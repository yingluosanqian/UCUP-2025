import argparse
import matplotlib
matplotlib.use("Agg")  # headless friendly
import matplotlib.pyplot as plt
from pathlib import Path
from typing import Dict, Iterable, List, Optional, Tuple

import numpy as np
import torch
import torch.nn as nn
import torch.nn.functional as F
from torch.utils.data import DataLoader, Dataset

from tqdm import tqdm


def _clamp(value: int, low: int, high: int) -> int:
    return max(low, min(high, value))


def parse_sol_file(
    path: Path, max_rows: Optional[int] = None, rng: Optional[np.random.Generator] = None
) -> List[List[int]]:
    """Read one log file and collect rows that start with 'sol:'."""
    rows: List[List[int]] = []
    with path.open("r", encoding="utf-8") as f:
        for line in f:
            if "sol:" not in line:
                continue
            try:
                _, payload = line.split("sol:", 1)
            except ValueError:
                continue
            parts = payload.strip().split(",")
            try:
                nums = [int(p.strip()) for p in parts if p.strip() != ""]
            except ValueError:
                continue
            if len(nums) > 8:
                # Legacy format had an extra penultimate column; drop it.
                nums.pop(-2)
            if len(nums) != 8:
                continue  # expect: cat + 6 numeric + target
            rows.append(nums)
    if max_rows is not None and len(rows) > max_rows:
        generator = rng if rng is not None else np.random.default_rng()
        indices = generator.choice(len(rows), size=max_rows, replace=False)
        rows = [rows[i] for i in indices]
    return rows


class SolDataset(Dataset):
    def __init__(
        self,
        files: Iterable[Path],
        numeric_stats: Optional[Dict[str, np.ndarray]] = None,
        max_rows_per_file: Optional[int] = None,
        rng: Optional[np.random.Generator] = None,
        log_numeric: bool = False,
    ):
        self.files = list(files)
        self.max_rows_per_file = max_rows_per_file
        all_rows: List[List[int]] = []
        for p in self.files:
            all_rows.extend(parse_sol_file(p, max_rows=max_rows_per_file, rng=rng))

        if not all_rows:
            raise ValueError(f"No valid data rows found in: {self.files}")

        arr = np.array(all_rows, dtype=np.float32)
        # Columns: [cat_feature, numeric... , target_cls]
        cat_raw = arr[:, 0].astype(np.int64)
        cls_target = arr[:, -1].astype(np.int64)

        # Clamp discrete columns to expected ranges then shift to 0-based indices.
        cat_clamped = np.array([_clamp(int(v), 1, 7) - 1 for v in cat_raw], dtype=np.int64)
        cls_clamped = np.array([_clamp(int(v), 1, 128) - 1 for v in cls_target], dtype=np.int64)

        numeric = arr[:, 1:-1].astype(np.float32)
        if log_numeric:
            numeric = np.sign(numeric) * np.log1p(np.abs(numeric))

        if numeric_stats is None:
            mean = numeric.mean(axis=0)
            std = numeric.std(axis=0)
            std[std < 1e-6] = 1.0
            numeric_stats = {"mean": mean.astype(np.float32), "std": std.astype(np.float32)}

        self.numeric_mean = numeric_stats["mean"]
        self.numeric_std = numeric_stats["std"]
        self.numeric = numeric
        self.cat = cat_clamped
        self.cls = cls_clamped
        self.num_classes = 128
        self.input_dim = numeric.shape[1] + 7  # one-hot for first column + numeric part
        self.stats = numeric_stats

    def __len__(self) -> int:
        return len(self.cls)

    def __getitem__(self, idx: int) -> Tuple[torch.Tensor, torch.Tensor]:
        numeric_norm = (self.numeric[idx] - self.numeric_mean) / self.numeric_std
        numeric_tensor = torch.from_numpy(numeric_norm.astype(np.float32))
        one_hot = torch.zeros(7, dtype=torch.float32)
        one_hot[self.cat[idx]] = 1.0
        features = torch.cat([one_hot, numeric_tensor], dim=0)
        cls_target = torch.tensor(self.cls[idx], dtype=torch.long)
        return features, cls_target


class SimpleNet(nn.Module):
    def __init__(self, input_dim: int, hidden: int = 4, num_classes: int = 128):
        super().__init__()
        self.backbone = nn.Sequential(
            nn.Linear(input_dim, hidden),
            nn.ReLU(),
            nn.Linear(hidden, hidden),
            nn.ReLU(),
        )
        self.cls_head = nn.Linear(hidden, num_classes)

    def forward(self, x: torch.Tensor) -> torch.Tensor:
        h = self.backbone(x)
        logits = self.cls_head(h)
        return logits


def accuracy_from_logits(logits: torch.Tensor, targets: torch.Tensor) -> float:
    preds = logits.argmax(dim=1)
    correct = (preds == targets).sum().item()
    return correct


def run_epoch(
    model: nn.Module,
    loader: DataLoader,
    optimizer: Optional[torch.optim.Optimizer],
    device: torch.device,
    log_interval: int,
    desc: str,
) -> Tuple[float, float]:
    is_train = optimizer is not None
    model.train(is_train)
    total_loss = 0.0
    total_acc = 0.0
    total_count = 0

    iterator = enumerate(loader, 1)
    if tqdm is not None:
        iterator = tqdm(iterator, total=len(loader), desc=desc, dynamic_ncols=True)

    for step, (x, y_cls) in iterator:
        x = x.to(device)
        y_cls = y_cls.to(device)

        with torch.set_grad_enabled(is_train):
            logits = model(x)
            loss = F.cross_entropy(logits, y_cls)

            if is_train:
                optimizer.zero_grad()
                loss.backward()
                optimizer.step()

        batch_size = x.size(0)
        total_loss += loss.item() * batch_size
        total_acc += accuracy_from_logits(logits, y_cls)
        total_count += batch_size

        if tqdm is not None:
            if step % log_interval == 0 or step == len(loader):
                iterator.set_postfix(
                    loss=total_loss / total_count,
                    acc=total_acc / total_count,
                )
        elif step % log_interval == 0:
            print(
                f"{desc} step {step}/{len(loader)} "
                f"loss={total_loss / total_count:.4f} acc={total_acc / total_count:.4f}"
            )

    return total_loss / total_count, total_acc / total_count


def build_loaders(
    train_dir: Path,
    val_dir: Path,
    batch_size: int,
    num_workers: int,
    max_rows_per_file: Optional[int],
    seed: int,
    log_numeric: bool,
) -> Tuple[SolDataset, SolDataset, DataLoader, DataLoader]:
    train_files = sorted(train_dir.glob("*.log"))
    val_files = sorted(val_dir.glob("*.log"))
    if not train_files:
        raise FileNotFoundError(f"No training .log files found in {train_dir}")
    if not val_files:
        raise FileNotFoundError(f"No validation .log files found in {val_dir}")

    rng = np.random.default_rng(seed)
    train_ds = SolDataset(train_files, max_rows_per_file=max_rows_per_file, rng=rng, log_numeric=log_numeric)
    # For val, use a separate generator for independence while still reproducible.
    val_ds = SolDataset(
        val_files,
        numeric_stats=train_ds.stats,
        max_rows_per_file=max_rows_per_file,
        rng=np.random.default_rng(seed + 1),
        log_numeric=log_numeric,
    )

    train_loader = DataLoader(
        train_ds,
        batch_size=batch_size,
        shuffle=True,
        num_workers=num_workers,
        pin_memory=True,
    )
    val_loader = DataLoader(
        val_ds,
        batch_size=batch_size,
        shuffle=False,
        num_workers=num_workers,
        pin_memory=True,
    )
    return train_ds, val_ds, train_loader, val_loader


def plot_history(history: Dict[str, List[float]], out_path: Path) -> None:
    """Plot loss/acc curves over epochs and save to file."""
    out_path.parent.mkdir(parents=True, exist_ok=True)
    epochs = np.arange(1, len(history["train_loss"]) + 1)

    plt.figure(figsize=(10, 4))
    plt.subplot(1, 2, 1)
    plt.plot(epochs, history["train_loss"], label="train")
    plt.plot(epochs, history["val_loss"], label="val")
    plt.xlabel("epoch")
    plt.ylabel("loss")
    plt.title("Loss")
    plt.legend()

    plt.subplot(1, 2, 2)
    plt.plot(epochs, history["train_acc"], label="train")
    plt.plot(epochs, history["val_acc"], label="val")
    plt.xlabel("epoch")
    plt.ylabel("accuracy")
    plt.title("Accuracy")
    plt.legend()

    plt.tight_layout()
    plt.savefig(out_path, dpi=200)
    plt.close()
    print(f"Saved curves to {out_path}")


def export_model(
    model: nn.Module,
    stats: Dict[str, np.ndarray],
    export_path: Path,
    log_numeric: bool,
    num_classes: int,
) -> None:
    """Dump model weights/biases and normalization stats to a header-only C++ file."""
    export_path.parent.mkdir(parents=True, exist_ok=True)
    state = model.state_dict()

    def flatten(t: torch.Tensor) -> List[float]:
        return t.detach().cpu().view(-1).tolist()

    input_dim = state["backbone.0.weight"].shape[1]
    hidden = state["backbone.0.weight"].shape[0]
    numeric_mean = stats["mean"].tolist()
    numeric_std = stats["std"].tolist()
    numeric_dim = len(numeric_mean)

    w1 = flatten(state["backbone.0.weight"])
    b1 = flatten(state["backbone.0.bias"])
    w2 = flatten(state["backbone.2.weight"])
    b2 = flatten(state["backbone.2.bias"])
    w_cls = flatten(state["cls_head.weight"])
    b_cls = flatten(state["cls_head.bias"])

    def write_array(f, name: str, values: List[float]):
        f.write(f"inline constexpr float {name}[] = {{")
        for i, v in enumerate(values):
            if i > 0:
                f.write(",")
            f.write(f"{v:.8f}")
        f.write("};\n")

    with export_path.open("w", encoding="utf-8") as f:
        f.write("#pragma once\n")
        f.write("#include <cstddef>\n\n")
        f.write("namespace exported_model {\n")
        f.write(f"inline constexpr bool LOG_NUMERIC = {str(bool(log_numeric)).lower()};\n")
        f.write(f"inline constexpr int INPUT_DIM = {input_dim};\n")
        f.write(f"inline constexpr int HIDDEN = {hidden};\n")
        f.write(f"inline constexpr int NUM_CLASSES = {num_classes};\n")
        f.write(f"inline constexpr int NUMERIC_DIM = {numeric_dim};\n\n")

        write_array(f, "NUMERIC_MEAN", numeric_mean)
        write_array(f, "NUMERIC_STD", numeric_std)
        write_array(f, "W1", w1)
        write_array(f, "B1", b1)
        write_array(f, "W2", w2)
        write_array(f, "B2", b2)
        write_array(f, "W_CLS", w_cls)
        write_array(f, "B_CLS", b_cls)
        f.write("} // namespace exported_model\n")

    print(f"Exported model header to {export_path}")


def main():
    parser = argparse.ArgumentParser(description="Train simple net on sol: logs.")
    parser.add_argument("--train-dir", type=str, default="autotune/train")
    parser.add_argument("--val-dir", type=str, default="autotune/val")
    parser.add_argument("--epochs", type=int, default=100)
    parser.add_argument("--batch-size", type=int, default=256)
    parser.add_argument("--lr", type=float, default=7e-4)
    parser.add_argument("--log-interval", type=int, default=100)
    parser.add_argument("--num-workers", type=int, default=0)
    parser.add_argument("--hidden", type=int, default=32)
    parser.add_argument(
        "--plot-path",
        type=str,
        default="autotune/training_curve.png",
        help="Where to save epoch-wise loss/acc plot. Leave empty to skip plotting.",
    )
    parser.add_argument(
        "--max-rows-per-file",
        type=int,
        default=30000,
        help="If a single log has more than this many sol rows, randomly sample this many.",
    )
    parser.add_argument(
        "--seed",
        type=int,
        default=42,
        help="Random seed for per-file sampling.",
    )
    parser.add_argument(
        "--log-numeric",
        action="store_true",
        help="Apply sign-preserving log1p to numeric features to reduce scale skew (useful when some columns are very large).",
    )
    parser.add_argument(
        "--export-path",
        type=str,
        default="autotune/exported_model.h",
        help="Where to dump trained model weights for C++ inference (header-only).",
    )
    args = parser.parse_args()

    device = torch.device("cuda" if torch.cuda.is_available() else "cpu")

    train_dir = Path(args.train_dir)
    val_dir = Path(args.val_dir)

    train_ds, val_ds, train_loader, val_loader = build_loaders(
        train_dir,
        val_dir,
        args.batch_size,
        args.num_workers,
        args.max_rows_per_file,
        args.seed,
        args.log_numeric,
    )

    model = SimpleNet(train_ds.input_dim, hidden=args.hidden, num_classes=train_ds.num_classes)
    model.to(device)

    optimizer = torch.optim.Adam(model.parameters(), lr=args.lr)

    history = {"train_loss": [], "val_loss": [], "train_acc": [], "val_acc": []}

    for epoch in range(1, args.epochs + 1):
        print(f"\nEpoch {epoch}/{args.epochs}")
        train_loss, train_acc = run_epoch(
            model, train_loader, optimizer, device, args.log_interval, desc="Train"
        )
        val_loss, val_acc = run_epoch(
            model, val_loader, None, device, args.log_interval, desc="Val"
        )
        history["train_loss"].append(train_loss)
        history["val_loss"].append(val_loss)
        history["train_acc"].append(train_acc)
        history["val_acc"].append(val_acc)
        print(
            f"Epoch {epoch} done | train_loss={train_loss:.4f} train_acc={train_acc:.4f} "
            f"| val_loss={val_loss:.4f} val_acc={val_acc:.4f}"
        )

    if args.plot_path:
        plot_history(history, Path(args.plot_path))

    # Export weights for C++ inference.
    if args.export_path:
        export_model(
            model,
            train_ds.stats,
            Path(args.export_path),
            log_numeric=args.log_numeric,
            num_classes=train_ds.num_classes,
        )

    # Example forward on one batch to show probability distribution for the last column.
    model.eval()
    with torch.no_grad():
        sample_batch = next(iter(val_loader))[0].to(device)
        logits = model(sample_batch)
        probs = torch.softmax(logits, dim=1)
        print(f"Sample probability distribution shape: {tuple(probs.shape)}")


if __name__ == "__main__":
    main()

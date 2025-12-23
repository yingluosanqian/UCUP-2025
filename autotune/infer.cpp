#include <algorithm>
#include <cmath>
#include <vector>
#include "exported_model.h"

// Expect input features: raw first column (cat, 1-7) in feat[0], followed by raw numeric columns.
inline int infer(const std::vector<float>& feat) {
    using namespace exported_model;
    if (feat.size() != static_cast<size_t>(NUMERIC_DIM + 1)) return -1;

    std::vector<float> x(INPUT_DIM, 0.0f);
    int cat = static_cast<int>(std::lround(feat[0]));
    cat = std::max(1, std::min(7, cat)) - 1;
    x[cat] = 1.0f;
    for (int i = 0; i < NUMERIC_DIM; ++i) {
        float v = feat[i + 1];
        if (LOG_NUMERIC) v = std::copysign(std::log1p(std::abs(v)), v);
        v = (v - NUMERIC_MEAN[i]) / NUMERIC_STD[i];
        x[7 + i] = v;
    }

    auto matvec = [](const float* W, int rows, int cols, const std::vector<float>& xv, std::vector<float>& out) {
        out.assign(rows, 0.0f);
        for (int r = 0; r < rows; ++r) {
            const float* wrow = W + r * cols;
            float sum = 0.0f;
            for (int c = 0; c < cols; ++c) sum += wrow[c] * xv[c];
            out[r] = sum;
        }
    };

    std::vector<float> h1, h2, logits;
    matvec(W1, HIDDEN, INPUT_DIM, x, h1);
    for (int i = 0; i < HIDDEN; ++i) h1[i] = std::max(0.0f, h1[i] + B1[i]);
    matvec(W2, HIDDEN, HIDDEN, h1, h2);
    for (int i = 0; i < HIDDEN; ++i) h2[i] = std::max(0.0f, h2[i] + B2[i]);
    matvec(W_CLS, NUM_CLASSES, HIDDEN, h2, logits);
    for (int i = 0; i < NUM_CLASSES; ++i) logits[i] += B_CLS[i];

    int best = 0;
    float best_logit = logits[0];
    for (int i = 1; i < NUM_CLASSES; ++i) {
        if (logits[i] > best_logit) {
            best_logit = logits[i];
            best = i;
        }
    }
    return best + 1;  // back to 1-128 range
}

// Minimal example main (optional, remove in submission).
int main() {
    std::vector<float> feat(exported_model::NUMERIC_DIM + 1, 0.0f);
    feat[0] = 1;  // categorical value
    int pred = infer(feat);
    return 0;
}

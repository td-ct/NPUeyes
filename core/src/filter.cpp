#include <npe/filter.hpp>

#include <algorithm>
#include <cmath>

namespace npe {

double EmaFilter::update(double value) {
    if (!initialized_) {
        value_ = value;
        initialized_ = true;
        return value_;
    }
    value_ = alpha_ * value + (1.0 - alpha_) * value_;
    return value_;
}

void EmaFilter::reset(double value) {
    value_ = value;
    initialized_ = true;
}

OneEuroFilter::OneEuroFilter(double minCutoff, double beta, double cutoffDerivative)
    : minCutoff_(minCutoff), beta_(beta), cutoffDerivative_(cutoffDerivative) {}

double OneEuroFilter::cutoffFor(double derivative) const {
    return minCutoff_ + beta_ * std::abs(derivative);
}

double OneEuroFilter::smooth(double value, double previousRaw, double timestamp,
                             double& previousTimestamp, double& estimate,
                             double& derivativeEstimate, bool& initialized) const {
    if (!initialized) {
        previousTimestamp = timestamp;
        estimate = value;
        derivativeEstimate = 0.0;
        initialized = true;
        return estimate;
    }
    const double dt = timestamp - previousTimestamp;
    if (dt <= 1e-6) {
        return estimate;
    }
    const double rawDerivative = (value - previousRaw) / dt;
    const double derivative =
        (1.0 - std::exp(-2.0 * 3.14159265358979323846 * cutoffDerivative_ * dt)) * rawDerivative +
        std::exp(-2.0 * 3.14159265358979323846 * cutoffDerivative_ * dt) * derivativeEstimate;
    const double cutoff = cutoffFor(derivative);
    const double alpha = 1.0 / (1.0 + 1.0 / (2.0 * 3.14159265358979323846 * cutoff * dt));
    estimate = alpha * value + (1.0 - alpha) * estimate;
    derivativeEstimate = derivative;
    previousTimestamp = timestamp;
    return estimate;
}

ScreenPoint OneEuroFilter::update(const ScreenPoint& point, double timestampSeconds) {
    ScreenPoint result;
    result.x = smooth(point.x, previousRawX_, timestampSeconds, previousTimestampX_, estimateX_,
                      derivativeX_, initializedX_);
    result.y = smooth(point.y, previousRawY_, timestampSeconds, previousTimestampY_, estimateY_,
                      derivativeY_, initializedY_);
    previousRawX_ = point.x;
    previousRawY_ = point.y;
    return result;
}

void OneEuroFilter::reset() {
    initializedX_ = false;
    initializedY_ = false;
    derivativeX_ = 0.0;
    derivativeY_ = 0.0;
}

}  // namespace npe

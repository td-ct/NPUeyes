#pragma once

#include <npe/types.hpp>

namespace npe {

// Exponential moving average for scalar signals (e.g. EAR baselines).
class EmaFilter {
public:
    explicit EmaFilter(double alpha = 0.2) : alpha_(alpha) {}

    double update(double value);
    double value() const {
        return value_;
    }
    void reset(double value);

private:
    double alpha_;
    double value_ = 0.0;
    bool initialized_ = false;
};

// One Euro filter for the gaze point: strong smoothing when the gaze
// is steady, low latency when it moves quickly. Operates on normalized
// screen coordinates; frequency is in Hz.
class OneEuroFilter {
public:
    OneEuroFilter(double minCutoff = 1.0, double beta = 0.02, double cutoffDerivative = 1.0);

    ScreenPoint update(const ScreenPoint& point, double timestampSeconds);
    void reset();

private:
    double smooth(double value, double previousRaw, double timestamp, double& previousTimestamp,
                  double& estimate, double& derivativeEstimate, bool& initialized) const;
    double cutoffFor(double derivative) const;

    double minCutoff_;
    double beta_;
    double cutoffDerivative_;

    double previousRawX_ = 0.0;
    double previousRawY_ = 0.0;
    double previousTimestampX_ = 0.0;
    double previousTimestampY_ = 0.0;
    double estimateX_ = 0.0;
    double estimateY_ = 0.0;
    double derivativeX_ = 0.0;
    double derivativeY_ = 0.0;
    bool initializedX_ = false;
    bool initializedY_ = false;
};

}

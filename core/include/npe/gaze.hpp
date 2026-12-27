#pragma once

#include <npe/types.hpp>

namespace npe {

// Estimates the gaze direction in normalized eye space from the iris
// position relative to the eye corners. Both eyes are averaged; when
// one eye is closed (blink) only the open eye contributes.
//
// This is deliberately not a deep gaze network: the iris-offset signal
// is robust, cheap to compute on the CPU next to the NPU inference and
// precise enough for the 5-point calibration targets (4 corners + center).
// Head rotation is only compensated implicitly by the calibration, so
// large head movements after calibration reduce accuracy (see docs).
GazeSample estimateGaze(const FaceLandmarks& face, double rightEar, double leftEar,
                        double blinkEarRatio, double baselineEar);

}

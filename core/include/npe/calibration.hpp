#pragma once

#include <array>
#include <cstddef>
#include <vector>

#include <npe/types.hpp>

namespace npe {

// One calibration target: where the user looked (screen, normalized)
// and the averaged gaze samples measured while looking there.
struct CalibrationPoint {
    ScreenPoint target;
    GazeSample gaze;
};

// Affine mapping from gaze eye space to normalized screen coordinates:
//   screenX = a0 * gazeX + a1 * gazeY + a2
//   screenY = b0 * gazeX + b1 * gazeY + b2
// Six parameters are fitted by least squares over all calibration
// points, so the 5-point scheme (4 corners + center) is overdetermined
// and residual errors can be reported.
struct GazeMapping {
    std::array<double, 6> coefficients{};  // a0, a1, a2, b0, b1, b2
    bool valid = false;

    ScreenPoint map(const GazeSample& gaze) const;
};

struct CalibrationResult {
    GazeMapping mapping;
    std::vector<double> residualErrors;  // per point, in normalized screen units
    double meanError = 0.0;
    double maxError = 0.0;
    bool success = false;
};

// Fits the affine mapping. Requires at least 3 points; the standard
// 5-point scheme is recommended. Points with invalid gaze are ignored.
CalibrationResult fitCalibration(const std::vector<CalibrationPoint>& points);

// The standard 5 targets in normalized screen coordinates with a margin.
std::vector<ScreenPoint> defaultCalibrationTargets(double margin = 0.05);

}

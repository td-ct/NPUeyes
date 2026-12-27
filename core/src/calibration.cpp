#include <npe/calibration.hpp>

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace npe {
namespace {

// Solves A * x = b for a square system with Gauss elimination and
// partial pivoting. Returns false for (near-)singular systems.
bool solveLinearSystem(std::vector<std::vector<double>> matrix, std::vector<double> rhs,
                       std::vector<double>& solution) {
    const std::size_t n = rhs.size();
    for (std::size_t col = 0; col < n; ++col) {
        std::size_t pivot = col;
        for (std::size_t row = col + 1; row < n; ++row) {
            if (std::abs(matrix[row][col]) > std::abs(matrix[pivot][col])) {
                pivot = row;
            }
        }
        if (std::abs(matrix[pivot][col]) < 1e-12) {
            return false;
        }
        std::swap(matrix[pivot], matrix[col]);
        std::swap(rhs[pivot], rhs[col]);
        for (std::size_t row = col + 1; row < n; ++row) {
            const double factor = matrix[row][col] / matrix[col][col];
            for (std::size_t k = col; k < n; ++k) {
                matrix[row][k] -= factor * matrix[col][k];
            }
            rhs[row] -= factor * rhs[col];
        }
    }
    solution.assign(n, 0.0);
    for (std::size_t row = n; row-- > 0;) {
        double sum = rhs[row];
        for (std::size_t k = row + 1; k < n; ++k) {
            sum -= matrix[row][k] * solution[k];
        }
        solution[row] = sum / matrix[row][row];
    }
    return true;
}

// Least-squares fit of screen = c0 * gx + c1 * gy + c2 for one axis.
bool fitAxis(const std::vector<CalibrationPoint>& points, int axis, double& c0, double& c1,
             double& c2) {
    // Normal equations for the 3-parameter model.
    std::vector<std::vector<double>> ata(3, std::vector<double>(3, 0.0));
    std::vector<double> atb(3, 0.0);
    std::size_t used = 0;
    for (const CalibrationPoint& point : points) {
        if (!point.gaze.valid) {
            continue;
        }
        const double row[3] = {point.gaze.x, point.gaze.y, 1.0};
        const double value = axis == 0 ? point.target.x : point.target.y;
        for (std::size_t i = 0; i < 3; ++i) {
            for (std::size_t j = 0; j < 3; ++j) {
                ata[i][j] += row[i] * row[j];
            }
            atb[i] += row[i] * value;
        }
        ++used;
    }
    if (used < 3) {
        return false;
    }
    std::vector<double> solution;
    if (!solveLinearSystem(ata, atb, solution)) {
        return false;
    }
    c0 = solution[0];
    c1 = solution[1];
    c2 = solution[2];
    return true;
}

}  // namespace

ScreenPoint GazeMapping::map(const GazeSample& gaze) const {
    ScreenPoint screen;
    screen.x = coefficients[0] * gaze.x + coefficients[1] * gaze.y + coefficients[2];
    screen.y = coefficients[3] * gaze.x + coefficients[4] * gaze.y + coefficients[5];
    return screen;
}

CalibrationResult fitCalibration(const std::vector<CalibrationPoint>& points) {
    CalibrationResult result;
    double a0 = 0.0, a1 = 0.0, a2 = 0.0, b0 = 0.0, b1 = 0.0, b2 = 0.0;
    if (!fitAxis(points, 0, a0, a1, a2) || !fitAxis(points, 1, b0, b1, b2)) {
        return result;
    }
    result.mapping.coefficients = {a0, a1, a2, b0, b1, b2};
    result.mapping.valid = true;

    for (const CalibrationPoint& point : points) {
        if (!point.gaze.valid) {
            continue;
        }
        const ScreenPoint mapped = result.mapping.map(point.gaze);
        const double dx = mapped.x - point.target.x;
        const double dy = mapped.y - point.target.y;
        result.residualErrors.push_back(std::sqrt(dx * dx + dy * dy));
    }
    for (const double error : result.residualErrors) {
        result.meanError += error;
        result.maxError = std::max(result.maxError, error);
    }
    if (!result.residualErrors.empty()) {
        result.meanError /= static_cast<double>(result.residualErrors.size());
    }
    result.success = result.mapping.valid && result.residualErrors.size() >= 3;
    return result;
}

std::vector<ScreenPoint> defaultCalibrationTargets(double margin) {
    const double lo = margin;
    const double hi = 1.0 - margin;
    const double mid = 0.5;
    return {
        {lo, lo},   // top left
        {hi, lo},   // top right
        {lo, hi},   // bottom left
        {hi, hi},   // bottom right
        {mid, mid}  // center cross
    };
}

}  // namespace npe

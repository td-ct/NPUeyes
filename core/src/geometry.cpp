#include <npe/geometry.hpp>

#include <algorithm>
#include <stdexcept>

namespace npe {

CropRegion centerSquareCrop(int frameWidth, int frameHeight) {
    if (frameWidth <= 0 || frameHeight <= 0) {
        throw std::invalid_argument("Frame dimensions must be positive");
    }
    const double side = std::min(frameWidth, frameHeight);
    return {(frameWidth - side) * 0.5, (frameHeight - side) * 0.5, side, side};
}

CropRegion squareCropFromDetection(double x0, double y0, double x1, double y1,
                                   double margin) {
    if (x1 <= x0 || y1 <= y0 || margin < 0.0) {
        throw std::invalid_argument("Invalid detection box or crop margin");
    }
    const double centerX = (x0 + x1) * 0.5;
    const double centerY = (y0 + y1) * 0.5;
    const double side = (1.0 + 2.0 * margin) * std::max(x1 - x0, y1 - y0);
    return {centerX - side * 0.5, centerY - side * 0.5, side, side};
}

double landmarkAxisScale(double cropSize, int inputSize, bool normalized) {
    if (cropSize <= 0.0 || inputSize <= 0) {
        throw std::invalid_argument("Crop and input dimensions must be positive");
    }
    return normalized ? cropSize : cropSize / inputSize;
}

}

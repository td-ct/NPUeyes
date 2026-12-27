#include <npe/gaze.hpp>

#include <npe/landmarks.hpp>

namespace npe {

GazeSample estimateGaze(const FaceLandmarks& face, double rightEar, double leftEar,
                        double blinkEarRatio, double baselineEar) {
    GazeSample sample;
    if (baselineEar <= 1e-6) {
        return sample;
    }
    const bool rightOpen = rightEar / baselineEar >= blinkEarRatio;
    const bool leftOpen = leftEar / baselineEar >= blinkEarRatio;
    if (!rightOpen && !leftOpen) {
        return sample;
    }

    double x = 0.0;
    double y = 0.0;
    int count = 0;
    if (rightOpen) {
        const Point2f offset = lm::rightIrisOffset(face);
        x += offset.x;
        y += offset.y;
        ++count;
    }
    if (leftOpen) {
        const Point2f offset = lm::leftIrisOffset(face);
        x += offset.x;
        y += offset.y;
        ++count;
    }
    sample.x = x / count;
    sample.y = y / count;
    sample.valid = true;
    return sample;
}

}  // namespace npe

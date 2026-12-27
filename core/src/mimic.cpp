#include <npe/mimic.hpp>

#include <algorithm>
#include <cmath>

#include <npe/landmarks.hpp>

namespace npe {
namespace {

double cornerRaise(const FaceLandmarks& face, std::size_t corner, std::size_t lipTop,
                   std::size_t lipBottom, double scale) {
    if (scale <= 1e-6) {
        return 0.0;
    }
    // Positive when the corner sits higher (smaller y) than the lip center line.
    const double lipCenterY = (face[lipTop].y + face[lipBottom].y) * 0.5;
    return (lipCenterY - face[corner].y) / scale;
}

}  // namespace

MimicMetrics computeMimicMetrics(const FaceLandmarks& face) {
    MimicMetrics metrics;
    const double scale = lm::interOcularDistance(face);
    const double mouthWidthPx = distance(face[lm::kMouthCornerRight], face[lm::kMouthCornerLeft]);
    if (scale <= 1e-6 || mouthWidthPx <= 1e-6) {
        return metrics;
    }

    metrics.rightEar = lm::rightEyeAspectRatio(face);
    metrics.leftEar = lm::leftEyeAspectRatio(face);
    metrics.mouthOpen = distance(face[lm::kInnerUpperLip], face[lm::kInnerLowerLip]) / mouthWidthPx;
    metrics.mouthWidth = mouthWidthPx / scale;
    metrics.cornerRight = cornerRaise(face, lm::kMouthCornerRight, lm::kUpperLipRight,
                                      lm::kLowerLipRight, scale);
    metrics.cornerLeft = cornerRaise(face, lm::kMouthCornerLeft, lm::kUpperLipLeft,
                                     lm::kLowerLipLeft, scale);
    metrics.smile = (metrics.cornerRight + metrics.cornerLeft) * 0.5;
    metrics.browRight = lm::rightEyebrowRaise(face);
    metrics.browLeft = lm::leftEyebrowRaise(face);
    metrics.valid = true;
    return metrics;
}

const char* gestureName(Gesture gesture) {
    switch (gesture) {
    case Gesture::BlinkRight:
        return "blink_right";
    case Gesture::BlinkLeft:
        return "blink_left";
    case Gesture::MouthOpen:
        return "mouth_open";
    case Gesture::Smile:
        return "smile";
    case Gesture::MouthCornerRight:
        return "mouth_corner_right";
    case Gesture::MouthCornerLeft:
        return "mouth_corner_left";
    case Gesture::EyebrowsUp:
        return "eyebrows_up";
    case Gesture::Shock:
        return "shock";
    default:
        return "none";
    }
}

GestureStates detectGestures(const MimicMetrics& metrics, const MimicThresholds& thresholds) {
    GestureStates states;
    if (!metrics.valid || thresholds.baselineEar <= 1e-6) {
        return states;
    }

    const double baseline = thresholds.baselineEar;
    states.blinkRight = metrics.rightEar / baseline < thresholds.blinkEarRatio;
    states.blinkLeft = metrics.leftEar / baseline < thresholds.blinkEarRatio;
    states.mouthOpen = metrics.mouthOpen > thresholds.mouthOpenRatio;

    const bool cornersRaised = metrics.smile > thresholds.smileRaise;
    const bool mouthWide = metrics.mouthWidth > thresholds.neutralMouthWidth * thresholds.smileWidthRatio;
    states.smile = cornersRaised && mouthWide;

    const double asymmetry = std::abs(metrics.cornerRight - metrics.cornerLeft);
    const bool asymmetric = asymmetry > thresholds.cornerAsymmetry;
    states.mouthCornerRight = asymmetric && metrics.cornerRight > thresholds.cornerRaise &&
                              metrics.cornerRight > metrics.cornerLeft;
    states.mouthCornerLeft = asymmetric && metrics.cornerLeft > thresholds.cornerRaise &&
                             metrics.cornerLeft > metrics.cornerRight;

    states.eyebrowsUp = metrics.browRight > thresholds.browRaise &&
                        metrics.browLeft > thresholds.browRaise;

    const bool eyesWide = metrics.rightEar / baseline > thresholds.wideEarRatio &&
                          metrics.leftEar / baseline > thresholds.wideEarRatio;
    states.shock = states.eyebrowsUp && eyesWide && states.mouthOpen;
    return states;
}

}  // namespace npe

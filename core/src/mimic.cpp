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
    case Gesture::BlinkBoth:
        return "blink_both";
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
    case Gesture::GazeNorth:
        return "gaze_north";
    case Gesture::GazeNorthEast:
        return "gaze_north_east";
    case Gesture::GazeEast:
        return "gaze_east";
    case Gesture::GazeSouthEast:
        return "gaze_south_east";
    case Gesture::GazeSouth:
        return "gaze_south";
    case Gesture::GazeSouthWest:
        return "gaze_south_west";
    case Gesture::GazeWest:
        return "gaze_west";
    case Gesture::GazeNorthWest:
        return "gaze_north_west";
    case Gesture::HeadNorth:
        return "head_north";
    case Gesture::HeadNorthEast:
        return "head_north_east";
    case Gesture::HeadEast:
        return "head_east";
    case Gesture::HeadSouthEast:
        return "head_south_east";
    case Gesture::HeadSouth:
        return "head_south";
    case Gesture::HeadSouthWest:
        return "head_south_west";
    case Gesture::HeadWest:
        return "head_west";
    case Gesture::HeadNorthWest:
        return "head_north_west";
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
    const bool rightClosed = metrics.rightEar / baseline < thresholds.blinkEarRatio;
    const bool leftClosed = metrics.leftEar / baseline < thresholds.blinkEarRatio;
    // Mutually exclusive: individual winks require the other eye to be open.
    // Both-closed is a separate gesture (natural blink or deliberate squint).
    states.blinkRight = rightClosed && !leftClosed;
    states.blinkLeft = leftClosed && !rightClosed;
    states.blinkBoth = rightClosed && leftClosed;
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

int directionSector(double dx, double dy, double threshold) {
    const double magnitude = std::sqrt(dx * dx + dy * dy);
    if (magnitude < threshold) {
        return -1;
    }
    // Screen convention: +x = right, +y = down. atan2 returns [-PI, PI].
    // Sector 0 = East (angle 0), increasing clockwise (screen y is down).
    const double angle = std::atan2(dy, dx);
    constexpr double kSectorAngle = 3.14159265358979323846 / 4.0;  // 45 degrees
    // Shift by half a sector so sector boundaries fall between directions.
    int sector = static_cast<int>(std::floor((angle + kSectorAngle / 2.0) / kSectorAngle));
    sector = ((sector % 8) + 8) % 8;  // normalize to [0, 7]
    return sector;
}

void applyDirectionSector(GestureStates& states, int sector, bool isGaze) {
    if (sector < 0 || sector > 7) {
        return;
    }
    // Sector order: 0=E, 1=SE, 2=S, 3=SW, 4=W, 5=NW, 6=N, 7=NE
    if (isGaze) {
        switch (sector) {
        case 0: states.gazeEast = true; break;
        case 1: states.gazeSouthEast = true; break;
        case 2: states.gazeSouth = true; break;
        case 3: states.gazeSouthWest = true; break;
        case 4: states.gazeWest = true; break;
        case 5: states.gazeNorthWest = true; break;
        case 6: states.gazeNorth = true; break;
        case 7: states.gazeNorthEast = true; break;
        }
    } else {
        switch (sector) {
        case 0: states.headEast = true; break;
        case 1: states.headSouthEast = true; break;
        case 2: states.headSouth = true; break;
        case 3: states.headSouthWest = true; break;
        case 4: states.headWest = true; break;
        case 5: states.headNorthWest = true; break;
        case 6: states.headNorth = true; break;
        case 7: states.headNorthEast = true; break;
        }
    }
}

}  // namespace npe

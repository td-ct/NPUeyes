#pragma once

#include <cstdint>

#include <npe/types.hpp>

namespace npe {

// Scale-invariant mimic metrics computed from one frame of landmarks.
// All distances are normalized by a stable face reference so that the
// thresholds in config/gestures.json do not depend on camera distance.
struct MimicMetrics {
    double rightEar = 0.0;         // eye aspect ratio, right eye
    double leftEar = 0.0;          // eye aspect ratio, left eye
    double mouthOpen = 0.0;        // inner lip distance / mouth width
    double mouthWidth = 0.0;       // mouth corner distance / inter-ocular distance
    double smile = 0.0;            // mouth corner raise relative to lip center line
    double cornerRight = 0.0;      // right mouth corner raise (subject's right)
    double cornerLeft = 0.0;       // left mouth corner raise (subject's left)
    double browRight = 0.0;        // eyebrow raise, right
    double browLeft = 0.0;         // eyebrow raise, left
    bool valid = false;            // false when face geometry is degenerate
};

MimicMetrics computeMimicMetrics(const FaceLandmarks& face);

// Gesture identifiers. Each entry maps to an action in config/hotkeys.json.
// Tongue gestures are intentionally absent: the 478-landmark model has no
// tongue landmarks; see docs/ARCHITECTURE.md for the planned extension point.
enum class Gesture : std::uint32_t {
    None = 0,
    BlinkRight,
    BlinkLeft,
    MouthOpen,
    Smile,
    MouthCornerRight,
    MouthCornerLeft,
    EyebrowsUp,
    Shock,
    Count
};

const char* gestureName(Gesture gesture);

// Thresholds are absolute values on the normalized metrics above.
// baselineEar is the open-eye EAR established during calibration; blink
// detection uses the ratio metric/baseline so it adapts to the person.
struct MimicThresholds {
    double blinkEarRatio = 0.65;       // EAR / baselineEar below this = closed
    double mouthOpenRatio = 0.35;      // inner lip distance / mouth width
    double smileWidthRatio = 1.15;     // mouthWidth relative to neutral baseline
    double smileRaise = 0.04;          // corner raise normalized by inter-ocular distance
    double cornerRaise = 0.05;         // unilateral corner raise
    double cornerAsymmetry = 0.03;     // min. difference between the two corners
    double browRaise = 0.42;           // eyebrow-eye distance / inter-ocular distance
    double wideEarRatio = 1.15;        // EAR / baselineEar above this = wide eyes
    double neutralMouthWidth = 0.95;   // mouthWidth baseline from calibration
    double baselineEar = 0.30;         // open-eye EAR from calibration
};

struct GestureStates {
    bool blinkRight = false;
    bool blinkLeft = false;
    bool mouthOpen = false;
    bool smile = false;
    bool mouthCornerRight = false;
    bool mouthCornerLeft = false;
    bool eyebrowsUp = false;
    bool shock = false;
};

GestureStates detectGestures(const MimicMetrics& metrics, const MimicThresholds& thresholds);

}

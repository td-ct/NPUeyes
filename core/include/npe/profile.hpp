#pragma once

#include <string>

#include <npe/calibration.hpp>
#include <npe/mimic.hpp>

namespace npe {

// Persistent result of a calibration run: the gaze-to-screen mapping plus
// the personal baselines that the mimic thresholds are relative to.
struct CalibrationProfile {
    GazeMapping mapping;
    double baselineEar = 0.30;        // open-eye EAR of the user
    double neutralMouthWidth = 0.95;  // relaxed mouth width / inter-ocular distance
    bool valid = false;
};

// Serializes to the JSON shape used in config/calibration.json.
std::string profileToJson(const CalibrationProfile& profile);

// Parses config/calibration.json content. Throws std::runtime_error on
// malformed content; returns an invalid profile when the file describes
// no usable calibration (e.g. directly after installation).
CalibrationProfile profileFromJson(const std::string& jsonText);

// Applies the personal baselines to the gesture thresholds.
void applyProfile(const CalibrationProfile& profile, MimicThresholds& thresholds);

}

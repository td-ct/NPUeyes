#pragma once

#include <string>
#include <vector>

#include <npe/calibration.hpp>
#include <npe/mimic.hpp>

namespace npe {

// One eye calibration captured at a specific head pose: the user aligned
// their head to one of the diagonal crosses and repeated the 5-point eye
// calibration while keeping the head still.
struct PoseCalibration {
    HeadPose headPose;   // head pose (yaw/pitch) during this calibration
    GazeMapping mapping; // eye mapping valid at this head pose
};

// Persistent result of a calibration run: the gaze-to-screen mapping plus
// the personal baselines that the mimic thresholds are relative to.
// headMapping is fitted in a second calibration round where the user
// moves their head (not just eyes) toward the targets. It is optional:
// profiles calibrated before this feature was added have no headMapping.
// poseMappings holds one eye mapping per head pose from the intermediate
// calibration rounds; at runtime the mapping is blended by head pose so
// eye-only tracking stays correct when the head is held differently than
// during calibration. Optional for backward compatibility.
struct CalibrationProfile {
    GazeMapping mapping;
    GazeMapping headMapping;          // head pose (yaw/pitch) -> screen
    std::vector<PoseCalibration> poseMappings;  // eye mappings per head pose
    double baselineEar = 0.30;        // open-eye EAR of the user
    double neutralMouthWidth = 0.95;  // relaxed mouth width / inter-ocular distance
    double smoothingFactor = 0.5;     // gaze smoothing 0.0 (raw) .. 1.0 (max smooth)
    bool valid = false;

    bool hasHeadMapping() const { return headMapping.valid; }
};

// Returns the eye mapping to use for the given current head pose: an
// inverse-distance-weighted blend of the pose-specific calibrations in
// yaw/pitch space. Falls back to the base mapping when the pose is
// invalid or no pose calibrations are stored (old profiles).
GazeMapping mappingForHeadPose(const CalibrationProfile& profile, const HeadPose& pose);

// Serializes to the JSON shape used in config/calibration.json.
std::string profileToJson(const CalibrationProfile& profile);

// Parses config/calibration.json content. Throws std::runtime_error on
// malformed content; returns an invalid profile when the file describes
// no usable calibration (e.g. directly after installation).
CalibrationProfile profileFromJson(const std::string& jsonText);

// Applies the personal baselines to the gesture thresholds.
void applyProfile(const CalibrationProfile& profile, MimicThresholds& thresholds);

}

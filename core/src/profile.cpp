#include <npe/profile.hpp>

#include <iomanip>
#include <sstream>
#include <stdexcept>

#include <npe/json.hpp>

namespace npe {

std::string profileToJson(const CalibrationProfile& profile) {
    if (!profile.mapping.valid) {
        throw std::runtime_error("Cannot serialize an invalid calibration profile");
    }
    std::ostringstream out;
    out << std::setprecision(17);
    out << "{\n";
    out << "  \"schemaVersion\": 1,\n";
    out << "  \"mapping\": {\"coefficients\": [";
    for (std::size_t i = 0; i < 6; ++i) {
        out << (i == 0 ? "" : ", ") << profile.mapping.coefficients[i];
    }
    out << "]},\n";
    if (profile.headMapping.valid) {
        out << "  \"headMapping\": {\"coefficients\": [";
        for (std::size_t i = 0; i < 6; ++i) {
            out << (i == 0 ? "" : ", ") << profile.headMapping.coefficients[i];
        }
        out << "]},\n";
    }
    out << "  \"baselineEar\": " << profile.baselineEar << ",\n";
    out << "  \"neutralMouthWidth\": " << profile.neutralMouthWidth << ",\n";
    out << "  \"smoothingFactor\": " << profile.smoothingFactor << "\n";
    out << "}\n";
    return out.str();
}

CalibrationProfile profileFromJson(const std::string& jsonText) {
    CalibrationProfile profile;
    const Json root = Json::parse(jsonText);
    if (!root.contains("mapping")) {
        return profile;
    }
    const Json& coefficients = root.at("mapping").at("coefficients");
    if (!coefficients.isArray() || coefficients.arrayItems().size() != 6) {
        throw std::runtime_error("calibration.json: mapping.coefficients must have 6 entries");
    }
    for (std::size_t i = 0; i < 6; ++i) {
        profile.mapping.coefficients[i] = coefficients.arrayItems()[i].numberValue();
    }
    profile.mapping.valid = true;
    if (root.contains("headMapping") && root.at("headMapping").contains("coefficients")) {
        const Json& headCoeffs = root.at("headMapping").at("coefficients");
        if (headCoeffs.isArray() && headCoeffs.arrayItems().size() == 6) {
            for (std::size_t i = 0; i < 6; ++i) {
                profile.headMapping.coefficients[i] = headCoeffs.arrayItems()[i].numberValue();
            }
            profile.headMapping.valid = true;
        }
    }
    if (root.contains("baselineEar")) {
        profile.baselineEar = root.at("baselineEar").numberValue();
    }
    if (root.contains("neutralMouthWidth")) {
        profile.neutralMouthWidth = root.at("neutralMouthWidth").numberValue();
    }
    if (root.contains("smoothingFactor")) {
        profile.smoothingFactor = root.at("smoothingFactor").numberValue();
    }
    if (profile.baselineEar <= 1e-6 || profile.neutralMouthWidth <= 1e-6) {
        throw std::runtime_error("calibration.json: baselines must be positive");
    }
    profile.valid = true;
    return profile;
}

void applyProfile(const CalibrationProfile& profile, MimicThresholds& thresholds) {
    if (!profile.valid) {
        return;
    }
    thresholds.baselineEar = profile.baselineEar;
    thresholds.neutralMouthWidth = profile.neutralMouthWidth;
}

GazeMapping mappingForHeadPose(const CalibrationProfile& profile, const HeadPose& pose) {
    if (pose.valid && !profile.poseMappings.empty()) {
        // Inverse-distance-weighted blend of the pose-specific eye
        // mappings in yaw/pitch space. The epsilon keeps the weight
        // finite at an exact pose match and lets that pose dominate.
        constexpr double kEpsilon = 1e-4;
        double weightSum = 0.0;
        std::array<double, 6> blended{};
        for (const PoseCalibration& entry : profile.poseMappings) {
            if (!entry.mapping.valid || !entry.headPose.valid) {
                continue;
            }
            const double dyaw = pose.yaw - entry.headPose.yaw;
            const double dpitch = pose.pitch - entry.headPose.pitch;
            const double distSquared = dyaw * dyaw + dpitch * dpitch;
            const double weight = 1.0 / (distSquared + kEpsilon);
            weightSum += weight;
            for (std::size_t i = 0; i < 6; ++i) {
                blended[i] += weight * entry.mapping.coefficients[i];
            }
        }
        if (weightSum > 0.0) {
            GazeMapping result;
            for (std::size_t i = 0; i < 6; ++i) {
                result.coefficients[i] = blended[i] / weightSum;
            }
            result.valid = true;
            return result;
        }
    }
    return profile.mapping;
}

}  // namespace npe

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
    out << "  \"baselineEar\": " << profile.baselineEar << ",\n";
    out << "  \"neutralMouthWidth\": " << profile.neutralMouthWidth << "\n";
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
    if (root.contains("baselineEar")) {
        profile.baselineEar = root.at("baselineEar").numberValue();
    }
    if (root.contains("neutralMouthWidth")) {
        profile.neutralMouthWidth = root.at("neutralMouthWidth").numberValue();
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

}  // namespace npe

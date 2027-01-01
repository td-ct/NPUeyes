#include <npe/actions.hpp>

#include <algorithm>
#include <cctype>
#include <stdexcept>

#include <npe/json.hpp>

namespace npe {
namespace {

std::string lowercase(std::string value) {
    std::transform(value.begin(), value.end(), value.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return value;
}

Gesture parseGestureName(const std::string& name) {
    for (std::size_t i = 1; i < static_cast<std::size_t>(Gesture::Count); ++i) {
        const Gesture gesture = static_cast<Gesture>(i);
        if (name == gestureName(gesture)) {
            return gesture;
        }
    }
    throw std::runtime_error("Unknown gesture in hotkeys.json: " + name);
}

double numberOr(const Json& object, const std::string& key, double fallback) {
    if (!object.contains(key)) {
        return fallback;
    }
    return object.at(key).numberValue();
}

std::uint32_t uintOr(const Json& object, const std::string& key, std::uint32_t fallback) {
    return static_cast<std::uint32_t>(numberOr(object, key, fallback));
}

Action parseAction(const Json& json) {
    Action action;
    const std::string type = lowercase(json.at("type").stringValue());
    if (type == "key_tap") {
        action.type = ActionType::KeyTap;
        for (const Json& key : json.at("keys").arrayItems()) {
            action.keys.push_back(key.stringValue());
        }
        if (action.keys.empty()) {
            throw std::runtime_error("key_tap action requires at least one key");
        }
    } else if (type == "mouse_click") {
        action.type = ActionType::MouseClick;
        action.button = lowercase(json.at("button").stringValue());
    } else if (type == "mouse_move_zone") {
        action.type = ActionType::MouseMoveZone;
        const Json& zone = json.at("zone");
        action.zone.x = zone.at("x").numberValue();
        action.zone.y = zone.at("y").numberValue();
    } else if (type == "none") {
        action.type = ActionType::None;
    } else {
        throw std::runtime_error("Unknown action type in hotkeys.json: " + type);
    }
    if (json.contains("enabled")) {
        action.enabled = json.at("enabled").boolValue();
    }
    return action;
}

}  // namespace

const Action* NpeConfig::findAction(Gesture gesture, GesturePhase phase) const {
    for (const GestureBinding& binding : bindings) {
        if (binding.gesture != gesture) {
            continue;
        }
        const Action& action = phase == GesturePhase::Activated ? binding.onActivate
                                                                : binding.onDeactivate;
        if (action.type != ActionType::None && action.enabled) {
            return &action;
        }
    }
    return nullptr;
}

NpeConfig parseGesturesConfig(const std::string& jsonText) {
    NpeConfig config;
    const Json root = Json::parse(jsonText);
    if (root.contains("thresholds")) {
        const Json& t = root.at("thresholds");
        config.thresholds.blinkEarRatio = numberOr(t, "blinkEarRatio", config.thresholds.blinkEarRatio);
        config.thresholds.mouthOpenRatio = numberOr(t, "mouthOpenRatio", config.thresholds.mouthOpenRatio);
        config.thresholds.smileWidthRatio = numberOr(t, "smileWidthRatio", config.thresholds.smileWidthRatio);
        config.thresholds.smileRaise = numberOr(t, "smileRaise", config.thresholds.smileRaise);
        config.thresholds.cornerRaise = numberOr(t, "cornerRaise", config.thresholds.cornerRaise);
        config.thresholds.cornerAsymmetry = numberOr(t, "cornerAsymmetry", config.thresholds.cornerAsymmetry);
        config.thresholds.browRaise = numberOr(t, "browRaise", config.thresholds.browRaise);
        config.thresholds.wideEarRatio = numberOr(t, "wideEarRatio", config.thresholds.wideEarRatio);
        config.thresholds.neutralMouthWidth = numberOr(t, "neutralMouthWidth", config.thresholds.neutralMouthWidth);
        config.thresholds.baselineEar = numberOr(t, "baselineEar", config.thresholds.baselineEar);
        config.thresholds.gazeDirectionThreshold = numberOr(t, "gazeDirectionThreshold", config.thresholds.gazeDirectionThreshold);
        config.thresholds.headDirectionThreshold = numberOr(t, "headDirectionThreshold", config.thresholds.headDirectionThreshold);
    }
    if (root.contains("timing")) {
        const Json& t = root.at("timing");
        config.timing.activateMs = uintOr(t, "activateMs", config.timing.activateMs);
        config.timing.releaseMs = uintOr(t, "releaseMs", config.timing.releaseMs);
        config.timing.cooldownMs = uintOr(t, "cooldownMs", config.timing.cooldownMs);
        config.timing.dwellMs = uintOr(t, "dwellMs", config.timing.dwellMs);
        config.timing.confirmWindowMs = uintOr(t, "confirmWindowMs", config.timing.confirmWindowMs);
        config.timing.dwellRadius = numberOr(t, "dwellRadius", config.timing.dwellRadius);
    }
    if (root.contains("runtime")) {
        const Json& runtime = root.at("runtime");
        if (runtime.contains("mouseMode")) {
            const std::string mode = runtime.at("mouseMode").stringValue();
            if (mode == "eye") {
                config.mouseMode = MouseMode::Eye;
            } else if (mode == "head") {
                config.mouseMode = MouseMode::Head;
            } else if (mode == "head_eye") {
                config.mouseMode = MouseMode::HeadEye;
            } else {
                config.mouseMode = MouseMode::Off;
            }
        } else if (runtime.contains("mouseFollowGaze")) {
            // Backward compatibility: old bool field.
            config.mouseMode = runtime.at("mouseFollowGaze").boolValue() ? MouseMode::Eye
                                                                         : MouseMode::Off;
        }
        if (runtime.contains("positionMode")) {
            const std::string posMode = runtime.at("positionMode").stringValue();
            if (posMode == "relative") {
                config.positionMode = PositionMode::Relative;
            } else if (posMode == "hybrid") {
                config.positionMode = PositionMode::Hybrid;
            } else if (posMode == "differential") {
                config.positionMode = PositionMode::Differential;
            } else {
                config.positionMode = PositionMode::Absolute;
            }
        }
        if (runtime.contains("lightEnabled")) {
            config.lightEnabled = runtime.at("lightEnabled").boolValue();
        }
        if (runtime.contains("lightMode")) {
            config.lightMode = runtime.at("lightMode").stringValue() == "dynamik"
                                   ? LightMode::Dynamik
                                   : LightMode::Statisch;
        }
        if (runtime.contains("zoomLevel")) {
            config.zoomLevel = runtime.at("zoomLevel").numberValue();
        }
    }
    return config;
}

void parseHotkeysConfig(const std::string& jsonText, NpeConfig& config) {
    const Json root = Json::parse(jsonText);
    // Profile files may override runtime settings (e.g. mouseMode).
    if (root.contains("runtime")) {
        const Json& runtime = root.at("runtime");
        if (runtime.contains("mouseMode")) {
            const std::string mode = runtime.at("mouseMode").stringValue();
            if (mode == "eye") {
                config.mouseMode = MouseMode::Eye;
            } else if (mode == "head") {
                config.mouseMode = MouseMode::Head;
            } else if (mode == "head_eye") {
                config.mouseMode = MouseMode::HeadEye;
            } else {
                config.mouseMode = MouseMode::Off;
            }
        } else if (runtime.contains("mouseFollowGaze")) {
            // Backward compatibility: old bool field.
            config.mouseMode = runtime.at("mouseFollowGaze").boolValue() ? MouseMode::Eye
                                                                         : MouseMode::Off;
        }
        if (runtime.contains("positionMode")) {
            const std::string posMode = runtime.at("positionMode").stringValue();
            if (posMode == "relative") {
                config.positionMode = PositionMode::Relative;
            } else if (posMode == "hybrid") {
                config.positionMode = PositionMode::Hybrid;
            } else if (posMode == "differential") {
                config.positionMode = PositionMode::Differential;
            } else {
                config.positionMode = PositionMode::Absolute;
            }
        }
        if (runtime.contains("lightEnabled")) {
            config.lightEnabled = runtime.at("lightEnabled").boolValue();
        }
        if (runtime.contains("lightMode")) {
            config.lightMode = runtime.at("lightMode").stringValue() == "dynamik"
                                   ? LightMode::Dynamik
                                   : LightMode::Statisch;
        }
        // zoomLevel is a global setting (gestures.json), not per-profile.
        if (runtime.contains("mimicSmoothing")) {
            config.mimicSmoothingIndex = static_cast<int>(
                runtime.at("mimicSmoothing").numberValue());
            config.mimicSmoothingIndex = std::clamp(config.mimicSmoothingIndex, 0, 9);
        }
    }
    // Calibration data is now part of the profile JSON.
    if (root.contains("calibration")) {
        const Json& cal = root.at("calibration");
        if (cal.contains("mapping") && cal.at("mapping").contains("coefficients")) {
            const Json& coeffs = cal.at("mapping").at("coefficients");
            if (coeffs.isArray() && coeffs.arrayItems().size() == 6) {
                for (std::size_t i = 0; i < 6; ++i) {
                    config.calibration.mapping.coefficients[i] =
                        coeffs.arrayItems()[i].numberValue();
                }
                config.calibration.mapping.valid = true;
            }
        }
        if (cal.contains("headMapping") && cal.at("headMapping").contains("coefficients")) {
            const Json& headCoeffs = cal.at("headMapping").at("coefficients");
            if (headCoeffs.isArray() && headCoeffs.arrayItems().size() == 6) {
                for (std::size_t i = 0; i < 6; ++i) {
                    config.calibration.headMapping.coefficients[i] =
                        headCoeffs.arrayItems()[i].numberValue();
                }
                config.calibration.headMapping.valid = true;
            }
        }
        if (cal.contains("poseMappings") && cal.at("poseMappings").isArray()) {
            for (const Json& entry : cal.at("poseMappings").arrayItems()) {
                PoseCalibration poseCal;
                if (entry.contains("headPose")) {
                    const Json& hp = entry.at("headPose");
                    if (hp.contains("yaw")) {
                        poseCal.headPose.yaw = hp.at("yaw").numberValue();
                    }
                    if (hp.contains("pitch")) {
                        poseCal.headPose.pitch = hp.at("pitch").numberValue();
                    }
                    poseCal.headPose.valid = true;
                }
                if (entry.contains("coefficients")) {
                    const Json& coeffs = entry.at("coefficients");
                    if (coeffs.isArray() && coeffs.arrayItems().size() == 6) {
                        for (std::size_t i = 0; i < 6; ++i) {
                            poseCal.mapping.coefficients[i] =
                                coeffs.arrayItems()[i].numberValue();
                        }
                        poseCal.mapping.valid = true;
                    }
                }
                if (poseCal.mapping.valid) {
                    config.calibration.poseMappings.push_back(poseCal);
                }
            }
        }
        if (cal.contains("baselineEar")) {
            config.calibration.baselineEar = cal.at("baselineEar").numberValue();
        }
        if (cal.contains("neutralMouthWidth")) {
            config.calibration.neutralMouthWidth = cal.at("neutralMouthWidth").numberValue();
        }
        if (cal.contains("smoothingFactor")) {
            config.calibration.smoothingFactor = cal.at("smoothingFactor").numberValue();
        }
        config.calibration.valid = config.calibration.mapping.valid &&
                                   config.calibration.baselineEar > 1e-6 &&
                                   config.calibration.neutralMouthWidth > 1e-6;
    }
    if (!root.contains("bindings")) {
        return;
    }
    for (const Json& entry : root.at("bindings").arrayItems()) {
        GestureBinding binding;
        binding.gesture = parseGestureName(entry.at("gesture").stringValue());
        if (entry.contains("on_activate")) {
            binding.onActivate = parseAction(entry.at("on_activate"));
        }
        if (entry.contains("on_deactivate")) {
            binding.onDeactivate = parseAction(entry.at("on_deactivate"));
        }
        config.bindings.push_back(binding);
    }
}

void validateConfig(const NpeConfig& config) {
    for (const GestureBinding& binding : config.bindings) {
        for (const Action* action : {&binding.onActivate, &binding.onDeactivate}) {
            if (action->type == ActionType::KeyTap) {
                for (const std::string& key : action->keys) {
                    if (key.empty()) {
                        throw std::runtime_error("Empty key name in hotkeys.json");
                    }
                }
            }
            if (action->type == ActionType::MouseClick) {
                const std::string button = lowercase(action->button);
                if (button != "left" && button != "right" && button != "middle") {
                    throw std::runtime_error("Unknown mouse button in hotkeys.json: " + action->button);
                }
            }
            if (action->type == ActionType::MouseMoveZone) {
                if (action->zone.x < 0.0 || action->zone.x > 1.0 || action->zone.y < 0.0 ||
                    action->zone.y > 1.0) {
                    throw std::runtime_error("mouse_move_zone zone must be within [0,1]");
                }
            }
        }
    }
}

bool isGestureDisabledByMouseMode(Gesture gesture, MouseMode mode) {
    if (mode == MouseMode::Off) {
        return false;
    }
    const bool isGazeDir = gesture >= Gesture::GazeNorth && gesture <= Gesture::GazeNorthWest;
    const bool isHeadDir = gesture >= Gesture::HeadNorth && gesture <= Gesture::HeadNorthWest;
    if (mode == MouseMode::Eye) {
        return isGazeDir;
    }
    if (mode == MouseMode::Head) {
        return isHeadDir;
    }
    // HeadEye: both conflict.
    return isGazeDir || isHeadDir;
}

}  // namespace npe

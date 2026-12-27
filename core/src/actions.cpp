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
        if (runtime.contains("mouseFollowGaze")) {
            config.mouseFollowGaze = runtime.at("mouseFollowGaze").boolValue();
        }
    }
    return config;
}

void parseHotkeysConfig(const std::string& jsonText, NpeConfig& config) {
    const Json root = Json::parse(jsonText);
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

}  // namespace npe

#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include <npe/gestures.hpp>
#include <npe/mimic.hpp>

namespace npe {

// Portable description of an action bound to a gesture. The Win32 layer
// translates these into SendInput calls; the core only parses, validates
// and stores them so the mapping is testable without Windows.
enum class ActionType : std::uint8_t {
    None,
    KeyTap,       // keys: e.g. ["MEDIA_PLAY_PAUSE"] or ["CTRL", "LEFT"]
    MouseClick,   // button: "left" | "right" | "middle"
    MouseMoveZone // zone: normalized screen target the gaze pointer snaps to
};

struct Action {
    ActionType type = ActionType::None;
    std::vector<std::string> keys;  // KeyTap: key names, see docs/USAGE.md
    std::string button;             // MouseClick
    ScreenPoint zone;               // MouseMoveZone
    bool enabled = true;
};

struct GestureBinding {
    Gesture gesture = Gesture::None;
    Action onActivate;
    Action onDeactivate;  // optional, e.g. release a held key
};

// Full runtime configuration parsed from the JSON files in config/.
struct NpeConfig {
    MimicThresholds thresholds;
    GestureTiming timing;
    std::vector<GestureBinding> bindings;
    bool mouseFollowGaze = false;  // runtime.mouseFollowGaze in gestures.json

    const Action* findAction(Gesture gesture, GesturePhase phase) const;
};

// Parses config/gestures.json content (thresholds + timing).
NpeConfig parseGesturesConfig(const std::string& jsonText);

// Parses config/hotkeys.json content and merges the bindings into config.
void parseHotkeysConfig(const std::string& jsonText, NpeConfig& config);

// Validates key names and buttons; throws std::runtime_error on unknown
// entries so configuration mistakes surface at startup, not mid-gesture.
void validateConfig(const NpeConfig& config);

}

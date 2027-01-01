#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include <npe/gestures.hpp>
#include <npe/mimic.hpp>
#include <npe/profile.hpp>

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

// Mouse control mode for gaze/head tracking.
enum class MouseMode : std::uint8_t {
    Off,      // mouse does not follow
    Eye,      // mouse follows eye gaze only
    Head,     // mouse follows head pose only
    HeadEye   // mouse follows combined head + eye movement
};

// How mapped gaze/head coordinates are translated to mouse movement.
enum class PositionMode : std::uint8_t {
    Absolute,     // cursor jumps to the mapped screen position
    Relative,     // cursor velocity proportional to distance from neutral
    Hybrid,       // coarse+fine: gain scales with the gaze movement size
    Differential  // cursor follows frame-to-frame changes of the mapped position
};

// Screen light behavior. "Statisch" shows only the bright edge strip,
// "Dynamik" additionally adapts the display brightness (gamma ramp) to the
// measured camera darkness. Persisted as runtime.lightMode in the profile.
enum class LightMode : std::uint8_t {
    Statisch,
    Dynamik
};

// Returns true when the given gesture conflicts with the active mouse mode
// and should therefore not fire. Gaze direction gestures conflict with
// eye-following modes, head direction gestures with head-following modes.
// The binding itself is preserved in the profile; it is only skipped at
// runtime and shown as disabled in menus.
bool isGestureDisabledByMouseMode(Gesture gesture, MouseMode mode);

// Full runtime configuration parsed from the JSON files in config/.
// Since the profile merge, each profile JSON contains bindings, runtime
// settings (mouseMode, zoomLevel) and the calibration data.
struct NpeConfig {
    MimicThresholds thresholds;
    GestureTiming timing;
    std::vector<GestureBinding> bindings;
    MouseMode mouseMode = MouseMode::Off;  // runtime.mouseMode in profile JSON
    PositionMode positionMode = PositionMode::Absolute;  // runtime.positionMode
    int mimicSmoothingIndex = 5;  // runtime.mimicSmoothing: 0 (fast) .. 9 (heavy)
    double zoomLevel = 1.0;        // runtime.zoomLevel: digital camera zoom (1.0-4.0)
    bool lightEnabled = false;     // runtime.lightEnabled: screen light on/off
    LightMode lightMode = LightMode::Statisch;  // runtime.lightMode: statisch/dynamik
    CalibrationProfile calibration; // calibration.* in profile JSON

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

#pragma once

#include <array>
#include <cstdint>
#include <vector>

#include <npe/mimic.hpp>
#include <npe/types.hpp>

namespace npe {

// Timing configuration for the gesture state machine. All durations are
// milliseconds; timestamps are supplied by the caller as steady-clock
// milliseconds so the core stays platform independent and testable.
struct GestureTiming {
    std::uint32_t activateMs = 120;    // gesture must hold this long to fire
    std::uint32_t releaseMs = 250;     // and stay released this long to re-arm
    std::uint32_t cooldownMs = 400;    // min. time between two activations
    std::uint32_t dwellMs = 1200;      // gaze rest time that arms confirmation
    std::uint32_t confirmWindowMs = 800;  // blink after dwell = confirm click
    double dwellRadius = 0.08;         // max. gaze movement in normalized screen units
};

enum class GesturePhase : std::uint8_t {
    Activated,
    Deactivated
};

struct GestureEvent {
    Gesture gesture = Gesture::None;
    GesturePhase phase = GesturePhase::Activated;
    std::uint64_t timestampMs = 0;
};

// Debounced per-gesture state machine. Raw per-frame detections go in,
// stable activated/deactivated events come out. This is what prevents
// natural blinking or talking from firing hotkeys on single frames.
class GestureStateMachine {
public:
    explicit GestureStateMachine(GestureTiming timing = {}) : timing_(timing) {}

    std::vector<GestureEvent> update(const GestureStates& states, std::uint64_t timestampMs);
    void reset();

private:
    struct Channel {
        bool active = false;
        bool candidateActive = false;
        std::uint64_t candidateSinceMs = 0;
        std::uint64_t lastActivationMs = 0;
        bool hasActivated = false;
    };

    GestureTiming timing_;
    std::array<Channel, static_cast<std::size_t>(Gesture::Count)> channels_{};
};

// Dwell-based gaze confirmation ("look and confirm"): when the smoothed
// gaze point rests inside a small radius for dwellMs, the confirm window
// opens; a blink (either eye) inside the window emits a confirm event.
class DwellConfirm {
public:
    explicit DwellConfirm(GestureTiming timing = {}) : timing_(timing) {}

    // Returns true exactly on the frame the confirmation fires.
    bool update(const ScreenPoint& gaze, bool gazeValid, bool anyBlink,
                std::uint64_t timestampMs);
    void reset();

    bool windowOpen() const {
        return windowOpen_;
    }

private:
    GestureTiming timing_;
    bool tracking_ = false;
    bool windowOpen_ = false;
    ScreenPoint anchor_{};
    std::uint64_t restSinceMs_ = 0;
    std::uint64_t windowSinceMs_ = 0;
};

}

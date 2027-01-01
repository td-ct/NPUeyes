#include <npe/gestures.hpp>

#include <cmath>

namespace npe {

std::vector<GestureEvent> GestureStateMachine::update(const GestureStates& states,
                                                      std::uint64_t timestampMs) {
    std::vector<GestureEvent> events;
    const bool raw[static_cast<std::size_t>(Gesture::Count)] = {
        false,
        states.blinkRight,
        states.blinkLeft,
        states.blinkBoth,
        states.mouthOpen,
        states.smile,
        states.mouthCornerRight,
        states.mouthCornerLeft,
        states.eyebrowsUp,
        states.shock,
        states.gazeNorth,
        states.gazeNorthEast,
        states.gazeEast,
        states.gazeSouthEast,
        states.gazeSouth,
        states.gazeSouthWest,
        states.gazeWest,
        states.gazeNorthWest,
        states.headNorth,
        states.headNorthEast,
        states.headEast,
        states.headSouthEast,
        states.headSouth,
        states.headSouthWest,
        states.headWest,
        states.headNorthWest,
    };
    for (std::size_t i = 1; i < static_cast<std::size_t>(Gesture::Count); ++i) {
        Channel& channel = channels_[i];
        const bool active = raw[i];
        if (active != channel.candidateActive) {
            channel.candidateActive = active;
            channel.candidateSinceMs = timestampMs;
            continue;
        }
        const std::uint64_t heldMs = timestampMs - channel.candidateSinceMs;
        if (active && !channel.active && heldMs >= timing_.activateMs) {
            const bool cooldownElapsed =
                !channel.hasActivated ||
                timestampMs - channel.lastActivationMs >= timing_.cooldownMs;
            if (cooldownElapsed) {
                channel.active = true;
                channel.lastActivationMs = timestampMs;
                channel.hasActivated = true;
                events.push_back({static_cast<Gesture>(i), GesturePhase::Activated, timestampMs});
            }
        } else if (!active && channel.active && heldMs >= timing_.releaseMs) {
            channel.active = false;
            events.push_back({static_cast<Gesture>(i), GesturePhase::Deactivated, timestampMs});
        }
    }
    return events;
}

void GestureStateMachine::reset() {
    channels_ = {};
}

bool DwellConfirm::update(const ScreenPoint& gaze, bool gazeValid, bool anyBlink,
                          std::uint64_t timestampMs) {
    if (!gazeValid) {
        reset();
        return false;
    }
    const double dx = gaze.x - anchor_.x;
    const double dy = gaze.y - anchor_.y;
    const bool insideRadius = dx * dx + dy * dy <= timing_.dwellRadius * timing_.dwellRadius;

    if (windowOpen_) {
        if (timestampMs - windowSinceMs_ > timing_.confirmWindowMs) {
            windowOpen_ = false;
            tracking_ = false;
            return false;
        }
        if (anyBlink) {
            windowOpen_ = false;
            tracking_ = false;
            return true;
        }
        return false;
    }

    if (!tracking_ || !insideRadius) {
        tracking_ = true;
        anchor_ = gaze;
        restSinceMs_ = timestampMs;
        return false;
    }
    if (timestampMs - restSinceMs_ >= timing_.dwellMs) {
        windowOpen_ = true;
        windowSinceMs_ = timestampMs;
    }
    return false;
}

void DwellConfirm::reset() {
    tracking_ = false;
    windowOpen_ = false;
    restSinceMs_ = 0;
    windowSinceMs_ = 0;
}

}  // namespace npe

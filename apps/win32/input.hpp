#pragma once

#include <string>
#include <vector>

#include <npe/actions.hpp>

namespace npe::win {

// Translates portable core actions into Windows SendInput calls.
// Key names are resolved case-insensitively; see docs/USAGE.md for the
// supported names. Throws std::runtime_error for unknown names.
void executeAction(const npe::Action& action);

// Resolves all key names without sending anything; used at startup so
// configuration mistakes surface before the run loop.
void validateActionKeys(const npe::Action& action);

// Absolute mouse position in normalized screen coordinates ([0,1]).
void moveMouseTo(double normalizedX, double normalizedY);

void sendKeyTap(const std::vector<std::string>& keys);
void sendMouseClick(const std::string& button);

}

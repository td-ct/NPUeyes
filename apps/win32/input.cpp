#include "input.hpp"

#define NOMINMAX
#include <windows.h>

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <map>
#include <stdexcept>

#include "text.hpp"

namespace npe::win {
namespace {

std::string upper(std::string value) {
    std::transform(value.begin(), value.end(), value.begin(), [](unsigned char c) {
        return static_cast<char>(std::toupper(c));
    });
    return value;
}

const std::map<std::string, WORD>& keyTable() {
    static const std::map<std::string, WORD> table = {
        {"SPACE", VK_SPACE},       {"ENTER", VK_RETURN},     {"ESC", VK_ESCAPE},
        {"ESCAPE", VK_ESCAPE},     {"TAB", VK_TAB},          {"BACKSPACE", VK_BACK},
        {"DELETE", VK_DELETE},     {"INSERT", VK_INSERT},    {"HOME", VK_HOME},
        {"END", VK_END},           {"PAGEUP", VK_PRIOR},     {"PAGEDOWN", VK_NEXT},
        {"LEFT", VK_LEFT},         {"RIGHT", VK_RIGHT},      {"UP", VK_UP},
        {"DOWN", VK_DOWN},         {"CTRL", VK_CONTROL},     {"CONTROL", VK_CONTROL},
        {"SHIFT", VK_SHIFT},       {"ALT", VK_MENU},         {"WIN", VK_LWIN},
        {"LWIN", VK_LWIN},         {"RWIN", VK_RWIN},        {"MEDIA_PLAY_PAUSE", VK_MEDIA_PLAY_PAUSE},
        {"MEDIA_NEXT_TRACK", VK_MEDIA_NEXT_TRACK}, {"MEDIA_PREV_TRACK", VK_MEDIA_PREV_TRACK},
        {"MEDIA_STOP", VK_MEDIA_STOP}, {"VOLUME_UP", VK_VOLUME_UP},
        {"VOLUME_DOWN", VK_VOLUME_DOWN}, {"VOLUME_MUTE", VK_VOLUME_MUTE},
        {"MUTE", VK_VOLUME_MUTE},  {"PRINTSCREEN", VK_SNAPSHOT},
    };
    return table;
}

WORD resolveKey(const std::string& name) {
    const std::string key = upper(name);
    const auto& table = keyTable();
    const auto it = table.find(key);
    if (it != table.end()) {
        return it->second;
    }
    if (key.size() == 1) {
        const char c = key[0];
        if (c >= 'A' && c <= 'Z') {
            return static_cast<WORD>(c);
        }
        if (c >= '0' && c <= '9') {
            return static_cast<WORD>(c);
        }
    }
    if (key.size() >= 2 && key[0] == 'F') {
        const int number = std::atoi(key.c_str() + 1);
        if (number >= 1 && number <= 24) {
            return static_cast<WORD>(VK_F1 + number - 1);
        }
    }
    throw std::runtime_error("Unknown key name: " + name);
}

void sendInputs(std::vector<INPUT>& inputs) {
    if (inputs.empty()) {
        return;
    }
    const UINT sent = SendInput(static_cast<UINT>(inputs.size()), inputs.data(), sizeof(INPUT));
    if (sent != inputs.size()) {
        throw std::runtime_error("SendInput failed");
    }
}

void appendKey(std::vector<INPUT>& inputs, WORD key, bool keyDown) {
    INPUT input{};
    input.type = INPUT_KEYBOARD;
    input.ki.wVk = key;
    input.ki.dwFlags = keyDown ? 0 : KEYEVENTF_KEYUP;
    inputs.push_back(input);
}

}  // namespace

void sendKeyTap(const std::vector<std::string>& keys) {
    if (keys.empty()) {
        return;
    }
    // All keys except the last are treated as modifiers that are held
    // while the final key is tapped: ["CTRL", "LEFT"] = Ctrl+Left.
    std::vector<INPUT> inputs;
    std::vector<WORD> resolved;
    resolved.reserve(keys.size());
    for (const std::string& key : keys) {
        resolved.push_back(resolveKey(key));
    }
    for (std::size_t i = 0; i + 1 < resolved.size(); ++i) {
        appendKey(inputs, resolved[i], true);
    }
    appendKey(inputs, resolved.back(), true);
    appendKey(inputs, resolved.back(), false);
    for (std::size_t i = resolved.size() - 1; i-- > 0;) {
        appendKey(inputs, resolved[i], false);
    }
    sendInputs(inputs);
}

void sendMouseClick(const std::string& button) {
    const std::string lowered = lowercase(button);
    DWORD downFlag = 0;
    DWORD upFlag = 0;
    if (lowered == "left") {
        downFlag = MOUSEEVENTF_LEFTDOWN;
        upFlag = MOUSEEVENTF_LEFTUP;
    } else if (lowered == "right") {
        downFlag = MOUSEEVENTF_RIGHTDOWN;
        upFlag = MOUSEEVENTF_RIGHTUP;
    } else if (lowered == "middle") {
        downFlag = MOUSEEVENTF_MIDDLEDOWN;
        upFlag = MOUSEEVENTF_MIDDLEUP;
    } else {
        throw std::runtime_error("Unknown mouse button: " + button);
    }
    std::vector<INPUT> inputs(2);
    inputs[0].type = INPUT_MOUSE;
    inputs[0].mi.dwFlags = downFlag;
    inputs[1].type = INPUT_MOUSE;
    inputs[1].mi.dwFlags = upFlag;
    sendInputs(inputs);
}

void moveMouseTo(double normalizedX, double normalizedY) {
    // MOUSEEVENTF_ABSOLUTE addresses the primary screen in 0..65535.
    // Multi-monitor setups are not normalized per monitor (see docs).
    const double x = std::clamp(normalizedX, 0.0, 1.0);
    const double y = std::clamp(normalizedY, 0.0, 1.0);

    INPUT input{};
    input.type = INPUT_MOUSE;
    input.mi.dwFlags = MOUSEEVENTF_MOVE | MOUSEEVENTF_ABSOLUTE;
    input.mi.dx = static_cast<LONG>(x * 65535.0);
    input.mi.dy = static_cast<LONG>(y * 65535.0);
    std::vector<INPUT> inputs{input};
    sendInputs(inputs);
}

void validateActionKeys(const npe::Action& action) {
    if (action.type != npe::ActionType::KeyTap) {
        return;
    }
    for (const std::string& key : action.keys) {
        resolveKey(key);
    }
}

void executeAction(const npe::Action& action) {
    switch (action.type) {
    case npe::ActionType::KeyTap:
        sendKeyTap(action.keys);
        break;
    case npe::ActionType::MouseClick:
        sendMouseClick(action.button);
        break;
    case npe::ActionType::MouseMoveZone:
        moveMouseTo(action.zone.x, action.zone.y);
        break;
    case npe::ActionType::None:
        break;
    }
}

}  // namespace npe::win

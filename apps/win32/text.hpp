#pragma once

#include <string>

namespace npe::win {

std::wstring utf8ToWide(const std::string& value);
std::string wideToUtf8(const std::wstring& value);
std::string lowercase(std::string value);

// Reads one line from the console key by key (via _getch) so that Escape
// can be detected -- std::getline cannot see ESC at all. Typed characters
// are echoed, Backspace edits, Enter finishes the line. Returns false on
// Escape or EOF; callers treat that as "back/abort" (same as entering 0).
bool readConsoleLine(std::string& out);

// Reads a single keypress without requiring Enter, for menu navigation.
// Letters are returned in lowercase and the key is echoed. Editing keys
// (Enter, Backspace, Tab) and extended keys (arrows, F-keys) are ignored.
// Returns false on Escape or EOF; callers treat that as "back/abort".
bool readConsoleKey(char& out);

}

#include "text.hpp"

#define NOMINMAX
#include <windows.h>

#include <algorithm>
#include <cctype>
#include <conio.h>
#include <cstdlib>
#include <iostream>
#include <stdexcept>

namespace npe::win {

std::wstring utf8ToWide(const std::string& value) {
    if (value.empty()) {
        return {};
    }
    const int size = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, value.data(),
                                         static_cast<int>(value.size()), nullptr, 0);
    if (size <= 0) {
        throw std::runtime_error("Invalid UTF-8 text");
    }
    std::wstring output(static_cast<std::size_t>(size), L'\0');
    MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, value.data(), static_cast<int>(value.size()),
                        output.data(), size);
    return output;
}

std::string wideToUtf8(const std::wstring& value) {
    if (value.empty()) {
        return {};
    }
    const int size = WideCharToMultiByte(CP_UTF8, 0, value.data(), static_cast<int>(value.size()),
                                         nullptr, 0, nullptr, nullptr);
    if (size <= 0) {
        throw std::runtime_error("Invalid wide text");
    }
    std::string output(static_cast<std::size_t>(size), '\0');
    WideCharToMultiByte(CP_UTF8, 0, value.data(), static_cast<int>(value.size()),
                        output.data(), size, nullptr, nullptr);
    return output;
}

std::string lowercase(std::string value) {
    std::transform(value.begin(), value.end(), value.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return value;
}

bool readConsoleLine(std::string& out) {
    out.clear();
    for (;;) {
        const int ch = _getch();
        if (ch == EOF || ch == 27) {  // EOF or Escape: back/abort
            std::cout << '\n';
            return false;
        }
        if (ch == '\r') {  // Enter finishes the line
            std::cout << '\n';
            return true;
        }
        if (ch == '\b') {  // Backspace edits the line
            if (!out.empty()) {
                out.pop_back();
                std::cout << "\b \b" << std::flush;
            }
            continue;
        }
        if (ch == 0 || ch == 0xE0) {  // extended key: drop the scan code
            _getch();
            continue;
        }
        if (ch == 3) {  // Ctrl+C when console processed input is disabled
            std::exit(130);
        }
        out.push_back(static_cast<char>(ch));
        std::cout << static_cast<char>(ch) << std::flush;
    }
}

bool readConsoleKey(char& out) {
    for (;;) {
        const int ch = _getch();
        if (ch == EOF || ch == 27) {  // EOF or Escape: back/abort
            std::cout << '\n';
            return false;
        }
        if (ch == 0 || ch == 0xE0) {  // extended key: drop the scan code
            _getch();
            continue;
        }
        if (ch == '\r' || ch == '\n' || ch == '\b' || ch == '\t') {
            continue;  // editing/confirm keys have no meaning here
        }
        if (ch == 3) {  // Ctrl+C when console processed input is disabled
            std::exit(130);
        }
        out = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
        std::cout << static_cast<char>(ch) << '\n' << std::flush;
        return true;
    }
}

}

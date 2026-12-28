#include "enabler.hpp"
#include "text.hpp"

#define NOMINMAX
#include <windows.h>
#include <shellapi.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <stdexcept>
#include <string>
#include <vector>

namespace npe::win {
namespace {

struct ProcessResult {
    DWORD exitCode = 1;
    std::string output;
};

std::wstring quote(const std::wstring& value) {
    std::wstring output = L"\"";
    std::size_t backslashes = 0;
    for (const wchar_t c : value) {
        if (c == L'\\') {
            ++backslashes;
        } else if (c == L'\"') {
            output.append(backslashes * 2 + 1, L'\\');
            output.push_back(L'\"');
            backslashes = 0;
        } else {
            output.append(backslashes, L'\\');
            backslashes = 0;
            output.push_back(c);
        }
    }
    output.append(backslashes * 2, L'\\');
    output.push_back(L'\"');
    return output;
}

ProcessResult runProcess(const std::wstring& application, const std::wstring& arguments) {
    std::wstring commandLine = quote(application);
    if (!arguments.empty()) {
        commandLine += L" " + arguments;
    }
    std::vector<wchar_t> mutableCommand(commandLine.begin(), commandLine.end());
    mutableCommand.push_back(L'\0');
    HANDLE readPipe = nullptr;
    HANDLE writePipe = nullptr;
    SECURITY_ATTRIBUTES security{sizeof(security), nullptr, TRUE};
    if (!CreatePipe(&readPipe, &writePipe, &security, 0) ||
        !SetHandleInformation(readPipe, HANDLE_FLAG_INHERIT, 0)) {
        throw std::runtime_error("Cannot create process output pipe");
    }
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    startup.dwFlags = STARTF_USESTDHANDLES;
    startup.hStdOutput = writePipe;
    startup.hStdError = writePipe;
    PROCESS_INFORMATION process{};
    const BOOL created = CreateProcessW(application.c_str(), mutableCommand.data(), nullptr,
                                        nullptr, TRUE, CREATE_NO_WINDOW, nullptr, nullptr,
                                        &startup, &process);
    CloseHandle(writePipe);
    if (!created) {
        CloseHandle(readPipe);
        throw std::runtime_error("CreateProcess failed with error " +
                                 std::to_string(GetLastError()) + " for " +
                                 wideToUtf8(application));
    }
    ProcessResult result;
    std::array<char, 4096> buffer{};
    while (true) {
        DWORD read = 0;
        const BOOL ok = ReadFile(readPipe, buffer.data(), static_cast<DWORD>(buffer.size()),
                                 &read, nullptr);
        if (!ok || read == 0) {
            break;
        }
        result.output.append(buffer.data(), read);
    }
    CloseHandle(readPipe);
    WaitForSingleObject(process.hProcess, INFINITE);
    GetExitCodeProcess(process.hProcess, &result.exitCode);
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    return result;
}

std::vector<unsigned> parseVersion(const std::string& value) {
    std::vector<unsigned> parts;
    std::size_t start = 0;
    while (start < value.size()) {
        const auto end = value.find('.', start);
        const auto part = value.substr(start,
            end == std::string::npos ? std::string::npos : end - start);
        if (part.empty() || !std::all_of(part.begin(), part.end(), [](unsigned char c) {
                return std::isdigit(c);
            })) {
            return {};
        }
        parts.push_back(static_cast<unsigned>(std::stoul(part)));
        if (end == std::string::npos) {
            break;
        }
        start = end + 1;
    }
    return parts;
}

bool versionAtLeast(const std::string& installed, const std::string& required) {
    const auto left = parseVersion(installed);
    const auto right = parseVersion(required);
    if (left.empty() || right.empty()) {
        return !installed.empty();
    }
    const auto count = std::max(left.size(), right.size());
    for (std::size_t i = 0; i < count; ++i) {
        const unsigned a = i < left.size() ? left[i] : 0;
        const unsigned b = i < right.size() ? right[i] : 0;
        if (a != b) {
            return a > b;
        }
    }
    return true;
}

bool registryDependencyDetected(const Dependency& dependency) {
    std::wstring path = dependency.detectionPath.wstring();
    const std::wstring root = L"HKLM\\";
    if (!path.starts_with(root)) {
        return false;
    }
    path = path.substr(root.size());
    std::array<wchar_t, 256> version{};
    DWORD size = static_cast<DWORD>(version.size() * sizeof(wchar_t));
    const LONG status = RegGetValueW(HKEY_LOCAL_MACHINE, path.c_str(), L"Version",
                                     RRF_RT_REG_SZ, nullptr, version.data(), &size);
    if (status != ERROR_SUCCESS) {
        return false;
    }
    return versionAtLeast(wideToUtf8(std::wstring(version.data())), dependency.version);
}

}

void extractArchive(const std::filesystem::path& archive,
                    const std::filesystem::path& targetDirectory) {
    if (std::filesystem::exists(targetDirectory)) {
        throw std::runtime_error("Target directory already exists: " + targetDirectory.string());
    }
    std::filesystem::create_directories(targetDirectory.parent_path());
    const auto temporary = targetDirectory.parent_path() /
        (".npe-extract-" + std::to_string(GetCurrentProcessId()));
    std::error_code ignored;
    std::filesystem::remove_all(temporary, ignored);
    std::filesystem::create_directories(temporary);
    try {
        std::array<wchar_t, MAX_PATH> systemDirectory{};
        const UINT length = GetSystemDirectoryW(systemDirectory.data(),
                                                static_cast<UINT>(systemDirectory.size()));
        if (length == 0 || length >= systemDirectory.size()) {
            throw std::runtime_error("Cannot locate Windows system directory");
        }
        const std::wstring tar = std::wstring(systemDirectory.data(), length) + L"\\tar.exe";
        const auto result = runProcess(tar, L"-xf " + quote(archive.wstring()) + L" -C " +
                                               quote(temporary.wstring()));
        if (result.exitCode != 0) {
            throw std::runtime_error("Archive extraction failed: " + result.output);
        }
        std::vector<std::filesystem::path> entries;
        for (const auto& entry : std::filesystem::directory_iterator(temporary)) {
            entries.push_back(entry.path());
        }
        if (entries.size() == 1 && std::filesystem::is_directory(entries.front())) {
            std::filesystem::rename(entries.front(), targetDirectory);
            std::filesystem::remove_all(temporary);
        } else {
            std::filesystem::rename(temporary, targetDirectory);
        }
    } catch (...) {
        std::filesystem::remove_all(temporary, ignored);
        throw;
    }
}

void runInstaller(const std::filesystem::path& installer) {
    const std::wstring installerPath = installer.wstring();
    SHELLEXECUTEINFOW execute{};
    execute.cbSize = sizeof(execute);
    execute.fMask = SEE_MASK_NOCLOSEPROCESS;
    execute.lpVerb = L"runas";
    execute.lpFile = installerPath.c_str();
    execute.nShow = SW_SHOWNORMAL;
    if (!ShellExecuteExW(&execute)) {
        throw std::runtime_error("Installer could not be started");
    }
    if (execute.hProcess) {
        WaitForSingleObject(execute.hProcess, INFINITE);
        DWORD exitCode = 1;
        GetExitCodeProcess(execute.hProcess, &exitCode);
        CloseHandle(execute.hProcess);
        if (exitCode != 0 && exitCode != 3010 && exitCode != 1641) {
            throw std::runtime_error("Installer exit code: " + std::to_string(exitCode));
        }
    }
}

void openInBrowser(const std::string& url) {
    if (!isAllowedSourceUrl(url)) {
        throw std::runtime_error("URL is not in the source allowlist");
    }
    const std::wstring wideUrl = utf8ToWide(url);
    const auto result = reinterpret_cast<INT_PTR>(ShellExecuteW(
        nullptr, L"open", wideUrl.c_str(), nullptr, nullptr, SW_SHOWNORMAL));
    if (result <= 32) {
        throw std::runtime_error("Cannot open download page");
    }
}

void openWindowsUpdate() {
    ShellExecuteW(nullptr, L"open", L"ms-settings:windowsupdate", nullptr, nullptr,
                  SW_SHOWNORMAL);
}

bool dependencyDetected(const Dependency& dependency,
                        const std::vector<std::string>& availableDevices) {
    if (dependency.detectionType == "file") {
        return std::filesystem::exists(dependency.detectionPath);
    }
    if (dependency.detectionType == "device") {
        return std::find(availableDevices.begin(), availableDevices.end(),
                         dependency.detectionPath.string()) != availableDevices.end();
    }
    if (dependency.detectionType == "registry") {
        return registryDependencyDetected(dependency);
    }
    return dependency.detectionType == "none";
}

}

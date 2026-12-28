#include "enabler.hpp"
#include "text.hpp"

#define NOMINMAX
#include <windows.h>
#include <winhttp.h>

#include <algorithm>
#include <array>
#include <fstream>
#include <stdexcept>
#include <string>

#include <npe/sha256.hpp>

namespace npe::win {
namespace {

struct InternetHandle {
    HINTERNET value = nullptr;
    ~InternetHandle() {
        if (value) {
            WinHttpCloseHandle(value);
        }
    }
    InternetHandle() = default;
    InternetHandle(const InternetHandle&) = delete;
    InternetHandle& operator=(const InternetHandle&) = delete;
};

struct AttemptResult {
    DWORD status = 0;
    std::wstring location;
};

bool isRedirect(DWORD status) {
    return status == HTTP_STATUS_MOVED || status == HTTP_STATUS_REDIRECT ||
           status == HTTP_STATUS_REDIRECT_METHOD || status == HTTP_STATUS_REDIRECT_KEEP_VERB ||
           status == 308;
}

AttemptResult attemptDownload(const std::string& url, const std::filesystem::path& temporary,
                              std::uint64_t expectedSize) {
    URL_COMPONENTS parts{};
    parts.dwStructSize = sizeof(parts);
    const std::wstring wideUrl = utf8ToWide(url);
    std::array<wchar_t, 256> host{};
    std::array<wchar_t, 8192> path{};
    std::array<wchar_t, 8192> extraInfo{};
    parts.lpszHostName = host.data();
    parts.dwHostNameLength = static_cast<DWORD>(host.size());
    parts.lpszUrlPath = path.data();
    parts.dwUrlPathLength = static_cast<DWORD>(path.size());
    parts.lpszExtraInfo = extraInfo.data();
    parts.dwExtraInfoLength = static_cast<DWORD>(extraInfo.size());
    if (!WinHttpCrackUrl(wideUrl.c_str(), static_cast<DWORD>(wideUrl.size()), 0, &parts) ||
        parts.nScheme != INTERNET_SCHEME_HTTPS) {
        throw std::runtime_error("Only valid HTTPS download URLs are supported");
    }
    InternetHandle session;
    session.value = WinHttpOpen(L"NPUeyes/1.0", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                                WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!session.value) {
        throw std::runtime_error("WinHttpOpen failed");
    }
    DWORD timeout = 60000;
    WinHttpSetOption(session.value, WINHTTP_OPTION_CONNECT_TIMEOUT, &timeout, sizeof(timeout));
    WinHttpSetOption(session.value, WINHTTP_OPTION_SEND_TIMEOUT, &timeout, sizeof(timeout));
    WinHttpSetOption(session.value, WINHTTP_OPTION_RECEIVE_TIMEOUT, &timeout, sizeof(timeout));
    InternetHandle connection;
    connection.value = WinHttpConnect(session.value, parts.lpszHostName, parts.nPort, 0);
    if (!connection.value) {
        throw std::runtime_error("WinHttpConnect failed");
    }
    std::wstring resource(parts.lpszUrlPath, parts.dwUrlPathLength);
    if (parts.lpszExtraInfo && parts.dwExtraInfoLength > 0) {
        resource.append(parts.lpszExtraInfo, parts.dwExtraInfoLength);
    }
    InternetHandle request;
    request.value = WinHttpOpenRequest(connection.value, L"GET", resource.c_str(), nullptr,
                                       WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                                       WINHTTP_FLAG_SECURE);
    if (!request.value) {
        throw std::runtime_error("WinHttpOpenRequest failed");
    }
    DWORD secureProtocols = WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2 |
                            WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_3;
    WinHttpSetOption(request.value, WINHTTP_OPTION_SECURE_PROTOCOLS,
                     &secureProtocols, sizeof(secureProtocols));
    if (!WinHttpSendRequest(request.value, WINHTTP_NO_ADDITIONAL_HEADERS, 0,
                            WINHTTP_NO_REQUEST_DATA, 0, 0, 0) ||
        !WinHttpReceiveResponse(request.value, nullptr)) {
        throw std::runtime_error("WinHTTP request failed with error " +
                                 std::to_string(GetLastError()));
    }
    AttemptResult result;
    DWORD statusSize = sizeof(result.status);
    if (!WinHttpQueryHeaders(request.value,
                             WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                             WINHTTP_HEADER_NAME_BY_INDEX, &result.status, &statusSize,
                             WINHTTP_NO_HEADER_INDEX)) {
        throw std::runtime_error("Cannot query HTTP status");
    }
    if (isRedirect(result.status)) {
        std::array<wchar_t, 8192> location{};
        DWORD locationSize = static_cast<DWORD>(location.size() * sizeof(wchar_t));
        if (!WinHttpQueryHeaders(request.value, WINHTTP_QUERY_LOCATION,
                                 WINHTTP_HEADER_NAME_BY_INDEX, location.data(), &locationSize,
                                 WINHTTP_NO_HEADER_INDEX)) {
            throw std::runtime_error("Redirect without a valid location");
        }
        result.location = location.data();
        return result;
    }
    if (result.status != HTTP_STATUS_OK) {
        throw std::runtime_error("Download HTTP status: " + std::to_string(result.status));
    }
    std::ofstream output(temporary, std::ios::binary | std::ios::trunc);
    if (!output) {
        throw std::runtime_error("Cannot create download file");
    }
    std::array<char, 65536> buffer{};
    std::uint64_t totalBytes = 0;
    while (true) {
        DWORD available = 0;
        if (!WinHttpQueryDataAvailable(request.value, &available)) {
            throw std::runtime_error("WinHttpQueryDataAvailable failed");
        }
        if (available == 0) {
            break;
        }
        DWORD read = 0;
        const DWORD requested = std::min<DWORD>(available, static_cast<DWORD>(buffer.size()));
        if (!WinHttpReadData(request.value, buffer.data(), requested, &read)) {
            throw std::runtime_error("WinHttpReadData failed");
        }
        if (read == 0) {
            break;
        }
        if (expectedSize != 0 &&
            (totalBytes > expectedSize || read > expectedSize - totalBytes)) {
            throw std::runtime_error("Download exceeds the size declared in the manifest");
        }
        totalBytes += read;
        output.write(buffer.data(), read);
        if (!output) {
            throw std::runtime_error("Cannot write download file");
        }
    }
    output.close();
    return result;
}

std::string resolveRedirect(const std::string& currentUrl, const std::wstring& location) {
    if (location.starts_with(L"https://")) {
        return wideToUtf8(location);
    }
    if (location.starts_with(L"//")) {
        return wideToUtf8(L"https:" + location);
    }
    if (!location.starts_with(L"/")) {
        throw std::runtime_error("Unsupported relative redirect location");
    }
    URL_COMPONENTS parts{};
    parts.dwStructSize = sizeof(parts);
    const std::wstring wideUrl = utf8ToWide(currentUrl);
    std::array<wchar_t, 256> host{};
    parts.lpszHostName = host.data();
    parts.dwHostNameLength = static_cast<DWORD>(host.size());
    if (!WinHttpCrackUrl(wideUrl.c_str(), static_cast<DWORD>(wideUrl.size()), 0, &parts) ||
        parts.nScheme != INTERNET_SCHEME_HTTPS) {
        throw std::runtime_error("Cannot resolve redirect location");
    }
    std::wstring resolved = L"https://" + std::wstring(parts.lpszHostName, parts.dwHostNameLength);
    if (parts.nPort != INTERNET_DEFAULT_HTTPS_PORT) {
        resolved += L":" + std::to_wstring(parts.nPort);
    }
    resolved += location;
    return wideToUtf8(resolved);
}

}

void WinHttpDownloader::download(const DownloadRequest& request) const {
    validateDownloadRequest(request);
    if (request.destination.has_parent_path()) {
        std::filesystem::create_directories(request.destination.parent_path());
    }
    const auto temporary = request.destination.string() + ".part";
    std::error_code ignored;
    std::filesystem::remove(temporary, ignored);
    try {
        std::string currentUrl = request.url;
        bool downloaded = false;
        for (int redirects = 0; redirects <= 5 && !downloaded; ++redirects) {
            if (!isAllowedSourceUrl(currentUrl)) {
                throw std::runtime_error("Redirect target is not in the source allowlist");
            }
            const AttemptResult result = attemptDownload(currentUrl, temporary,
                                                          request.expectedSize);
            if (result.status == HTTP_STATUS_OK) {
                downloaded = true;
                break;
            }
            if (redirects == 5) {
                throw std::runtime_error("Too many download redirects");
            }
            currentUrl = resolveRedirect(currentUrl, result.location);
        }
        if (!downloaded) {
            throw std::runtime_error("Download did not complete");
        }
        if (request.expectedSize != 0 &&
            std::filesystem::file_size(temporary) != request.expectedSize) {
            throw std::runtime_error("Downloaded file size does not match the manifest");
        }
        if (!request.expectedSha256.empty() &&
            sha256File(temporary) != request.expectedSha256) {
            throw std::runtime_error("Downloaded file SHA-256 does not match the manifest");
        }
        if (!MoveFileExW(utf8ToWide(temporary).c_str(), request.destination.wstring().c_str(),
                         MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
            throw std::runtime_error("Cannot move verified download into place");
        }
    } catch (...) {
        std::filesystem::remove(temporary, ignored);
        throw;
    }
}

}

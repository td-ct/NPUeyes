#include <npe/download.hpp>

#include <stdexcept>

#include <npe/dependency_catalog.hpp>
#include <npe/sha256.hpp>

namespace npe {

void validateDownloadRequest(const DownloadRequest& request) {
    if (!isAllowedSourceUrl(request.url)) {
        throw std::runtime_error("Download URL is not in the source allowlist");
    }
    if (request.destination.empty()) {
        throw std::runtime_error("Download destination must not be empty");
    }
    if (!request.expectedSha256.empty() && !isSha256(request.expectedSha256)) {
        throw std::runtime_error("Invalid expected SHA-256");
    }
}

}

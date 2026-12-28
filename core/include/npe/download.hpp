#pragma once

#include <cstdint>
#include <filesystem>
#include <string>

namespace npe {

struct DownloadRequest {
    std::string url;
    std::filesystem::path destination;
    std::string expectedSha256;
    std::uint64_t expectedSize = 0;
};

void validateDownloadRequest(const DownloadRequest& request);

}

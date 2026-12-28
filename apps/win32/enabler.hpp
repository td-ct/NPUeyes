#pragma once

#include <filesystem>
#include <string>
#include <vector>

#include <npe/dependency_catalog.hpp>
#include <npe/download.hpp>

namespace npe::win {

class WinHttpDownloader {
public:
    void download(const DownloadRequest& request) const;
};

void configureOpenVinoRuntime(const std::filesystem::path& runtimeRoot);
bool openVinoRuntimeAvailable();
void extractArchive(const std::filesystem::path& archive,
                    const std::filesystem::path& targetDirectory);
void runInstaller(const std::filesystem::path& installer);
void openInBrowser(const std::string& url);
void openWindowsUpdate();
bool verifyAuthenticode(const std::filesystem::path& path,
                        const std::string& expectedPublisher,
                        std::string& actualSubject);
bool dependencyDetected(const Dependency& dependency,
                        const std::vector<std::string>& availableDevices);

}

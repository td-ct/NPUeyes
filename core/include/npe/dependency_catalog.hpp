#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace npe {

struct Artifact {
    std::string url;
    std::string sha256;
    std::uint64_t sizeBytes = 0;
};

enum class DependencyScope {
    Portable,
    System,
    Manual
};

enum class InstallAction {
    None,
    Download,
    Extract,
    Installer,
    OpenPage
};

struct Dependency {
    std::string id;
    std::string displayName;
    std::string version;
    Artifact artifact;
    DependencyScope scope = DependencyScope::Manual;
    InstallAction action = InstallAction::OpenPage;
    std::string landingPage;
    std::string expectedPublisher;
    std::string detectionType;
    std::filesystem::path detectionPath;
    std::filesystem::path targetPath;
};

std::vector<Dependency> loadDependencyCatalog(const std::filesystem::path& manifestPath);
bool isAllowedSourceUrl(const std::string& url);
std::string toString(DependencyScope scope);
std::string toString(InstallAction action);

}

#pragma once

#include <filesystem>
#include <iosfwd>
#include <string>
#include <vector>

#include <npe/dependency_catalog.hpp>

namespace npe::win {

class SetupManager {
public:
    explicit SetupManager(std::filesystem::path configDir);

    void initialize();
    bool canUseRuntime() const;
    bool restartRequired() const;
    const std::string& runtimeSource() const;
    void requireRuntime() const;
    void printStatus(std::ostream& output,
                     const std::vector<std::string>& availableDevices) const;
    void installSetupBundle();
    void installModels();
    void install(const std::string& id);
    void openUpdate();

    const std::vector<Dependency>& dependencies() const;

private:
    const Dependency& findDependency(const std::string& id) const;
    void installModelsInternal();
    void installInternal(const Dependency& dependency, bool ask);
    bool confirm(const std::string& message) const;

    std::filesystem::path configDir_;
    std::vector<Dependency> dependencies_;
    bool runtimeReady_ = false;
    bool restartRequired_ = false;
    std::string runtimeSource_ = "nicht initialisiert";
};

}

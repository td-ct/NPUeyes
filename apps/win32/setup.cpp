#include "setup.hpp"

#include <iostream>
#include <stdexcept>
#include <utility>

#include "enabler.hpp"

namespace npe::win {
namespace {

std::string fileNameFromUrl(const std::string& url) {
    const auto query = url.find_first_of("?#");
    const std::string clean = url.substr(0, query);
    const auto slash = clean.find_last_of('/');
    const std::string name = slash == std::string::npos ? clean : clean.substr(slash + 1);
    if (name.empty()) {
        throw std::runtime_error("Download URL has no file name");
    }
    return name;
}

}

SetupManager::SetupManager(std::filesystem::path configDir)
    : configDir_(std::move(configDir)) {}

void SetupManager::initialize() {
    dependencies_ = loadDependencyCatalog(configDir_ / "dependencies.json");
    const auto& runtime = findDependency("openvino-runtime-archive");
    runtimeReady_ = false;
    restartRequired_ = false;
    if (std::filesystem::is_regular_file(runtime.detectionPath)) {
        try {
            configureOpenVinoRuntime(runtime.targetPath);
            runtimeReady_ = true;
            runtimeSource_ = "portabel: " + runtime.targetPath.string();
            return;
        } catch (const std::exception& error) {
            runtimeSource_ = std::string("portable Runtime fehlerhaft: ") + error.what();
        }
    }
    if (openVinoRuntimeAvailable()) {
        runtimeReady_ = true;
        runtimeSource_ = "Systeminstallation";
        return;
    }
    if (runtimeSource_ == "nicht initialisiert") {
        runtimeSource_ = "fehlt";
    } else {
        runtimeSource_ += "; keine Systemruntime gefunden";
    }
}

bool SetupManager::canUseRuntime() const {
    return runtimeReady_ && !restartRequired_;
}

bool SetupManager::restartRequired() const {
    return restartRequired_;
}

const std::string& SetupManager::runtimeSource() const {
    return runtimeSource_;
}

void SetupManager::requireRuntime() const {
    if (restartRequired_) {
        throw std::runtime_error("Runtime oder Systemkomponente wurde geändert. NPUeyes bitte neu starten.");
    }
    if (!runtimeReady_) {
        throw std::runtime_error(
            "OpenVINO Runtime fehlt oder ist fehlerhaft. Bitte zuerst den Enabler über Menüpunkt E verwenden.");
    }
}

void SetupManager::printStatus(std::ostream& output,
                               const std::vector<std::string>& availableDevices) const {
    output << "  Runtime: " << runtimeSource_ << "\n";
    if (restartRequired_) {
        output << "  Neustart: erforderlich\n";
    }
    for (const auto& dependency : dependencies_) {
        const bool detected = dependencyDetected(dependency, availableDevices);
        output << "  " << dependency.id << ": "
               << (detected ? "vorhanden" : "fehlt/offen") << " - "
               << dependency.displayName << "\n";
    }
}

void SetupManager::installSetupBundle() {
    if (!confirm("OpenVINO Runtime (falls fehlend) und Face-Modelle herunterladen?")) {
        std::cout << "Abgebrochen\n";
        return;
    }
    if (!runtimeReady_) {
        installInternal(findDependency("openvino-runtime-archive"), false);
    } else {
        std::cout << "Runtime bereits vorhanden: " << runtimeSource_ << "\n";
    }
    installModelsInternal();
    if (restartRequired_) {
        std::cout << "Setup abgeschlossen. NPUeyes vor der ersten Inferenz neu starten.\n";
    } else {
        std::cout << "Modell-Setup abgeschlossen.\n";
    }
}

void SetupManager::installModels() {
    if (!confirm("Face-Landmark- und Detektor-Modelle herunterladen?")) {
        std::cout << "Abgebrochen\n";
        return;
    }
    installModelsInternal();
    std::cout << "Modell-Setup abgeschlossen.\n";
}

void SetupManager::install(const std::string& id) {
    installInternal(findDependency(id), true);
}

void SetupManager::openUpdate() {
    openWindowsUpdate();
}

const std::vector<Dependency>& SetupManager::dependencies() const {
    return dependencies_;
}

void SetupManager::installModelsInternal() {
    for (const char* id : {"face-landmarks", "face-detector-xml", "face-detector-bin"}) {
        installInternal(findDependency(id), false);
    }
}

const Dependency& SetupManager::findDependency(const std::string& id) const {
    for (const auto& dependency : dependencies_) {
        if (dependency.id == id) {
            return dependency;
        }
    }
    throw std::out_of_range("Unknown dependency: " + id);
}

bool SetupManager::confirm(const std::string& message) const {
    std::cout << message << " [y/N] " << std::flush;
    std::string answer;
    if (!std::getline(std::cin, answer)) {
        return false;
    }
    return answer == "y" || answer == "Y" || answer == "j" || answer == "J";
}

void SetupManager::installInternal(const Dependency& dependency, bool ask) {
    if (dependency.action == InstallAction::None) {
        throw std::runtime_error("Dependency has no install action: " + dependency.id);
    }
    if (dependency.action == InstallAction::OpenPage) {
        std::cout << "Öffne offiziellen Treiber-/Informationsseite: "
                  << dependency.displayName << "\n";
        openInBrowser(dependency.landingPage);
        return;
    }
    if (dependencyDetected(dependency, {})) {
        std::cout << "Bereits vorhanden: " << dependency.displayName << "\n";
        return;
    }
    std::string message = dependency.displayName + " (" + toString(dependency.scope) +
                          ") herunterladen/installieren?";
    if (dependency.action == InstallAction::Installer) {
        message += " Systemänderung mit Administratorbestätigung!";
    }
    if (ask && !confirm(message)) {
        std::cout << "Abgebrochen\n";
        return;
    }

    WinHttpDownloader downloader;
    if (dependency.action == InstallAction::Download) {
        std::cout << "Download: " << dependency.artifact.url << "\nZiel: "
                  << dependency.targetPath << "\n";
        downloader.download({dependency.artifact.url, dependency.targetPath,
                             dependency.artifact.sha256, dependency.artifact.sizeBytes});
        std::cout << "Abgeschlossen und SHA-256 geprüft: " << dependency.displayName << "\n";
        return;
    }

    const auto destination = configDir_ / "downloads" / fileNameFromUrl(dependency.artifact.url);
    std::cout << "Download: " << dependency.artifact.url << "\nZiel: " << destination << "\n";
    downloader.download({dependency.artifact.url, destination, dependency.artifact.sha256,
                         dependency.artifact.sizeBytes});
    if (dependency.action == InstallAction::Extract) {
        extractArchive(destination, dependency.targetPath);
    } else if (dependency.action == InstallAction::Installer) {
        std::string subject;
        if (!verifyAuthenticode(destination, dependency.expectedPublisher, subject)) {
            throw std::runtime_error("Authenticode-Prüfung fehlgeschlagen. Subject: " + subject);
        }
        std::cout << "Verifizierter Herausgeber: " << subject << "\n";
        runInstaller(destination);
    } else {
        throw std::runtime_error("Unsupported install action for " + dependency.id);
    }
    if (dependency.id == "openvino-runtime-archive" ||
        dependency.action == InstallAction::Installer) {
        restartRequired_ = true;
        runtimeReady_ = false;
        runtimeSource_ = "Neustart nach Setup erforderlich";
    }
    std::cout << "Abgeschlossen: " << dependency.displayName << "\n";
}

}

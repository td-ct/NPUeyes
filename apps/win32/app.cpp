#include "app.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <numeric>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

#define NOMINMAX
#include <windows.h>

#include <npe/actions.hpp>
#include <npe/calibration.hpp>
#include <npe/filter.hpp>
#include <npe/gaze.hpp>
#include <npe/json.hpp>
#include <npe/mimic.hpp>
#include <npe/profile.hpp>

#include "camera.hpp"
#include "engine.hpp"
#include "input.hpp"
#include "overlay.hpp"
#include "preview.hpp"
#include "setup.hpp"
#include "text.hpp"

namespace npe {
namespace {

namespace fs = std::filesystem;
using npe::win::Camera;
using npe::win::CameraFrame;
using npe::win::Engine;
using npe::win::EngineModels;
using npe::win::EngineResult;
using npe::win::SetupManager;

std::uint64_t nowMs() {
    return static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(
                                          std::chrono::steady_clock::now().time_since_epoch())
                                          .count());
}

std::string readTextFile(const fs::path& path) {
    std::ifstream stream(path, std::ios::binary);
    if (!stream) {
        throw std::runtime_error("Cannot open file: " + path.string());
    }
    return std::string(std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>());
}

void writeTextFile(const fs::path& path, const std::string& content) {
    std::ofstream stream(path, std::ios::binary | std::ios::trunc);
    if (!stream) {
        throw std::runtime_error("Cannot write file: " + path.string());
    }
    stream << content;
}

struct AppOptions {
    fs::path configDir = "config";
    std::string device;
    std::string installId;
    int cameraWidth = 0;
    int cameraHeight = 0;
    int cameraFps = 0;
    bool showPreview = false;
};

struct ModelsConfig {
    EngineModels engine;
    int cameraWidth = 1280;
    int cameraHeight = 720;
    int cameraFps = 30;
};

fs::path resolvePath(const fs::path& configDir, const std::string& path) {
    const fs::path p(path);
    return p.is_absolute() ? p : configDir / p;
}

ModelsConfig loadModelsConfig(const fs::path& configDir, const AppOptions& options) {
    ModelsConfig config;
    const Json root = Json::parse(readTextFile(configDir / "models.json"));
    config.engine.device = options.device.empty()
                               ? (root.contains("device") ? root.at("device").stringValue() : "NPU")
                               : options.device;
    if (root.contains("camera")) {
        const Json& camera = root.at("camera");
        if (camera.contains("width")) {
            config.cameraWidth = static_cast<int>(camera.at("width").numberValue());
        }
        if (camera.contains("height")) {
            config.cameraHeight = static_cast<int>(camera.at("height").numberValue());
        }
        if (camera.contains("fps")) {
            config.cameraFps = static_cast<int>(camera.at("fps").numberValue());
        }
    }
    if (options.cameraWidth > 0) {
        config.cameraWidth = options.cameraWidth;
    }
    if (options.cameraHeight > 0) {
        config.cameraHeight = options.cameraHeight;
    }
    if (options.cameraFps > 0) {
        config.cameraFps = options.cameraFps;
    }
    if (root.contains("faceLandmarks")) {
        const Json& landmarks = root.at("faceLandmarks");
        config.engine.faceLandmarks = resolvePath(configDir, landmarks.at("path").stringValue());
        if (landmarks.contains("scale")) {
            config.engine.inputScale = static_cast<float>(landmarks.at("scale").numberValue());
        }
        if (landmarks.contains("shift")) {
            config.engine.inputShift = static_cast<float>(landmarks.at("shift").numberValue());
        }
        if (landmarks.contains("rgb")) {
            config.engine.inputRgb = landmarks.at("rgb").boolValue();
        }
        if (landmarks.contains("outputUnits")) {
            const std::string units = landmarks.at("outputUnits").stringValue();
            if (units == "normalized") {
                config.engine.landmarkOutputUnits = npe::win::LandmarkOutputUnits::Normalized;
            } else if (units == "inputPixels") {
                config.engine.landmarkOutputUnits = npe::win::LandmarkOutputUnits::InputPixels;
            } else {
                throw std::runtime_error("models.json: unknown landmark outputUnits: " + units);
            }
        }
        if (landmarks.contains("confidence")) {
            config.engine.landmarkConfidence =
                static_cast<float>(landmarks.at("confidence").numberValue());
        }
    } else {
        throw std::runtime_error("models.json: faceLandmarks entry is required");
    }
    if (root.contains("faceDetection")) {
        const Json& detector = root.at("faceDetection");
        const std::string path = detector.at("path").stringValue();
        if (!path.empty()) {
            config.engine.faceDetection = resolvePath(configDir, path);
        }
        if (detector.contains("scale")) {
            config.engine.detectorScale = static_cast<float>(detector.at("scale").numberValue());
        }
        if (detector.contains("shift")) {
            config.engine.detectorShift = static_cast<float>(detector.at("shift").numberValue());
        }
        if (detector.contains("rgb")) {
            config.engine.detectorRgb = detector.at("rgb").boolValue();
        }
        if (detector.contains("confidence")) {
            config.engine.detectorConfidence =
                static_cast<float>(detector.at("confidence").numberValue());
        }
        if (detector.contains("cropMargin")) {
            config.engine.cropMargin = static_cast<float>(detector.at("cropMargin").numberValue());
        }
    }
    return config;
}

NpeConfig loadNpeConfig(const fs::path& configDir) {
    NpeConfig config = parseGesturesConfig(readTextFile(configDir / "gestures.json"));
    parseHotkeysConfig(readTextFile(configDir / "hotkeys.json"), config);
    validateConfig(config);
    return config;
}

CalibrationProfile loadProfile(const fs::path& configDir) {
    const fs::path path = configDir / "calibration.json";
    if (!fs::is_regular_file(path)) {
        return {};
    }
    return profileFromJson(readTextFile(path));
}

void validateBindingKeys(const NpeConfig& config) {
    for (const GestureBinding& binding : config.bindings) {
        npe::win::validateActionKeys(binding.onActivate);
        npe::win::validateActionKeys(binding.onDeactivate);
    }
}

int runCheck(const AppOptions& options, SetupManager& setup) {
    std::cout << "NPUeyes Systemcheck\n";
    std::vector<std::string> devices;
    if (setup.canUseRuntime()) {
        try {
            std::cout << "  OpenVINO Runtime: " << Engine::openVinoVersion() << " ("
                      << setup.runtimeSource() << ")\n";
            devices = Engine::availableDevices();
        } catch (const std::exception& error) {
            std::cout << "  OpenVINO Runtime: FEHLER: " << error.what() << "\n";
        }
    } else {
        std::cout << "  OpenVINO Runtime: " << setup.runtimeSource() << "\n";
    }
    std::cout << "  OpenVINO Geraete:";
    for (const std::string& device : devices) {
        std::cout << " " << device;
    }
    if (devices.empty()) {
        std::cout << " keine";
    }
    std::cout << "\n";
    std::cout << "  Kameras:\n";
    Camera cameraRuntime;
    (void)cameraRuntime;
    for (const std::wstring& name : Camera::listDevices()) {
        std::cout << "    - " << npe::win::wideToUtf8(name) << "\n";
    }
    const ModelsConfig models = loadModelsConfig(options.configDir, options);
    std::cout << "  Landmark-Modell: " << models.engine.faceLandmarks.string() << " ("
              << (fs::is_regular_file(models.engine.faceLandmarks) ? "gefunden" : "FEHLT") << ")\n";
    if (!models.engine.faceDetection.empty()) {
        std::cout << "  Detektor-Modell: " << models.engine.faceDetection.string() << " ("
                  << (fs::is_regular_file(models.engine.faceDetection) ? "gefunden" : "FEHLT")
                  << ")\n";
    }
    const NpeConfig config = loadNpeConfig(options.configDir);
    validateBindingKeys(config);
    std::cout << "  Gesten-Bindings: " << config.bindings.size() << " (validiert)\n";
    const CalibrationProfile profile = loadProfile(options.configDir);
    std::cout << "  Kalibrierung: "
              << (profile.valid ? "vorhanden" : "FEHLT (bitte --calibrate ausfuehren)") << "\n";
    setup.printStatus(std::cout, devices);
    return 0;
}

struct CalibrationAccumulator {
    std::vector<double> earSamples;
    std::vector<double> mouthWidthSamples;

    void addFrame(const MimicMetrics& metrics) {
        if (!metrics.valid) {
            return;
        }
        earSamples.push_back((metrics.rightEar + metrics.leftEar) * 0.5);
        mouthWidthSamples.push_back(metrics.mouthWidth);
    }

    double percentile(std::vector<double> values, double percentileValue) const {
        if (values.empty()) {
            return 0.0;
        }
        std::sort(values.begin(), values.end());
        const std::size_t index = static_cast<std::size_t>(
            percentileValue * static_cast<double>(values.size() - 1));
        return values[index];
    }

    double openEarBaseline() const {
        // 80th percentile ignores natural blinks during calibration.
        return percentile(earSamples, 0.8);
    }

    double neutralMouthWidth() const {
        return percentile(mouthWidthSamples, 0.5);
    }
};

// Samples the gaze for one calibration target while the overlay shows
// the crosshair. Returns false when the user cancelled.
bool sampleTarget(Camera& camera, Engine& engine, CalibrationOverlay& overlay,
                  const ScreenPoint& target, const std::string& hint,
                  const MimicThresholds& thresholds, GazeSample& averaged,
                  CalibrationAccumulator& accumulator) {
    overlay.showTarget(target, hint);
    const std::uint64_t settleUntil = nowMs() + 600;
    while (nowMs() < settleUntil) {
        if (!overlay.pumpMessages()) {
            return false;
        }
        CameraFrame frame;
        camera.read(frame);
    }

    std::vector<GazeSample> samples;
    const std::uint64_t sampleDurationMs = 1500;
    const std::uint64_t started = nowMs();
    while (nowMs() - started < sampleDurationMs) {
        if (!overlay.pumpMessages()) {
            return false;
        }
        overlay.setProgress(static_cast<double>(nowMs() - started) /
                            static_cast<double>(sampleDurationMs));
        CameraFrame frame;
        if (!camera.read(frame)) {
            continue;
        }
        npe::win::mirrorHorizontally(frame);
        const EngineResult result = engine.infer(frame);
        if (!result.faceFound) {
            continue;
        }
        const MimicMetrics metrics = computeMimicMetrics(result.landmarks);
        accumulator.addFrame(metrics);
        const GazeSample gaze = estimateGaze(result.landmarks, metrics.rightEar, metrics.leftEar,
                                             thresholds.blinkEarRatio, thresholds.baselineEar);
        if (gaze.valid) {
            samples.push_back(gaze);
        }
    }
    if (samples.empty()) {
        throw std::runtime_error("Kein gueltiger Blick fuer Kalibrierpunkt erkannt. "
                                 "Gesicht in die Kamera halten und erneut versuchen.");
    }
    averaged.x = std::accumulate(samples.begin(), samples.end(), 0.0,
                                 [](double sum, const GazeSample& s) { return sum + s.x; }) /
                 static_cast<double>(samples.size());
    averaged.y = std::accumulate(samples.begin(), samples.end(), 0.0,
                                 [](double sum, const GazeSample& s) { return sum + s.y; }) /
                 static_cast<double>(samples.size());
    averaged.valid = true;
    return true;
}

int runCalibration(const AppOptions& options, SetupManager& setup) {
    setup.requireRuntime();
    const ModelsConfig models = loadModelsConfig(options.configDir, options);
    NpeConfig config = loadNpeConfig(options.configDir);
    const CalibrationProfile existing = loadProfile(options.configDir);
    applyProfile(existing, config.thresholds);

    Camera camera;
    camera.open(models.cameraWidth, models.cameraHeight, models.cameraFps);
    Engine engine(models.engine);
    CalibrationOverlay overlay;

    const std::vector<ScreenPoint> targets = defaultCalibrationTargets(0.05);
    const std::vector<std::string> hints = {
        "Schau auf das Kreuz: Ecke links oben",
        "Schau auf das Kreuz: Ecke rechts oben",
        "Schau auf das Kreuz: Ecke links unten",
        "Schau auf das Kreuz: Ecke rechts unten",
        "Schau auf das Kreuz: Bildzentrum",
    };

    std::vector<CalibrationPoint> points;
    CalibrationAccumulator accumulator;
    for (std::size_t i = 0; i < targets.size(); ++i) {
        GazeSample averaged;
        std::cout << "Kalibrierpunkt " << (i + 1) << "/" << targets.size() << ": " << hints[i]
                  << "\n";
        if (!sampleTarget(camera, engine, overlay, targets[i], hints[i], config.thresholds,
                          averaged, accumulator)) {
            overlay.hide();
            std::cout << "Kalibrierung abgebrochen.\n";
            return 1;
        }
        points.push_back({targets[i], averaged});
    }
    overlay.hide();

    const CalibrationResult result = fitCalibration(points);
    if (!result.success) {
        std::cout << "Kalibrierung fehlgeschlagen: Blickpunkte liegen zu dicht beieinander.\n";
        return 1;
    }
    std::cout << "Kalibrierungsfehler (normalisiert, 0..1 Bildschirm):\n";
    for (std::size_t i = 0; i < result.residualErrors.size(); ++i) {
        std::cout << "  Punkt " << (i + 1) << ": " << result.residualErrors[i] << "\n";
    }
    std::cout << "  Mittel: " << result.meanError << ", Maximum: " << result.maxError << "\n";
    if (result.maxError > 0.15) {
        std::cout << "Warnung: Hoher Fehler. Bitte mit ruhigem Kopf und gleichmaessigem "
                     "Licht wiederholen.\n";
    }

    CalibrationProfile profile;
    profile.mapping = result.mapping;
    profile.baselineEar = accumulator.openEarBaseline();
    profile.neutralMouthWidth = accumulator.neutralMouthWidth();
    if (profile.baselineEar <= 1e-6 || profile.neutralMouthWidth <= 1e-6) {
        std::cout << "Kalibrierung fehlgeschlagen: Baselines konnten nicht bestimmt werden.\n";
        return 1;
    }
    profile.valid = true;
    writeTextFile(options.configDir / "calibration.json", profileToJson(profile));
    std::cout << "Kalibrierung gespeichert in "
              << (options.configDir / "calibration.json").string() << "\n";
    std::cout << "  Open-Eye-EAR-Basis: " << profile.baselineEar << "\n";
    std::cout << "  Neutrale Mundbreite: " << profile.neutralMouthWidth << "\n";
    return 0;
}

bool stopRequested() {
    return (GetAsyncKeyState(VK_ESCAPE) & 0x8000) != 0 ||
           (GetAsyncKeyState('Q') & 0x8000) != 0;
}

int runLoop(const AppOptions& options, SetupManager& setup, bool previewEnabled,
            bool actionsEnabled) {
    setup.requireRuntime();
    const ModelsConfig models = loadModelsConfig(options.configDir, options);
    NpeConfig config = loadNpeConfig(options.configDir);
    if (actionsEnabled) {
        validateBindingKeys(config);
    }
    const CalibrationProfile profile = loadProfile(options.configDir);
    if (actionsEnabled && !profile.valid) {
        std::cout << "Keine gueltige Kalibrierung gefunden. Bitte zuerst --calibrate ausfuehren.\n";
        return 1;
    }
    if (profile.valid) {
        applyProfile(profile, config.thresholds);
    }

    Camera camera;
    camera.open(models.cameraWidth, models.cameraHeight, models.cameraFps);
    Engine engine(models.engine);
    std::cout << "Landmark-Modell laeuft auf: " << engine.landmarkDevice() << "\n";
    if (!models.engine.faceDetection.empty()) {
        std::cout << "Detektor-Modell laeuft auf: " << engine.detectorDevice() << "\n";
    }
    std::cout << "Loop laeuft. Esc oder Q beendet. Aktionen: "
              << (actionsEnabled ? "an" : "aus") << ", Maus folgt dem Blick: "
              << (actionsEnabled && config.mouseFollowGaze ? "ja" : "nein") << "\n";

    std::optional<npe::win::TrackingPreview> preview;
    if (previewEnabled) {
        preview.emplace();
    }
    GestureStateMachine fsm(config.timing);
    DwellConfirm dwell(config.timing);
    OneEuroFilter gazeFilter(1.0, 0.03, 1.0);

    std::uint64_t frames = 0;
    std::uint64_t statusAt = nowMs();
    double currentFps = 0.0;
    while (!stopRequested()) {
        if (preview && !preview->pumpMessages()) {
            break;
        }
        CameraFrame frame;
        if (!camera.read(frame)) {
            Sleep(1);
            continue;
        }
        npe::win::mirrorHorizontally(frame);
        const std::uint64_t timestamp = nowMs();
        const EngineResult result = engine.infer(frame);
        MimicMetrics metrics;
        GestureStates states;
        GazeSample gaze;
        ScreenPoint filtered;
        bool hasScreen = false;

        if (result.faceFound) {
            metrics = computeMimicMetrics(result.landmarks);
            states = detectGestures(metrics, config.thresholds);
            if (actionsEnabled) {
                for (const GestureEvent& event : fsm.update(states, timestamp)) {
                    const Action* action = config.findAction(event.gesture, event.phase);
                    if (action == nullptr) {
                        continue;
                    }
                    try {
                        npe::win::executeAction(*action);
                        std::cout << "Geste " << gestureName(event.gesture)
                                  << " -> Aktion ausgeloest\n";
                    } catch (const std::exception& error) {
                        std::cout << "Aktion fehlgeschlagen: " << error.what() << "\n";
                    }
                }
            }
            gaze = estimateGaze(result.landmarks, metrics.rightEar, metrics.leftEar,
                                config.thresholds.blinkEarRatio, config.thresholds.baselineEar);
        } else if (actionsEnabled) {
            dwell.reset();
        }

        if (gaze.valid && profile.valid) {
            const ScreenPoint raw = profile.mapping.map(gaze);
            filtered = gazeFilter.update(raw, static_cast<double>(timestamp) / 1000.0);
            hasScreen = true;
            if (actionsEnabled) {
                if (config.mouseFollowGaze) {
                    npe::win::moveMouseTo(filtered.x, filtered.y);
                }
                const bool anyBlink = states.blinkLeft || states.blinkRight;
                if (dwell.update(filtered, true, anyBlink, timestamp)) {
                    npe::win::sendMouseClick("left");
                    std::cout << "Dwell-Bestaetigung: Linksklick\n";
                }
            }
        } else if (actionsEnabled && result.faceFound) {
            dwell.update({}, false, false, timestamp);
        }

        ++frames;
        if (timestamp - statusAt >= 2000) {
            currentFps = static_cast<double>(frames) * 1000.0 /
                         static_cast<double>(timestamp - statusAt);
            std::cout << "FPS " << currentFps << " | EAR L/R " << metrics.leftEar << "/"
                      << metrics.rightEar << " | Mund " << metrics.mouthOpen << " | Brauen "
                      << metrics.browLeft << "/" << metrics.browRight << "\n";
            frames = 0;
            statusAt = timestamp;
        }

        if (preview) {
            npe::win::PreviewState state;
            state.frame = std::move(frame);
            state.engine = result;
            state.metrics = metrics;
            state.gestures = states;
            state.gaze = gaze;
            state.screen = filtered;
            state.hasScreen = hasScreen;
            state.fps = currentFps;
            state.device = engine.landmarkDevice();
            state.actionsEnabled = actionsEnabled;
            preview->update(std::move(state));
            if (!preview->pumpMessages()) {
                break;
            }
        }
    }
    std::cout << "Beendet.\n";
    return 0;
}

void printUsage() {
    std::cout <<
        "NPUeyes - energieeffizientes Eye-Tracking und Mimik-Steuerung auf der NPU\n"
        "\n"
        "Aufruf:\n"
        "  NPUeyes --check              Systemcheck (Geraete, Kameras, Modelle, Konfiguration)\n"
        "  NPUeyes --setup              Runtime und Modelle mit Bestaetigung bereitstellen\n"
        "  NPUeyes --install <id>       Einzelne Enabler-Abhaengigkeit installieren\n"
        "  NPUeyes --calibrate          5-Punkt-Kalibrierung (4 Ecken + Zentrum)\n"
        "  NPUeyes --run                Steuerungs-Loop starten\n"
        "  NPUeyes --preview            Live-Vorschau ohne Maus-/Hotkey-Aktionen\n"
        "  NPUeyes                      Interaktives Menue\n"
        "\n"
        "Optionen:\n"
        "  --config <verzeichnis>       Konfigurationsverzeichnis (Standard: config)\n"
        "  --device <name>              OpenVINO-Geraet, z.B. NPU oder CPU\n"
        "  --show-preview               Live-Fenster zusammen mit --run aktivieren\n"
        "  --width/--height/--fps <n>   Kameraaufloesung ueberschreiben\n";
}

void runEnablerMenu(SetupManager& setup) {
    for (;;) {
        std::cout << "\nNPUeyes Enabler\n"
                     "  [1] Gesamt-Setup: Runtime (falls fehlend) und Modelle\n"
                     "  [2] Nur OpenVINO Runtime bereitstellen\n"
                     "  [3] Nur Face-Modelle herunterladen\n"
                     "  [4] VC Redistributable installieren (System, Admin)\n"
                     "  [5] Intel-NPU-Treiberseite oeffnen\n"
                     "  [6] Intel-Grafiktreiberseite oeffnen\n"
                     "  [7] Windows Update oeffnen\n"
                     "  [0] Zurueck\n"
                     "> " << std::flush;
        std::string command;
        if (!std::getline(std::cin, command)) {
            return;
        }
        try {
            if (command == "1") setup.installSetupBundle();
            else if (command == "2") setup.install("openvino-runtime-archive");
            else if (command == "3") setup.installModels();
            else if (command == "4") setup.install("vc-redist-x64");
            else if (command == "5") setup.install("intel-npu-driver");
            else if (command == "6") setup.install("intel-graphics-driver");
            else if (command == "7") setup.openUpdate();
            else if (command == "0" || command == "q" || command == "Q") return;
            else std::cout << "Unbekannter Befehl.\n";
        } catch (const std::exception& error) {
            std::cout << "Fehler: " << error.what() << "\n";
        }
    }
}

void runMenu(const AppOptions& options, SetupManager& setup) {
    for (;;) {
        std::cout << "\nNPUeyes Menue\n"
                     "  [E] Enabler und Setup\n"
                     "  [K] Kalibrierung (5 Punkte)\n"
                     "  [V] Live-Vorschau ohne Aktionen\n"
                     "  [R] Steuerung starten\n"
                     "  [P] Steuerung mit Live-Vorschau\n"
                     "  [C] Systemcheck\n"
                     "  [Q] Beenden\n"
                     "> " << std::flush;
        std::string command;
        if (!std::getline(std::cin, command)) {
            return;
        }
        if (command.empty()) {
            continue;
        }
        try {
            switch (command[0]) {
            case 'e':
            case 'E':
                runEnablerMenu(setup);
                break;
            case 'k':
            case 'K':
                runCalibration(options, setup);
                break;
            case 'v':
            case 'V':
                runLoop(options, setup, true, false);
                break;
            case 'r':
            case 'R':
                runLoop(options, setup, false, true);
                break;
            case 'p':
            case 'P':
                runLoop(options, setup, true, true);
                break;
            case 'c':
            case 'C':
                runCheck(options, setup);
                break;
            case 'q':
            case 'Q':
                return;
            default:
                std::cout << "Unbekannter Befehl.\n";
                break;
            }
        } catch (const std::exception& error) {
            std::cout << "Fehler: " << error.what() << "\n";
        }
    }
}

}  // namespace

int runApplication(const std::vector<std::string>& arguments) {
    AppOptions options;
    enum class Command { Menu, Check, Setup, Install, Calibrate, Run, Preview, Help } command = Command::Menu;
    for (std::size_t i = 0; i < arguments.size(); ++i) {
        const std::string& arg = arguments[i];
        auto nextValue = [&](const char* name) -> std::string {
            if (i + 1 >= arguments.size()) {
                throw std::runtime_error(std::string("Missing value for ") + name);
            }
            return arguments[++i];
        };
        if (arg == "--check") {
            command = Command::Check;
        } else if (arg == "--setup") {
            command = Command::Setup;
        } else if (arg == "--install") {
            command = Command::Install;
            options.installId = nextValue("--install");
        } else if (arg == "--calibrate") {
            command = Command::Calibrate;
        } else if (arg == "--run") {
            command = Command::Run;
        } else if (arg == "--preview") {
            command = Command::Preview;
        } else if (arg == "--show-preview") {
            options.showPreview = true;
        } else if (arg == "--help" || arg == "-h" || arg == "/?") {
            command = Command::Help;
        } else if (arg == "--config") {
            options.configDir = nextValue("--config");
        } else if (arg == "--device") {
            options.device = nextValue("--device");
        } else if (arg == "--width") {
            options.cameraWidth = std::stoi(nextValue("--width"));
        } else if (arg == "--height") {
            options.cameraHeight = std::stoi(nextValue("--height"));
        } else if (arg == "--fps") {
            options.cameraFps = std::stoi(nextValue("--fps"));
        } else {
            throw std::runtime_error("Unknown argument: " + arg);
        }
    }

    if (command == Command::Help) {
        printUsage();
        return 0;
    }
    SetupManager setup(options.configDir);
    setup.initialize();
    switch (command) {
    case Command::Check:
        return runCheck(options, setup);
    case Command::Setup:
        setup.installSetupBundle();
        return 0;
    case Command::Install:
        setup.install(options.installId);
        return 0;
    case Command::Calibrate:
        return runCalibration(options, setup);
    case Command::Run:
        return runLoop(options, setup, options.showPreview, true);
    case Command::Preview:
        return runLoop(options, setup, true, false);
    case Command::Menu:
        runMenu(options, setup);
        return 0;
    case Command::Help:
        break;
    }
    return 1;
}

}  // namespace npe

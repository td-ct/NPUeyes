#include "app.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <numeric>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

#include <conio.h>

#define NOMINMAX
#include <windows.h>

#include <npe/actions.hpp>
#include <npe/calibration.hpp>
#include <npe/filter.hpp>
#include <npe/gaze.hpp>
#include <npe/json.hpp>
#include <npe/landmarks.hpp>
#include <npe/mimic.hpp>
#include <npe/profile.hpp>

#include "camera.hpp"
#include "engine.hpp"
#include "input.hpp"
#include "light.hpp"
#include "overlay.hpp"
#include "preview.hpp"
#include "setup.hpp"
#include "text.hpp"

namespace npe {
namespace {

namespace fs = std::filesystem;
using npe::win::Camera;
using npe::win::CameraFrame;
using npe::win::CalibrationOverlay;
using npe::win::Engine;
using npe::win::EngineModels;
using npe::win::EngineResult;
using npe::win::SetupManager;
using npe::win::ScreenLight;
using npe::win::readConsoleKey;
using npe::win::readConsoleLine;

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
    bool configDirExplicit = false;
    std::string device;
    std::string installId;
    int cameraWidth = 0;
    int cameraHeight = 0;
    int cameraFps = 0;
    bool showPreview = false;
};

// Returns the directory containing the running executable. Used to resolve
// the default config directory so profiles and calibration are found next
// to NPUeyes.exe regardless of the current working directory.
fs::path executableDir() {
    std::wstring buffer(32768, L'\0');
    const DWORD length = GetModuleFileNameW(nullptr, buffer.data(),
                                            static_cast<DWORD>(buffer.size()));
    if (length == 0 || length >= buffer.size()) {
        return fs::current_path();
    }
    buffer.resize(length);
    return fs::path(buffer).parent_path();
}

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

fs::path profilesDir(const fs::path& configDir) {
    return configDir / "profiles";
}

std::string activeProfileName(const fs::path& configDir) {
    const fs::path path = configDir / "active_profile.txt";
    if (!fs::is_regular_file(path)) {
        return "default";
    }
    std::string name = readTextFile(path);
    // Trim whitespace/newlines.
    const auto start = name.find_first_not_of(" \t\r\n");
    const auto end = name.find_last_not_of(" \t\r\n");
    if (start == std::string::npos) {
        return "default";
    }
    name = name.substr(start, end - start + 1);
    // Guard against legacy standalone calibration files.
    if (name.find(".calibration") != std::string::npos) {
        return "default";
    }
    return name;
}

void setActiveProfile(const fs::path& configDir, const std::string& name) {
    writeTextFile(configDir / "active_profile.txt", name + "\n");
}

std::vector<std::string> listProfiles(const fs::path& configDir) {
    std::vector<std::string> names;
    const fs::path dir = profilesDir(configDir);
    if (!fs::is_directory(dir)) {
        return names;
    }
    for (const auto& entry : fs::directory_iterator(dir)) {
        if (entry.path().extension() == ".json") {
            const std::string stem = entry.path().stem().string();
            // Skip legacy standalone calibration files (e.g. "default.calibration.json").
            // Calibration data lives inside the profile JSON since the merge.
            if (stem.find(".calibration") != std::string::npos) {
                continue;
            }
            names.push_back(stem);
        }
    }
    std::sort(names.begin(), names.end());
    return names;
}

// Persists the global zoom level to gestures.json. Zoom is a global
// setting (not per-profile) since the calibration mapping is zoom-invariant
// due to inter-ocular normalization.
void saveGlobalZoomLevel(const fs::path& configDir, double zoom) {
    const fs::path path = configDir / "gestures.json";
    std::string content = readTextFile(path);

    std::ostringstream zoomStr;
    zoomStr << zoom;
    const std::string key = "\"zoomLevel\"";
    const size_t keyPos = content.find(key);

    if (keyPos != std::string::npos) {
        // Replace existing value.
        const size_t colonPos = content.find(':', keyPos);
        if (colonPos == std::string::npos) return;
        const size_t valueStart = content.find_first_not_of(" \t", colonPos + 1);
        if (valueStart == std::string::npos) return;
        const size_t valueEnd = content.find_first_of(",}\n\r", valueStart);
        if (valueEnd == std::string::npos) return;
        content = content.substr(0, valueStart) + zoomStr.str() + content.substr(valueEnd);
    } else {
        // Add to the runtime section.
        const size_t runtimePos = content.find("\"runtime\"");
        if (runtimePos == std::string::npos) return;
        const size_t bracePos = content.find('{', runtimePos);
        if (bracePos == std::string::npos) return;
        content.insert(bracePos + 1, " \"zoomLevel\": " + zoomStr.str() + ",");
    }
    writeTextFile(path, content);
}

fs::path profilePath(const fs::path& configDir, const std::string& name) {
    return profilesDir(configDir) / (name + ".json");
}

NpeConfig loadNpeConfig(const fs::path& configDir) {
    NpeConfig config = parseGesturesConfig(readTextFile(configDir / "gestures.json"));
    const std::string profile = activeProfileName(configDir);
    const fs::path path = profilePath(configDir, profile);
    if (fs::is_regular_file(path)) {
        parseHotkeysConfig(readTextFile(path), config);
    } else {
        // Fall back to hotkeys.json for backwards compatibility.
        const fs::path legacy = configDir / "hotkeys.json";
        if (fs::is_regular_file(legacy)) {
            parseHotkeysConfig(readTextFile(legacy), config);
        }
    }
    validateConfig(config);
    return config;
}

void validateBindingKeys(const NpeConfig& config) {
    for (const GestureBinding& binding : config.bindings) {
        npe::win::validateActionKeys(binding.onActivate);
        npe::win::validateActionKeys(binding.onDeactivate);
    }
}

int runCheck(const AppOptions& options, SetupManager& setup) {
    std::cout << "NPUeyes Systemcheck\n";
    std::cout << "  Config-Verzeichnis: " << options.configDir.string() << "\n";
    std::cout << "  Aktives Profil: " << activeProfileName(options.configDir) << "\n";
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
    std::cout << "  Kalibrierung: "
              << (config.calibration.valid ? "vorhanden" : "FEHLT (bitte kalibrieren)") << "\n";
    setup.printStatus(std::cout, devices);
    return 0;
}

// --- Automatic screen light controller ---
// File-static, single-threaded: every camera mode configures it from its
// loaded config, holds a LightSession for its whole lifetime and feeds each
// captured frame to processFrame(). When enabled in the active profile, the
// light then follows the measured camera brightness in ALL camera modes
// (preview, calibration, mimic settings, tracking), not only in the light
// mode itself.
constexpr double kLightBrightEnough = 0.45;  // mean luma considered bright enough
constexpr int kLightMaxStripPx = 48;         // strip width at full darkness

// Edge detection for polled keys that also catches quick taps: the low bit
// of GetAsyncKeyState latches any press since the previous query, so a tap
// that begins and ends between two (possibly slow) loop iterations is not
// missed. Returns true exactly once per physical key press.
bool keyTapped(int vk, bool& held) {
    const SHORT state = GetAsyncKeyState(vk);
    const bool down = (state & 0x8000) != 0;
    const bool tapped = (state & 0x0001) != 0;
    if (!down && !tapped) {
        held = false;
        return false;
    }
    if (held && down && !tapped) {
        return false;  // still holding the already-handled press
    }
    held = true;
    return true;
}

struct LightController {
    bool enabled = false;
    npe::LightMode mode = npe::LightMode::Statisch;
    std::unique_ptr<ScreenLight> light;
    int lastGammaStep = -1;
    std::uint64_t lastRaiseMs = 0;
    double lastBrightness = 0.0;
    int lastStrip = 0;
    // Virtual pointer (calibration gaze dot) that replaces the physical
    // mouse for the light's sector cut-out while set.
    bool virtualPointerActive = false;
    double virtualPointerX = 0.5;
    double virtualPointerY = 0.5;

    void configure(bool enabledConfig, npe::LightMode modeConfig) {
        enabled = enabledConfig;
        mode = modeConfig;
    }

    void setVirtualPointer(double x01, double y01, bool active) {
        virtualPointerActive = active;
        virtualPointerX = x01;
        virtualPointerY = y01;
        if (light) {
            light->setVirtualPointer(x01, y01, active);
        }
    }

    void beginSession() {
        if (!enabled) {
            return;
        }
        if (!light) {
            light = std::make_unique<ScreenLight>();
        }
        light->setVirtualPointer(virtualPointerX, virtualPointerY, virtualPointerActive);
        lastGammaStep = -1;
    }

    void processFrame(const CameraFrame& frame) {
        if (!enabled || !light) {
            return;
        }
        const double brightness = npe::win::measureFrameBrightness(frame);
        lastBrightness = brightness;
        const double darkness =
            std::clamp((kLightBrightEnough - brightness) / kLightBrightEnough, 0.0, 1.0);
        const int strip = static_cast<int>(std::lround(darkness * kLightMaxStripPx));
        const double intensity = 0.35 + 0.65 * darkness;
        lastStrip = strip;
        light->update(strip, intensity);
        // Keep the strip above other topmost windows: the calibration
        // overlay raises itself via SetForegroundWindow, which would
        // otherwise cover the light. Re-assert our place at the top of
        // the topmost band, throttled to twice per second.
        const std::uint64_t now = nowMs();
        if (now - lastRaiseMs >= 500) {
            lastRaiseMs = now;
            light->raiseToTop();
        }
        // Dynamik only: display brightness follows the measured darkness via
        // the gamma ramp (quantized to 0.05 steps). Statisch never touches it.
        if (mode == npe::LightMode::Dynamik) {
            const double gamma = 1.0 - 0.6 * darkness;
            const int gammaStep = static_cast<int>(std::lround(gamma * 20.0));
            if (gammaStep != lastGammaStep) {
                lastGammaStep = gammaStep;
                npe::win::applyScreenGamma(gammaStep / 20.0);
            }
        }
    }

    void endSession() {
        virtualPointerActive = false;
        if (light) {
            light->setVirtualPointer(0.0, 0.0, false);
            light->hide();
        }
        npe::win::restoreScreenGamma();
        lastGammaStep = -1;
    }
};

LightController g_light;

// RAII session guard: begins the light session on construction and ends it
// (hide strip, restore gamma) on destruction - covers all early returns and
// exceptions in the camera modes.
struct LightSession {
    LightSession() { g_light.beginSession(); }
    ~LightSession() { g_light.endSession(); }
};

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
// the crosshair. Returns false when the user cancelled or no valid
// gaze could be collected.
bool sampleTarget(Camera& camera, Engine& engine, CalibrationOverlay& overlay,
                  const ScreenPoint& target, const std::string& hint,
                  const MimicThresholds& thresholds, GazeSample& averaged,
                  CalibrationAccumulator& accumulator,
                  const CalibrationProfile& existingProfile,
                  HeadPose* averageHeadPose = nullptr) {
    // If a valid calibration already exists, show the calibrated screen
    // position as a full-screen dot so the user sees it move toward the
    // crosshair. Otherwise fall back to the raw iris offset box.
    const bool useScreenMode = existingProfile.valid && existingProfile.mapping.valid;
    overlay.setScreenMode(useScreenMode);
    overlay.showTarget(target, hint);
    // 0.5s pre-mark: the target center lights up bright red before the
    // rotating animation and the measurement start.
    overlay.setTargetPreMark(true);
    overlay.setStatus("Roter Punkt: bitte fixieren - Messung startet gleich...");
    const std::uint64_t settleUntil = nowMs() + 500;
    while (nowMs() < settleUntil) {
        if (!overlay.pumpMessages()) {
            overlay.setTargetPreMark(false);
            return false;
        }
        CameraFrame frame;
        if (camera.read(frame)) {
            npe::win::mirrorHorizontally(frame);
            overlay.setLiveFrame(frame);
            g_light.processFrame(frame);
        }
    }
    overlay.setTargetPreMark(false);
    overlay.setStatus("");

    std::vector<GazeSample> samples;
    // Extended sampling window to average out nystagmus and micro-saccades.
    const std::uint64_t sampleDurationMs = 3000;
    const std::uint64_t started = nowMs();
    int framesTotal = 0;
    int framesFaceFound = 0;
    double poseSumYaw = 0.0;
    double poseSumPitch = 0.0;
    int poseCount = 0;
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
        ++framesTotal;
        npe::win::mirrorHorizontally(frame);
        overlay.setLiveFrame(frame);
        g_light.processFrame(frame);
        const EngineResult result = engine.infer(frame);
        if (!result.faceFound) {
            overlay.setStatus("Kein Gesicht erkannt - bitte in die Kamera schauen");
            overlay.setLiveGaze(0.0, 0.0, false, false);
            g_light.setVirtualPointer(0.0, 0.0, false);
            overlay.setHeadPose(0.0, 0.0, false);
            continue;
        }
        ++framesFaceFound;
        const MimicMetrics metrics = computeMimicMetrics(result.landmarks);
        accumulator.addFrame(metrics);
        // During calibration, bypass the blink gate by passing a minimal
        // baseline. The user is instructed to keep eyes open on the target;
        // blink detection is for gesture recognition, not calibration.
        // The real baseline is learned from accumulated EAR samples below.
        const GazeSample gaze = estimateGaze(result.landmarks, metrics.rightEar, metrics.leftEar,
                                             thresholds.blinkEarRatio, 0.001);
        if (gaze.valid) {
            samples.push_back(gaze);
        }
        if (useScreenMode && gaze.valid) {
            // Map raw gaze through the existing calibration to screen
            // coordinates, so the dot shows where the system thinks the
            // user is looking on the full screen.
            const ScreenPoint screen = existingProfile.mapping.map(gaze);
            overlay.setLiveGaze(screen.x, screen.y, true, result.faceFound);
            // The blue gaze dot acts as the pointer for the screen
            // light's sector cut-out during calibration.
            g_light.setVirtualPointer(screen.x, screen.y, true);
        } else {
            overlay.setLiveGaze(gaze.valid ? gaze.x : 0.0, gaze.valid ? gaze.y : 0.0,
                                gaze.valid, result.faceFound);
            g_light.setVirtualPointer(0.0, 0.0, false);
        }
        // Show head pose so the user can see when they move their head
        // instead of just their eyes during calibration.
        const HeadPose headPose = lm::estimateHeadPose(result.landmarks);
        overlay.setHeadPose(headPose.yaw, headPose.pitch, headPose.valid);
        if (averageHeadPose != nullptr && headPose.valid) {
            poseSumYaw += headPose.yaw;
            poseSumPitch += headPose.pitch;
            ++poseCount;
        }
        char status[128];
        snprintf(status, sizeof(status),
                 "Samples: %zu | Konfidenz: %.0f%%",
                 samples.size(), result.confidence * 100.0);
        overlay.setStatus(status);
    }
    if (samples.empty()) {
        char status[128];
        snprintf(status, sizeof(status),
                 "Fehlgeschlagen: %d Frames, %d mit Gesicht, 0 gueltige Blicke",
                 framesTotal, framesFaceFound);
        overlay.setStatus(status);
        std::cout << "Kalibrierpunkt fehlgeschlagen: " << status << "\n";
        // Brief pause so the user can read the error before we move on.
        const std::uint64_t errorUntil = nowMs() + 2000;
        while (nowMs() < errorUntil) {
            if (!overlay.pumpMessages()) {
                return false;
            }
            Sleep(50);
        }
        return false;
    }
    averaged.x = std::accumulate(samples.begin(), samples.end(), 0.0,
                                 [](double sum, const GazeSample& s) { return sum + s.x; }) /
                 static_cast<double>(samples.size());
    averaged.y = std::accumulate(samples.begin(), samples.end(), 0.0,
                                 [](double sum, const GazeSample& s) { return sum + s.y; }) /
                 static_cast<double>(samples.size());
    averaged.valid = true;
    if (averageHeadPose != nullptr && poseCount > 0) {
        averageHeadPose->yaw = poseSumYaw / static_cast<double>(poseCount);
        averageHeadPose->pitch = poseSumPitch / static_cast<double>(poseCount);
        averageHeadPose->valid = true;
    }
    return true;
}

// Samples head pose (yaw/pitch) while the user points their head at a
// target. Used for the second calibration round (combined head+eye mode).
// Unlike sampleTarget, the user is instructed to move their HEAD while
// keeping eyes relatively centered.
bool sampleHeadTarget(Camera& camera, Engine& engine, CalibrationOverlay& overlay,
                      const ScreenPoint& target, const std::string& hint,
                      HeadPose& averaged) {
    overlay.setScreenMode(false);  // Head calibration uses raw pose box.
    overlay.showTarget(target, hint);
    // 0.5s pre-mark: the target center lights up bright red before the
    // rotating animation and the measurement start.
    overlay.setTargetPreMark(true);
    overlay.setStatus("Roter Punkt: bitte fixieren - Messung startet gleich...");
    const std::uint64_t settleUntil = nowMs() + 500;
    while (nowMs() < settleUntil) {
        if (!overlay.pumpMessages()) {
            overlay.setTargetPreMark(false);
            return false;
        }
        CameraFrame frame;
        if (camera.read(frame)) {
            npe::win::mirrorHorizontally(frame);
            overlay.setLiveFrame(frame);
            g_light.processFrame(frame);
        }
    }
    overlay.setTargetPreMark(false);
    overlay.setStatus("");

    std::vector<HeadPose> samples;
    const std::uint64_t sampleDurationMs = 3000;
    const std::uint64_t started = nowMs();
    int framesTotal = 0;
    int framesFaceFound = 0;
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
        ++framesTotal;
        npe::win::mirrorHorizontally(frame);
        overlay.setLiveFrame(frame);
        g_light.processFrame(frame);
        const EngineResult result = engine.infer(frame);
        if (!result.faceFound) {
            overlay.setStatus("Kein Gesicht erkannt - bitte in die Kamera schauen");
            overlay.setLiveGaze(0.0, 0.0, false, false);
            g_light.setVirtualPointer(0.0, 0.0, false);
            overlay.setHeadPose(0.0, 0.0, false);
            continue;
        }
        ++framesFaceFound;
        const HeadPose headPose = lm::estimateHeadPose(result.landmarks);
        if (headPose.valid) {
            samples.push_back(headPose);
        }
        // Show live head pose in the overlay's head box.
        overlay.setHeadPose(headPose.yaw, headPose.pitch, headPose.valid);
        // Also show gaze so the user sees if their eyes are wandering.
        const MimicMetrics metrics = computeMimicMetrics(result.landmarks);
        const GazeSample gaze = estimateGaze(result.landmarks, metrics.rightEar, metrics.leftEar,
                                             0.5, 0.001);
        overlay.setLiveGaze(gaze.valid ? gaze.x : 0.0, gaze.valid ? gaze.y : 0.0,
                            gaze.valid, true);
        g_light.setVirtualPointer(0.0, 0.0, false);
        char status[128];
        snprintf(status, sizeof(status),
                 "Samples: %zu | Konfidenz: %.0f%%",
                 samples.size(), result.confidence * 100.0);
        overlay.setStatus(status);
    }
    if (samples.empty()) {
        char status[128];
        snprintf(status, sizeof(status),
                 "Fehlgeschlagen: %d Frames, %d mit Gesicht, 0 gueltige Kopfposen",
                 framesTotal, framesFaceFound);
        overlay.setStatus(status);
        std::cout << "Kopf-Kalibrierpunkt fehlgeschlagen: " << status << "\n";
        const std::uint64_t errorUntil = nowMs() + 2000;
        while (nowMs() < errorUntil) {
            if (!overlay.pumpMessages()) {
                return false;
            }
            Sleep(50);
        }
        return false;
    }
    averaged.yaw = std::accumulate(samples.begin(), samples.end(), 0.0,
                                   [](double sum, const HeadPose& s) { return sum + s.yaw; }) /
                   static_cast<double>(samples.size());
    averaged.pitch = std::accumulate(samples.begin(), samples.end(), 0.0,
                                     [](double sum, const HeadPose& s) { return sum + s.pitch; }) /
                     static_cast<double>(samples.size());
    averaged.valid = true;
    return true;
}

const char* mouseModeToString(MouseMode mode) {
    switch (mode) {
    case MouseMode::Off:     return "off";
    case MouseMode::Eye:     return "eye";
    case MouseMode::Head:    return "head";
    case MouseMode::HeadEye: return "head_eye";
    }
    return "off";
}

const char* mouseModeToDisplay(MouseMode mode) {
    switch (mode) {
    case MouseMode::Off:     return "aus";
    case MouseMode::Eye:     return "nur Augen";
    case MouseMode::Head:    return "nur Kopf";
    case MouseMode::HeadEye: return "Kopf + Augen";
    }
    return "aus";
}

const char* positionModeToString(PositionMode mode) {
    switch (mode) {
    case PositionMode::Absolute:     return "absolute";
    case PositionMode::Relative:     return "relative";
    case PositionMode::Hybrid:       return "hybrid";
    case PositionMode::Differential: return "differential";
    }
    return "absolute";
}

const char* positionModeToDisplay(PositionMode mode) {
    switch (mode) {
    case PositionMode::Absolute:     return "absolut";
    case PositionMode::Relative:     return "relativ";
    case PositionMode::Hybrid:       return "grob+fein";
    case PositionMode::Differential: return "differenzial";
    }
    return "absolut";
}

// Forward declarations for functions defined later in this file.
std::string bindingsToJson(const NpeConfig& config);
const char* lightModeName(npe::LightMode mode);
std::string lightModeToString(npe::LightMode mode);
fs::path profilesDir(const fs::path& configDir);
std::string activeProfileName(const fs::path& configDir);
fs::path profilePath(const fs::path& configDir, const std::string& name);
int runMimicSettings(const AppOptions& options, SetupManager& setup);

int runCalibration(const AppOptions& options, SetupManager& setup) {
    setup.requireRuntime();
    const ModelsConfig models = loadModelsConfig(options.configDir, options);
    NpeConfig config = loadNpeConfig(options.configDir);
    const CalibrationProfile existing = config.calibration;  // copy, not reference
    applyProfile(existing, config.thresholds);

    Camera camera;
    camera.open(models.cameraWidth, models.cameraHeight, models.cameraFps);
    Engine engine(models.engine);
    CalibrationOverlay overlay;
    // Screen light follows the camera brightness during the whole
    // calibration when enabled in the active profile.
    g_light.configure(config.lightEnabled, config.lightMode);
    LightSession lightSession;
    // Live camera preview stays visible during the whole calibration so
    // the user can check head position etc. on every screen.
    overlay.setShowLivePreview(true);
    overlay.setAnchorCross({0.5, 0.5}, false);  // clear stale anchor state

    const std::vector<ScreenPoint> targets = defaultCalibrationTargets(0.05);
    const std::vector<std::string> hints = {
        "Kopf still halten! Nur mit den Augen schauen: Ecke links oben",
        "Kopf still halten! Nur mit den Augen schauen: Ecke rechts oben",
        "Kopf still halten! Nur mit den Augen schauen: Ecke links unten",
        "Kopf still halten! Nur mit den Augen schauen: Ecke rechts unten",
        "Kopf still halten! Nur mit den Augen schauen: Bildzentrum",
    };

    // --- Live preview state ---
    // Filters are recreatable so the smoothing index can be adjusted live
    // with +/- in the settings screen. Index 0-9 maps to smoothingFactor
    // 0.0-1.0, which maps to OneEuroFilter minCutoff 5.0-0.5.
    int smoothingIndex = static_cast<int>(std::round(
        (existing.valid ? existing.smoothingFactor : 0.5) * 9.0));
    smoothingIndex = std::clamp(smoothingIndex, 0, 9);
    std::optional<OneEuroFilter> gazeFilter;
    std::optional<OneEuroFilter> headFilter;

    auto recreateFilters = [&]() {
        const double smoothingFactor = static_cast<double>(smoothingIndex) / 9.0;
        const double cutoff = 5.0 - smoothingFactor * 4.5;
        gazeFilter.emplace(cutoff, 0.03, 1.0);
        headFilter.emplace(cutoff, 0.03, 1.0);
    };
    recreateFilters();

    double virtualMouseX = 0.5;
    double virtualMouseY = 0.5;
    // Reference position for the delta-based position modes (Differenzial,
    // Grob+Fein). Reset whenever the mode changes or no mapped position
    // was available, so no spurious jump occurs.
    double lastMappedX = 0.5;
    double lastMappedY = 0.5;
    bool hasLastMapped = false;
    PositionMode lastPositionMode = config.positionMode;

    // Pump one camera frame and update the overlay's live preview dot.
    // The dot behavior respects config.mouseMode (Eye/Head/HeadEye) and
    // config.positionMode (Absolute/Relative/Differenzial/Grob+Fein), so
    // pressing 1-7 in the settings screen immediately changes the dot
    // behavior.
    // Returns false if the overlay was cancelled.
    auto pumpIdleFrame = [&](const CalibrationProfile* mapping) -> bool {
        if (!overlay.pumpMessages()) {
            return false;
        }
        CameraFrame frame;
        if (!camera.read(frame)) {
            return true;
        }
        npe::win::mirrorHorizontally(frame);
        overlay.setLiveFrame(frame);
        g_light.processFrame(frame);
        const std::uint64_t timestamp = nowMs();
        const EngineResult result = engine.infer(frame);
        if (!result.faceFound) {
            overlay.setLiveGaze(0.0, 0.0, false, false);
            g_light.setVirtualPointer(0.0, 0.0, false);
            overlay.setHeadPose(0.0, 0.0, false);
            hasLastMapped = false;
            return true;
        }
        const MimicMetrics metrics = computeMimicMetrics(result.landmarks);
        const GazeSample gaze = estimateGaze(result.landmarks, metrics.rightEar, metrics.leftEar,
                                             config.thresholds.blinkEarRatio, 0.001);
        const HeadPose headPose = lm::estimateHeadPose(result.landmarks);
        overlay.setHeadPose(headPose.yaw, headPose.pitch, headPose.valid);

        const bool hasMapping = mapping && mapping->valid && mapping->mapping.valid;
        if (!hasMapping) {
            // No calibration: show raw iris offset.
            overlay.setLiveGaze(gaze.valid ? gaze.x : 0.0, gaze.valid ? gaze.y : 0.0,
                                gaze.valid, true);
            g_light.setVirtualPointer(0.0, 0.0, false);
            hasLastMapped = false;
            return true;
        }

        // Filtered eye screen position. The eye mapping is compensated for
        // the current head pose (blend of the per-pose calibrations), so
        // eye-only tracking stays correct when the head is held differently
        // than during calibration.
        ScreenPoint eyeScreen;
        bool hasEyeScreen = false;
        if (gaze.valid) {
            const GazeMapping eyeMapping = mappingForHeadPose(*mapping, headPose);
            const ScreenPoint raw = eyeMapping.map(gaze);
            eyeScreen = gazeFilter->update(raw, static_cast<double>(timestamp) / 1000.0);
            hasEyeScreen = true;
        }

        // Filtered head screen position.
        ScreenPoint headScreen;
        bool hasHeadScreen = false;
        if (mapping->headMapping.valid && headPose.valid) {
            const ScreenPoint raw = mapping->headMapping.map(headPose);
            headScreen = headFilter->update(raw, static_cast<double>(timestamp) / 1000.0);
            hasHeadScreen = true;
        }

        // Compute mapped position based on mouse mode.
        // Neutral reference is always screen center (0.5, 0.5) — this is
        // where the calibration center target was, NOT mapRaw(0,0) which
        // is where zero iris offset lands (a different point entirely).
        double mappedX = 0.0, mappedY = 0.0;
        const double neutralX = 0.5;
        const double neutralY = 0.5;
        bool hasMapped = false;

        if (config.mouseMode == MouseMode::Eye && hasEyeScreen) {
            mappedX = eyeScreen.x;
            mappedY = eyeScreen.y;
            hasMapped = true;
        } else if (config.mouseMode == MouseMode::Head && hasHeadScreen) {
            mappedX = headScreen.x;
            mappedY = headScreen.y;
            hasMapped = true;
        } else if (config.mouseMode == MouseMode::HeadEye && hasHeadScreen) {
            // Combined: eye position + head delta from screen center.
            // Head mapping places the center calibration target at (0.5, 0.5),
            // so headScreen - 0.5 is the head's contribution.
            // Falls back to screen center for eyes when gaze is invalid.
            const double eyeX = hasEyeScreen ? eyeScreen.x : 0.5;
            const double eyeY = hasEyeScreen ? eyeScreen.y : 0.5;
            mappedX = eyeX + (headScreen.x - 0.5);
            mappedY = eyeY + (headScreen.y - 0.5);
            hasMapped = true;
        } else if (hasEyeScreen) {
            // Fallback: head mode selected but no head mapping, or gaze only.
            mappedX = eyeScreen.x;
            mappedY = eyeScreen.y;
            hasMapped = true;
        }

        if (!hasMapped) {
            overlay.setLiveGaze(0.0, 0.0, false, true);
            g_light.setVirtualPointer(0.0, 0.0, false);
            hasLastMapped = false;
            return true;
        }

        mappedX = std::clamp(mappedX, 0.0, 1.0);
        mappedY = std::clamp(mappedY, 0.0, 1.0);

        // Apply position mode to virtual cursor. Delta-based modes reset
        // their reference when the mode changes to avoid a spurious jump.
        if (config.positionMode != lastPositionMode) {
            lastPositionMode = config.positionMode;
            hasLastMapped = false;
        }
        switch (config.positionMode) {
        case PositionMode::Absolute:
            virtualMouseX = mappedX;
            virtualMouseY = mappedY;
            break;
        case PositionMode::Relative: {
            // Velocity control with radial dead zone. Without the dead zone,
            // any constant offset from neutral causes continuous drift until
            // the cursor pins at the screen edge.
            const double deadZone = 0.03;
            const double dx = mappedX - neutralX;
            const double dy = mappedY - neutralY;
            const double dist = std::sqrt(dx * dx + dy * dy);
            if (dist > deadZone) {
                const double sensitivity = 0.08;
                // Scale by how far outside the dead zone we are, so movement
                // starts smoothly at the boundary.
                const double scale = (dist - deadZone) / dist;
                virtualMouseX += dx * scale * sensitivity;
                virtualMouseY += dy * scale * sensitivity;
            }
            break;
        }
        case PositionMode::Differential: {
            // Cursor follows the CHANGE of the mapped position, like a
            // physical mouse: every eye/head movement moves the cursor by
            // the same delta, holding still stops it, and reversing the
            // gaze reverses the cursor immediately (no neutral crossing).
            if (hasLastMapped) {
                virtualMouseX += mappedX - lastMappedX;
                virtualMouseY += mappedY - lastMappedY;
            }
            lastMappedX = mappedX;
            lastMappedY = mappedY;
            hasLastMapped = true;
            break;
        }
        case PositionMode::Hybrid: {
            // Coarse+fine: the gain scales with the SIZE of the gaze
            // movement, not with the gaze position (position-based
            // switching made the screen center unreachable). Small
            // movements move the cursor precisely, large/fast movements
            // move it far. Works everywhere, including the center.
            if (hasLastMapped) {
                const double dx = mappedX - lastMappedX;
                const double dy = mappedY - lastMappedY;
                const double deltaDist = std::sqrt(dx * dx + dy * dy);
                const double fineGain = 1.0;      // precise 1:1 for small moves
                const double coarseGain = 4.0;    // fast travel for large moves
                const double fineBelow = 0.01;    // per-frame delta: pure fine below
                const double coarseAbove = 0.06;  // full coarse above
                const double t = std::clamp((deltaDist - fineBelow) /
                                                (coarseAbove - fineBelow),
                                            0.0, 1.0);
                const double gain = fineGain + (coarseGain - fineGain) * t;
                virtualMouseX += dx * gain;
                virtualMouseY += dy * gain;
            }
            lastMappedX = mappedX;
            lastMappedY = mappedY;
            hasLastMapped = true;
            break;
        }
        }
        virtualMouseX = std::clamp(virtualMouseX, 0.0, 1.0);
        virtualMouseY = std::clamp(virtualMouseY, 0.0, 1.0);
        overlay.setLiveGaze(virtualMouseX, virtualMouseY, true, true);
        // The blue dot (virtual cursor position) acts as the pointer for
        // the screen light's sector cut-out during calibration.
        g_light.setVirtualPointer(virtualMouseX, virtualMouseY, true);
        return true;
    };

    // Build the settings menu text with highlighted active entries.
    auto buildMenuText = [&](bool showRecalibrate) -> std::string {
        auto item = [](const std::string& label, bool active) -> std::string {
            return active ? ">>> " + label + " <<<" : "    " + label;
        };
        std::string menu = "=== Maus-Modus ===\n";
        menu += item("[1] Eye", config.mouseMode == MouseMode::Eye) + "\n";
        menu += item("[2] Head", config.mouseMode == MouseMode::Head) + "\n";
        menu += item("[3] Head+Eye", config.mouseMode == MouseMode::HeadEye) + "\n";
        menu += "=== Positionierung ===\n";
        menu += item("[4] Absolut", config.positionMode == PositionMode::Absolute) + "\n";
        menu += item("[5] Relativ", config.positionMode == PositionMode::Relative) + "\n";
        menu += item("[6] Differenzial", config.positionMode == PositionMode::Differential) + "\n";
        menu += item("[7] Grob+Fein", config.positionMode == PositionMode::Hybrid) + "\n";
        menu += "=== Smoothing ===\n";
        menu += "  [-] schwaecher   [+] staerker\n";
        menu += "  Index: " + std::to_string(smoothingIndex) + "  (0=roh, 9=max)\n";
        menu += "Modi 1-7 waehlen, +/- Smoothing, blauen Punkt beobachten\n";
        if (showRecalibrate) {
            menu += "[N] Neu kalibrieren\n";
        }
        menu += "[S] Speichern + Beenden\n";
        menu += "[0]/[Esc] Zurueck (ohne Speichern)";
        return menu;
    };

    // Settings screen loop. Returns: 0 = save+exit, 1 = recalibrate, 2 = abort.
    auto runSettingsScreen = [&](bool allowRecalibrate,
                                  const CalibrationProfile* mapping) -> int {
        overlay.setScreenMode(true);
        overlay.setShowAllTargets(true);
        overlay.showTarget({0.5, 0.5}, "");
        overlay.setWaitMessage(buildMenuText(allowRecalibrate));
        overlay.setStatus("1-7: Einstellung aendern (Live-Vorschau)");

        bool keyHeld[256] = {};
        while (!overlay.cancelled()) {
            if (!pumpIdleFrame(mapping)) {
                return 2;
            }
            for (int k = '1'; k <= '7'; ++k) {
                const bool down = (GetAsyncKeyState(k) & 0x8000) != 0;
                if (down && !keyHeld[k]) {
                    keyHeld[k] = true;
                    switch (k) {
                    case '1': config.mouseMode = MouseMode::Eye; break;
                    case '2': config.mouseMode = MouseMode::Head; break;
                    case '3': config.mouseMode = MouseMode::HeadEye; break;
                    case '4': config.positionMode = PositionMode::Absolute; break;
                    case '5': config.positionMode = PositionMode::Relative; break;
                    case '6': config.positionMode = PositionMode::Differential; break;
                    case '7': config.positionMode = PositionMode::Hybrid; break;
                    default: break;
                    }
                    overlay.setWaitMessage(buildMenuText(allowRecalibrate));
                    std::cout << "  -> Maus: " << mouseModeToDisplay(config.mouseMode)
                              << " | Pos: " << positionModeToDisplay(config.positionMode) << "\n";
                } else if (!down) {
                    keyHeld[k] = false;
                }
            }
            if (allowRecalibrate) {
                const bool nDown = (GetAsyncKeyState('N') & 0x8000) != 0;
                if (nDown && !keyHeld['N']) {
                    keyHeld['N'] = true;
                    return 1;
                } else if (!nDown) {
                    keyHeld['N'] = false;
                }
            }
            // +/-: adjust smoothing index (0-9).
            const bool plusDown = (GetAsyncKeyState(VK_ADD) & 0x8000) != 0 ||
                                   (GetAsyncKeyState(VK_OEM_PLUS) & 0x8000) != 0;
            const bool minusDown = (GetAsyncKeyState(VK_SUBTRACT) & 0x8000) != 0 ||
                                    (GetAsyncKeyState(VK_OEM_MINUS) & 0x8000) != 0;
            if (plusDown && !keyHeld[VK_ADD]) {
                keyHeld[VK_ADD] = true;
                if (smoothingIndex < 9) {
                    ++smoothingIndex;
                    recreateFilters();
                    overlay.setWaitMessage(buildMenuText(allowRecalibrate));
                    std::cout << "  -> Smoothing-Index: " << smoothingIndex << "\n";
                }
            } else if (!plusDown) {
                keyHeld[VK_ADD] = false;
            }
            if (minusDown && !keyHeld[VK_SUBTRACT]) {
                keyHeld[VK_SUBTRACT] = true;
                if (smoothingIndex > 0) {
                    --smoothingIndex;
                    recreateFilters();
                    overlay.setWaitMessage(buildMenuText(allowRecalibrate));
                    std::cout << "  -> Smoothing-Index: " << smoothingIndex << "\n";
                }
            } else if (!minusDown) {
                keyHeld[VK_SUBTRACT] = false;
            }
            const bool sDown = (GetAsyncKeyState('S') & 0x8000) != 0;
            if (sDown && !keyHeld['S']) {
                keyHeld['S'] = true;
                return 0;
            } else if (!sDown) {
                keyHeld['S'] = false;
            }
            const bool zeroDown = (GetAsyncKeyState('0') & 0x8000) != 0;
            if (zeroDown && !keyHeld['0']) {
                keyHeld['0'] = true;
                return 2;  // Back without saving.
            } else if (!zeroDown) {
                keyHeld['0'] = false;
            }
            // Esc: back without saving (same as 0). Polled globally so it
            // works even when the overlay window does not have focus.
            const bool escDown = (GetAsyncKeyState(VK_ESCAPE) & 0x8000) != 0;
            if (escDown && !keyHeld[VK_ESCAPE]) {
                keyHeld[VK_ESCAPE] = true;
                return 2;
            } else if (!escDown) {
                keyHeld[VK_ESCAPE] = false;
            }
            Sleep(5);
        }
        return 2;
    };

    // === Main flow ===
    const bool hasExisting = existing.valid && existing.mapping.valid;

    // When a valid calibration already exists, show the settings screen
    // directly — no need to re-calibrate unless the user chooses N.
    if (hasExisting) {
        std::cout << "Bestehende Kalibrierung geladen. Einstellungen pruefen.\n";
        std::cout << "  Kopfposen-Mappings fuer die Kompensation: "
                  << existing.poseMappings.size() << "\n";
        std::cout << "  [1-7] Einstellung aendern (Live-Vorschau)\n";
        std::cout << "  [N] Neu kalibrieren  [S] Speichern  [Esc] Abbrechen\n";
        const int action = runSettingsScreen(true, &existing);
        overlay.hide();
        if (action == 0) {
            // Save settings only; calibration is unchanged.
            config.calibration.smoothingFactor = static_cast<double>(smoothingIndex) / 9.0;
            const std::string profileName = activeProfileName(options.configDir);
            fs::create_directories(profilesDir(options.configDir));
            writeTextFile(profilePath(options.configDir, profileName), bindingsToJson(config));
            std::cout << "Einstellungen gespeichert in Profil '" << profileName << "'.\n";
            return 0;
        }
        if (action == 2) {
            std::cout << "Abgebrochen.\n";
            return 1;
        }
        // action == 1: re-calibrate. Fall through to calibration rounds.
        std::cout << "Neu-Kalibrierung gestartet.\n";
    }

    // --- Pre-start screen (only when no prior calibration exists) ---
    if (!hasExisting) {
        overlay.setScreenMode(false);
        overlay.setShowAllTargets(true);
        overlay.setWaitMessage("S druecken zum Starten");
        overlay.showTarget({0.5, 0.5}, "");
        overlay.setStatus("Noch keine Kalibrierung - blauer Punkt zeigt Iris-Offset");

        std::cout << "Kalibrierung bereit. Druecke S zum Starten (Esc bricht ab).\n";

        bool keyHeld[256] = {};
        bool startPressed = false;
        while (!startPressed && !overlay.cancelled()) {
            if (!pumpIdleFrame(nullptr)) {
                break;
            }
            const bool sDown = (GetAsyncKeyState('S') & 0x8000) != 0;
            if (sDown && !keyHeld['S']) {
                keyHeld['S'] = true;
                startPressed = true;
            } else if (!sDown) {
                keyHeld['S'] = false;
            }
            Sleep(5);
        }
        if (!startPressed || overlay.cancelled()) {
            overlay.hide();
            std::cout << "Kalibrierung abgebrochen.\n";
            return 1;
        }
    }

    // --- Main calibration loop: 5 targets, one at a time ---
    overlay.setShowAllTargets(false);
    overlay.setWaitMessage("");
    overlay.setStatus("");
    // The center cross stays visible (orange) as the head anchor for
    // round 1: the head should remain directed at the image center.
    overlay.setAnchorCross({0.5, 0.5}, true);

    std::vector<CalibrationPoint> points;
    CalibrationAccumulator accumulator;
    // Average head pose during round 1: the anchor pose of the base eye
    // mapping for the runtime head-pose compensation.
    double round1Yaw = 0.0;
    double round1Pitch = 0.0;
    int round1PoseCount = 0;
    for (std::size_t i = 0; i < targets.size(); ++i) {
        GazeSample averaged;
        HeadPose targetPose;
        std::cout << "Kalibrierpunkt " << (i + 1) << "/" << targets.size() << ": " << hints[i]
                  << "\n";
        // Retry up to 2 times if sampling fails (e.g. face not detected).
        bool sampled = false;
        for (int attempt = 0; attempt < 3 && !sampled; ++attempt) {
            if (attempt > 0) {
                std::cout << "  Versuch " << (attempt + 1) << "...\n";
            }
            sampled = sampleTarget(camera, engine, overlay, targets[i], hints[i],
                                   config.thresholds, averaged, accumulator, existing,
                                   &targetPose);
            if (!sampled && overlay.cancelled()) {
                overlay.hide();
                std::cout << "Kalibrierung abgebrochen.\n";
                return 1;
            }
        }
        if (!sampled) {
            overlay.hide();
            std::cout << "Kalibrierpunkt " << (i + 1)
                      << " nach 3 Versuchen fehlgeschlagen. Abbruch.\n";
            return 1;
        }
        if (targetPose.valid) {
            round1Yaw += targetPose.yaw;
            round1Pitch += targetPose.pitch;
            ++round1PoseCount;
        }
        points.push_back({targets[i], averaged});
    }

    const CalibrationResult result = fitCalibration(points);
    if (!result.success) {
        overlay.hide();
        std::cout << "Kalibrierung fehlgeschlagen: Blickpunkte liegen zu dicht beieinander.\n";
        return 1;
    }
    std::cout << "Kalibrierungsfehler Auge (normalisiert, 0..1 Bildschirm):\n";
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
    // Preserve existing smoothing factor and head mapping if re-calibrating.
    profile.smoothingFactor = existing.valid ? existing.smoothingFactor : 0.5;
    profile.headMapping = existing.headMapping;  // keep old head mapping for now
    if (profile.baselineEar <= 1e-6 || profile.neutralMouthWidth <= 1e-6) {
        overlay.hide();
        std::cout << "Kalibrierung fehlgeschlagen: Baselines konnten nicht bestimmt werden.\n";
        return 1;
    }
    profile.valid = true;

    // Anchor the base eye mapping at the head pose it was calibrated with.
    if (round1PoseCount > 0) {
        PoseCalibration anchor;
        anchor.headPose.yaw = round1Yaw / static_cast<double>(round1PoseCount);
        anchor.headPose.pitch = round1Pitch / static_cast<double>(round1PoseCount);
        anchor.headPose.valid = true;
        anchor.mapping = result.mapping;
        profile.poseMappings.push_back(anchor);
    }

    // --- Intermediate rounds: eye calibration at 4 diagonal head poses ---
    // For each diagonal cross (30% from the center) the user aligns their
    // HEAD to the cross, then repeats the 5-point eye calibration with the
    // head held still. The per-pose eye mappings let the runtime compensate
    // head pose changes in eye-only tracking. Esc skips the remaining
    // intermediate rounds (like round 2).
    const std::vector<ScreenPoint> poseTargets = headPoseCalibrationTargets(0.30);
    bool poseRoundsSkipped = false;
    for (std::size_t p = 0; p < poseTargets.size() && !poseRoundsSkipped; ++p) {
        // The diagonal cross of this round stays visible (orange) as the
        // head anchor during alignment AND the eye sampling below.
        overlay.setAnchorCross(poseTargets[p], true);
        // Alignment screen: the user moves their head onto the cross.
        overlay.setShowAllTargets(false);
        overlay.setScreenMode(false);
        overlay.setWaitMessage("Zwischenrunde " + std::to_string(p + 1) +
                               "/4: Kopf auf das Kreuz ausrichten, dann S");
        overlay.showTarget(poseTargets[p],
                           "Nur mit dem KOPF auf das Kreuz zeigen, dann S druecken");
        overlay.setStatus("Esc ueberspringt die Zwischenrunden.");
        std::cout << "\n=== Zwischenrunde " << (p + 1) << "/4 ===\n";
        std::cout << "Kopf auf das Kreuz ausrichten (nur Kopf bewegen), dann S. "
                  << "Esc ueberspringt die Zwischenrunden.\n";

        bool alignStart = false;
        bool alignSkip = false;
        {
            bool keyHeld[256] = {};
            while (!alignStart && !alignSkip && !overlay.cancelled()) {
                if (!pumpIdleFrame(nullptr)) {
                    break;
                }
                const bool sDown = (GetAsyncKeyState('S') & 0x8000) != 0;
                if (sDown && !keyHeld['S']) {
                    keyHeld['S'] = true;
                    alignStart = true;
                } else if (!sDown) {
                    keyHeld['S'] = false;
                }
                const bool escDown = (GetAsyncKeyState(VK_ESCAPE) & 0x8000) != 0;
                if (escDown && !keyHeld[VK_ESCAPE]) {
                    keyHeld[VK_ESCAPE] = true;
                    alignSkip = true;
                } else if (!escDown) {
                    keyHeld[VK_ESCAPE] = false;
                }
                Sleep(5);
            }
        }
        if (alignSkip) {
            poseRoundsSkipped = true;
            std::cout << "Zwischenrunden uebersprungen.\n";
            break;
        }
        if (overlay.cancelled() || !alignStart) {
            overlay.hide();
            std::cout << "Kalibrierung abgebrochen.\n";
            return 1;
        }

        // Eye calibration at this head pose: the 5 known targets with the
        // head held still on the cross.
        overlay.setWaitMessage("");
        overlay.setStatus("");
        std::vector<CalibrationPoint> posePoints;
        CalibrationAccumulator poseAccumulator;  // throwaway: baselines stay from round 1
        double poseYaw = 0.0;
        double posePitch = 0.0;
        int poseCount = 0;
        bool poseFailed = false;
        for (std::size_t i = 0; i < targets.size(); ++i) {
            GazeSample averaged;
            HeadPose targetPose;
            std::cout << "  Punkt " << (i + 1) << "/" << targets.size() << ": " << hints[i]
                      << "\n";
            bool sampled = false;
            for (int attempt = 0; attempt < 3 && !sampled; ++attempt) {
                sampled = sampleTarget(camera, engine, overlay, targets[i], hints[i],
                                       config.thresholds, averaged, poseAccumulator, existing,
                                       &targetPose);
                if (!sampled && overlay.cancelled()) {
                    break;
                }
            }
            if (overlay.cancelled()) {
                // Esc during sampling: skip the remaining intermediate rounds.
                poseRoundsSkipped = true;
                break;
            }
            if (!sampled) {
                poseFailed = true;
                break;
            }
            if (targetPose.valid) {
                poseYaw += targetPose.yaw;
                posePitch += targetPose.pitch;
                ++poseCount;
            }
            posePoints.push_back({targets[i], averaged});
        }
        if (poseRoundsSkipped) {
            std::cout << "Zwischenrunden uebersprungen.\n";
            break;
        }
        if (poseFailed) {
            std::cout << "  Zwischenrunde " << (p + 1) << " fehlgeschlagen, uebersprungen.\n";
            continue;
        }
        const CalibrationResult poseResult = fitCalibration(posePoints);
        if (!poseResult.success || poseCount == 0) {
            std::cout << "  Zwischenrunde " << (p + 1)
                      << " ohne gueltiges Mapping, uebersprungen.\n";
            continue;
        }
        PoseCalibration poseCal;
        poseCal.headPose.yaw = poseYaw / static_cast<double>(poseCount);
        poseCal.headPose.pitch = posePitch / static_cast<double>(poseCount);
        poseCal.headPose.valid = true;
        poseCal.mapping = poseResult.mapping;
        profile.poseMappings.push_back(poseCal);
        std::cout << "  Mapping fuer Kopfpose (yaw " << poseCal.headPose.yaw << ", pitch "
                  << poseCal.headPose.pitch << ") gespeichert, mittlerer Fehler "
                  << poseResult.meanError << ".\n";
    }
    // No persistent head cross during round 2 (the head moves to the targets).
    overlay.setAnchorCross({0.5, 0.5}, false);

    // --- Head calibration round: user moves HEAD (not just eyes) to targets ---
    const std::vector<std::string> headHints = {
        "Nur mit dem KOPF zeigen (Augen ruhig): Ecke links oben",
        "Nur mit dem KOPF zeigen (Augen ruhig): Ecke rechts oben",
        "Nur mit dem KOPF zeigen (Augen ruhig): Ecke links unten",
        "Nur mit dem KOPF zeigen (Augen ruhig): Ecke rechts unten",
        "Nur mit dem KOPF zeigen (Augen ruhig): Bildzentrum",
    };

    overlay.setShowAllTargets(true);
    overlay.setScreenMode(false);
    overlay.setWaitMessage("Runde 2: Kopf-Kalibrierung - S druecken");
    overlay.showTarget({0.5, 0.5}, "");
    overlay.setStatus("Nun den Kopf bewegen, nicht nur die Augen. S startet Runde 2, "
                      "Esc ueberspringt.");

    std::cout << "\n=== Runde 2: Kopf-Kalibrierung ===\n";
    std::cout << "Nun mit dem Kopf auf die Ziele zeigen (Augen dabei ruhig halten).\n";
    std::cout << "S = starten, Esc = ueberspringen (nur Augen-Kalibrierung speichern).\n";

    bool headStartPressed = false;
    bool headSkipped = false;
    {
        bool keyHeld[256] = {};
        while (!headStartPressed && !headSkipped && !overlay.cancelled()) {
            if (!pumpIdleFrame(nullptr)) {
                break;
            }
            const bool sDown = (GetAsyncKeyState('S') & 0x8000) != 0;
            if (sDown && !keyHeld['S']) {
                keyHeld['S'] = true;
                headStartPressed = true;
            } else if (!sDown) {
                keyHeld['S'] = false;
            }
            const bool escDown = (GetAsyncKeyState(VK_ESCAPE) & 0x8000) != 0;
            if (escDown && !keyHeld[VK_ESCAPE]) {
                keyHeld[VK_ESCAPE] = true;
                headSkipped = true;
            } else if (!escDown) {
                keyHeld[VK_ESCAPE] = false;
            }
            Sleep(5);
        }
    }

    if (overlay.cancelled()) {
        overlay.hide();
        std::cout << "Kalibrierung abgebrochen.\n";
        return 1;
    }

    if (!headSkipped && headStartPressed) {
        overlay.setShowAllTargets(false);
        overlay.setWaitMessage("");
        overlay.setStatus("");

        std::vector<HeadCalibrationPoint> headPoints;
        for (std::size_t i = 0; i < targets.size(); ++i) {
            HeadPose averagedHead;
            std::cout << "Kopf-Kalibrierpunkt " << (i + 1) << "/" << targets.size()
                      << ": " << headHints[i] << "\n";
            bool sampled = false;
            for (int attempt = 0; attempt < 3 && !sampled; ++attempt) {
                if (attempt > 0) {
                    std::cout << "  Versuch " << (attempt + 1) << "...\n";
                }
                sampled = sampleHeadTarget(camera, engine, overlay, targets[i], headHints[i],
                                           averagedHead);
                if (!sampled && overlay.cancelled()) {
                    overlay.hide();
                    std::cout << "Kalibrierung abgebrochen.\n";
                    return 1;
                }
            }
            if (!sampled) {
                std::cout << "Kopf-Kalibrierpunkt " << (i + 1)
                          << " fehlgeschlagen. Kopf-Kalibrierung uebersprungen.\n";
                break;
            }
            headPoints.push_back({targets[i], averagedHead});
        }

        if (headPoints.size() >= 3) {
            const CalibrationResult headResult = fitHeadCalibration(headPoints);
            if (headResult.success) {
                profile.headMapping = headResult.mapping;
                std::cout << "Kopf-Kalibrierungsfehler (normalisiert):\n";
                for (std::size_t i = 0; i < headResult.residualErrors.size(); ++i) {
                    std::cout << "  Punkt " << (i + 1) << ": "
                              << headResult.residualErrors[i] << "\n";
                }
                std::cout << "  Mittel: " << headResult.meanError
                          << ", Maximum: " << headResult.maxError << "\n";
            } else {
                std::cout << "Kopf-Kalibrierung fehlgeschlagen (Punkte zu dicht beieinander). "
                          << "Nur Augen-Kalibrierung wird gespeichert.\n";
            }
        } else {
            std::cout << "Zu wenige Kopf-Kalibrierpunkte. Nur Augen-Kalibrierung wird "
                      << "gespeichert.\n";
        }
    } else {
        std::cout << "Kopf-Kalibrierung uebersprungen.\n";
    }

    // Update config so the preview and save use the new calibration.
    config.calibration = profile;

    // --- Post-calibration settings screen ---
    std::cout << "\nKalibrierung abgeschlossen. Einstellungen pruefen.\n";
    std::cout << "  Fehler Auge: " << result.meanError << " (max " << result.maxError << ")\n";
    const int action = runSettingsScreen(false, &profile);
    overlay.hide();

    if (action == 2 || overlay.cancelled()) {
        std::cout << "Kalibrierung abgebrochen (Ergebnisse werden nicht gespeichert).\n";
        return 1;
    }

    // Save everything: calibration + settings.
    profile.smoothingFactor = static_cast<double>(smoothingIndex) / 9.0;
    config.calibration = profile;
    const std::string profileName = activeProfileName(options.configDir);
    fs::create_directories(profilesDir(options.configDir));
    writeTextFile(profilePath(options.configDir, profileName), bindingsToJson(config));
    std::cout << "Kalibrierung gespeichert in Profil '" << profileName << "'.\n";
    std::cout << "  Open-Eye-EAR-Basis: " << profile.baselineEar << "\n";
    std::cout << "  Neutrale Mundbreite: " << profile.neutralMouthWidth << "\n";
    std::cout << "  Smoothing: " << profile.smoothingFactor
              << " (Index " << smoothingIndex << ")\n";
    std::cout << "  Maus-Modus: " << mouseModeToDisplay(config.mouseMode) << "\n";
    std::cout << "  Positionierung: " << positionModeToDisplay(config.positionMode) << "\n";
    return 0;
}

bool stopRequested() {
    return (GetAsyncKeyState(VK_ESCAPE) & 0x8000) != 0 ||
           (GetAsyncKeyState('Q') & 0x8000) != 0;
}

// Crops a centered region of the frame for digital zoom. zoom=1.0 keeps
// the full frame; zoom=2.0 keeps the center half (width and height).
// All downstream processing uses normalized coordinates, so cropping is
// safe for gaze, mimic and head-pose metrics.
void applyDigitalZoom(CameraFrame& frame, double zoom) {
    if (zoom <= 1.001 || frame.width <= 0 || frame.height <= 0) {
        return;
    }
    const int newWidth = std::max(64, static_cast<int>(frame.width / zoom));
    const int newHeight = std::max(64, static_cast<int>(frame.height / zoom));
    const int offsetX = (frame.width - newWidth) / 2;
    const int offsetY = (frame.height - newHeight) / 2;
    std::vector<std::uint8_t> cropped(static_cast<std::size_t>(newWidth) * newHeight * 3);
    for (int y = 0; y < newHeight; ++y) {
        std::memcpy(&cropped[static_cast<std::size_t>(y) * newWidth * 3],
                    &frame.bgr[(static_cast<std::size_t>(y + offsetY) * frame.width + offsetX) * 3],
                    static_cast<std::size_t>(newWidth) * 3);
    }
    frame.bgr = std::move(cropped);
    frame.width = newWidth;
    frame.height = newHeight;
}

// Mimic settings screen: live camera preview with adjustable gesture
// smoothing. Index 0-9 maps to FSM activateMs (50ms .. 500ms): higher
// index = gesture must be held longer before it triggers. Adjusted with
// +/- keys, saved with S, exit with 0.
int runMimicSettings(const AppOptions& options, SetupManager& setup) {
    setup.requireRuntime();
    const ModelsConfig models = loadModelsConfig(options.configDir, options);
    NpeConfig config = loadNpeConfig(options.configDir);

    Camera camera;
    camera.open(models.cameraWidth, models.cameraHeight, models.cameraFps);
    Engine engine(models.engine);
    g_light.configure(config.lightEnabled, config.lightMode);
    LightSession lightSession;

    npe::win::TrackingPreview preview;
    preview.setZoomLevel(config.zoomLevel);

    int index = std::clamp(config.mimicSmoothingIndex, 0, 9);
    bool keyHeld[256] = {};
    bool saveRequested = false;
    bool exitRequested = false;

    std::cout << "\n=== Mimik-Einstellungen ===\n";
    std::cout << "  [-] schwaecher  [+] staerker  (Index 0-9)\n";
    std::cout << "  [S] Speichern   [0]/[Esc] Verlassen (ohne Speichern)\n";
    std::cout << "  Hoeherer Index = Geste muss laenger gehalten werden.\n\n";

    std::uint64_t frames = 0;
    std::uint64_t statusAt = nowMs();

    while (!exitRequested && !saveRequested) {
        // Pump preview window messages.
        if (!preview.pumpMessages()) {
            break;
        }

        // +/-: adjust mimic smoothing index.
        const bool plusDown = (GetAsyncKeyState(VK_ADD) & 0x8000) != 0 ||
                               (GetAsyncKeyState(VK_OEM_PLUS) & 0x8000) != 0;
        const bool minusDown = (GetAsyncKeyState(VK_SUBTRACT) & 0x8000) != 0 ||
                                (GetAsyncKeyState(VK_OEM_MINUS) & 0x8000) != 0;
        if (plusDown && !keyHeld[VK_ADD]) {
            keyHeld[VK_ADD] = true;
            if (index < 9) {
                ++index;
                std::cout << "  Index: " << index
                          << "  (activateMs: " << (50 + index * 50) << "ms)\n";
            }
        } else if (!plusDown) {
            keyHeld[VK_ADD] = false;
        }
        if (minusDown && !keyHeld[VK_SUBTRACT]) {
            keyHeld[VK_SUBTRACT] = true;
            if (index > 0) {
                --index;
                std::cout << "  Index: " << index
                          << "  (activateMs: " << (50 + index * 50) << "ms)\n";
            }
        } else if (!minusDown) {
            keyHeld[VK_SUBTRACT] = false;
        }

        // S: save. 0: exit without saving.
        const bool sDown = (GetAsyncKeyState('S') & 0x8000) != 0;
        if (sDown && !keyHeld['S']) {
            keyHeld['S'] = true;
            saveRequested = true;
        } else if (!sDown) {
            keyHeld['S'] = false;
        }
        const bool zeroDown = (GetAsyncKeyState('0') & 0x8000) != 0;
        if (zeroDown && !keyHeld['0']) {
            keyHeld['0'] = true;
            exitRequested = true;
        } else if (!zeroDown) {
            keyHeld['0'] = false;
        }
        // Esc: leave without saving (same as 0). Polled globally so it
        // works even when the preview window does not have focus.
        const bool escDown = (GetAsyncKeyState(VK_ESCAPE) & 0x8000) != 0;
        if (escDown && !keyHeld[VK_ESCAPE]) {
            keyHeld[VK_ESCAPE] = true;
            exitRequested = true;
        } else if (!escDown) {
            keyHeld[VK_ESCAPE] = false;
        }

        // Read frame and run inference.
        CameraFrame frame;
        if (!camera.read(frame)) {
            Sleep(1);
            continue;
        }
        npe::win::mirrorHorizontally(frame);
        g_light.processFrame(frame);
        applyDigitalZoom(frame, config.zoomLevel);
        const std::uint64_t timestamp = nowMs();
        const EngineResult result = engine.infer(frame);

        MimicMetrics metrics;
        GestureStates states;
        if (result.faceFound) {
            metrics = computeMimicMetrics(result.landmarks);
            states = detectGestures(metrics, config.thresholds);
        }

        // Apply current index to FSM timing so the user can feel the effect.
        GestureTiming timing = config.timing;
        timing.activateMs = static_cast<std::uint32_t>(50 + index * 50);
        timing.releaseMs = timing.activateMs * 2;
        GestureStateMachine fsm(timing);

        // Update preview.
        npe::win::PreviewState state;
        state.frame = std::move(frame);
        state.engine = result;
        state.metrics = metrics;
        state.gestures = states;
        state.zoomLevel = config.zoomLevel;
        state.actionsEnabled = false;
        preview.update(std::move(state));

        // Print active gestures periodically so the user sees what triggers.
        ++frames;
        if (timestamp - statusAt >= 500) {
            statusAt = timestamp;
            frames = 0;
            std::cout << "\r  Index " << index << " | ";
            bool any = false;
            auto show = [&](bool active, const char* name) {
                if (active) { std::cout << name << " "; any = true; }
            };
            show(states.blinkRight, "blinkR");
            show(states.blinkLeft, "blinkL");
            show(states.blinkBoth, "blinkBoth");
            show(states.mouthOpen, "mouth");
            show(states.smile, "smile");
            show(states.eyebrowsUp, "brows");
            show(states.shock, "shock");
            if (!any) {
                std::cout << "(keine Geste)";
            }
            std::cout << "          " << std::flush;
        }

        Sleep(5);
    }

    std::cout << "\n";

    if (saveRequested) {
        config.mimicSmoothingIndex = index;
        const std::string profileName = activeProfileName(options.configDir);
        fs::create_directories(profilesDir(options.configDir));
        writeTextFile(profilePath(options.configDir, profileName), bindingsToJson(config));
        std::cout << "Mimik-Smoothing (Index " << index << ") gespeichert in Profil '"
                  << profileName << "'.\n";
        return 0;
    }

    std::cout << "Ohne Speichern verlassen.\n";
    return 0;
}

int runLoop(const AppOptions& options, SetupManager& setup, bool previewEnabled,
            bool actionsEnabled) {
    setup.requireRuntime();
    const ModelsConfig models = loadModelsConfig(options.configDir, options);
    NpeConfig config = loadNpeConfig(options.configDir);
    if (actionsEnabled) {
        validateBindingKeys(config);
    }
    const CalibrationProfile& profile = config.calibration;
    if (actionsEnabled && !profile.valid) {
        std::cout << "Keine gueltige Kalibrierung gefunden. Bitte zuerst kalibrieren.\n";
        return 1;
    }
    if (profile.valid) {
        applyProfile(profile, config.thresholds);
    }

    Camera camera;
    camera.open(models.cameraWidth, models.cameraHeight, models.cameraFps);
    Engine engine(models.engine);
    g_light.configure(config.lightEnabled, config.lightMode);
    LightSession lightSession;
    std::cout << "Landmark-Modell laeuft auf: " << engine.landmarkDevice() << "\n";
    if (!models.engine.faceDetection.empty()) {
        std::cout << "Detektor-Modell laeuft auf: " << engine.detectorDevice() << "\n";
    }
    std::cout << "Loop laeuft. Esc oder Q beendet. Aktionen: "
              << (actionsEnabled ? "an" : "aus") << ", Maus-Modus: "
              << (actionsEnabled ? mouseModeToDisplay(config.mouseMode) : "aus")
              << " (" << positionModeToDisplay(config.positionMode) << ")\n";

    std::optional<npe::win::TrackingPreview> preview;
    if (previewEnabled) {
        preview.emplace();
        preview->setZoomLevel(config.zoomLevel);
    }
    double currentZoom = config.zoomLevel;
    // Apply per-profile mimic smoothing index to FSM timing.
    // Index 0-9 maps to activateMs 50-500ms.
    GestureTiming effectiveTiming = config.timing;
    effectiveTiming.activateMs = static_cast<std::uint32_t>(50 + config.mimicSmoothingIndex * 50);
    effectiveTiming.releaseMs = effectiveTiming.activateMs * 2;
    GestureStateMachine fsm(effectiveTiming);
    DwellConfirm dwell(config.timing);
    // Map smoothingFactor [0..1] to OneEuroFilter minCutoff.
    // Higher smoothing = lower cutoff frequency = smoother but more lag.
    const double filterCutoff = 5.0 - profile.smoothingFactor * 4.5;
    OneEuroFilter gazeFilter(filterCutoff, 0.03, 1.0);
    OneEuroFilter headFilter(filterCutoff, 0.03, 1.0);

    // Virtual cursor position for relative/hybrid positioning modes.
    // Synced from the real cursor on startup.
    double virtualMouseX = 0.5;
    double virtualMouseY = 0.5;
    // Reference position for the delta-based position modes (Differenzial,
    // Grob+Fein). Reset whenever no mapped position was available, so no
    // spurious jump occurs across gaps (blinks, face lost).
    double lastMappedX = 0.5;
    double lastMappedY = 0.5;
    bool hasLastMapped = false;
    {
        POINT cursorPos{};
        if (GetCursorPos(&cursorPos)) {
            const int screenW = GetSystemMetrics(SM_CXSCREEN);
            const int screenH = GetSystemMetrics(SM_CYSCREEN);
            if (screenW > 0 && screenH > 0) {
                virtualMouseX = static_cast<double>(cursorPos.x) / screenW;
                virtualMouseY = static_cast<double>(cursorPos.y) / screenH;
            }
        }
    }

    std::uint64_t frames = 0;
    std::uint64_t statusAt = nowMs();
    double currentFps = 0.0;
    bool zoomPlusHeld = false;
    bool zoomMinusHeld = false;
    while (!stopRequested()) {
        // Zoom keys: poll globally so they work regardless of window focus.
        // Edge detection: only trigger on key press, not hold.
        if (previewEnabled) {
            const bool plusDown = (GetAsyncKeyState(VK_ADD) & 0x8000) != 0 ||
                                  (GetAsyncKeyState(VK_OEM_PLUS) & 0x8000) != 0;
            const bool minusDown = (GetAsyncKeyState(VK_SUBTRACT) & 0x8000) != 0 ||
                                   (GetAsyncKeyState(VK_OEM_MINUS) & 0x8000) != 0;
            if (plusDown && !zoomPlusHeld) {
                currentZoom = std::clamp(currentZoom + 0.25, 1.0, 4.0);
                if (preview) preview->setZoomLevel(currentZoom);
                std::cout << "Zoom: " << currentZoom << "x\n";
            }
            if (minusDown && !zoomMinusHeld) {
                currentZoom = std::clamp(currentZoom - 0.25, 1.0, 4.0);
                if (preview) preview->setZoomLevel(currentZoom);
                std::cout << "Zoom: " << currentZoom << "x\n";
            }
            zoomPlusHeld = plusDown;
            zoomMinusHeld = minusDown;
        }
        if (preview && !preview->pumpMessages()) {
            break;
        }
        CameraFrame frame;
        if (!camera.read(frame)) {
            Sleep(1);
            continue;
        }
        npe::win::mirrorHorizontally(frame);
        g_light.processFrame(frame);
        applyDigitalZoom(frame, currentZoom);
        const std::uint64_t timestamp = nowMs();
        const EngineResult result = engine.infer(frame);
        MimicMetrics metrics;
        GestureStates states;
        GazeSample gaze;
        HeadPose headPose;
        ScreenPoint filtered;
        bool hasScreen = false;

        if (result.faceFound) {
            metrics = computeMimicMetrics(result.landmarks);
            states = detectGestures(metrics, config.thresholds);

            // Head pose direction: 8 sectors from landmark-based yaw/pitch.
            headPose = lm::estimateHeadPose(result.landmarks);
            if (headPose.valid) {
                const int headSector = directionSector(
                    headPose.yaw, headPose.pitch,
                    config.thresholds.headDirectionThreshold);
                applyDirectionSector(states, headSector, false);
            }

            gaze = estimateGaze(result.landmarks, metrics.rightEar, metrics.leftEar,
                                config.thresholds.blinkEarRatio, config.thresholds.baselineEar);
        } else if (actionsEnabled) {
            dwell.reset();
        }

        if (gaze.valid && profile.valid) {
            // Head-pose-compensated eye mapping (blend of the per-pose
            // calibrations, falls back to the base mapping for old profiles).
            const GazeMapping eyeMapping = mappingForHeadPose(profile, headPose);
            const ScreenPoint raw = eyeMapping.map(gaze);
            filtered = gazeFilter.update(raw, static_cast<double>(timestamp) / 1000.0);
            hasScreen = true;

            // Gaze direction: 8 sectors from the calibrated screen position.
            const int gazeSector = directionSector(
                filtered.x - 0.5, filtered.y - 0.5,
                config.thresholds.gazeDirectionThreshold);
            applyDirectionSector(states, gazeSector, true);
        } else if (actionsEnabled && result.faceFound) {
            dwell.update({}, false, false, timestamp);
        }

        // Mouse positioning: independent of gaze validity so head-only mode
        // works even during blinks. Computes a mapped target position from
        // the active mouse mode, then applies the position mode.
        if (actionsEnabled && config.mouseMode != MouseMode::Off && result.faceFound) {
            // Filtered head screen position (smoothing fix: head was unfiltered).
            ScreenPoint headFiltered;
            bool hasHeadScreen = false;
            if (profile.hasHeadMapping() && headPose.valid) {
                const ScreenPoint headRaw = profile.headMapping.map(headPose);
                headFiltered = headFilter.update(headRaw,
                                                  static_cast<double>(timestamp) / 1000.0);
                hasHeadScreen = true;
            }

            // Compute mapped target position. Neutral reference is always
            // screen center (0.5, 0.5) — where the calibration center target
            // was, NOT mapRaw(0,0) which is where zero iris offset lands.
            double mappedX = 0.0, mappedY = 0.0;
            const double neutralX = 0.5;
            const double neutralY = 0.5;
            bool hasMapped = false;

            if (config.mouseMode == MouseMode::Eye && hasScreen) {
                mappedX = filtered.x;
                mappedY = filtered.y;
                hasMapped = true;
            } else if (config.mouseMode == MouseMode::Head && hasHeadScreen) {
                mappedX = headFiltered.x;
                mappedY = headFiltered.y;
                hasMapped = true;
            } else if (config.mouseMode == MouseMode::HeadEye && hasHeadScreen) {
                // Combined: eye position + head delta from screen center.
                // Head mapping places the center calibration target at
                // (0.5, 0.5), so headFiltered - 0.5 is the head contribution.
                // Falls back to screen center for eyes when gaze is invalid.
                const double eyeX = hasScreen ? filtered.x : 0.5;
                const double eyeY = hasScreen ? filtered.y : 0.5;
                mappedX = eyeX + (headFiltered.x - 0.5);
                mappedY = eyeY + (headFiltered.y - 0.5);
                hasMapped = true;
            }

            if (hasMapped) {
                mappedX = std::clamp(mappedX, 0.0, 1.0);
                mappedY = std::clamp(mappedY, 0.0, 1.0);

                switch (config.positionMode) {
                case PositionMode::Absolute:
                    virtualMouseX = mappedX;
                    virtualMouseY = mappedY;
                    break;
                case PositionMode::Relative: {
                    // Velocity control with radial dead zone to prevent drift.
                    const double deadZone = 0.03;
                    const double dx = mappedX - neutralX;
                    const double dy = mappedY - neutralY;
                    const double dist = std::sqrt(dx * dx + dy * dy);
                    if (dist > deadZone) {
                        const double sensitivity = 0.08;
                        const double scale = (dist - deadZone) / dist;
                        virtualMouseX += dx * scale * sensitivity;
                        virtualMouseY += dy * scale * sensitivity;
                    }
                    break;
                }
                case PositionMode::Differential: {
                    // Cursor follows the CHANGE of the mapped position,
                    // like a physical mouse: every eye/head movement moves
                    // the cursor by the same delta, holding still stops
                    // it, reversing the gaze reverses it immediately.
                    if (hasLastMapped) {
                        virtualMouseX += mappedX - lastMappedX;
                        virtualMouseY += mappedY - lastMappedY;
                    }
                    lastMappedX = mappedX;
                    lastMappedY = mappedY;
                    hasLastMapped = true;
                    break;
                }
                case PositionMode::Hybrid: {
                    // Coarse+fine: the gain scales with the SIZE of the
                    // gaze movement, not with the gaze position
                    // (position-based switching made the screen center
                    // unreachable). Small movements are precise, large/fast
                    // movements travel far. Works everywhere, even center.
                    if (hasLastMapped) {
                        const double dx = mappedX - lastMappedX;
                        const double dy = mappedY - lastMappedY;
                        const double deltaDist = std::sqrt(dx * dx + dy * dy);
                        const double fineGain = 1.0;      // precise 1:1 small moves
                        const double coarseGain = 4.0;    // fast travel large moves
                        const double fineBelow = 0.01;    // per-frame delta threshold
                        const double coarseAbove = 0.06;  // full coarse above this
                        const double t = std::clamp((deltaDist - fineBelow) /
                                                        (coarseAbove - fineBelow),
                                                    0.0, 1.0);
                        const double gain = fineGain + (coarseGain - fineGain) * t;
                        virtualMouseX += dx * gain;
                        virtualMouseY += dy * gain;
                    }
                    lastMappedX = mappedX;
                    lastMappedY = mappedY;
                    hasLastMapped = true;
                    break;
                }
                }
                virtualMouseX = std::clamp(virtualMouseX, 0.0, 1.0);
                virtualMouseY = std::clamp(virtualMouseY, 0.0, 1.0);
                npe::win::moveMouseTo(virtualMouseX, virtualMouseY);
            } else {
                // No mapped position this frame (e.g. blink in eye mode):
                // delta-based modes must not integrate across the gap.
                hasLastMapped = false;
            }
            // Dwell-to-click is intentionally not wired up: blink
            // gestures are bound directly to mouse buttons via the
            // active profile, which would conflict with dwell confirm.
        } else {
            // Positioning block skipped (face lost, mouse off, preview
            // only): reset the delta reference so reacquiring does not
            // produce a spurious jump.
            hasLastMapped = false;
        }

        // FSM update after all state detection (mimic + head + gaze dirs).
        // Gestures that conflict with the active mouse mode are skipped:
        // their bindings stay in the profile but do not fire.
        if (actionsEnabled && result.faceFound) {
            for (const GestureEvent& event : fsm.update(states, timestamp)) {
                if (isGestureDisabledByMouseMode(event.gesture, config.mouseMode)) {
                    continue;
                }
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
            state.zoomLevel = currentZoom;
            preview->update(std::move(state));
            if (!preview->pumpMessages()) {
                break;
            }
        }
    }
    // Persist zoom level globally (gestures.json) if it changed.
    if (previewEnabled && currentZoom != config.zoomLevel) {
        config.zoomLevel = currentZoom;
        saveGlobalZoomLevel(options.configDir, currentZoom);
        std::cout << "Zoom " << currentZoom << "x global gespeichert.\n";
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
                     "  [0]/[Esc] Zurueck\n"
                     "> " << std::flush;
        char key = 0;
        if (!readConsoleKey(key)) {
            return;  // Esc/EOF: zurueck zum Hauptmenue
        }
        try {
            switch (key) {
            case '1':
                setup.installSetupBundle();
                break;
            case '2':
                setup.install("openvino-runtime-archive");
                break;
            case '3':
                setup.installModels();
                break;
            case '4':
                setup.install("vc-redist-x64");
                break;
            case '5':
                setup.install("intel-npu-driver");
                break;
            case '6':
                setup.install("intel-graphics-driver");
                break;
            case '7':
                setup.openUpdate();
                break;
            case '0':
            case 'q':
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

std::string formatAction(const Action& action) {
    if (!action.enabled || action.type == ActionType::None) {
        return "(frei)";
    }
    switch (action.type) {
    case ActionType::KeyTap: {
        std::string result;
        for (std::size_t i = 0; i < action.keys.size(); ++i) {
            if (i > 0) result += "+";
            result += action.keys[i];
        }
        return result;
    }
    case ActionType::MouseClick:
        return "Mausklick " + action.button;
    case ActionType::MouseMoveZone:
        return "Maus zu Zone";
    default:
        return "(frei)";
    }
}

std::string actionToJson(const Action& action, const char* fieldName) {
    if (action.type == ActionType::None) {
        return "";
    }
    std::ostringstream json;
    json << ",\n      \"" << fieldName << "\": { ";
    switch (action.type) {
    case ActionType::KeyTap:
        json << "\"type\": \"key_tap\", \"keys\": [";
        for (std::size_t k = 0; k < action.keys.size(); ++k) {
            if (k > 0) json << ", ";
            json << "\"" << action.keys[k] << "\"";
        }
        json << "]";
        break;
    case ActionType::MouseClick:
        json << "\"type\": \"mouse_click\", \"button\": \"" << action.button << "\"";
        break;
    case ActionType::MouseMoveZone:
        json << "\"type\": \"mouse_move_zone\", \"zone\": { \"x\": " << action.zone.x
             << ", \"y\": " << action.zone.y << " }";
        break;
    default:
        break;
    }
    json << " }";
    return json.str();
}

std::string bindingsToJson(const NpeConfig& config) {
    std::ostringstream json;
    json << "{\n  \"schemaVersion\": 1,\n";
    json << "  \"runtime\": { \"mouseMode\": \"" << mouseModeToString(config.mouseMode)
         << "\", \"positionMode\": \"" << positionModeToString(config.positionMode)
         << "\", \"mimicSmoothing\": " << config.mimicSmoothingIndex
         << ", \"lightEnabled\": " << (config.lightEnabled ? "true" : "false")
         << ", \"lightMode\": \"" << lightModeToString(config.lightMode) << "\" },\n";
    // Calibration data is part of the profile.
    if (config.calibration.valid) {
        json << "  \"calibration\": {\n";
        json << "    \"mapping\": { \"coefficients\": [";
        for (std::size_t i = 0; i < 6; ++i) {
            if (i > 0) json << ", ";
            json << config.calibration.mapping.coefficients[i];
        }
        json << "] },\n";
        if (config.calibration.headMapping.valid) {
            json << "    \"headMapping\": { \"coefficients\": [";
            for (std::size_t i = 0; i < 6; ++i) {
                if (i > 0) json << ", ";
                json << config.calibration.headMapping.coefficients[i];
            }
            json << "] },\n";
        }
        if (!config.calibration.poseMappings.empty()) {
            json << "    \"poseMappings\": [\n";
            for (std::size_t p = 0; p < config.calibration.poseMappings.size(); ++p) {
                const PoseCalibration& poseCal = config.calibration.poseMappings[p];
                json << "      { \"headPose\": { \"yaw\": " << poseCal.headPose.yaw
                     << ", \"pitch\": " << poseCal.headPose.pitch << " }, \"coefficients\": [";
                for (std::size_t i = 0; i < 6; ++i) {
                    if (i > 0) json << ", ";
                    json << poseCal.mapping.coefficients[i];
                }
                json << " ] }";
                json << (p + 1 < config.calibration.poseMappings.size() ? ",\n" : "\n");
            }
            json << "    ],\n";
        }
        json << "    \"baselineEar\": " << config.calibration.baselineEar << ",\n";
        json << "    \"neutralMouthWidth\": " << config.calibration.neutralMouthWidth << ",\n";
        json << "    \"smoothingFactor\": " << config.calibration.smoothingFactor << "\n";
        json << "  },\n";
    }
    json << "  \"bindings\": [\n";
    bool first = true;
    for (const GestureBinding& binding : config.bindings) {
        if (binding.onActivate.type == ActionType::None &&
            binding.onDeactivate.type == ActionType::None) {
            continue;
        }
        if (!first) json << ",\n";
        first = false;
        json << "    {\n      \"gesture\": \"" << gestureName(binding.gesture) << "\"";
        json << actionToJson(binding.onActivate, "on_activate");
        json << actionToJson(binding.onDeactivate, "on_deactivate");
        json << "\n    }";
    }
    json << "\n  ]\n}\n";
    return json.str();
}

void runDirectionMenu(const AppOptions& options) {
    std::string activeProfile = activeProfileName(options.configDir);
    NpeConfig config = loadNpeConfig(options.configDir);
    bool dirty = false;

    // Helper: read a line, return false on Esc/EOF (treated as back/abort).
    auto readLine = [](std::string& out) -> bool {
        return readConsoleLine(out);
    };

    // Helper: pick from a numbered list. Returns index (0-based) or -1.
    // Short lists (<= 9 items) are answered with a single keypress;
    // longer lists keep number + Enter entry. Esc aborts either way.
    auto pickFromList = [&](const std::vector<std::string>& items,
                            const std::string& title) -> int {
        std::cout << "\n" << title << "\n";
        for (std::size_t i = 0; i < items.size(); ++i) {
            std::cout << "  [" << (i + 1) << "] " << items[i] << "\n";
        }
        std::cout << "  [0]/[Esc] Abbrechen\n> " << std::flush;
        if (items.size() <= 9) {
            char key = 0;
            if (!readConsoleKey(key) || key == '0' || key < '1' || key > '9') {
                return -1;
            }
            const int index = key - '1';
            return index < static_cast<int>(items.size()) ? index : -1;
        }
        std::string choice;
        if (!readLine(choice) || choice.empty() || choice == "0") {
            return -1;
        }
        int index = 0;
        try {
            index = std::stoi(choice);
        } catch (...) {
            return -1;
        }
        if (index < 1 || index > static_cast<int>(items.size())) {
            return -1;
        }
        return index - 1;
    };

    for (;;) {
        std::cout << "\n=== Profile und Belegungen ===\n";
        std::cout << "  Profil: " << activeProfile << (dirty ? " * (ungespeichert)" : "") << "\n";
        std::cout << "  Maus-Modus: " << mouseModeToDisplay(config.mouseMode)
                  << " (" << positionModeToDisplay(config.positionMode) << ")\n";
        std::cout << "  Smoothing: "
                  << (config.calibration.valid
                          ? std::to_string(config.calibration.smoothingFactor).substr(0, 4)
                          : "n/a")
                  << " | Zoom: " << config.zoomLevel << "x (global)\n";
        std::cout << "\n"
                     "  [1] Profil wechseln\n"
                     "  [2] Neues Profil anlegen\n"
                     "  [3] Profil loeschen\n"
                     "  [4] Maus-Modus (aus/Augen/Kopf/Kopf+Augen)\n"
                     "  [5] Belegung aendern\n"
                     "  [6] Belegungen anzeigen\n"
                     "  [7] Speichern\n"
                     "  [8] Kalibrierungswerte bearbeiten\n"
                     "  [9] Kalibrierung auf anderes Profil uebertragen\n"
                     "  [0]/[Esc] Zurueck\n"
                     "> " << std::flush;
        char key = 0;
        if (!readConsoleKey(key)) {
            key = '0';  // Esc/EOF wie "Zurueck" behandeln
        }

        if (key == '0' || key == 'q') {
            if (dirty) {
                std::cout << "Ungespeicherte Aenderungen verworfen.\n";
            }
            return;
        }

        if (key == '1') {
            // --- Profil wechseln ---
            const std::vector<std::string> profiles = listProfiles(options.configDir);
            std::vector<std::string> display;
            for (const std::string& p : profiles) {
                display.push_back(p + (p == activeProfile ? "  (aktiv)" : ""));
            }
            const int idx = pickFromList(display, "Profil waehlen:");
            if (idx < 0) continue;
            const std::string& name = profiles[static_cast<std::size_t>(idx)];
            if (dirty) {
                std::cout << "Ungespeicherte Aenderungen verworfen.\n";
            }
            setActiveProfile(options.configDir, name);
            activeProfile = name;
            config = loadNpeConfig(options.configDir);
            dirty = false;
            std::cout << "Profil gewechselt zu: " << name << "\n";
            continue;
        }

        if (key == '2') {
            // --- Neues Profil anlegen ---
            std::cout << "Name des neuen Profils: " << std::flush;
            std::string name;
            if (!readLine(name) || name.empty()) continue;
            if (fs::is_regular_file(profilePath(options.configDir, name))) {
                std::cout << "Profil existiert bereits: " << name << "\n";
                continue;
            }
            fs::create_directories(profilesDir(options.configDir));
            writeTextFile(profilePath(options.configDir, name), bindingsToJson(config));
            std::cout << "Profil '" << name << "' angelegt (Kopie von '" << activeProfile << "').\n";
            continue;
        }

        if (key == '3') {
            // --- Profil loeschen ---
            std::vector<std::string> profiles = listProfiles(options.configDir);
            std::vector<std::string> deletable;
            std::vector<std::string> deletableDisplay;
            for (const std::string& p : profiles) {
                if (p != "default") {
                    deletable.push_back(p);
                    deletableDisplay.push_back(p);
                }
            }
            if (deletable.empty()) {
                std::cout << "Keine loeschbaren Profile (default ist geschuetzt).\n";
                continue;
            }
            const int idx = pickFromList(deletableDisplay, "Profil loeschen:");
            if (idx < 0) continue;
            const std::string& name = deletable[static_cast<std::size_t>(idx)];
            std::cout << "Wirklich '" << name << "' loeschen? (j/n): " << std::flush;
            char confirmKey = 0;
            if (!readConsoleKey(confirmKey) || confirmKey != 'j') {
                std::cout << "Abgebrochen.\n";
                continue;
            }
            fs::remove(profilePath(options.configDir, name));
            std::cout << "Profil '" << name << "' geloescht.\n";
            if (name == activeProfile) {
                setActiveProfile(options.configDir, "default");
                activeProfile = "default";
                config = loadNpeConfig(options.configDir);
                dirty = false;
                std::cout << "Zurueck zu Profil 'default'.\n";
            }
            continue;
        }

        if (key == '4') {
            // --- Maus-Modus + Positionierungsmodus waehlen ---
            std::cout << "\nMaus-Modus (aktuell: " << mouseModeToDisplay(config.mouseMode)
                      << "):\n"
                         "  [1] Aus\n"
                         "  [2] Nur Augen\n"
                         "  [3] Nur Kopf\n"
                         "  [4] Kopf + Augen";
            if (!config.calibration.hasHeadMapping()) {
                std::cout << "  (keine Kopf-Kalibrierung vorhanden!)";
            }
            std::cout << "\n> " << std::flush;
            char modeKey = 0;
            if (!readConsoleKey(modeKey)) continue;
            if (modeKey == '1') {
                config.mouseMode = MouseMode::Off;
            } else if (modeKey == '2') {
                config.mouseMode = MouseMode::Eye;
            } else if (modeKey == '3') {
                if (!config.calibration.hasHeadMapping()) {
                    std::cout << "Warnung: Keine Kopf-Kalibrierung in diesem Profil. "
                              << "Bitte zuerst kalibrieren (Runde 2).\n";
                }
                config.mouseMode = MouseMode::Head;
            } else if (modeKey == '4') {
                if (!config.calibration.hasHeadMapping()) {
                    std::cout << "Warnung: Keine Kopf-Kalibrierung in diesem Profil. "
                              << "Bitte zuerst kalibrieren (Runde 2).\n";
                }
                config.mouseMode = MouseMode::HeadEye;
            } else {
                continue;
            }

            // Position mode submenu (only relevant when mouse is active).
            if (config.mouseMode != MouseMode::Off) {
                std::cout << "Positionierung (aktuell: "
                          << positionModeToDisplay(config.positionMode) << "):\n"
                             "  [1] Absolut (Cursor springt zur Blickposition)\n"
                             "  [2] Relativ (Tempo aus Abstand zur Mitte)\n"
                             "  [3] Differenzial (jede Blickaenderung bewegt den Cursor mit)\n"
                             "  [4] Grob+Fein (Verstaerkung nach Bewegungsgroesse)\n"
                             "  [Esc] Unveraendert\n> " << std::flush;
                char posKey = 0;
                if (readConsoleKey(posKey)) {
                    if (posKey == '1') {
                        config.positionMode = PositionMode::Absolute;
                    } else if (posKey == '2') {
                        config.positionMode = PositionMode::Relative;
                    } else if (posKey == '3') {
                        config.positionMode = PositionMode::Differential;
                    } else if (posKey == '4') {
                        config.positionMode = PositionMode::Hybrid;
                    }
                }
            }

            std::cout << "Maus-Modus: " << mouseModeToDisplay(config.mouseMode)
                      << " (" << positionModeToDisplay(config.positionMode) << ")\n";
            dirty = true;
            continue;
        }

        if (key == '5') {
            // --- Belegung aendern ---
            // Build numbered gesture list grouped by category.
            std::vector<Gesture> gestures;
            std::vector<std::string> display;
            auto addGroup = [&](const char* title, Gesture first, Gesture last) {
                display.push_back("-- " + std::string(title) + " --");
                gestures.push_back(Gesture::None);  // placeholder for header
                for (int i = static_cast<int>(first); i <= static_cast<int>(last); ++i) {
                    const Gesture g = static_cast<Gesture>(i);
                    const Action* action = config.findAction(g, GesturePhase::Activated);
                    std::string entry = std::string("   ") + gestureName(g) + " = " +
                                        (action ? formatAction(*action) : "(frei)");
                    if (isGestureDisabledByMouseMode(g, config.mouseMode)) {
                        entry += "  (disabled)";
                    }
                    display.push_back(entry);
                    gestures.push_back(g);
                }
            };
            addGroup("Mimik", Gesture::BlinkRight, Gesture::Shock);
            addGroup("Blickrichtungen", Gesture::GazeNorth, Gesture::GazeNorthWest);
            addGroup("Kopfdrehungen", Gesture::HeadNorth, Gesture::HeadNorthWest);

            // Show list with numbers only for actual gestures.
            std::cout << "\nGeste waehlen:\n";
            int num = 0;
            std::vector<int> gestureNumbers;  // maps display line to gesture index
            for (std::size_t i = 0; i < display.size(); ++i) {
                if (gestures[i] == Gesture::None) {
                    std::cout << display[i] << "\n";
                } else {
                    ++num;
                    std::cout << "  [" << num << "]" << display[i].substr(3) << "\n";
                    gestureNumbers.push_back(static_cast<int>(i));
                }
            }
            std::cout << "  [0]/[Esc] Abbrechen\n> " << std::flush;
            std::string choice;
            if (!readLine(choice) || choice.empty() || choice == "0") continue;
            int pick = 0;
            try {
                pick = std::stoi(choice);
            } catch (...) {
                continue;
            }
            if (pick < 1 || pick > num) continue;
            const Gesture gesture = gestures[static_cast<std::size_t>(gestureNumbers[pick - 1])];

            // Action type submenu.
            std::cout << "\nAktion fuer '" << gestureName(gesture) << "':\n"
                         "  [1] Taste/Hotkey (z.B. CTRL + LEFT)\n"
                         "  [2] Mausklick (links/rechts/mittel)\n"
                         "  [3] Belegung entfernen\n"
                         "  [0]/[Esc] Abbrechen\n> " << std::flush;
            char actionKey = 0;
            if (!readConsoleKey(actionKey) || actionKey == '0') continue;

            auto it = std::find_if(config.bindings.begin(), config.bindings.end(),
                                   [&](const GestureBinding& b) { return b.gesture == gesture; });
            if (it == config.bindings.end()) {
                config.bindings.push_back({gesture, {}, {}});
                it = config.bindings.end() - 1;
            }

            if (actionKey == '1') {
                std::cout << "Tasten (durch Leerzeichen getrennt, z.B. 'CTRL LEFT'): "
                          << std::flush;
                std::string keysLine;
                if (!readLine(keysLine) || keysLine.empty()) continue;
                Action action;
                action.type = ActionType::KeyTap;
                std::istringstream keyStream(keysLine);
                std::string keyName;
                while (keyStream >> keyName) {
                    action.keys.push_back(keyName);
                }
                it->onActivate = action;
                std::cout << gestureName(gesture) << " -> " << formatAction(action) << "\n";
                dirty = true;
            } else if (actionKey == '2') {
                std::cout << "Mausklick:\n"
                             "  [1] Links\n"
                             "  [2] Rechts\n"
                             "  [3] Mittel\n> " << std::flush;
                char buttonKey = 0;
                if (!readConsoleKey(buttonKey)) continue;
                std::string button;
                if (buttonKey == '1') button = "left";
                else if (buttonKey == '2') button = "right";
                else if (buttonKey == '3') button = "middle";
                else continue;
                Action action;
                action.type = ActionType::MouseClick;
                action.button = button;
                it->onActivate = action;
                std::cout << gestureName(gesture) << " -> " << formatAction(action) << "\n";
                dirty = true;
            } else if (actionKey == '3') {
                it->onActivate = {};
                std::cout << gestureName(gesture) << " -> (frei)\n";
                dirty = true;
            }
            continue;
        }

        if (key == '6') {
            // --- Belegungen anzeigen ---
            auto printBinding = [&](Gesture g) {
                const Action* action = config.findAction(g, GesturePhase::Activated);
                std::cout << "  " << gestureName(g) << " = "
                          << (action ? formatAction(*action) : "(frei)");
                if (isGestureDisabledByMouseMode(g, config.mouseMode)) {
                    std::cout << "  (disabled)";
                }
                std::cout << "\n";
            };
            std::cout << "\nMimik-Gesten:\n";
            for (int i = static_cast<int>(Gesture::BlinkRight);
                 i <= static_cast<int>(Gesture::Shock); ++i) {
                printBinding(static_cast<Gesture>(i));
            }
            std::cout << "Blickrichtungen:\n";
            for (int i = static_cast<int>(Gesture::GazeNorth);
                 i <= static_cast<int>(Gesture::GazeNorthWest); ++i) {
                printBinding(static_cast<Gesture>(i));
            }
            std::cout << "Kopfdrehungen:\n";
            for (int i = static_cast<int>(Gesture::HeadNorth);
                 i <= static_cast<int>(Gesture::HeadNorthWest); ++i) {
                printBinding(static_cast<Gesture>(i));
            }
            std::cout << "\nBeliebige Taste fuer Weiter..." << std::flush;
            char dummy = 0;
            readConsoleKey(dummy);
            continue;
        }

        if (key == '7') {
            // --- Speichern ---
            fs::create_directories(profilesDir(options.configDir));
            writeTextFile(profilePath(options.configDir, activeProfile),
                          bindingsToJson(config));
            std::cout << "Gespeichert: "
                      << profilePath(options.configDir, activeProfile).string() << "\n";
            dirty = false;
            continue;
        }

        if (key == '8') {
            // --- Kalibrierungswerte bearbeiten ---
            if (!config.calibration.valid) {
                std::cout << "Keine Kalibrierung fuer dieses Profil. Bitte zuerst kalibrieren.\n";
                continue;
            }
            for (;;) {
                std::cout << "\n=== Kalibrierungswerte: " << activeProfile << " ===\n";
                std::cout << "  [1] baselineEar:        " << config.calibration.baselineEar << "\n";
                std::cout << "  [2] neutralMouthWidth:  " << config.calibration.neutralMouthWidth << "\n";
                std::cout << "  [3] smoothingFactor:    " << config.calibration.smoothingFactor << "\n";
                std::cout << "  Augen-Mapping-Koeffizienten:\n";
                for (int i = 0; i < 6; ++i) {
                    std::cout << "  [" << (4 + i) << "] eyeCoeff[" << i << "]:      "
                              << config.calibration.mapping.coefficients[i] << "\n";
                }
                if (config.calibration.headMapping.valid) {
                    std::cout << "  Kopf-Mapping-Koeffizienten:\n";
                    for (int i = 0; i < 6; ++i) {
                        std::cout << "  [" << (10 + i) << "] headCoeff[" << i << "]:     "
                                  << config.calibration.headMapping.coefficients[i] << "\n";
                    }
                } else {
                    std::cout << "  (keine Kopf-Kalibrierung vorhanden)\n";
                }
                std::cout << "  [0]/[Esc] Zurueck\n> " << std::flush;
                std::string choice;
                if (!readLine(choice) || choice.empty() || choice == "0") break;

                int field = 0;
                try {
                    field = std::stoi(choice);
                } catch (...) {
                    continue;
                }
                const int maxField = config.calibration.headMapping.valid ? 15 : 9;
                if (field < 1 || field > maxField) continue;

                const char* names[] = {"baselineEar", "neutralMouthWidth", "smoothingFactor",
                                       "eyeCoeff[0]", "eyeCoeff[1]", "eyeCoeff[2]",
                                       "eyeCoeff[3]", "eyeCoeff[4]", "eyeCoeff[5]",
                                       "headCoeff[0]", "headCoeff[1]", "headCoeff[2]",
                                       "headCoeff[3]", "headCoeff[4]", "headCoeff[5]"};
                double current = 0.0;
                if (field == 1) current = config.calibration.baselineEar;
                else if (field == 2) current = config.calibration.neutralMouthWidth;
                else if (field == 3) current = config.calibration.smoothingFactor;
                else if (field <= 9) current = config.calibration.mapping.coefficients[field - 4];
                else current = config.calibration.headMapping.coefficients[field - 10];

                std::cout << names[field - 1] << " (aktuell: " << current << "): " << std::flush;
                std::string input;
                if (!readLine(input) || input.empty()) continue;
                double value = 0.0;
                try {
                    value = std::stod(input);
                } catch (...) {
                    std::cout << "Ungueltiger Wert.\n";
                    continue;
                }

                if (field == 1) config.calibration.baselineEar = value;
                else if (field == 2) config.calibration.neutralMouthWidth = value;
                else if (field == 3) config.calibration.smoothingFactor = std::clamp(value, 0.0, 1.0);
                else if (field <= 9) config.calibration.mapping.coefficients[field - 4] = value;
                else config.calibration.headMapping.coefficients[field - 10] = value;

                fs::create_directories(profilesDir(options.configDir));
                writeTextFile(profilePath(options.configDir, activeProfile),
                              bindingsToJson(config));
                std::cout << "Gespeichert.\n";
            }
            continue;
        }

        if (key == '9') {
            // --- Kalibrierung auf anderes Profil uebertragen ---
            if (!config.calibration.valid) {
                std::cout << "Keine gueltige Kalibrierung zum Uebertragen.\n";
                continue;
            }
            std::vector<std::string> profiles = listProfiles(options.configDir);
            std::vector<std::string> targets;
            std::vector<std::string> targetDisplay;
            for (const std::string& p : profiles) {
                if (p != activeProfile) {
                    targets.push_back(p);
                    targetDisplay.push_back(p);
                }
            }
            if (targets.empty()) {
                std::cout << "Keine anderen Profile vorhanden.\n";
                continue;
            }
            const int idx = pickFromList(targetDisplay, "Zielprofil waehlen:");
            if (idx < 0) continue;
            const std::string& targetName = targets[static_cast<std::size_t>(idx)];

            // Load target profile, copy calibration + zoom, save.
            NpeConfig targetConfig = parseGesturesConfig(
                readTextFile(options.configDir / "gestures.json"));
            const fs::path targetPath = profilePath(options.configDir, targetName);
            if (fs::is_regular_file(targetPath)) {
                parseHotkeysConfig(readTextFile(targetPath), targetConfig);
            }
            targetConfig.calibration = config.calibration;
            writeTextFile(targetPath, bindingsToJson(targetConfig));
            std::cout << "Kalibrierung auf '" << targetName << "' uebertragen.\n";
            continue;
        }

        std::cout << "Unbekannte Auswahl.\n";
    }
}

// Persisted screen light state (runtime settings of the active profile),
// shown in the main menu. "Dynamik" additionally adapts the display
// brightness (gamma ramp) to the measured darkness; "Statisch" only shows
// the edge strip.
bool g_lightEnabled = false;
npe::LightMode g_lightMode = npe::LightMode::Statisch;

const char* lightModeName(npe::LightMode mode) {
    return mode == npe::LightMode::Dynamik ? "Dynamik" : "Statisch";
}

std::string lightModeToString(npe::LightMode mode) {
    return mode == npe::LightMode::Dynamik ? "dynamik" : "statisch";
}

// Writes the current config (including the light state) into the active
// profile, so the light state survives app restarts.
void persistLightState(const AppOptions& options, const NpeConfig& config) {
    const std::string profileName = activeProfileName(options.configDir);
    fs::create_directories(profilesDir(options.configDir));
    writeTextFile(profilePath(options.configDir, profileName), bindingsToJson(config));
}

// Screen light mode: adjustment screen for the automatic screen light.
// The camera image brightness is measured every frame; strip width and
// intensity scale automatically with the measured darkness (the darker the
// image, the wider and brighter the strip; when the image is bright enough
// the strip disappears). Strip sectors closer than 3cm to the mouse position
// are switched off. In "Dynamik" mode the display brightness additionally
// follows the measured darkness via the gamma ramp (restored on exit).
// The light state (on/off + mode) is persisted in the active profile, so it
// survives app restarts; when enabled, the light auto-activates in ALL camera
// modes (preview, calibration, mimic settings, tracking) via the file-static
// LightController. Keys: M = Modus wechseln (Statisch/Dynamik),
// A = Licht an/aus (sofort ins Profil gespeichert), 0/Esc = Zurueck.
// No OpenVINO inference is needed, so the light works even without models.
int runLightMode(const AppOptions& options, SetupManager& setup) {
    (void)setup;
    const ModelsConfig models = loadModelsConfig(options.configDir, options);
    NpeConfig config = loadNpeConfig(options.configDir);
    Camera camera;
    camera.open(models.cameraWidth, models.cameraHeight, models.cameraFps);

    g_light.configure(config.lightEnabled, config.lightMode);
    g_lightEnabled = config.lightEnabled;
    g_lightMode = config.lightMode;
    LightSession lightSession;

    std::cout << "\n=== Bildschirmlicht (" << lightModeName(g_lightMode) << "): "
              << (g_lightEnabled ? "an" : "aus") << " ===\n";
    std::cout << "Heller Randstreifen als Kameralicht: Breite und Intensitaet folgen\n";
    std::cout << "automatisch der gemessenen Bildhelligkeit. Sektoren naeher als 3cm\n";
    std::cout << "an der Mausposition werden abgeschaltet.\n";
    std::cout << "M = Modus wechseln (Statisch/Dynamik)\n";
    std::cout << "A = Licht an/aus (wird sofort im aktiven Profil gespeichert)\n";
    std::cout << "0/Esc = Zurueck zum Menue\n";
    std::cout << "Dynamik zusaetzlich: Bildschirmhelligkeit folgt der Dunkelheit.\n";
    std::cout << "Bei 'an' laeuft das Licht automatisch in allen Kamera-Modi mit.\n\n";

    bool keyHeld[256] = {};
    bool running = true;
    std::uint64_t statusAt = 0;
    while (running) {
        // Pump the whole thread message queue every iteration so the
        // console window keeps repainting even when the light is off.
        {
            MSG message{};
            while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
                if (message.message == WM_QUIT) {
                    running = false;
                    break;
                }
                TranslateMessage(&message);
                DispatchMessageW(&message);
            }
        }
        if (!running) {
            break;
        }
        if (keyTapped('M', keyHeld['M'])) {
            g_lightMode = g_lightMode == npe::LightMode::Statisch ? npe::LightMode::Dynamik
                                                                 : npe::LightMode::Statisch;
            config.lightMode = g_lightMode;
            g_light.configure(config.lightEnabled, config.lightMode);
            if (g_lightMode == npe::LightMode::Statisch) {
                npe::win::restoreScreenGamma();
                g_light.lastGammaStep = -1;
            }
            persistLightState(options, config);
            std::cout << "\nModus: " << lightModeName(g_lightMode) << " (gespeichert)\n";
        }
        if (keyTapped('A', keyHeld['A'])) {
            config.lightEnabled = !config.lightEnabled;
            g_lightEnabled = config.lightEnabled;
            g_light.configure(config.lightEnabled, config.lightMode);
            if (config.lightEnabled) {
                g_light.beginSession();
            } else {
                g_light.endSession();
            }
            persistLightState(options, config);
            std::cout << "\nLicht: " << (config.lightEnabled ? "an" : "aus")
                      << " (gespeichert)\n";
        }
        // Console input fallback (non-blocking, only when the console has
        // focus): 0 and Esc also arrive here, so leaving works regardless
        // of which window has keyboard focus.
        while (_kbhit()) {
            const int ch = _getch();
            if (ch == '0' || ch == 27) {
                running = false;
            }
        }
        // 0 (main row or numpad) and Esc: back to the main menu. The light
        // switches off here (LightSession destructor) and switches itself
        // on again in every camera mode while the persisted state is "an".
        if (keyTapped('0', keyHeld['0']) || keyTapped(VK_NUMPAD0, keyHeld[VK_NUMPAD0]) ||
            keyTapped(VK_ESCAPE, keyHeld[VK_ESCAPE])) {
            running = false;
        }

        CameraFrame frame;
        if (!camera.read(frame)) {
            Sleep(5);
            continue;
        }
        g_light.processFrame(frame);
        const double brightness = npe::win::measureFrameBrightness(frame);

        const std::uint64_t now = nowMs();
        if (now - statusAt >= 500) {
            statusAt = now;
            std::cout << "\r  [" << lightModeName(g_lightMode) << "] "
                      << (g_lightEnabled ? "an" : "aus")
                      << "  Helligkeit " << static_cast<int>(brightness * 100.0) << "%"
                      << (g_lightEnabled
                              ? "  ->  Streifen " + std::to_string(g_light.lastStrip) + "px"
                              : "")
                      << "   " << std::flush;
        }
        Sleep(5);
    }
    std::cout << "\nZurueck zum Menue. Licht: "
              << (g_lightEnabled ? "an (laeuft in allen Kamera-Modi mit)" : "aus") << "\n";
    return 0;
}

void runMenu(const AppOptions& options, SetupManager& setup) {
    for (;;) {
        // Refresh the persisted light state from the active profile so the
        // menu always shows the state of the currently active profile.
        try {
            const NpeConfig config = loadNpeConfig(options.configDir);
            g_lightEnabled = config.lightEnabled;
            g_lightMode = config.lightMode;
        } catch (const std::exception&) {
            // No config yet: defaults (light off) apply.
        }
        std::cout << "\nNPUeyes Menue\n"
                     "  [E] Enabler und Setup\n"
                     "  [P] Profile und Belegungen\n"
                     "  [L] Bildschirmlicht ("
                  << lightModeName(g_lightMode) << "): "
                  << (g_lightEnabled ? "an" : "aus") << "\n"
                     "  [Z] Zoom / Preview (ohne Aktionen)\n"
                     "  [C] Kalibrierung (5 Punkte)\n"
                     "  [M] Mimik-Einstellungen\n"
                     "  [S] Steuerung starten\n"
                     "  [T] Steuerung mit Live-Vorschau\n"
                     "  [I] Info (Systemcheck)\n"
                     "  [Q]/[Esc]/[0] Beenden\n"
                     "  (ein Tastendruck genuegt, kein Enter noetig)\n"
                     "> " << std::flush;
        // Discard keys pressed while a mode was running: modes poll
        // GetAsyncKeyState and never consume console input, so e.g. the
        // 's' used to save the calibration would otherwise leak into the
        // menu selection and directly start the steering loop.
        while (_kbhit()) {
            (void)_getch();
        }
        char key = 0;
        if (!readConsoleKey(key)) {
            return;  // Esc/EOF: Programm beenden
        }
        try {
            switch (key) {
            case 'e':
                runEnablerMenu(setup);
                break;
            case 'p':
                runDirectionMenu(options);
                break;
            case 'c':
                runCalibration(options, setup);
                break;
            case 'm':
                runMimicSettings(options, setup);
                break;
            case 'z':
                runLoop(options, setup, true, false);
                break;
            case 's':
                runLoop(options, setup, false, true);
                break;
            case 't':
                runLoop(options, setup, true, true);
                break;
            case 'i':
                runCheck(options, setup);
                break;
            case 'l':
                runLightMode(options, setup);
                break;
            case 'q':
            case '0':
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
            options.configDirExplicit = true;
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

    // Resolve the default config directory relative to the executable so
    // profiles, calibration and models are found next to NPUeyes.exe
    // regardless of the current working directory. An explicit --config
    // path is used as-is (relative to CWD).
    if (!options.configDirExplicit) {
        options.configDir = executableDir() / options.configDir;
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

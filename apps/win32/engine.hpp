#pragma once

#include <filesystem>
#include <string>
#include <vector>

#include <npe/types.hpp>

#include "camera.hpp"

namespace npe::win {

enum class LandmarkOutputUnits {
    Normalized,
    InputPixels
};

struct EngineModels {
    std::filesystem::path faceDetection;
    std::filesystem::path faceLandmarks;
    std::string device = "NPU";
    float inputScale = 1.0F / 255.0F;
    float inputShift = 0.0F;
    bool inputRgb = false;
    LandmarkOutputUnits landmarkOutputUnits = LandmarkOutputUnits::Normalized;
    float landmarkConfidence = 0.0F;
    float detectorScale = 1.0F;
    float detectorShift = 0.0F;
    bool detectorRgb = false;
    float detectorConfidence = 0.5F;
    float cropMargin = 0.25F;
};

struct EngineResult {
    bool faceFound = false;
    npe::FaceLandmarks landmarks;
    float confidence = 0.0F;
};

class Engine {
public:
    explicit Engine(const EngineModels& models);
    ~Engine();

    Engine(const Engine&) = delete;
    Engine& operator=(const Engine&) = delete;

    EngineResult infer(const CameraFrame& frame);

    const std::string& landmarkDevice() const;
    const std::string& detectorDevice() const;

    static std::vector<std::string> availableDevices();
    static std::string openVinoVersion();

private:
    struct Impl;
    Impl* impl_ = nullptr;
};

}

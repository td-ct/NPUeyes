#pragma once

#include <filesystem>
#include <string>
#include <vector>

#include <npe/types.hpp>

#include "camera.hpp"

namespace npe::win {

struct EngineModels {
    std::filesystem::path faceDetection;  // optional OMZ-style detector
    std::filesystem::path faceLandmarks;  // required: 478-landmark model incl. iris
    std::string device = "NPU";           // preferred device, CPU fallback
    float inputScale = 1.0F / 255.0F;     // landmark model input normalization
    float inputShift = 0.0F;
    float detectorScale = 1.0F;           // detector input normalization
    float detectorShift = 0.0F;
    float detectorConfidence = 0.5F;
    float cropMargin = 0.25F;             // face box enlargement for the landmark crop
};

struct EngineResult {
    bool faceFound = false;
    npe::FaceLandmarks landmarks;  // pixel coordinates in the mirrored frame
};

// OpenVINO inference for face detection (optional) and the 478-point
// face landmark model. Runs on the NPU when available and falls back to
// CPU otherwise. Model input layouts (NCHW/NHWC, dynamic input size) are
// read from the compiled models; the expected output layouts are
// documented in docs/MODELS.md.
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

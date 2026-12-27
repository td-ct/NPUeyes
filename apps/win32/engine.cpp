#include "engine.hpp"

#include <openvino/openvino.hpp>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <stdexcept>
#include <utility>

namespace npe::win {
namespace {

struct Rect {
    int x = 0;
    int y = 0;
    int width = 0;
    int height = 0;
};

struct ModelInfo {
    ov::CompiledModel compiled;
    ov::InferRequest request;
    int inputWidth = 0;
    int inputHeight = 0;
    bool nhwc = false;
    std::size_t outputSize = 0;
};

ModelInfo compileModel(ov::Core& core, const std::filesystem::path& path,
                       const std::string& preferredDevice, std::string& usedDevice) {
    if (!std::filesystem::is_regular_file(path)) {
        throw std::runtime_error("Model file not found: " + path.string());
    }
    ov::CompiledModel compiled;
    try {
        compiled = core.compile_model(path.string(), preferredDevice);
        usedDevice = preferredDevice;
    } catch (const std::exception&) {
        if (preferredDevice == "CPU") {
            throw;
        }
        compiled = core.compile_model(path.string(), "CPU");
        usedDevice = preferredDevice + " (unavailable, fell back to CPU)";
    }

    ModelInfo info;
    info.compiled = std::move(compiled);
    info.request = info.compiled.create_infer_request();
    const auto input = info.compiled.input();
    const auto shape = input.get_shape();
    if (shape.size() != 4) {
        throw std::runtime_error("Expected a 4-dimensional model input: " + path.string());
    }
    if (shape[1] == 3) {
        info.nhwc = false;
        info.inputHeight = static_cast<int>(shape[2]);
        info.inputWidth = static_cast<int>(shape[3]);
    } else if (shape[3] == 3) {
        info.nhwc = true;
        info.inputHeight = static_cast<int>(shape[1]);
        info.inputWidth = static_cast<int>(shape[2]);
    } else {
        throw std::runtime_error("Cannot determine channel axis of model input: " + path.string());
    }
    info.outputSize = ov::shape_size(info.compiled.output().get_shape());
    return info;
}

// Bilinear resize of a BGR24 crop into the model input tensor.
void fillInputTensor(const CameraFrame& frame, const Rect& crop, const ModelInfo& info,
                     float scale, float shift) {
    ov::Tensor tensor = info.request.get_input_tensor();
    float* data = tensor.data<float>();
    const int outW = info.inputWidth;
    const int outH = info.inputHeight;
    for (int y = 0; y < outH; ++y) {
        const double sourceY = crop.y + (static_cast<double>(y) + 0.5) * crop.height / outH - 0.5;
        const int y0 = std::clamp(static_cast<int>(std::floor(sourceY)), 0, frame.height - 1);
        const int y1 = std::clamp(y0 + 1, 0, frame.height - 1);
        const double fy = std::clamp(sourceY - y0, 0.0, 1.0);
        for (int x = 0; x < outW; ++x) {
            const double sourceX = crop.x + (static_cast<double>(x) + 0.5) * crop.width / outW - 0.5;
            const int x0 = std::clamp(static_cast<int>(std::floor(sourceX)), 0, frame.width - 1);
            const int x1 = std::clamp(x0 + 1, 0, frame.width - 1);
            const double fx = std::clamp(sourceX - x0, 0.0, 1.0);

            const std::uint8_t* p00 = frame.bgr.data() + (static_cast<std::size_t>(y0) * frame.width + x0) * 3;
            const std::uint8_t* p01 = frame.bgr.data() + (static_cast<std::size_t>(y0) * frame.width + x1) * 3;
            const std::uint8_t* p10 = frame.bgr.data() + (static_cast<std::size_t>(y1) * frame.width + x0) * 3;
            const std::uint8_t* p11 = frame.bgr.data() + (static_cast<std::size_t>(y1) * frame.width + x1) * 3;

            float channels[3];
            for (int c = 0; c < 3; ++c) {
                const double top = p00[c] + (p01[c] - p00[c]) * fx;
                const double bottom = p10[c] + (p11[c] - p10[c]) * fx;
                channels[c] = static_cast<float>((top + (bottom - top) * fy) * scale + shift);
            }
            const std::size_t pixel = static_cast<std::size_t>(y) * outW + x;
            if (info.nhwc) {
                data[pixel * 3 + 0] = channels[0];
                data[pixel * 3 + 1] = channels[1];
                data[pixel * 3 + 2] = channels[2];
            } else {
                const std::size_t plane = static_cast<std::size_t>(outW) * outH;
                data[pixel] = channels[0];
                data[plane + pixel] = channels[1];
                data[2 * plane + pixel] = channels[2];
            }
        }
    }
}

Rect centerSquareCrop(const CameraFrame& frame) {
    const int side = std::min(frame.width, frame.height);
    return {(frame.width - side) / 2, (frame.height - side) / 2, side, side};
}

}  // namespace

struct Engine::Impl {
    ov::Core core;
    EngineModels models;
    ModelInfo landmarks;
    bool hasDetector = false;
    ModelInfo detector;
    std::string landmarkDeviceName;
    std::string detectorDeviceName;

    explicit Impl(const EngineModels& modelConfig) : models(modelConfig) {
        landmarks = compileModel(core, models.faceLandmarks, models.device, landmarkDeviceName);
        if (landmarks.outputSize != npe::kLandmarkCount * 3 &&
            landmarks.outputSize != npe::kLandmarkCount * 2) {
            throw std::runtime_error(
                "Landmark model must output 478 x/y(/z) values; got " +
                std::to_string(landmarks.outputSize) +
                " outputs. A 468-point model without iris refinement cannot be used for gaze.");
        }
        if (!models.faceDetection.empty()) {
            detector = compileModel(core, models.faceDetection, models.device, detectorDeviceName);
            hasDetector = true;
        }
    }

    Rect detectFace(const CameraFrame& frame) {
        if (!hasDetector) {
            return centerSquareCrop(frame);
        }
        const Rect full{0, 0, frame.width, frame.height};
        fillInputTensor(frame, full, detector, models.detectorScale, models.detectorShift);
        detector.request.infer();
        const ov::Tensor output = detector.request.get_output_tensor();
        const float* data = output.data<float>();

        // OMZ detection output: [1, 1, N, 7] rows of
        // (image_id, label, confidence, x_min, y_min, x_max, y_max), normalized.
        if (detector.outputSize % 7 != 0) {
            throw std::runtime_error("Unsupported detector output layout (expected rows of 7)");
        }
        const std::size_t rows = detector.outputSize / 7;
        float bestConfidence = models.detectorConfidence;
        Rect best;
        bool found = false;
        for (std::size_t row = 0; row < rows; ++row) {
            const float confidence = data[row * 7 + 2];
            if (confidence <= bestConfidence) {
                continue;
            }
            const int x0 = static_cast<int>(data[row * 7 + 3] * frame.width);
            const int y0 = static_cast<int>(data[row * 7 + 4] * frame.height);
            const int x1 = static_cast<int>(data[row * 7 + 5] * frame.width);
            const int y1 = static_cast<int>(data[row * 7 + 6] * frame.height);
            if (x1 <= x0 || y1 <= y0) {
                continue;
            }
            bestConfidence = confidence;
            best = {x0, y0, x1 - x0, y1 - y0};
            found = true;
        }
        if (!found) {
            return {};
        }
        const int marginX = static_cast<int>(best.width * models.cropMargin);
        const int marginY = static_cast<int>(best.height * models.cropMargin);
        Rect crop{best.x - marginX, best.y - marginY, best.width + 2 * marginX,
                  best.height + 2 * marginY};
        crop.x = std::clamp(crop.x, 0, frame.width - 1);
        crop.y = std::clamp(crop.y, 0, frame.height - 1);
        crop.width = std::clamp(crop.width, 1, frame.width - crop.x);
        crop.height = std::clamp(crop.height, 1, frame.height - crop.y);
        return crop;
    }

    EngineResult infer(const CameraFrame& frame) {
        EngineResult result;
        const Rect crop = detectFace(frame);
        if (crop.width <= 0 || crop.height <= 0) {
            return result;
        }
        fillInputTensor(frame, crop, landmarks, models.inputScale, models.inputShift);
        landmarks.request.infer();
        const ov::Tensor output = landmarks.request.get_output_tensor();
        const float* data = output.data<float>();

        const std::size_t stride = landmarks.outputSize / npe::kLandmarkCount;
        for (std::size_t i = 0; i < npe::kLandmarkCount; ++i) {
            const float nx = data[i * stride];
            const float ny = data[i * stride + 1];
            result.landmarks[i] = {crop.x + nx * crop.width, crop.y + ny * crop.height};
        }
        result.faceFound = true;
        return result;
    }
};

Engine::Engine(const EngineModels& models) : impl_(new Impl(models)) {}

Engine::~Engine() {
    delete impl_;
}

EngineResult Engine::infer(const CameraFrame& frame) {
    return impl_->infer(frame);
}

const std::string& Engine::landmarkDevice() const {
    return impl_->landmarkDeviceName;
}

const std::string& Engine::detectorDevice() const {
    return impl_->detectorDeviceName;
}

std::vector<std::string> Engine::availableDevices() {
    ov::Core core;
    return core.get_available_devices();
}

std::string Engine::openVinoVersion() {
    ov::Core core;
    const auto versions = core.get_versions("CPU");
    const auto it = versions.find("openvino");
    return it != versions.end() ? it->second.buildNumber : "unknown";
}

}  // namespace npe::win

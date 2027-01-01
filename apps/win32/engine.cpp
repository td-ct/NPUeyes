#define NOMINMAX
#include "engine.hpp"

#include <npe/geometry.hpp>

#include <openvino/openvino.hpp>

#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <utility>

namespace npe::win {
namespace {

constexpr std::size_t kNoOutput = std::numeric_limits<std::size_t>::max();

using Rect = npe::CropRegion;

struct ModelInfo {
    ov::CompiledModel compiled;
    ov::InferRequest request;
    int inputWidth = 0;
    int inputHeight = 0;
    bool nhwc = false;
    std::size_t outputCount = 0;
    std::size_t outputIndex = 0;
    std::size_t presenceOutputIndex = kNoOutput;
};

ModelInfo compileModel(ov::Core& core, const std::filesystem::path& path,
                       const std::string& preferredDevice, std::string& usedDevice) {
    if (!std::filesystem::is_regular_file(path)) {
        throw std::runtime_error("Model file not found: " + path.string());
    }
    auto model = core.read_model(path.string());
    if (model->inputs().size() != 1) {
        throw std::runtime_error("Expected exactly one model input: " + path.string());
    }
    const auto input = model->input();
    if (input.get_element_type() != ov::element::f32) {
        throw std::runtime_error("The model requires an FP32 input: " + path.string());
    }
    auto shape = input.get_partial_shape();
    if (shape.rank().is_dynamic() || shape.size() != 4) {
        throw std::runtime_error("Expected a 4-dimensional model input: " + path.string());
    }
    shape[0] = 1;
    for (std::size_t i = 1; i < 4; ++i) {
        if (shape[i].is_dynamic()) {
            throw std::runtime_error("Dynamic non-batch model dimensions are not supported: " +
                                     path.string());
        }
    }
    model->reshape(shape);

    ov::CompiledModel compiled;
    try {
        compiled = core.compile_model(model, preferredDevice);
        usedDevice = preferredDevice;
    } catch (const std::exception&) {
        if (preferredDevice == "CPU") {
            throw;
        }
        compiled = core.compile_model(model, "CPU");
        usedDevice = preferredDevice + " (unavailable, fell back to CPU)";
    }

    ModelInfo info;
    info.compiled = std::move(compiled);
    info.request = info.compiled.create_infer_request();
    const auto compiledInput = info.compiled.input();
    const auto compiledShape = compiledInput.get_shape();
    if (compiledShape[1] == 3) {
        info.nhwc = false;
        info.inputHeight = static_cast<int>(compiledShape[2]);
        info.inputWidth = static_cast<int>(compiledShape[3]);
    } else if (compiledShape[3] == 3) {
        info.nhwc = true;
        info.inputHeight = static_cast<int>(compiledShape[1]);
        info.inputWidth = static_cast<int>(compiledShape[2]);
    } else {
        throw std::runtime_error("Cannot determine channel axis of model input: " + path.string());
    }
    info.outputCount = info.compiled.outputs().size();
    if (info.outputCount == 0) {
        throw std::runtime_error("Model has no outputs: " + path.string());
    }
    return info;
}

void fillInputTensor(const CameraFrame& frame, const Rect& crop, ModelInfo& info,
                     float scale, float shift, bool rgb) {
    ov::Tensor tensor = info.request.get_input_tensor();
    float* data = tensor.data<float>();
    const int outW = info.inputWidth;
    const int outH = info.inputHeight;
    for (int y = 0; y < outH; ++y) {
        const double sourceY = crop.y + (static_cast<double>(y) + 0.5) * crop.height / outH - 0.5;
        const int y0 = static_cast<int>(std::floor(sourceY));
        const double fy = sourceY - y0;
        for (int x = 0; x < outW; ++x) {
            const double sourceX = crop.x + (static_cast<double>(x) + 0.5) * crop.width / outW - 0.5;
            const int x0 = static_cast<int>(std::floor(sourceX));
            const double fx = sourceX - x0;
            const auto sample = [&](int px, int py, int channel) -> double {
                if (px < 0 || py < 0 || px >= frame.width || py >= frame.height) {
                    return 0.0;
                }
                return frame.bgr[(static_cast<std::size_t>(py) * frame.width + px) * 3 + channel];
            };
            float channels[3];
            for (int c = 0; c < 3; ++c) {
                const double top = sample(x0, y0, c) +
                                   (sample(x0 + 1, y0, c) - sample(x0, y0, c)) * fx;
                const double bottom = sample(x0, y0 + 1, c) +
                                      (sample(x0 + 1, y0 + 1, c) - sample(x0, y0 + 1, c)) * fx;
                channels[c] = static_cast<float>((top + (bottom - top) * fy) * scale + shift);
            }
            if (rgb) {
                std::swap(channels[0], channels[2]);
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

}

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
        if (landmarks.outputCount > 1) {
            landmarks.presenceOutputIndex = 1;
        }
        if (models.landmarkConfidence > 0.0F &&
            landmarks.presenceOutputIndex == kNoOutput) {
            throw std::runtime_error("landmarkConfidence requires a face-presence output");
        }
        if (!models.faceDetection.empty()) {
            detector = compileModel(core, models.faceDetection, models.device, detectorDeviceName);
            hasDetector = true;
        }
    }

    // Detects ALL faces above the confidence threshold. Tracking follows
    // only the NEAREST person (largest face box = closest to the camera);
    // every other detection is returned via otherFaces and is currently
    // unused. A simple IoU suppression removes duplicate boxes of the
    // same face first.
    Rect detectFace(const CameraFrame& frame, float& confidence,
                    std::vector<DetectedFace>& otherFaces) {
        confidence = 0.0F;
        otherFaces.clear();
        if (!hasDetector) {
            return npe::centerSquareCrop(frame.width, frame.height);
        }
        const Rect full{0.0, 0.0, static_cast<double>(frame.width),
                        static_cast<double>(frame.height)};
        fillInputTensor(frame, full, detector, models.detectorScale, models.detectorShift,
                        models.detectorRgb);
        detector.request.infer();
        const ov::Tensor output = detector.request.get_output_tensor(detector.outputIndex);
        const std::size_t outputSize = output.get_size();
        if (outputSize % 7 != 0) {
            throw std::runtime_error("Unsupported detector output layout (expected rows of 7)");
        }
        const float* data = output.data<float>();
        const std::size_t rows = outputSize / 7;
        std::vector<DetectedFace> faces;
        for (std::size_t row = 0; row < rows; ++row) {
            const float currentConfidence = data[row * 7 + 2];
            if (currentConfidence <= models.detectorConfidence) {
                continue;
            }
            const double x0 = data[row * 7 + 3] * frame.width;
            const double y0 = data[row * 7 + 4] * frame.height;
            const double x1 = data[row * 7 + 5] * frame.width;
            const double y1 = data[row * 7 + 6] * frame.height;
            if (x1 <= x0 || y1 <= y0) {
                continue;
            }
            faces.push_back({x0, y0, x1 - x0, y1 - y0, currentConfidence});
        }
        if (faces.empty()) {
            return {};
        }
        // Suppress duplicate boxes of the same face (highest confidence wins).
        std::sort(faces.begin(), faces.end(),
                  [](const DetectedFace& a, const DetectedFace& b) {
                      return a.confidence > b.confidence;
                  });
        std::vector<DetectedFace> unique;
        for (const DetectedFace& face : faces) {
            bool duplicate = false;
            for (const DetectedFace& kept : unique) {
                const double ix = std::max(0.0, std::min(face.x + face.width, kept.x + kept.width) -
                                                   std::max(face.x, kept.x));
                const double iy = std::max(0.0, std::min(face.y + face.height, kept.y + kept.height) -
                                                   std::max(face.y, kept.y));
                const double intersection = ix * iy;
                const double unionArea = face.width * face.height + kept.width * kept.height -
                                          intersection;
                if (unionArea > 0.0 && intersection / unionArea > 0.5) {
                    duplicate = true;
                    break;
                }
            }
            if (!duplicate) {
                unique.push_back(face);
            }
        }
        // Nearest person = largest face area; ties broken by confidence.
        std::size_t best = 0;
        for (std::size_t i = 1; i < unique.size(); ++i) {
            const double area = unique[i].width * unique[i].height;
            const double bestArea = unique[best].width * unique[best].height;
            if (area > bestArea ||
                (area == bestArea && unique[i].confidence > unique[best].confidence)) {
                best = i;
            }
        }
        for (std::size_t i = 0; i < unique.size(); ++i) {
            if (i != best) {
                otherFaces.push_back(unique[i]);
            }
        }
        confidence = unique[best].confidence;
        const DetectedFace& nearest = unique[best];
        return npe::squareCropFromDetection(nearest.x, nearest.y,
                                            nearest.x + nearest.width,
                                            nearest.y + nearest.height, models.cropMargin);
    }

    EngineResult infer(const CameraFrame& frame) {
        EngineResult result;
        const Rect crop = detectFace(frame, result.confidence, result.otherFaces);
        if (crop.width <= 0.0 || crop.height <= 0.0) {
            return result;
        }
        fillInputTensor(frame, crop, landmarks, models.inputScale, models.inputShift,
                        models.inputRgb);
        landmarks.request.infer();
        const ov::Tensor output = landmarks.request.get_output_tensor(landmarks.outputIndex);
        const std::size_t outputSize = output.get_size();
        if (outputSize != npe::kLandmarkCount * 3 &&
            outputSize != npe::kLandmarkCount * 2) {
            throw std::runtime_error(
                "Landmark model must output 478 x/y(/z) values. A 468-point model without iris refinement cannot be used for gaze.");
        }
        if (landmarks.presenceOutputIndex != kNoOutput) {
            const ov::Tensor presence = landmarks.request.get_output_tensor(
                landmarks.presenceOutputIndex);
            if (presence.get_size() != 1) {
                if (models.landmarkConfidence > 0.0F) {
                    throw std::runtime_error("Face-presence output must contain exactly one logit");
                }
            } else {
                const float logit = presence.data<float>()[0];
                result.confidence = 1.0F / (1.0F + std::exp(-logit));
                if (models.landmarkConfidence > 0.0F &&
                    result.confidence < models.landmarkConfidence) {
                    return result;
                }
            }
        }
        const float* data = output.data<float>();
        const std::size_t stride = outputSize / npe::kLandmarkCount;
        const bool normalized = models.landmarkOutputUnits == LandmarkOutputUnits::Normalized;
        const double scaleX = npe::landmarkAxisScale(crop.width, landmarks.inputWidth, normalized);
        const double scaleY = npe::landmarkAxisScale(crop.height, landmarks.inputHeight, normalized);
        for (std::size_t i = 0; i < npe::kLandmarkCount; ++i) {
            const double x = data[i * stride];
            const double y = data[i * stride + 1];
            result.landmarks[i] = {static_cast<float>(crop.x + x * scaleX),
                                   static_cast<float>(crop.y + y * scaleY)};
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

}

#include "camera.hpp"

#define NOMINMAX
#include <windows.h>

#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>

#include <chrono>
#include <cstring>
#include <stdexcept>
#include <utility>

#pragma comment(lib, "mfplat")
#pragma comment(lib, "mfreadwrite")
#pragma comment(lib, "mfuuid")

namespace npe::win {
namespace {

void checkHr(HRESULT hr, const char* what) {
    if (FAILED(hr)) {
        throw std::runtime_error(std::string(what) + " failed (HRESULT " +
                                 std::to_string(static_cast<long>(hr)) + ")");
    }
}

template <typename T>
void releaseCom(T*& pointer) {
    if (pointer != nullptr) {
        pointer->Release();
        pointer = nullptr;
    }
}

}  // namespace

struct Camera::Impl {
    IMFMediaSource* source = nullptr;
    IMFSourceReader* reader = nullptr;
    int width = 0;
    int height = 0;
    bool streaming = false;

    ~Impl() {
        close();
    }

    void close() {
        releaseCom(reader);
        if (source != nullptr) {
            source->Stop();
            source->Shutdown();
            releaseCom(source);
        }
        streaming = false;
    }
};

Camera::Camera() : impl_(new Impl()) {
    checkHr(MFStartup(MF_VERSION, MFSTARTUP_NOSOCKET), "MFStartup");
}

Camera::~Camera() {
    impl_->close();
    delete impl_;
    MFShutdown();
}

std::vector<std::wstring> Camera::listDevices() {
    std::vector<std::wstring> names;
    IMFAttributes* attributes = nullptr;
    IMFActivate** devices = nullptr;
    UINT32 count = 0;
    if (FAILED(MFCreateAttributes(&attributes, 1)) ||
        FAILED(attributes->SetGUID(MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE,
                                   MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE_VIDCAP_GUID)) ||
        FAILED(MFEnumDeviceSources(attributes, &devices, &count))) {
        releaseCom(attributes);
        return names;
    }
    for (UINT32 i = 0; i < count; ++i) {
        WCHAR* name = nullptr;
        UINT32 length = 0;
        if (SUCCEEDED(devices[i]->GetAllocatedString(MF_DEVSOURCE_ATTRIBUTE_FRIENDLY_NAME, &name,
                                                     &length)) &&
            name != nullptr) {
            names.emplace_back(name, length);
            CoTaskMemFree(name);
        }
        releaseCom(devices[i]);
    }
    CoTaskMemFree(devices);
    releaseCom(attributes);
    return names;
}

void Camera::open(int width, int height, int fps) {
    impl_->close();

    IMFAttributes* attributes = nullptr;
    checkHr(MFCreateAttributes(&attributes, 1), "MFCreateAttributes");
    checkHr(attributes->SetGUID(MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE,
                                MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE_VIDCAP_GUID),
            "SetGUID source type");

    IMFActivate** devices = nullptr;
    UINT32 count = 0;
    checkHr(MFEnumDeviceSources(attributes, &devices, &count), "MFEnumDeviceSources");
    releaseCom(attributes);
    if (count == 0) {
        CoTaskMemFree(devices);
        throw std::runtime_error("No video capture device found");
    }
    checkHr(devices[0]->ActivateObject(IID_PPV_ARGS(&impl_->source)), "ActivateObject");
    for (UINT32 i = 0; i < count; ++i) {
        releaseCom(devices[i]);
    }
    CoTaskMemFree(devices);

    checkHr(MFCreateSourceReaderFromMediaSource(impl_->source, nullptr, &impl_->reader),
            "MFCreateSourceReaderFromMediaSource");

    // Ask the source reader for RGB32 output; it inserts the converter.
    IMFMediaType* outputType = nullptr;
    checkHr(MFCreateMediaType(&outputType), "MFCreateMediaType");
    checkHr(outputType->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video), "SetGUID major");
    checkHr(outputType->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_RGB32), "SetGUID subtype");
    checkHr(impl_->reader->SetCurrentMediaType(static_cast<DWORD>(MF_SOURCE_READER_FIRST_VIDEO_STREAM),
                                               nullptr, outputType),
            "SetCurrentMediaType RGB32");
    releaseCom(outputType);

    IMFMediaType* actualType = nullptr;
    checkHr(impl_->reader->GetCurrentMediaType(static_cast<DWORD>(MF_SOURCE_READER_FIRST_VIDEO_STREAM),
                                               &actualType),
            "GetCurrentMediaType");
    UINT32 w = 0, h = 0;
    checkHr(MFGetAttributeSize(actualType, MF_MT_FRAME_SIZE, &w, &h), "MFGetAttributeSize");
    releaseCom(actualType);
    impl_->width = static_cast<int>(w);
    impl_->height = static_cast<int>(h);
    // The device negotiates its own resolution/fps; the app works with
    // whatever the device delivers. Requested values are best-effort only.
    (void)width;
    (void)height;
    (void)fps;
    impl_->streaming = true;
}

bool Camera::read(CameraFrame& frame) {
    if (!impl_->streaming) {
        return false;
    }
    DWORD flags = 0;
    IMFSample* sample = nullptr;
    const HRESULT hr = impl_->reader->ReadSample(
        static_cast<DWORD>(MF_SOURCE_READER_FIRST_VIDEO_STREAM), 0, nullptr, &flags, nullptr,
        &sample);
    if (FAILED(hr)) {
        throw std::runtime_error("Source reader ReadSample failed");
    }
    if (flags & MF_SOURCE_READERF_ENDOFSTREAM) {
        releaseCom(sample);
        return false;
    }
    if (flags & MF_SOURCE_READERF_STREAMTICK) {
        releaseCom(sample);
        return false;
    }
    if (sample == nullptr) {
        return false;
    }

    IMFMediaBuffer* buffer = nullptr;
    checkHr(sample->ConvertToContiguousBuffer(&buffer), "ConvertToContiguousBuffer");
    BYTE* data = nullptr;
    DWORD length = 0;
    checkHr(buffer->Lock(&data, nullptr, &length), "Buffer Lock");

    const int width = impl_->width;
    const int height = impl_->height;
    const std::size_t rowBytes = static_cast<std::size_t>(width) * 4;
    frame.width = width;
    frame.height = height;
    frame.bgr.resize(static_cast<std::size_t>(width) * height * 3);
    // RGB32 from the source reader is bottom-up; flip into top-down BGR24.
    for (int y = 0; y < height; ++y) {
        const BYTE* source = data + static_cast<std::size_t>(height - 1 - y) * rowBytes;
        std::uint8_t* target = frame.bgr.data() + static_cast<std::size_t>(y) * width * 3;
        for (int x = 0; x < width; ++x) {
            target[x * 3 + 0] = source[x * 4 + 0];  // B
            target[x * 3 + 1] = source[x * 4 + 1];  // G
            target[x * 3 + 2] = source[x * 4 + 2];  // R
        }
    }
    buffer->Unlock();
    releaseCom(buffer);
    releaseCom(sample);

    frame.timestampMs = static_cast<std::uint64_t>(
        std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now().time_since_epoch())
            .count());
    return true;
}

void Camera::close() {
    impl_->close();
}

void mirrorHorizontally(CameraFrame& frame) {
    const int width = frame.width;
    const int height = frame.height;
    for (int y = 0; y < height; ++y) {
        std::uint8_t* row = frame.bgr.data() + static_cast<std::size_t>(y) * width * 3;
        for (int x = 0; x < width / 2; ++x) {
            for (int c = 0; c < 3; ++c) {
                std::swap(row[x * 3 + c], row[(width - 1 - x) * 3 + c]);
            }
        }
    }
}

}  // namespace npe::win

#include "camera.hpp"

#define NOMINMAX
#include <windows.h>

#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>

#include <chrono>
#include <cstdio>
#include <cstring>
#include <iostream>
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
    int stride = 0;       // bytes per row, sign indicates orientation
    bool topDown = false; // true if first row in memory is the top of the image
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

    // Enable video processing so the source reader can insert color converters.
    IMFAttributes* readerAttrs = nullptr;
    checkHr(MFCreateAttributes(&readerAttrs, 1), "MFCreateAttributes reader");
    checkHr(readerAttrs->SetUINT32(MF_SOURCE_READER_ENABLE_VIDEO_PROCESSING, TRUE),
            "SetUINT32 video processing");
    checkHr(MFCreateSourceReaderFromMediaSource(impl_->source, readerAttrs, &impl_->reader),
            "MFCreateSourceReaderFromMediaSource");
    releaseCom(readerAttrs);

    const DWORD streamIndex = static_cast<DWORD>(MF_SOURCE_READER_FIRST_VIDEO_STREAM);

    // Enumerate native formats for diagnostics.
    {
        std::string formats;
        for (DWORD i = 0;; ++i) {
            IMFMediaType* t = nullptr;
            if (FAILED(impl_->reader->GetNativeMediaType(streamIndex, i, &t))) {
                break;
            }
            GUID subtype = GUID_NULL;
            t->GetGUID(MF_MT_SUBTYPE, &subtype);
            UINT32 w = 0, h = 0;
            MFGetAttributeSize(t, MF_MT_FRAME_SIZE, &w, &h);

            const char* name = "unknown";
            if (subtype == MFVideoFormat_RGB32) name = "RGB32";
            else if (subtype == MFVideoFormat_RGB24) name = "RGB24";
            else if (subtype == MFVideoFormat_YUY2) name = "YUY2";
            else if (subtype == MFVideoFormat_NV12) name = "NV12";
            else if (subtype == MFVideoFormat_I420) name = "I420";
            else if (subtype == MFVideoFormat_IYUV) name = "IYUV";
            else if (subtype == MFVideoFormat_MJPG) name = "MJPG";
            else if (subtype == MFVideoFormat_UYVY) name = "UYVY";

            char buf[128];
            snprintf(buf, sizeof(buf), " [%lu] %-8s %lux%lu\n", i, name, w, h);
            formats += buf;
            releaseCom(t);
        }
        std::cout << "Native camera formats:\n" << formats << std::flush;
    }

    // Try to set RGB32 output with video processing enabled.
    IMFMediaType* outputType = nullptr;
    checkHr(MFCreateMediaType(&outputType), "MFCreateMediaType");
    checkHr(outputType->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video), "SetGUID major");
    checkHr(outputType->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_RGB32), "SetGUID subtype");

    HRESULT hr = impl_->reader->SetCurrentMediaType(streamIndex, nullptr, outputType);
    releaseCom(outputType);

    if (FAILED(hr)) {
        throw std::runtime_error("SetCurrentMediaType RGB32 failed (HRESULT " +
                                 std::to_string(static_cast<long>(hr)) +
                                 "). See native formats listed above.");
    }

    IMFMediaType* actualType = nullptr;
    checkHr(impl_->reader->GetCurrentMediaType(streamIndex, &actualType),
            "GetCurrentMediaType");
    UINT32 w = 0, h = 0;
    checkHr(MFGetAttributeSize(actualType, MF_MT_FRAME_SIZE, &w, &h), "MFGetAttributeSize");

    // Read the stride to determine row orientation. Positive stride means
    // bottom-up (first row in memory is the bottom of the image); negative
    // means top-down. The video processor may flip the default orientation.
    UINT32 strideAttr = 0;
    LONG stride = 0;
    if (SUCCEEDED(actualType->GetUINT32(MF_MT_DEFAULT_STRIDE, &strideAttr))) {
        stride = static_cast<LONG>(strideAttr);
    } else {
        // Fallback: compute expected stride for RGB32.
        stride = static_cast<LONG>(w) * 4;
    }
    releaseCom(actualType);

    impl_->width = static_cast<int>(w);
    impl_->height = static_cast<int>(h);
    impl_->stride = stride;
    // The MF video processor outputs top-down RGB32 regardless of the
    // stride attribute sign. Treating positive stride as bottom-up caused
    // a vertical flip that corrupted engine input. Always treat the source
    // reader output as top-down.
    impl_->topDown = true;

    std::cout << "Camera: " << w << "x" << h << " stride=" << stride
              << " (treating as top-down)\n"
              << std::flush;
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
    const int stride = impl_->stride;
    const bool topDown = impl_->topDown;
    const std::size_t absStride = static_cast<std::size_t>(stride < 0 ? -stride : stride);
    frame.width = width;
    frame.height = height;
    frame.bgr.resize(static_cast<std::size_t>(width) * height * 3);
    // Convert RGB32 to top-down BGR24, respecting the buffer's row order.
    for (int y = 0; y < height; ++y) {
        const int srcRow = topDown ? y : (height - 1 - y);
        const BYTE* source = data + static_cast<std::size_t>(srcRow) * absStride;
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

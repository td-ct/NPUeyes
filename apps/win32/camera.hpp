#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace npe::win {

// One captured camera frame in top-down BGR24 layout (3 bytes per pixel).
struct CameraFrame {
    int width = 0;
    int height = 0;
    std::vector<std::uint8_t> bgr;
    std::uint64_t timestampMs = 0;
};

// Minimal Media Foundation capture of the default video device.
// Frames are delivered as RGB32 by the source reader and converted to
// BGR24 top-down here, so the rest of the app never sees MF types.
class Camera {
public:
    Camera();
    ~Camera();

    Camera(const Camera&) = delete;
    Camera& operator=(const Camera&) = delete;

    void open(int width, int height, int fps);
    bool read(CameraFrame& frame);
    void close();

    static std::vector<std::wstring> listDevices();

private:
    struct Impl;
    Impl* impl_ = nullptr;
};

// Mirrors the frame horizontally in place. The app mirrors the camera
// image (selfie view), which makes image-left equal the subject's left;
// the landmark constants in core/npe/landmarks.hpp rely on that.
void mirrorHorizontally(CameraFrame& frame);

}

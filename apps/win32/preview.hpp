#pragma once

#define NOMINMAX
#include <windows.h>

#include <cstdint>
#include <string>
#include <vector>

#include <npe/mimic.hpp>
#include <npe/types.hpp>

#include "camera.hpp"
#include "engine.hpp"

namespace npe::win {

struct PreviewState {
    CameraFrame frame;
    EngineResult engine;
    MimicMetrics metrics{};
    GestureStates gestures{};
    GazeSample gaze{};
    ScreenPoint screen{};
    bool hasScreen = false;
    double fps = 0.0;
    std::string device;
    bool actionsEnabled = false;
    double zoomLevel = 1.0;
};

class TrackingPreview {
public:
    TrackingPreview();
    ~TrackingPreview();

    TrackingPreview(const TrackingPreview&) = delete;
    TrackingPreview& operator=(const TrackingPreview&) = delete;

    void update(PreviewState state);
    bool pumpMessages();
    bool closed() const;

    // Digital zoom level, adjustable with +/- keys while the preview is
    // focused. 1.0 = full frame, higher = cropped/zoomed center region.
    double zoomLevel() const { return zoomLevel_; }
    void setZoomLevel(double zoom);

    static LRESULT CALLBACK wndProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam);

private:
    void paint(HDC dc);
    void paintContent(HDC dc);

    HWND hwnd_ = nullptr;
    PreviewState state_{};
    std::vector<std::uint8_t> bgra_;
    bool closed_ = false;
    bool visible_ = false;
    double zoomLevel_ = 1.0;
};

}

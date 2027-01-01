#pragma once

#define NOMINMAX
#include <windows.h>

#include <utility>
#include <vector>

#include "camera.hpp"

namespace npe::win {

// Mean luma of a camera frame, 0.0 (black) .. 1.0 (white). Subsampled on
// a grid for speed; used to drive the automatic screen light.
double measureFrameBrightness(const CameraFrame& frame);

// Applies a display gamma ramp on the primary display. gamma 1.0 leaves
// the image unchanged, < 1.0 brightens the midtones (more light output),
// > 1.0 darkens. The original ramp is saved on the first call and can be
// restored with restoreScreenGamma(). Used by the "Dynamik" light mode.
bool applyScreenGamma(double gamma);
void restoreScreenGamma();

// Fullscreen click-through overlay that shows a thin bright strip around
// the edges of the work area (taskbar stays free) as a camera light in
// poor lighting. Width and intensity are driven by the measured image
// brightness; the center of the screen stays fully transparent.
//
// The strip is divided into sectors of ~4cm along the horizontal and
// vertical edges (equal sizes per edge, minimal length differences
// allowed). Sectors closer than 3cm to the mouse position are switched
// off, so the light does not shine around the cursor.
class ScreenLight {
public:
    ScreenLight();
    ~ScreenLight();

    ScreenLight(const ScreenLight&) = delete;
    ScreenLight& operator=(const ScreenLight&) = delete;

    // Show/update the strip. Re-renders only when the width, the
    // quantized intensity or the mouse position (beyond 2px) changes.
    // stripWidthPx <= 0 hides the light.
    void update(int stripWidthPx, double intensity01);
    void hide();

    // Re-asserts the window at the top of the topmost band (above other
    // topmost windows such as the calibration overlay, which raises itself
    // via SetForegroundWindow) without activating it. No-op while hidden.
    void raiseToTop();

    // Optional virtual pointer (normalized full-screen coordinates, same
    // convention as the calibration overlay's gaze dot) that replaces the
    // physical mouse for the sector cut-out. Used during calibration so
    // the sectors switch off around the blue gaze dot instead of the
    // physical mouse. active=false restores the physical mouse.
    void setVirtualPointer(double x01, double y01, bool active);

    // Pumps pending window messages. Returns false on WM_QUIT.
    bool pumpMessages();

    static LRESULT CALLBACK wndProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam);

private:
    void render();

    HWND hwnd_ = nullptr;
    int left_ = 0;
    int top_ = 0;
    int width_ = 0;
    int height_ = 0;
    int stripWidth_ = 0;
    int intensityStep_ = -1;  // quantized 0..20, -1 = never rendered
    bool visible_ = false;
    // Physical scale and sector layout (computed once at construction).
    double pxPerCmX_ = 96.0 / 2.54;
    double pxPerCmY_ = 96.0 / 2.54;
    double cutRadiusPx_ = 3.0 * 96.0 / 2.54;
    std::vector<std::pair<int, int>> horizontalSectors_;  // x-intervals, top/bottom
    std::vector<std::pair<int, int>> verticalSectors_;    // y-intervals, left/right
    int lastMouseX_ = -100000;
    int lastMouseY_ = -100000;
    // Optional virtual pointer (calibration gaze dot) replacing the
    // physical mouse for the sector cut-out, in screen pixels.
    bool virtualPointerActive_ = false;
    LONG virtualPointerScreenX_ = 0;
    LONG virtualPointerScreenY_ = 0;

    POINT effectivePointer() const;
};

}  // namespace npe::win

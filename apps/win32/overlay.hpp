#pragma once

#define NOMINMAX
#include <windows.h>

#include <string>

#include <npe/types.hpp>

namespace npe::win {

// Borderless topmost full-screen window used during calibration: it
// draws the crosshair target (4 corners + center) and the dwell
// progress. Escape cancels the calibration.
class CalibrationOverlay {
public:
    CalibrationOverlay();
    ~CalibrationOverlay();

    CalibrationOverlay(const CalibrationOverlay&) = delete;
    CalibrationOverlay& operator=(const CalibrationOverlay&) = delete;

    void showTarget(const npe::ScreenPoint& target, const std::string& hintUtf8);
    void setProgress(double progress01);
    void hide();

    // Pumps pending window messages. Returns false when the user pressed
    // Escape or closed the overlay.
    bool pumpMessages();
    bool cancelled() const {
        return cancelled_;
    }

    static LRESULT CALLBACK wndProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam);

private:
    void paint(HDC dc);

    HWND hwnd_ = nullptr;
    npe::ScreenPoint target_{0.5, 0.5};
    std::wstring hint_;
    double progress_ = 0.0;
    bool cancelled_ = false;
    bool visible_ = false;
};

}

#pragma once

#define NOMINMAX
#include <windows.h>

#include <cstdint>
#include <string>
#include <vector>

#include <npe/types.hpp>

#include "camera.hpp"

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
    void setStatus(const std::string& statusUtf8);
    // Live graphical feedback: gaze dot position (normalized iris offset),
    // whether the gaze is valid, and whether a face is detected.
    void setLiveGaze(double gazeX, double gazeY, bool gazeValid, bool faceFound);
    // Head pose feedback: yaw/pitch normalized offsets, so the user can
    // see when they are moving their head instead of just their eyes.
    void setHeadPose(double yaw, double pitch, bool valid);
    // When enabled, the gaze dot is positioned using calibrated screen
    // coordinates (0.0-1.0) mapped to the full window, instead of the
    // small center box. Used during re-calibration so the user sees the
    // dot move toward the crosshair targets.
    void setScreenMode(bool enabled);
    // Show all 5 calibration crosshairs simultaneously instead of one
    // target. Used for the pre-start and post-calibration screens.
    void setShowAllTargets(bool enabled);
    // Set a large centered message (e.g. "S druecken zum Starten").
    void setWaitMessage(const std::string& messageUtf8);
    // Persistent head-alignment cross, drawn in orange in addition to the
    // current (white) target. Keeps the head-alignment cross of a
    // calibration round visible while the eye targets are sampled one at
    // a time (center cross in round 1, diagonal cross in the intermediate
    // rounds). visible=false hides it again.
    void setAnchorCross(const npe::ScreenPoint& pos, bool visible);
    // When active, the center of the current target is filled bright red:
    // the 0.5s pre-mark before the rotating measurement animation starts.
    void setTargetPreMark(bool active);
    // Latest camera frame for the small live preview panel. Called once
    // per pumped frame; only drawn while the preview is enabled.
    void setLiveFrame(const CameraFrame& frame);
    // Show/hide the small live camera preview in the top-right corner.
    // Used on the settings screen so the user sees the camera image
    // while adjusting modes with 1-6 and +/-.
    void setShowLivePreview(bool enabled);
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
    void paintContent(HDC dc);

    HWND hwnd_ = nullptr;
    HFONT fontLarge_ = nullptr;
    HFONT fontSmall_ = nullptr;
    npe::ScreenPoint target_{0.5, 0.5};
    std::wstring hint_;
    std::wstring status_;
    double progress_ = 0.0;
    double liveGazeX_ = 0.0;
    double liveGazeY_ = 0.0;
    bool liveGazeValid_ = false;
    bool liveFaceFound_ = false;
    double headYaw_ = 0.0;
    double headPitch_ = 0.0;
    bool headPoseValid_ = false;
    bool screenMode_ = false;
    bool showAllTargets_ = false;
    npe::ScreenPoint anchorCross_{0.5, 0.5};
    bool anchorCrossVisible_ = false;
    bool targetPreMark_ = false;
    std::wstring waitMessage_;
    std::vector<std::uint8_t> previewBgra_;
    int previewWidth_ = 0;
    int previewHeight_ = 0;
    bool showLivePreview_ = false;
    bool cancelled_ = false;
    bool visible_ = false;
};

}

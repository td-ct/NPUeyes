#include "overlay.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <vector>

#include <npe/calibration.hpp>

#include "text.hpp"

namespace npe::win {
namespace {

constexpr wchar_t kClassName[] = L"NpuEyesCalibrationOverlay";

ATOM registerClass() {
    static ATOM atom = 0;
    if (atom != 0) {
        return atom;
    }
    WNDCLASSW wc{};
    wc.lpfnWndProc = CalibrationOverlay::wndProc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = kClassName;
    wc.hbrBackground = static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH));
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    atom = RegisterClassW(&wc);
    if (atom == 0) {
        throw std::runtime_error("RegisterClassW failed for calibration overlay");
    }
    return atom;
}

}  // namespace

CalibrationOverlay::CalibrationOverlay() {
    registerClass();
    const int width = GetSystemMetrics(SM_CXSCREEN);
    const int height = GetSystemMetrics(SM_CYSCREEN);
    // Larger fonts than the stock GUI font so all text stays readable
    // from a distance. Sizes scale with screen height so the full
    // settings menu still fits on smaller screens.
    const int largeHeight = std::clamp(height / 34, 20, 36);
    const int smallHeight = std::clamp(height / 40, 18, 28);
    fontLarge_ = CreateFontW(largeHeight, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                             DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                             CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
    fontSmall_ = CreateFontW(smallHeight, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                             DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                             CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
    hwnd_ = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, kClassName, L"NPUeyes Kalibrierung",
                            WS_POPUP, 0, 0, width, height, nullptr, nullptr,
                            GetModuleHandleW(nullptr), this);
    if (hwnd_ == nullptr) {
        throw std::runtime_error("CreateWindowExW failed for calibration overlay");
    }
}

CalibrationOverlay::~CalibrationOverlay() {
    if (hwnd_ != nullptr) {
        DestroyWindow(hwnd_);
    }
    if (fontLarge_ != nullptr) {
        DeleteObject(fontLarge_);
    }
    if (fontSmall_ != nullptr) {
        DeleteObject(fontSmall_);
    }
}

void CalibrationOverlay::showTarget(const npe::ScreenPoint& target, const std::string& hintUtf8) {
    target_ = target;
    hint_ = utf8ToWide(hintUtf8);
    progress_ = 0.0;
    cancelled_ = false;
    visible_ = true;
    ShowWindow(hwnd_, SW_SHOW);
    SetForegroundWindow(hwnd_);
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void CalibrationOverlay::setProgress(double progress01) {
    progress_ = std::clamp(progress01, 0.0, 1.0);
    if (visible_) {
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
}

void CalibrationOverlay::setStatus(const std::string& statusUtf8) {
    status_ = utf8ToWide(statusUtf8);
    if (visible_) {
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
}

void CalibrationOverlay::setLiveGaze(double gazeX, double gazeY, bool gazeValid,
                                     bool faceFound) {
    liveGazeX_ = gazeX;
    liveGazeY_ = gazeY;
    liveGazeValid_ = gazeValid;
    liveFaceFound_ = faceFound;
    if (visible_) {
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
}

void CalibrationOverlay::setHeadPose(double yaw, double pitch, bool valid) {
    headYaw_ = yaw;
    headPitch_ = pitch;
    headPoseValid_ = valid;
    if (visible_) {
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
}

void CalibrationOverlay::setScreenMode(bool enabled) {
    screenMode_ = enabled;
    if (visible_) {
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
}

void CalibrationOverlay::setShowAllTargets(bool enabled) {
    showAllTargets_ = enabled;
    if (visible_) {
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
}

void CalibrationOverlay::setWaitMessage(const std::string& messageUtf8) {
    waitMessage_ = utf8ToWide(messageUtf8);
    if (visible_) {
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
}

void CalibrationOverlay::setLiveFrame(const CameraFrame& frame) {
    const int width = frame.width;
    const int height = frame.height;
    if (width > 0 && height > 0 &&
        frame.bgr.size() == static_cast<std::size_t>(width) * height * 3) {
        // Convert BGR24 to BGRA32 for StretchDIBits (same layout the
        // TrackingPreview window uses).
        previewBgra_.resize(static_cast<std::size_t>(width) * height * 4);
        for (std::size_t i = 0; i < static_cast<std::size_t>(width) * height; ++i) {
            previewBgra_[i * 4 + 0] = frame.bgr[i * 3 + 0];
            previewBgra_[i * 4 + 1] = frame.bgr[i * 3 + 1];
            previewBgra_[i * 4 + 2] = frame.bgr[i * 3 + 2];
            previewBgra_[i * 4 + 3] = 255;
        }
        previewWidth_ = width;
        previewHeight_ = height;
    } else {
        previewBgra_.clear();
        previewWidth_ = 0;
        previewHeight_ = 0;
    }
    if (visible_ && showLivePreview_) {
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
}

void CalibrationOverlay::setShowLivePreview(bool enabled) {
    showLivePreview_ = enabled;
    if (visible_) {
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
}

void CalibrationOverlay::setAnchorCross(const npe::ScreenPoint& pos, bool visible) {
    anchorCross_ = pos;
    anchorCrossVisible_ = visible;
    if (visible_) {
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
}

void CalibrationOverlay::setTargetPreMark(bool active) {
    targetPreMark_ = active;
    if (visible_) {
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
}

void CalibrationOverlay::hide() {
    visible_ = false;
    ShowWindow(hwnd_, SW_HIDE);
}

bool CalibrationOverlay::pumpMessages() {
    MSG message{};
    while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
        if (message.message == WM_QUIT) {
            cancelled_ = true;
        }
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
    return !cancelled_;
}

void CalibrationOverlay::paint(HDC dc) {
    RECT client{};
    GetClientRect(hwnd_, &client);
    const int width = client.right - client.left;
    const int height = client.bottom - client.top;
    if (width <= 0 || height <= 0) {
        return;
    }
    // Double buffering: the whole frame is drawn into an offscreen bitmap
    // and blitted in one operation. Without this, the per-frame updates
    // (live camera preview, progress arc) visibly flicker because every
    // single drawing operation would appear directly on the screen.
    const HDC memory = CreateCompatibleDC(dc);
    const HBITMAP bitmap = CreateCompatibleBitmap(dc, width, height);
    const HGDIOBJ oldBitmap = SelectObject(memory, bitmap);
    paintContent(memory);
    BitBlt(dc, 0, 0, width, height, memory, 0, 0, SRCCOPY);
    SelectObject(memory, oldBitmap);
    DeleteObject(bitmap);
    DeleteDC(memory);
}

void CalibrationOverlay::paintContent(HDC dc) {
    RECT client{};
    GetClientRect(hwnd_, &client);
    const int width = client.right - client.left;
    const int height = client.bottom - client.top;

    FillRect(dc, &client, static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH)));

    const int left = static_cast<int>(client.left);
    const int right = static_cast<int>(client.right);
    const HFONT smallFont = fontSmall_ != nullptr
                                ? fontSmall_
                                : static_cast<HFONT>(GetStockObject(DEFAULT_GUI_FONT));
    const HFONT largeFont = fontLarge_ != nullptr ? fontLarge_ : smallFont;
    const HGDIOBJ oldFont = SelectObject(dc, smallFont);

    const int radius = 30;

    // Draw crosshairs: either all 5 calibration targets simultaneously
    // (pre-start / post-calibration screens) or just the current target.
    std::vector<npe::ScreenPoint> drawTargets;
    if (showAllTargets_) {
        drawTargets = npe::defaultCalibrationTargets(0.05);
    } else {
        drawTargets = {target_};
    }

    for (const auto& tp : drawTargets) {
        const int centerX = static_cast<int>(tp.x * width);
        const int centerY = static_cast<int>(tp.y * height);

        HPEN pen = CreatePen(PS_SOLID, 3, RGB(255, 255, 255));
        const HGDIOBJ oldPen = SelectObject(dc, pen);
        const HGDIOBJ oldBrush = SelectObject(dc, GetStockObject(HOLLOW_BRUSH));

        MoveToEx(dc, centerX - radius * 2, centerY, nullptr);
        LineTo(dc, centerX - radius / 2, centerY);
        MoveToEx(dc, centerX + radius / 2, centerY, nullptr);
        LineTo(dc, centerX + radius * 2, centerY);
        MoveToEx(dc, centerX, centerY - radius * 2, nullptr);
        LineTo(dc, centerX, centerY - radius / 2);
        MoveToEx(dc, centerX, centerY + radius / 2, nullptr);
        LineTo(dc, centerX, centerY + radius * 2);
        Ellipse(dc, centerX - radius / 2, centerY - radius / 2, centerX + radius / 2,
                centerY + radius / 2);

        // Progress arc only for the single active target.
        if (!showAllTargets_ && progress_ > 0.0) {
            HPEN progressPen = CreatePen(PS_SOLID, 5, RGB(0, 255, 128));
            SelectObject(dc, progressPen);
            const int arcRadius = radius * 2;
            const double angle = progress_ * 2.0 * 3.14159265358979323846;
            const int endX = centerX + static_cast<int>(arcRadius * sin(angle));
            const int endY = centerY - static_cast<int>(arcRadius * cos(angle));
            Pie(dc, centerX - arcRadius, centerY - arcRadius, centerX + arcRadius,
                centerY + arcRadius, centerX, centerY - arcRadius, endX, endY);
            SelectObject(dc, oldPen);
            DeleteObject(progressPen);
        }

        // Pre-mark: the center of the active target lights up bright red
        // for 0.5s before the rotating measurement animation starts.
        if (!showAllTargets_ && targetPreMark_) {
            HBRUSH preMarkBrush = CreateSolidBrush(RGB(255, 40, 40));
            SelectObject(dc, preMarkBrush);
            SelectObject(dc, GetStockObject(NULL_PEN));
            Ellipse(dc, centerX - radius / 2, centerY - radius / 2, centerX + radius / 2,
                    centerY + radius / 2);
            SelectObject(dc, oldBrush);
            SelectObject(dc, oldPen);
            DeleteObject(preMarkBrush);
        }

        SelectObject(dc, oldPen);
        SelectObject(dc, oldBrush);
        DeleteObject(pen);
    }

    // Persistent head-alignment cross (orange): stays visible during a
    // whole calibration round so the user can keep their head aligned on
    // it while the white eye targets are sampled one at a time.
    if (anchorCrossVisible_) {
        const int anchorX = static_cast<int>(anchorCross_.x * width);
        const int anchorY = static_cast<int>(anchorCross_.y * height);
        HPEN anchorPen = CreatePen(PS_SOLID, 3, RGB(255, 165, 0));
        const HGDIOBJ oldAnchorPen = SelectObject(dc, anchorPen);
        const HGDIOBJ oldAnchorBrush = SelectObject(dc, GetStockObject(HOLLOW_BRUSH));
        MoveToEx(dc, anchorX - radius * 2, anchorY, nullptr);
        LineTo(dc, anchorX - radius / 2, anchorY);
        MoveToEx(dc, anchorX + radius / 2, anchorY, nullptr);
        LineTo(dc, anchorX + radius * 2, anchorY);
        MoveToEx(dc, anchorX, anchorY - radius * 2, nullptr);
        LineTo(dc, anchorX, anchorY - radius / 2);
        MoveToEx(dc, anchorX, anchorY + radius / 2, nullptr);
        LineTo(dc, anchorX, anchorY + radius * 2);
        Ellipse(dc, anchorX - radius / 2, anchorY - radius / 2, anchorX + radius / 2,
                anchorY + radius / 2);
        SelectObject(dc, oldAnchorPen);
        SelectObject(dc, oldAnchorBrush);
        DeleteObject(anchorPen);
    }

    // --- Small live camera preview (right edge, vertically centered) ---
    // Shown during the whole calibration so the user can check head
    // position etc. Placed at the right edge (not a corner) so it never
    // covers one of the 5 calibration targets; a center cross helps
    // judging where the head is.
    int previewLeft = right;
    if (showLivePreview_ && previewWidth_ > 0 && previewHeight_ > 0 && !previewBgra_.empty()) {
        const int maxW = std::max(160, std::min(420, width / 3));
        const int maxH = std::max(120, height / 3);
        const double scale = std::min(static_cast<double>(maxW) / previewWidth_,
                                      static_cast<double>(maxH) / previewHeight_);
        const int drawW = std::max(1, static_cast<int>(previewWidth_ * scale));
        const int drawH = std::max(1, static_cast<int>(previewHeight_ * scale));
        const int x = width - drawW - 24;
        const int y = std::max(24, (height - drawH) / 2);
        previewLeft = x;

        BITMAPINFO info{};
        info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        info.bmiHeader.biWidth = previewWidth_;
        info.bmiHeader.biHeight = -previewHeight_;  // top-down DIB
        info.bmiHeader.biPlanes = 1;
        info.bmiHeader.biBitCount = 32;
        info.bmiHeader.biCompression = BI_RGB;
        SetStretchBltMode(dc, HALFTONE);
        StretchDIBits(dc, x, y, drawW, drawH, 0, 0, previewWidth_, previewHeight_,
                      previewBgra_.data(), &info, DIB_RGB_COLORS, SRCCOPY);

        const HGDIOBJ oldPen = SelectObject(dc, GetStockObject(DC_PEN));
        const HGDIOBJ oldBrush = SelectObject(dc, GetStockObject(HOLLOW_BRUSH));
        // Center cross to judge head positioning.
        SetDCPenColor(dc, RGB(140, 140, 140));
        const int crossX = x + drawW / 2;
        const int crossY = y + drawH / 2;
        MoveToEx(dc, crossX - 14, crossY, nullptr);
        LineTo(dc, crossX + 14, crossY);
        MoveToEx(dc, crossX, crossY - 14, nullptr);
        LineTo(dc, crossX, crossY + 14);
        // Border.
        SetDCPenColor(dc, RGB(0, 255, 255));
        Rectangle(dc, x - 3, y - 3, x + drawW + 3, y + drawH + 3);
        SelectObject(dc, oldPen);
        SelectObject(dc, oldBrush);
    }

    // Large centered wait message / settings menu. The text is measured
    // first (DT_CALCRECT) so long menus are never clipped, then centered
    // vertically between the hint/status area and the bottom edge. When
    // the live preview is shown, the text area ends left of the panel.
    if (!waitMessage_.empty()) {
        const int textLeft = left + 60;
        const int textRight = std::max(textLeft + 200, std::min(right - 60, previewLeft - 30));
        // Measure with the SAME font that is used for drawing, otherwise
        // the computed height is too small and the bottom menu lines
        // (e.g. [S] Speichern) get clipped.
        SelectObject(dc, largeFont);
        RECT measure{textLeft, 0, textRight, 0};
        DrawTextW(dc, waitMessage_.c_str(), static_cast<int>(waitMessage_.size()), &measure,
                  DT_CENTER | DT_WORDBREAK | DT_CALCRECT);
        const int textHeight = measure.bottom - measure.top;

        int regionTop = 40;
        if (!hint_.empty()) {
            regionTop += 100;
        }
        if (!status_.empty()) {
            regionTop += 90;
        }
        const int regionBottom = std::max(regionTop + 100, height - 110);
        const int top = regionTop + std::max(0, (regionBottom - regionTop - textHeight) / 2);

        RECT msgRect{textLeft, top, textRight, top + textHeight};
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, RGB(0, 255, 255));
        DrawTextW(dc, waitMessage_.c_str(), static_cast<int>(waitMessage_.size()), &msgRect,
                  DT_CENTER | DT_WORDBREAK);
        SelectObject(dc, smallFont);
    }

    if (!hint_.empty()) {
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, RGB(255, 255, 255));
        RECT textRect{client.left, 30, client.right, 130};
        DrawTextW(dc, hint_.c_str(), static_cast<int>(hint_.size()), &textRect,
                  DT_CENTER | DT_WORDBREAK);
        RECT escRect{client.left, height - 84, client.right, height - 32};
        const std::wstring esc = L"Esc bricht die Kalibrierung ab";
        DrawTextW(dc, esc.c_str(), static_cast<int>(esc.size()), &escRect, DT_CENTER);
    }

    if (!status_.empty()) {
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, RGB(0, 255, 128));
        RECT statusRect{client.left, 140, client.right, 225};
        DrawTextW(dc, status_.c_str(), static_cast<int>(status_.size()), &statusRect,
                  DT_CENTER | DT_WORDBREAK);
    }

    // --- Graphical live feedback ---
    const int midX = width / 2;

    if (screenMode_) {
        // Full-screen calibrated dot: liveGazeX_/Y_ are normalized screen
        // coordinates (0.0-1.0) from the calibration mapping. The dot moves
        // across the entire window, showing where the system thinks the
        // user is looking on screen.
        if (liveFaceFound_ && liveGazeValid_) {
            const int dotX = static_cast<int>(liveGazeX_ * width);
            const int dotY = static_cast<int>(liveGazeY_ * height);
            // Outer ring for visibility.
            HBRUSH ringBrush = CreateSolidBrush(RGB(0, 255, 255));
            SelectObject(dc, ringBrush);
            SelectObject(dc, GetStockObject(NULL_PEN));
            Ellipse(dc, dotX - 16, dotY - 16, dotX + 16, dotY + 16);
            DeleteObject(ringBrush);
            // Inner white dot.
            HBRUSH dotBrush = CreateSolidBrush(RGB(255, 255, 255));
            SelectObject(dc, dotBrush);
            Ellipse(dc, dotX - 6, dotY - 6, dotX + 6, dotY + 6);
            DeleteObject(dotBrush);
        }

        // Head pose warning still applies in screen mode.
        if (liveFaceFound_ && headPoseValid_) {
            const double headMagnitude = std::sqrt(headYaw_ * headYaw_ + headPitch_ * headPitch_);
            if (headMagnitude > 0.15) {
                SetBkMode(dc, TRANSPARENT);
                SetTextColor(dc, RGB(255, 200, 0));
                const std::wstring warning = L"Kopf still halten! Nur Augen bewegen.";
                RECT warnRect{client.left, height - 130, client.right, height - 76};
                DrawTextW(dc, warning.c_str(), static_cast<int>(warning.size()), &warnRect,
                          DT_CENTER | DT_SINGLELINE);
            }
        }
        SelectObject(dc, oldFont);
        return;
    }

    // Status LED: red = no face, yellow = face but no valid gaze,
    // green = valid gaze sample being collected.
    {
        const int ledY = 220;
        const int ledRadius = 14;
        COLORREF ledColor = RGB(255, 60, 60);       // red: no face
        if (liveFaceFound_ && liveGazeValid_) {
            ledColor = RGB(0, 255, 128);             // green: valid gaze
        } else if (liveFaceFound_) {
            ledColor = RGB(255, 200, 0);             // yellow: face, no gaze
        }
        HBRUSH ledBrush = CreateSolidBrush(ledColor);
        const HGDIOBJ oldBrush = SelectObject(dc, ledBrush);
        const HGDIOBJ oldPen = SelectObject(dc, GetStockObject(NULL_PEN));
        Ellipse(dc, midX - ledRadius, ledY - ledRadius, midX + ledRadius, ledY + ledRadius);
        SelectObject(dc, oldPen);
        SelectObject(dc, oldBrush);
        DeleteObject(ledBrush);

        // Label next to the LED.
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, RGB(200, 200, 200));
        const char* label = !liveFaceFound_ ? "Kein Gesicht"
                          : liveGazeValid_ ? "Blick OK" : "Blick ungueltig";
        const std::wstring wideLabel = utf8ToWide(label);
        RECT labelRect{midX + ledRadius + 10, ledY - 16, client.right, ledY + 20};
        DrawTextW(dc, wideLabel.c_str(), static_cast<int>(wideLabel.size()), &labelRect,
                  DT_LEFT | DT_SINGLELINE);
    }

    // Live gaze dot: shows where the system currently thinks the user is
    // looking. Mapped from iris offset (-1..1) to a box around screen center.
    if (liveFaceFound_) {
        const int gazeBoxSize = 200;
        const int gazeCenterX = midX;
        const int gazeCenterY = 320;
        // Draw the bounding box.
        const HGDIOBJ oldPen = SelectObject(dc, GetStockObject(DC_PEN));
        SetDCPenColor(dc, RGB(80, 80, 80));
        const HGDIOBJ oldBrush = SelectObject(dc, GetStockObject(HOLLOW_BRUSH));
        Rectangle(dc, gazeCenterX - gazeBoxSize / 2, gazeCenterY - gazeBoxSize / 2,
                  gazeCenterX + gazeBoxSize / 2, gazeCenterY + gazeBoxSize / 2);

        // Draw crosshair at center.
        MoveToEx(dc, gazeCenterX - 10, gazeCenterY, nullptr);
        LineTo(dc, gazeCenterX + 10, gazeCenterY);
        MoveToEx(dc, gazeCenterX, gazeCenterY - 10, nullptr);
        LineTo(dc, gazeCenterX, gazeCenterY + 10);

        // Draw the live gaze dot.
        if (liveGazeValid_) {
            // Gaze values are normalized by inter-ocular distance (smaller
            // range than the old eye-width normalization), so use a larger
            // visual multiplier to keep the dot movement visible.
            const int dotX = gazeCenterX + static_cast<int>(liveGazeX_ * gazeBoxSize * 1.5);
            const int dotY = gazeCenterY + static_cast<int>(liveGazeY_ * gazeBoxSize * 1.5);
            HBRUSH dotBrush = CreateSolidBrush(RGB(0, 255, 255));
            SelectObject(dc, dotBrush);
            SelectObject(dc, GetStockObject(NULL_PEN));
            Ellipse(dc, dotX - 8, dotY - 8, dotX + 8, dotY + 8);
            DeleteObject(dotBrush);
        }
        SelectObject(dc, oldPen);
        SelectObject(dc, oldBrush);

        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, RGB(140, 140, 140));
        const std::wstring gazeLabel = L"Live-Blick (Iris-Offset)";
        RECT gazeLabelRect{gazeCenterX - gazeBoxSize, gazeCenterY + gazeBoxSize / 2 + 10,
                           gazeCenterX + gazeBoxSize, gazeCenterY + gazeBoxSize / 2 + 44};
        DrawTextW(dc, gazeLabel.c_str(), static_cast<int>(gazeLabel.size()), &gazeLabelRect,
                  DT_CENTER | DT_SINGLELINE);
    }

    // Head pose indicator: orange dot shows head yaw/pitch. When this moves,
    // the user is turning their head instead of just moving their eyes,
    // which corrupts calibration. Warn when head movement is detected.
    if (liveFaceFound_ && headPoseValid_) {
        const int headBoxSize = 120;
        const int headCenterX = midX;
        const int headCenterY = 520;

        const HGDIOBJ oldPen = SelectObject(dc, GetStockObject(DC_PEN));
        SetDCPenColor(dc, RGB(80, 80, 80));
        const HGDIOBJ oldBrush = SelectObject(dc, GetStockObject(HOLLOW_BRUSH));
        Rectangle(dc, headCenterX - headBoxSize / 2, headCenterY - headBoxSize / 2,
                  headCenterX + headBoxSize / 2, headCenterY + headBoxSize / 2);

        // Center crosshair.
        MoveToEx(dc, headCenterX - 6, headCenterY, nullptr);
        LineTo(dc, headCenterX + 6, headCenterY);
        MoveToEx(dc, headCenterX, headCenterY - 6, nullptr);
        LineTo(dc, headCenterX, headCenterY + 6);

        // Head pose dot (orange). Scale: yaw/pitch are normalized by
        // inter-ocular distance, typically in [-0.5, 0.5] for moderate turns.
        const double headScale = headBoxSize * 0.5 / 0.5;  // map [-0.5,0.5] to box
        const int dotX = headCenterX + static_cast<int>(headYaw_ * headScale);
        const int dotY = headCenterY + static_cast<int>(headPitch_ * headScale);
        HBRUSH dotBrush = CreateSolidBrush(RGB(255, 165, 0));
        SelectObject(dc, dotBrush);
        SelectObject(dc, GetStockObject(NULL_PEN));
        Ellipse(dc, dotX - 6, dotY - 6, dotX + 6, dotY + 6);
        DeleteObject(dotBrush);
        SelectObject(dc, oldPen);
        SelectObject(dc, oldBrush);

        // Label.
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, RGB(140, 140, 140));
        const std::wstring headLabel = L"Kopfposition (orange)";
        RECT headLabelRect{headCenterX - headBoxSize, headCenterY + headBoxSize / 2 + 6,
                           headCenterX + headBoxSize, headCenterY + headBoxSize / 2 + 40};
        DrawTextW(dc, headLabel.c_str(), static_cast<int>(headLabel.size()), &headLabelRect,
                  DT_CENTER | DT_SINGLELINE);

        // Warning when head is significantly off-center.
        const double headMagnitude = std::sqrt(headYaw_ * headYaw_ + headPitch_ * headPitch_);
        if (headMagnitude > 0.15) {
            SetTextColor(dc, RGB(255, 200, 0));
            const std::wstring warning = L"Kopf still halten! Nur Augen bewegen.";
            RECT warnRect{client.left, headCenterY + headBoxSize / 2 + 32,
                          client.right, headCenterY + headBoxSize / 2 + 66};
            DrawTextW(dc, warning.c_str(), static_cast<int>(warning.size()), &warnRect,
                      DT_CENTER | DT_SINGLELINE);
        }
    }

    SelectObject(dc, oldFont);
}

LRESULT CALLBACK CalibrationOverlay::wndProc(HWND hwnd, UINT message, WPARAM wParam,
                                             LPARAM lParam) {
    CalibrationOverlay* self = nullptr;
    if (message == WM_NCCREATE) {
        const auto* create = reinterpret_cast<const CREATESTRUCTW*>(lParam);
        self = static_cast<CalibrationOverlay*>(create->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        self->hwnd_ = hwnd;
    } else {
        self = reinterpret_cast<CalibrationOverlay*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }
    if (self == nullptr) {
        return DefWindowProcW(hwnd, message, wParam, lParam);
    }
    switch (message) {
    case WM_ERASEBKGND:
        // The background is fully redrawn by the double-buffered paint;
        // erasing here would cause visible flicker on every frame update.
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps{};
        const HDC dc = BeginPaint(hwnd, &ps);
        self->paint(dc);
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_KEYDOWN:
        if (wParam == VK_ESCAPE) {
            self->cancelled_ = true;
            self->hide();
        }
        return 0;
    case WM_CLOSE:
        self->cancelled_ = true;
        self->hide();
        return 0;
    default:
        return DefWindowProcW(hwnd, message, wParam, lParam);
    }
}

}  // namespace npe::win

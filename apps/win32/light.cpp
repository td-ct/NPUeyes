#include "light.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <stdexcept>

namespace npe::win {
namespace {

constexpr wchar_t kClassName[] = L"NpuEyesScreenLight";

ATOM registerClass() {
    static ATOM atom = 0;
    if (atom != 0) {
        return atom;
    }
    WNDCLASSW wc{};
    wc.lpfnWndProc = ScreenLight::wndProc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = kClassName;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    atom = RegisterClassW(&wc);
    if (atom == 0) {
        throw std::runtime_error("RegisterClassW failed for screen light");
    }
    return atom;
}

// Original display gamma ramp, saved on first applyScreenGamma call.
WORD g_originalRamp[3][256];
bool g_rampSaved = false;

}  // namespace

double measureFrameBrightness(const CameraFrame& frame) {
    if (frame.width <= 0 || frame.height <= 0 || frame.bgr.empty()) {
        return 0.0;
    }
    // Subsample on a ~64x64 grid; mean Rec.601 luma of the BGR pixels.
    const int stepX = std::max(1, frame.width / 64);
    const int stepY = std::max(1, frame.height / 64);
    double sum = 0.0;
    int count = 0;
    for (int y = 0; y < frame.height; y += stepY) {
        for (int x = 0; x < frame.width; x += stepX) {
            const std::uint8_t* pixel =
                &frame.bgr[(static_cast<std::size_t>(y) * frame.width + x) * 3];
            sum += 0.114 * pixel[0] + 0.587 * pixel[1] + 0.299 * pixel[2];
            ++count;
        }
    }
    return count > 0 ? (sum / static_cast<double>(count)) / 255.0 : 0.0;
}

bool applyScreenGamma(double gamma) {
    HDC dc = CreateDCW(L"DISPLAY", nullptr, nullptr, nullptr);
    if (dc == nullptr) {
        return false;
    }
    if (!g_rampSaved) {
        if (!GetDeviceGammaRamp(dc, g_originalRamp)) {
            DeleteDC(dc);
            return false;
        }
        g_rampSaved = true;
    }
    WORD ramp[3][256];
    for (int channel = 0; channel < 3; ++channel) {
        for (int i = 0; i < 256; ++i) {
            const double normalized = i / 255.0;
            const double boosted = std::pow(normalized, gamma);
            ramp[channel][i] =
                static_cast<WORD>(std::clamp(boosted * 65535.0, 0.0, 65535.0));
        }
    }
    const BOOL ok = SetDeviceGammaRamp(dc, ramp);
    DeleteDC(dc);
    return ok == TRUE;
}

void restoreScreenGamma() {
    if (!g_rampSaved) {
        return;
    }
    HDC dc = CreateDCW(L"DISPLAY", nullptr, nullptr, nullptr);
    if (dc != nullptr) {
        SetDeviceGammaRamp(dc, g_originalRamp);
        DeleteDC(dc);
    }
    g_rampSaved = false;
}

ScreenLight::ScreenLight() {
    registerClass();
    // Cover the work area so the taskbar stays usable and visible.
    RECT workArea{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &workArea, 0);
    left_ = workArea.left;
    top_ = workArea.top;
    width_ = workArea.right - workArea.left;
    height_ = workArea.bottom - workArea.top;

    // Physical scale: pixels per cm from the display's physical size,
    // falling back to 96 DPI when the driver reports no physical size.
    {
        HDC dc = GetDC(nullptr);
        const int horzMm = GetDeviceCaps(dc, HORZSIZE);
        const int vertMm = GetDeviceCaps(dc, VERTSIZE);
        const int pxW = GetDeviceCaps(dc, HORZRES);
        const int pxH = GetDeviceCaps(dc, VERTRES);
        ReleaseDC(nullptr, dc);
        pxPerCmX_ = horzMm > 0 ? pxW / (horzMm / 10.0) : 96.0 / 2.54;
        pxPerCmY_ = vertMm > 0 ? pxH / (vertMm / 10.0) : 96.0 / 2.54;
    }
    cutRadiusPx_ = 3.0 * (pxPerCmX_ + pxPerCmY_) / 2.0;

    // Sectors of ~4cm along each edge, equal sizes per edge; the last
    // sector absorbs the remainder, so lengths may differ minimally.
    const int hCount =
        std::max(1, static_cast<int>(std::lround(width_ / (4.0 * pxPerCmX_))));
    for (int i = 0; i < hCount; ++i) {
        const int x0 = static_cast<int>(std::lround(i * width_ / static_cast<double>(hCount)));
        const int x1 =
            static_cast<int>(std::lround((i + 1) * width_ / static_cast<double>(hCount)));
        horizontalSectors_.push_back({x0, x1});
    }
    const int vCount =
        std::max(1, static_cast<int>(std::lround(height_ / (4.0 * pxPerCmY_))));
    for (int i = 0; i < vCount; ++i) {
        const int y0 = static_cast<int>(std::lround(i * height_ / static_cast<double>(vCount)));
        const int y1 =
            static_cast<int>(std::lround((i + 1) * height_ / static_cast<double>(vCount)));
        verticalSectors_.push_back({y0, y1});
    }

    // Layered + transparent: per-pixel alpha and click-through, so the
    // screen center stays fully usable while the light is on.
    hwnd_ = CreateWindowExW(WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOPMOST |
                                WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW,
                            kClassName, L"NPUeyes Bildschirmlicht", WS_POPUP, left_, top_,
                            width_, height_, nullptr, nullptr, GetModuleHandleW(nullptr), this);
    if (hwnd_ == nullptr) {
        throw std::runtime_error("CreateWindowExW failed for screen light");
    }
}

ScreenLight::~ScreenLight() {
    if (hwnd_ != nullptr) {
        DestroyWindow(hwnd_);
    }
}

void ScreenLight::update(int stripWidthPx, double intensity01) {
    if (stripWidthPx <= 0) {
        hide();
        return;
    }
    // Quantize intensity to 20 steps so continuous brightness changes do
    // not re-render the fullscreen layered window every frame.
    const int step = std::clamp(static_cast<int>(std::lround(intensity01 * 20.0)), 1, 20);
    const POINT mouse = effectivePointer();
    const bool mouseMoved = std::abs(mouse.x - lastMouseX_) > 2 ||
                            std::abs(mouse.y - lastMouseY_) > 2;
    if (visible_ && stripWidthPx == stripWidth_ && step == intensityStep_ && !mouseMoved) {
        return;
    }
    lastMouseX_ = mouse.x;
    lastMouseY_ = mouse.y;
    stripWidth_ = stripWidthPx;
    intensityStep_ = step;
    if (!visible_) {
        visible_ = true;
        ShowWindow(hwnd_, SW_SHOW);
    }
    render();
}

void ScreenLight::hide() {
    if (visible_) {
        visible_ = false;
        ShowWindow(hwnd_, SW_HIDE);
    }
    stripWidth_ = 0;
    intensityStep_ = -1;
}

void ScreenLight::raiseToTop() {
    if (hwnd_ != nullptr && visible_) {
        SetWindowPos(hwnd_, HWND_TOPMOST, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    }
}

void ScreenLight::setVirtualPointer(double x01, double y01, bool active) {
    virtualPointerActive_ = active;
    if (active) {
        // x01/y01 are normalized over the full screen (same convention as
        // the calibration overlay's gaze dot); store as screen pixels.
        const int screenW = GetSystemMetrics(SM_CXSCREEN);
        const int screenH = GetSystemMetrics(SM_CYSCREEN);
        virtualPointerScreenX_ = static_cast<LONG>(x01 * screenW);
        virtualPointerScreenY_ = static_cast<LONG>(y01 * screenH);
    }
}

POINT ScreenLight::effectivePointer() const {
    if (virtualPointerActive_) {
        POINT pt{virtualPointerScreenX_, virtualPointerScreenY_};
        return pt;
    }
    POINT pt{};
    GetCursorPos(&pt);
    return pt;
}

bool ScreenLight::pumpMessages() {
    MSG message{};
    while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
        if (message.message == WM_QUIT) {
            return false;
        }
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
    return true;
}

void ScreenLight::render() {
    if (hwnd_ == nullptr || stripWidth_ <= 0 || width_ <= 0 || height_ <= 0) {
        return;
    }
    const int strip = std::min(stripWidth_, std::min(width_, height_) / 2);
    const BYTE baseAlpha =
        static_cast<BYTE>(std::clamp(intensityStep_ * 255 / 20, 0, 255));

    const POINT mouse = effectivePointer();
    const double mx = mouse.x - left_;
    const double my = mouse.y - top_;

    HDC screenDc = GetDC(nullptr);
    HDC memDc = CreateCompatibleDC(screenDc);
    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = width_;
    bmi.bmiHeader.biHeight = -height_;  // top-down
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;
    void* bits = nullptr;
    HBITMAP dib = CreateDIBSection(memDc, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (dib == nullptr || bits == nullptr) {
        DeleteDC(memDc);
        ReleaseDC(nullptr, screenDc);
        return;
    }
    const HGDIOBJ oldBitmap = SelectObject(memDc, dib);
    // Fully transparent center, bright white border with per-pixel alpha.
    std::memset(bits, 0, static_cast<std::size_t>(width_) * height_ * 4);

    auto fillRect = [&](int x0, int y0, int x1, int y1, BYTE alpha) {
        if (alpha == 0 || x1 <= x0 || y1 <= y0) {
            return;
        }
        for (int y = y0; y < y1; ++y) {
            std::uint8_t* row = static_cast<std::uint8_t*>(bits) +
                                (static_cast<std::size_t>(y) * width_ + x0) * 4;
            for (int x = x0; x < x1; ++x) {
                row[0] = 255;  // B
                row[1] = 255;  // G
                row[2] = 255;  // R
                row[3] = alpha;
                row += 4;
            }
        }
    };
    // Sectors closer than 3cm to the mouse position are switched off.
    const double cutSquared = cutRadiusPx_ * cutRadiusPx_;
    auto sectorAlpha = [&](double x0, double y0, double x1, double y1) -> BYTE {
        const double cx = std::clamp(mx, x0, x1);
        const double cy = std::clamp(my, y0, y1);
        const double dx = mx - cx;
        const double dy = my - cy;
        return (dx * dx + dy * dy) < cutSquared ? 0 : baseAlpha;
    };

    for (const auto& sector : horizontalSectors_) {
        const int x0 = sector.first;
        const int x1 = sector.second;
        fillRect(x0, 0, x1, strip, sectorAlpha(x0, 0, x1, strip));  // top
        fillRect(x0, height_ - strip, x1, height_,
                 sectorAlpha(x0, height_ - strip, x1, height_));  // bottom
    }
    for (const auto& sector : verticalSectors_) {
        // Left/right strips span between the top/bottom strips so the
        // corners belong to the horizontal sectors only.
        const int y0 = std::max(sector.first, strip);
        const int y1 = std::min(sector.second, height_ - strip);
        fillRect(0, y0, strip, y1, sectorAlpha(0, y0, strip, y1));  // left
        fillRect(width_ - strip, y0, width_, y1,
                 sectorAlpha(width_ - strip, y0, width_, y1));  // right
    }

    POINT srcPoint{0, 0};
    POINT dstPoint{left_, top_};
    SIZE size{width_, height_};
    BLENDFUNCTION blend{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
    UpdateLayeredWindow(hwnd_, screenDc, &dstPoint, &size, memDc, &srcPoint, 0, &blend,
                        ULW_ALPHA);

    SelectObject(memDc, oldBitmap);
    DeleteObject(dib);
    DeleteDC(memDc);
    ReleaseDC(nullptr, screenDc);
}

LRESULT CALLBACK ScreenLight::wndProc(HWND hwnd, UINT message, WPARAM wParam,
                                      LPARAM lParam) {
    ScreenLight* self = nullptr;
    if (message == WM_NCCREATE) {
        const auto* create = reinterpret_cast<const CREATESTRUCTW*>(lParam);
        self = static_cast<ScreenLight*>(create->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        self->hwnd_ = hwnd;
    } else {
        self = reinterpret_cast<ScreenLight*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }
    if (self == nullptr) {
        return DefWindowProcW(hwnd, message, wParam, lParam);
    }
    switch (message) {
    case WM_CLOSE:
        self->hide();
        return 0;
    default:
        return DefWindowProcW(hwnd, message, wParam, lParam);
    }
}

}  // namespace npe::win

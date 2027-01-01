#include "preview.hpp"

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <initializer_list>
#include <sstream>
#include <stdexcept>
#include <utility>

#include <npe/landmarks.hpp>

#include "text.hpp"

namespace npe::win {
namespace {

constexpr wchar_t kClassName[] = L"NpuEyesTrackingPreview";

ATOM registerClass() {
    static ATOM atom = 0;
    if (atom != 0) {
        return atom;
    }
    WNDCLASSW wc{};
    wc.lpfnWndProc = TrackingPreview::wndProc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = kClassName;
    wc.hbrBackground = static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH));
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    atom = RegisterClassW(&wc);
    if (atom == 0) {
        throw std::runtime_error("RegisterClassW failed for tracking preview");
    }
    return atom;
}

std::string number(double value) {
    std::ostringstream output;
    output << std::fixed << std::setprecision(2) << value;
    return output.str();
}

void text(HDC dc, int x, int y, const std::string& value, COLORREF color) {
    SetTextColor(dc, color);
    const std::wstring wide = utf8ToWide(value);
    TextOutW(dc, x, y, wide.c_str(), static_cast<int>(wide.size()));
}

}

TrackingPreview::TrackingPreview() {
    registerClass();
    hwnd_ = CreateWindowExW(0, kClassName, L"NPUeyes Live-Tracking",
                            WS_OVERLAPPEDWINDOW | WS_VISIBLE,
                            CW_USEDEFAULT, CW_USEDEFAULT, 1200, 760,
                            nullptr, nullptr, GetModuleHandleW(nullptr), this);
    if (hwnd_ == nullptr) {
        throw std::runtime_error("CreateWindowExW failed for tracking preview");
    }
    visible_ = true;
}

TrackingPreview::~TrackingPreview() {
    if (hwnd_ != nullptr) {
        DestroyWindow(hwnd_);
    }
}

void TrackingPreview::update(PreviewState state) {
    if (closed_) {
        return;
    }
    state_ = std::move(state);
    const int width = state_.frame.width;
    const int height = state_.frame.height;
    if (width > 0 && height > 0 &&
        state_.frame.bgr.size() == static_cast<std::size_t>(width) * height * 3) {
        bgra_.resize(static_cast<std::size_t>(width) * height * 4);
        for (std::size_t i = 0; i < static_cast<std::size_t>(width) * height; ++i) {
            bgra_[i * 4 + 0] = state_.frame.bgr[i * 3 + 0];
            bgra_[i * 4 + 1] = state_.frame.bgr[i * 3 + 1];
            bgra_[i * 4 + 2] = state_.frame.bgr[i * 3 + 2];
            bgra_[i * 4 + 3] = 255;
        }
    } else {
        bgra_.clear();
        state_.frame.width = 0;
        state_.frame.height = 0;
    }
    if (!visible_) {
        visible_ = true;
        ShowWindow(hwnd_, SW_SHOW);
    }
    InvalidateRect(hwnd_, nullptr, FALSE);
}

bool TrackingPreview::pumpMessages() {
    MSG message{};
    while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
        if (message.message == WM_QUIT) {
            closed_ = true;
        }
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
    return !closed_;
}

bool TrackingPreview::closed() const {
    return closed_;
}

void TrackingPreview::setZoomLevel(double zoom) {
    zoomLevel_ = std::clamp(zoom, 1.0, 4.0);
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void TrackingPreview::paint(HDC dc) {
    RECT client{};
    GetClientRect(hwnd_, &client);
    const int width = client.right - client.left;
    const int height = client.bottom - client.top;
    if (width <= 0 || height <= 0) {
        return;
    }
    const HDC memory = CreateCompatibleDC(dc);
    const HBITMAP bitmap = CreateCompatibleBitmap(dc, width, height);
    const HGDIOBJ oldBitmap = SelectObject(memory, bitmap);
    paintContent(memory);
    BitBlt(dc, 0, 0, width, height, memory, 0, 0, SRCCOPY);
    SelectObject(memory, oldBitmap);
    DeleteObject(bitmap);
    DeleteDC(memory);
}

void TrackingPreview::paintContent(HDC dc) {
    RECT client{};
    GetClientRect(hwnd_, &client);
    const int width = client.right - client.left;
    const int height = client.bottom - client.top;
    HBRUSH background = CreateSolidBrush(RGB(18, 20, 24));
    FillRect(dc, &client, background);
    DeleteObject(background);
    SetBkMode(dc, TRANSPARENT);
    SelectObject(dc, GetStockObject(DEFAULT_GUI_FONT));

    const int statusWidth = std::min(340, std::max(220, width / 3));
    const int videoWidth = std::max(1, width - statusWidth);
    int offsetX = 0;
    int offsetY = 0;
    double scale = 0.0;
    int drawWidth = 0;
    int drawHeight = 0;
    if (state_.frame.width > 0 && state_.frame.height > 0 && !bgra_.empty()) {
        scale = std::min((videoWidth - 20.0) / state_.frame.width,
                         (height - 20.0) / state_.frame.height);
        scale = std::max(scale, 0.001);
        drawWidth = std::max(1, static_cast<int>(state_.frame.width * scale));
        drawHeight = std::max(1, static_cast<int>(state_.frame.height * scale));
        offsetX = (videoWidth - drawWidth) / 2;
        offsetY = (height - drawHeight) / 2;

        BITMAPINFO info{};
        info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        info.bmiHeader.biWidth = state_.frame.width;
        info.bmiHeader.biHeight = -state_.frame.height;
        info.bmiHeader.biPlanes = 1;
        info.bmiHeader.biBitCount = 32;
        info.bmiHeader.biCompression = BI_RGB;
        SetStretchBltMode(dc, HALFTONE);
        StretchDIBits(dc, offsetX, offsetY, drawWidth, drawHeight,
                      0, 0, state_.frame.width, state_.frame.height,
                      bgra_.data(), &info, DIB_RGB_COLORS, SRCCOPY);
    } else {
        text(dc, 20, 20, "Warte auf Kamera...", RGB(220, 220, 220));
    }

    const auto mapPoint = [&](const Point2f& point) {
        return POINT{offsetX + static_cast<LONG>(point.x * scale),
                     offsetY + static_cast<LONG>(point.y * scale)};
    };
    HPEN meshPen = CreatePen(PS_SOLID, 1, RGB(60, 220, 240));
    HPEN irisPen = CreatePen(PS_SOLID, 2, RGB(255, 210, 40));
    HPEN gazePen = CreatePen(PS_SOLID, 3, RGB(255, 80, 80));
    const HGDIOBJ oldPen = SelectObject(dc, meshPen);
    if (state_.engine.faceFound && scale > 0.0) {
        const HRGN videoClip = CreateRectRgn(offsetX, offsetY, offsetX + drawWidth,
                                             offsetY + drawHeight);
        SelectClipRgn(dc, videoClip);
        for (const auto& point : state_.engine.landmarks.points) {
            const POINT mapped = mapPoint(point);
            SetPixel(dc, mapped.x, mapped.y, RGB(100, 220, 255));
        }
        const auto path = [&](std::initializer_list<std::size_t> indices, HPEN pen) {
            SelectObject(dc, pen);
            std::vector<POINT> points;
            for (const std::size_t index : indices) {
                points.push_back(mapPoint(state_.engine.landmarks[index]));
            }
            if (points.size() > 1) {
                Polyline(dc, points.data(), static_cast<int>(points.size()));
            }
        };
        using namespace npe::lm;
        path({kRightEyeOuter, kRightEyeTop0, kRightEyeTop1, kRightEyeInner,
              kRightEyeBottom1, kRightEyeBottom0, kRightEyeOuter}, meshPen);
        path({kLeftEyeOuter, kLeftEyeTop0, kLeftEyeTop1, kLeftEyeInner,
              kLeftEyeBottom1, kLeftEyeBottom0, kLeftEyeOuter}, meshPen);
        path({kMouthCornerRight, kUpperLipRight, kUpperLipTop, kUpperLipLeft,
              kMouthCornerLeft, kLowerLipLeft, kLowerLipBottom, kLowerLipRight,
              kMouthCornerRight}, meshPen);
        path({kInnerUpperLip, kInnerLowerLip}, irisPen);
        path({kRightEyebrow[0], kRightEyebrow[1], kRightEyebrow[2],
              kRightEyebrow[3], kRightEyebrow[4]}, meshPen);
        path({kLeftEyebrow[0], kLeftEyebrow[1], kLeftEyebrow[2],
              kLeftEyebrow[3], kLeftEyebrow[4]}, meshPen);
        path({kRightIrisRing[0], kRightIrisRing[1], kRightIrisRing[2],
              kRightIrisRing[3], kRightIrisRing[0]}, irisPen);
        path({kLeftIrisRing[0], kLeftIrisRing[1], kLeftIrisRing[2],
              kLeftIrisRing[3], kLeftIrisRing[0]}, irisPen);

        if (state_.gaze.valid) {
            const Point2f center = midpoint(state_.engine.landmarks[kRightIrisCenter],
                                            state_.engine.landmarks[kLeftIrisCenter]);
            const POINT start = mapPoint(center);
            // Clamp gaze to a sane display range. The raw iris offset is
            // normalized by eye height (very small in pixels), so noise
            // produces large values that would shoot the line off-screen.
            const double gx = std::clamp(static_cast<double>(state_.gaze.x), -1.0, 1.0);
            const double gy = std::clamp(static_cast<double>(state_.gaze.y), -1.0, 1.0);
            const POINT end{start.x + static_cast<LONG>(gx * 100.0),
                            start.y + static_cast<LONG>(gy * 100.0)};
            SelectObject(dc, gazePen);
            MoveToEx(dc, start.x, start.y, nullptr);
            LineTo(dc, end.x, end.y);
            Ellipse(dc, end.x - 4, end.y - 4, end.x + 4, end.y + 4);
        }
        SelectClipRgn(dc, nullptr);
        DeleteObject(videoClip);
    }
    SelectObject(dc, oldPen);
    DeleteObject(meshPen);
    DeleteObject(irisPen);
    DeleteObject(gazePen);

    const int x = videoWidth + 14;
    int y = 14;
    const COLORREF white = RGB(235, 235, 235);
    const COLORREF muted = RGB(145, 150, 155);
    const COLORREF green = RGB(80, 230, 140);
    text(dc, x, y, "NPUeyes Live-Tracking", white);
    y += 26;
    text(dc, x, y, state_.actionsEnabled ? "MODUS: STEUERUNG AKTIV" : "MODUS: NUR VORSCHAU",
         state_.actionsEnabled ? RGB(255, 150, 90) : green);
    y += 24;
    text(dc, x, y, "Device: " + state_.device, muted);
    y += 22;
    text(dc, x, y, "FPS: " + number(state_.fps), white);
    y += 22;
    text(dc, x, y, "Zoom: " + number(state_.zoomLevel) + "x  (+/-)", white);
    y += 22;
    text(dc, x, y, state_.engine.faceFound ? "Gesicht: gefunden" : "Gesicht: nicht gefunden",
         state_.engine.faceFound ? green : RGB(255, 120, 100));
    y += 22;
    text(dc, x, y, "Konfidenz: " + number(state_.engine.confidence * 100.0) + " %", white);
    y += 30;
    text(dc, x, y, "EAR L/R: " + number(state_.metrics.leftEar) + " / " +
                       number(state_.metrics.rightEar), white);
    y += 22;
    text(dc, x, y, "Mund offen: " + number(state_.metrics.mouthOpen), white);
    y += 22;
    text(dc, x, y, "Laecheln: " + number(state_.metrics.smile), white);
    y += 22;
    text(dc, x, y, "Brauen L/R: " + number(state_.metrics.browLeft) + " / " +
                       number(state_.metrics.browRight), white);
    y += 22;
    text(dc, x, y, state_.gaze.valid
                       ? "Blick: " + number(state_.gaze.x) + " / " + number(state_.gaze.y)
                       : "Blick: --", white);
    y += 22;
    text(dc, x, y, state_.hasScreen
                       ? "Screen: " + number(state_.screen.x) + " / " + number(state_.screen.y)
                       : "Screen: nicht kalibriert", white);
    y += 32;
    text(dc, x, y, "MIMIK", muted);
    y += 24;
    struct GestureRow {
        const char* label;
        bool active;
    };
    const GestureRow rows[] = {
        {"Blinzeln links", state_.gestures.blinkLeft},
        {"Blinzeln rechts", state_.gestures.blinkRight},
        {"Mund auf", state_.gestures.mouthOpen},
        {"Laecheln", state_.gestures.smile},
        {"Mundwinkel links", state_.gestures.mouthCornerLeft},
        {"Mundwinkel rechts", state_.gestures.mouthCornerRight},
        {"Augenbrauen hoch", state_.gestures.eyebrowsUp},
        {"Geschockt", state_.gestures.shock},
    };
    HBRUSH activeBrush = CreateSolidBrush(green);
    const HGDIOBJ oldBrush = SelectObject(dc, activeBrush);
    for (const auto& row : rows) {
        if (row.active) {
            SelectObject(dc, activeBrush);
            Ellipse(dc, x, y + 4, x + 10, y + 14);
        }
        text(dc, x + 20, y, row.label, row.active ? green : muted);
        y += 23;
    }
    SelectObject(dc, oldBrush);
    DeleteObject(activeBrush);
    y += 8;
    text(dc, x, y, "Esc/Q oder Fenster schliessen: Ende", muted);
}

LRESULT CALLBACK TrackingPreview::wndProc(HWND hwnd, UINT message, WPARAM wParam,
                                          LPARAM lParam) {
    TrackingPreview* self = nullptr;
    if (message == WM_NCCREATE) {
        const auto* create = reinterpret_cast<const CREATESTRUCTW*>(lParam);
        self = static_cast<TrackingPreview*>(create->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        self->hwnd_ = hwnd;
    } else {
        self = reinterpret_cast<TrackingPreview*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }
    if (self == nullptr) {
        return DefWindowProcW(hwnd, message, wParam, lParam);
    }
    switch (message) {
    case WM_PAINT: {
        PAINTSTRUCT ps{};
        const HDC dc = BeginPaint(hwnd, &ps);
        self->paint(dc);
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_ERASEBKGND:
        return 1;
    case WM_KEYDOWN:
        if (wParam == VK_ESCAPE || wParam == 'Q') {
            self->closed_ = true;
            ShowWindow(hwnd, SW_HIDE);
        }
        return 0;
    case WM_CLOSE:
        self->closed_ = true;
        ShowWindow(hwnd, SW_HIDE);
        return 0;
    default:
        return DefWindowProcW(hwnd, message, wParam, lParam);
    }
}

}

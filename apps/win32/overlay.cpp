#include "overlay.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>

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
}

void CalibrationOverlay::showTarget(const npe::ScreenPoint& target, const std::string& hintUtf8) {
    target_ = target;
    hint_ = utf8ToWide(hintUtf8);
    progress_ = 0.0;
    cancelled_ = false;
    visible_ = true;
    ShowWindow(hwnd_, SW_SHOW);
    SetForegroundWindow(hwnd_);
    InvalidateRect(hwnd_, nullptr, TRUE);
}

void CalibrationOverlay::setProgress(double progress01) {
    progress_ = std::clamp(progress01, 0.0, 1.0);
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

    FillRect(dc, &client, static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH)));

    const int centerX = static_cast<int>(target_.x * width);
    const int centerY = static_cast<int>(target_.y * height);
    const int radius = 30;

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

    if (progress_ > 0.0) {
        HPEN progressPen = CreatePen(PS_SOLID, 5, RGB(0, 255, 128));
        SelectObject(dc, progressPen);
        // Progress arc around the crosshair, starting at 12 o'clock.
        const int arcRadius = radius * 2;
        const double angle = progress_ * 2.0 * 3.14159265358979323846;
        const int endX = centerX + static_cast<int>(arcRadius * sin(angle));
        const int endY = centerY - static_cast<int>(arcRadius * cos(angle));
        Pie(dc, centerX - arcRadius, centerY - arcRadius, centerX + arcRadius,
            centerY + arcRadius, centerX, centerY - arcRadius, endX, endY);
        SelectObject(dc, oldPen);
        DeleteObject(progressPen);
    }

    SelectObject(dc, oldPen);
    SelectObject(dc, oldBrush);
    DeleteObject(pen);

    if (!hint_.empty()) {
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, RGB(255, 255, 255));
        RECT textRect{client.left, 40, client.right, 120};
        DrawTextW(dc, hint_.c_str(), static_cast<int>(hint_.size()), &textRect,
                  DT_CENTER | DT_WORDBREAK);
        RECT escRect{client.left, height - 80, client.right, height - 40};
        const std::wstring esc = L"Esc bricht die Kalibrierung ab";
        DrawTextW(dc, esc.c_str(), static_cast<int>(esc.size()), &escRect, DT_CENTER);
    }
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

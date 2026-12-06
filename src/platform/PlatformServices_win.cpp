// Windows-specific parts of PlatformServices.
#include "PlatformServices.h"

#include "core/Logger.h"

#include <QWindow>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <dwmapi.h>

namespace flipx {

namespace {
// DWMWA_USE_IMMERSIVE_DARK_MODE is 20 on Windows 10 20H1+ and Windows 11;
// builds 17763..18985 used the undocumented value 19.
constexpr DWORD kImmersiveDarkMode = 20;
constexpr DWORD kImmersiveDarkModeLegacy = 19;
} // namespace

void PlatformServices::applyWindowTheme(QWindow* window, bool dark)
{
    if (!window)
        return;
    // winId() creates the native window if needed.
    const auto hwnd = reinterpret_cast<HWND>(window->winId());
    if (!hwnd)
        return;

    const BOOL value = dark ? TRUE : FALSE;
    HRESULT hr = DwmSetWindowAttribute(hwnd, kImmersiveDarkMode, &value, sizeof(value));
    if (FAILED(hr))
        hr = DwmSetWindowAttribute(hwnd, kImmersiveDarkModeLegacy, &value, sizeof(value));
    if (FAILED(hr)) {
        // Older Windows versions: the title bar simply stays light.
        qCDebug(lcPlatform) << "DwmSetWindowAttribute(immersive dark mode) failed, hr =" << Qt::hex << hr;
        return;
    }
    // Make the non-client area repaint with the new colours right away.
    SetWindowPos(hwnd, nullptr, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
}

} // namespace flipx

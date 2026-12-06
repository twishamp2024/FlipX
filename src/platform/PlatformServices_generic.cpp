// Non-Windows parts of PlatformServices. macOS and Linux desktops tint the
// title bar from the application palette / system theme themselves, so there
// is nothing to do here.
#include "PlatformServices.h"

namespace flipx {

void PlatformServices::applyWindowTheme(QWindow* window, bool dark)
{
    Q_UNUSED(window);
    Q_UNUSED(dark);
}

} // namespace flipx

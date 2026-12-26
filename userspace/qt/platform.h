#pragma once
#include <QtCore/QByteArray>

#if defined(__SRVROS__)
#include <QtCore/QtPlugin>
#include <srvros/app_bundle.h>

Q_IMPORT_PLUGIN(QWaylandIntegrationPlugin)
Q_IMPORT_PLUGIN(QWaylandXdgShellIntegrationPlugin)
#endif

static bool prepareWayland()
{
#if defined(__SRVROS__)
    // The bridge supplies WAYLAND_SOCKET and the app bundle root.
    const QByteArray root = qgetenv(SRV_BUNDLE_ROOT_ENV);
    if (root.isEmpty() || qgetenv("WAYLAND_SOCKET").isEmpty())
        return false;
    qputenv("QT_QPA_PLATFORM", "wayland");
    qputenv("QT_WAYLAND_SHELL_INTEGRATION", "xdg-shell");
    qputenv("QT_WAYLAND_DISABLE_WINDOWDECORATION", "1");
    qputenv("QT_STYLE_OVERRIDE", "Fusion");
    qputenv("QT_QPA_FONTDIR", root + "/Contents/resources");
#endif
    return true;
}

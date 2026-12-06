#pragma once

#include <QLoggingCategory>
#include <QString>

Q_DECLARE_LOGGING_CATEGORY(lcApp)
Q_DECLARE_LOGGING_CATEGORY(lcPdf)
Q_DECLARE_LOGGING_CATEGORY(lcRender)
Q_DECLARE_LOGGING_CATEGORY(lcAnim)
Q_DECLARE_LOGGING_CATEGORY(lcReader)
Q_DECLARE_LOGGING_CATEGORY(lcLibrary)
Q_DECLARE_LOGGING_CATEGORY(lcStorage)
Q_DECLARE_LOGGING_CATEGORY(lcAudio)
Q_DECLARE_LOGGING_CATEGORY(lcPlatform)

namespace flipx {

// Installs a Qt message handler that writes timestamped lines to stderr and to
// <logsDir>/flipx.log (rotated to flipx.1.log at 2 MiB). Thread-safe.
// Calling it more than once is harmless.
class Logger {
public:
    static void install(const QString& logDirectory);
    static void uninstall();
    static QString logFilePath();
};

} // namespace flipx

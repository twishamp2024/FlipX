// FlipX — animated PDF book reader. Process entry point.
//
// main() only prepares the process (application identity, logging, command
// line, Qt Quick style); Application builds and owns everything else.
// See docs/modules/app.md for the full startup sequence.

#include "Application.h"

#include "core/AppPaths.h"
#include "core/Logger.h"

#include <QApplication>
#include <QCommandLineOption>
#include <QCommandLineParser>
#include <QDir>
#include <QFileInfo>
#include <QIcon>
#include <QQuickStyle>
#include <QRegularExpression>
#include <QtQml/qqmlextensionplugin.h>

#include <cstdio>

#ifndef FLIPX_VERSION
#define FLIPX_VERSION "0.0.0"
#endif

// The QML module "FlipX" is a static plugin linked into the executable.
Q_IMPORT_QML_PLUGIN(FlipXPlugin)

namespace {

// Parses "WIDTHxHEIGHT" (e.g. "1440x900"). Returns an invalid size on error.
QSize parseSize(const QString& text)
{
    static const QRegularExpression re(QStringLiteral(R"(^\s*(\d{2,5})\s*[xX]\s*(\d{2,5})\s*$)"));
    const QRegularExpressionMatch m = re.match(text);
    if (!m.hasMatch())
        return {};
    const QSize size(m.captured(1).toInt(), m.captured(2).toInt());
    if (size.width() < 320 || size.height() < 240 || size.width() > 8192 || size.height() > 8192)
        return {};
    return size;
}

// Reports a command-line problem. FlipX is a GUI-subsystem executable on
// Windows, so stderr may go nowhere: the message is logged as well.
int commandLineError(const QString& message)
{
    std::fprintf(stderr, "FlipX: %s\n", qPrintable(message));
    qCCritical(lcApp).noquote() << "Command line:" << message;
    return 2;
}

} // namespace

int main(int argc, char* argv[])
{
    // Identity first: QStandardPaths (AppPaths) and QSettings derive their
    // locations from it.
    QCoreApplication::setOrganizationName(QStringLiteral("FlipX"));
    QCoreApplication::setOrganizationDomain(QStringLiteral("flipx.app"));
    QCoreApplication::setApplicationName(QStringLiteral("FlipX"));
    QCoreApplication::setApplicationVersion(QStringLiteral(FLIPX_VERSION));

    // QApplication (not QGuiApplication): QMessageBox for fatal errors and the
    // widget-based native dialog fallback used by Qt Quick Dialogs.
    QApplication app(argc, argv);
    QApplication::setApplicationDisplayName(QStringLiteral("FlipX"));
    QGuiApplication::setDesktopFileName(QStringLiteral("io.github.flipx.FlipX"));
    QApplication::setWindowIcon(QIcon(QStringLiteral(":/flipx/icons/flipx-app.svg")));

    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral("FlipX - an animated PDF book reader."));
    parser.addHelpOption();
    parser.addVersionOption();
    parser.addPositionalArgument(QStringLiteral("file"), QStringLiteral("PDF file to open."),
                                 QStringLiteral("[file.pdf]"));
    const QCommandLineOption captureOpt(
        QStringLiteral("capture"),
        QStringLiteral("Developer verification: run a scripted tour of the UI, save screenshots "
                       "into <dir>, then quit. Opens [file.pdf] for the reader steps."),
        QStringLiteral("dir"));
    const QCommandLineOption captureSizeOpt(QStringLiteral("capture-size"),
                                            QStringLiteral("Window size for --capture (default 1440x900)."),
                                            QStringLiteral("WxH"), QStringLiteral("1440x900"));
    const QCommandLineOption resetOpt(QStringLiteral("reset-settings"),
                                      QStringLiteral("Restore every preference and shortcut to its default."));
    const QCommandLineOption softwareOpt(QStringLiteral("software"),
                                         QStringLiteral("Use the software renderer (no GPU, no page curl)."));
    const QCommandLineOption dataDirOpt(
        QStringLiteral("data-dir"),
        QStringLiteral("Keep the library, settings, caches and logs in <dir> instead of the user profile "
                       "(portable use, testing)."),
        QStringLiteral("dir"));
    parser.addOptions({captureOpt, captureSizeOpt, resetOpt, softwareOpt, dataDirOpt});
    // process() prints --help/--version or the parse error and exits.
    parser.process(app);

    if (parser.isSet(dataDirOpt)) {
        const QString dir = parser.value(dataDirOpt).trimmed();
        if (dir.isEmpty() || !QDir().mkpath(dir))
            return commandLineError(QStringLiteral("--data-dir needs a writable directory"));
        flipx::AppPaths::setRootOverride(QDir::cleanPath(QFileInfo(dir).absoluteFilePath()));
    }
    // After --data-dir: the log lives with the rest of the data.
    flipx::Logger::install(flipx::AppPaths::logsDir());

    flipx::StartupOptions options;
    options.resetSettings = parser.isSet(resetOpt);
    options.forceSoftware = parser.isSet(softwareOpt);

    const QStringList positional = parser.positionalArguments();
    if (positional.size() > 1)
        qCWarning(lcApp) << "Only one file can be opened at start-up; ignoring" << positional.mid(1);
    if (!positional.isEmpty() && !positional.constFirst().trimmed().isEmpty()) {
        const QString given = positional.constFirst().trimmed();
        // file:// URLs are accepted too (some launchers pass them).
        const QUrl asUrl(given);
        const QString local = (asUrl.isLocalFile()) ? asUrl.toLocalFile() : given;
        options.file = QDir::cleanPath(QFileInfo(QDir::fromNativeSeparators(local)).absoluteFilePath());
    }

    if (parser.isSet(captureOpt)) {
        const QString dir = parser.value(captureOpt).trimmed();
        if (dir.isEmpty())
            return commandLineError(QStringLiteral("--capture needs an output directory"));
        options.captureDir = QDir::cleanPath(QFileInfo(dir).absoluteFilePath());
        const QSize size = parseSize(parser.value(captureSizeOpt));
        if (!size.isValid())
            return commandLineError(QStringLiteral("--capture-size must look like 1440x900 (320x240 .. 8192x8192)"));
        options.captureSize = size;
    }
    if (options.captureMode() && qEnvironmentVariableIsEmpty("QSG_RENDER_LOOP")) {
        // Deterministic frames for the scripted tour: the threaded render
        // loop paces QML animations by the display's vsync, which stalls for
        // a window that is not composited on screen (e.g. launched from a
        // background or CI session), freezing colour transitions mid-way.
        qputenv("QSG_RENDER_LOOP", "basic");
    }

    // Qt Quick Controls: FlipX styles every control itself on top of Basic,
    // the only style that is fully customisable and identical everywhere.
    QQuickStyle::setStyle(QStringLiteral("Basic"));

    int exitCode = 0;
    {
        flipx::Application application(std::move(options));
        exitCode = application.run();
        // ~Application tears everything down in reverse dependency order
        // while the QApplication is still alive.
    }
    qCInfo(lcApp) << "FlipX exited with code" << exitCode;
    flipx::Logger::uninstall();
    return exitCode;
}

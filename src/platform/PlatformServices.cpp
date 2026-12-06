#include "PlatformServices.h"

#include "core/Logger.h"

#include <QClipboard>
#include <QCoreApplication>
#include <QDesktopServices>
#include <QDir>
#include <QFileInfo>
#include <QFileOpenEvent>
#include <QGuiApplication>
#include <QProcess>
#include <QStyleHints>
#include <QSysInfo>

#ifndef FLIPX_PDFIUM_VERSION
#define FLIPX_PDFIUM_VERSION "unknown"
#endif
#ifndef FLIPX_APP_VERSION
#define FLIPX_APP_VERSION "0.0.0"
#endif

namespace flipx {

namespace {
constexpr qsizetype kMaxExternalUrlLength = 4096;
}

PlatformServices::PlatformServices(QObject* parent) : QObject(parent)
{
    if (QCoreApplication* app = QCoreApplication::instance())
        app->installEventFilter(this);
    if (qGuiApp) {
        if (QStyleHints* hints = QGuiApplication::styleHints())
            connect(hints, &QStyleHints::colorSchemeChanged, this, &PlatformServices::systemDarkModeChanged);
    }
}

QString PlatformServices::osName() const
{
#if defined(Q_OS_WIN)
    return QStringLiteral("Windows");
#elif defined(Q_OS_MACOS)
    return QStringLiteral("macOS");
#elif defined(Q_OS_LINUX)
    return QStringLiteral("Linux");
#else
    return QSysInfo::productType();
#endif
}

bool PlatformServices::systemDarkMode() const
{
    if (!qGuiApp)
        return false;
    const QStyleHints* hints = QGuiApplication::styleHints();
    return hints && hints->colorScheme() == Qt::ColorScheme::Dark;
}

QString PlatformServices::appVersion() const
{
    const QString version = QCoreApplication::applicationVersion();
    return version.isEmpty() ? QStringLiteral(FLIPX_APP_VERSION) : version;
}

QString PlatformServices::qtVersion() const
{
    return QString::fromLatin1(qVersion());
}

QString PlatformServices::pdfiumVersion() const
{
    return QStringLiteral(FLIPX_PDFIUM_VERSION);
}

QString PlatformServices::logFilePath() const
{
    return QDir::toNativeSeparators(Logger::logFilePath());
}

void PlatformServices::setGraphicsInfo(const QString& api, bool hardware)
{
    if (api == m_graphicsApi && hardware == m_hardware)
        return;
    m_graphicsApi = api;
    m_hardware = hardware;
    emit graphicsInfoChanged();
}

void PlatformServices::setGraphicsError(const QString& error)
{
    if (error == m_graphicsError)
        return;
    m_graphicsError = error;
    emit graphicsInfoChanged();
}

bool PlatformServices::isSafeExternalUrl(const QString& url)
{
    const QString text = url.trimmed();
    if (text.isEmpty() || text.size() > kMaxExternalUrlLength)
        return false;
    // No whitespace or control characters anywhere: they are a classic way to
    // smuggle a second command/argument or to disguise the real target.
    for (const QChar c : text) {
        if (c.isSpace() || c.category() == QChar::Other_Control || c.category() == QChar::Other_Format)
            return false;
    }

    const QUrl parsed(text, QUrl::StrictMode);
    if (!parsed.isValid() || parsed.isRelative())
        return false;

    const QString scheme = parsed.scheme().toLower();
    if (scheme == QLatin1String("http") || scheme == QLatin1String("https")) {
        if (parsed.host().isEmpty())
            return false;
        // Embedded credentials ("https://user:pass@host") are refused: they
        // are mostly used to make a link look like it points elsewhere.
        if (!parsed.userInfo().isEmpty())
            return false;
        return true;
    }
    if (scheme == QLatin1String("mailto")) {
        const QString address = parsed.path();
        if (address.isEmpty() || !address.contains(QLatin1Char('@')))
            return false;
        return !parsed.hasFragment();
    }
    return false;
}

bool PlatformServices::openExternalUrl(const QString& url)
{
    if (!isSafeExternalUrl(url)) {
        qCWarning(lcPlatform) << "Refusing to open unsafe URL" << url.left(200);
        return false;
    }
    const QUrl target(url.trimmed(), QUrl::StrictMode);
    if (!QDesktopServices::openUrl(target)) {
        qCWarning(lcPlatform) << "The system could not open" << target.toDisplayString();
        return false;
    }
    return true;
}

void PlatformServices::revealInFileManager(const QString& filePath)
{
    if (filePath.isEmpty())
        return;
    const QFileInfo info(filePath);
    if (!info.exists()) {
        // Fall back to the containing folder if only the file is gone.
        const QFileInfo dir(info.absolutePath());
        if (dir.isDir())
            QDesktopServices::openUrl(QUrl::fromLocalFile(dir.absoluteFilePath()));
        else
            qCWarning(lcPlatform) << "Cannot reveal missing file" << filePath;
        return;
    }
    const QString absolute = info.absoluteFilePath();

#if defined(Q_OS_WIN)
    // explorer.exe wants `/select,"C:\path\file.pdf"` verbatim; QProcess would
    // quote the whole argument, which explorer does not understand.
    QProcess explorer;
    explorer.setProgram(QStringLiteral("explorer.exe"));
    explorer.setNativeArguments(QStringLiteral("/select,\"%1\"").arg(QDir::toNativeSeparators(absolute)));
    if (!explorer.startDetached())
        qCWarning(lcPlatform) << "Could not start explorer.exe to reveal" << absolute;
#elif defined(Q_OS_MACOS)
    if (!QProcess::startDetached(QStringLiteral("/usr/bin/open"), {QStringLiteral("-R"), absolute}))
        qCWarning(lcPlatform) << "Could not reveal" << absolute << "in Finder";
#else
    const QString folder = info.isDir() ? absolute : info.absolutePath();
    if (!QDesktopServices::openUrl(QUrl::fromLocalFile(folder)))
        qCWarning(lcPlatform) << "Could not open the folder" << folder;
#endif
}

QString PlatformServices::urlToLocalFile(const QUrl& url) const
{
    if (url.isLocalFile())
        return url.toLocalFile();
    if (url.scheme().isEmpty())
        return QDir::fromNativeSeparators(url.toString(QUrl::PreferLocalFile));
    return {};
}

QUrl PlatformServices::localFileToUrl(const QString& path) const
{
    if (path.isEmpty())
        return {};
    return QUrl::fromLocalFile(QDir::fromNativeSeparators(path));
}

void PlatformServices::copyToClipboard(const QString& text)
{
    if (!qGuiApp)
        return;
    if (QClipboard* clipboard = QGuiApplication::clipboard())
        clipboard->setText(text);
}

bool PlatformServices::eventFilter(QObject* watched, QEvent* event)
{
    if (event && event->type() == QEvent::FileOpen) {
        const auto* openEvent = static_cast<QFileOpenEvent*>(event);
        QString path = openEvent->file();
        if (path.isEmpty() && openEvent->url().isLocalFile())
            path = openEvent->url().toLocalFile();
        if (!path.isEmpty()) {
            qCInfo(lcPlatform) << "File open requested by the system:" << path;
            emit fileOpenRequested(path);
            return true;
        }
    }
    return QObject::eventFilter(watched, event);
}

} // namespace flipx

#pragma once

#include <QObject>
#include <QString>
#include <QUrl>

class QWindow;

namespace flipx {

// Thin layer over OS integration, exposed to QML as singleton `Platform`.
// Platform-specific code lives in PlatformServices_<os>.cpp; everything else
// is portable Qt.
class PlatformServices : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString osName READ osName CONSTANT)              // "Windows", "macOS", "Linux"
    Q_PROPERTY(bool systemDarkMode READ systemDarkMode NOTIFY systemDarkModeChanged)
    Q_PROPERTY(QString graphicsApi READ graphicsApi NOTIFY graphicsInfoChanged)     // e.g. "Direct3D 11"
    Q_PROPERTY(bool hardwareAccelerated READ hardwareAccelerated NOTIFY graphicsInfoChanged)
    Q_PROPERTY(QString graphicsError READ graphicsError NOTIFY graphicsInfoChanged)
    Q_PROPERTY(QString appVersion READ appVersion CONSTANT)
    Q_PROPERTY(QString qtVersion READ qtVersion CONSTANT)
    Q_PROPERTY(QString pdfiumVersion READ pdfiumVersion CONSTANT)
    Q_PROPERTY(QString logFilePath READ logFilePath CONSTANT)

public:
    explicit PlatformServices(QObject* parent = nullptr);

    QString osName() const;
    bool systemDarkMode() const;
    QString graphicsApi() const { return m_graphicsApi; }
    bool hardwareAccelerated() const { return m_hardware; }
    QString graphicsError() const { return m_graphicsError; }
    QString appVersion() const;
    QString qtVersion() const;
    QString pdfiumVersion() const;
    QString logFilePath() const;

    // Called by Application once the scene graph is initialised.
    void setGraphicsInfo(const QString& api, bool hardware);
    void setGraphicsError(const QString& error);

    // Only http, https and mailto URLs are accepted; everything else is
    // refused (returns false). The UI must have asked the user first.
    Q_INVOKABLE bool openExternalUrl(const QString& url);
    Q_INVOKABLE static bool isSafeExternalUrl(const QString& url);
    Q_INVOKABLE void revealInFileManager(const QString& filePath);
    Q_INVOKABLE QString urlToLocalFile(const QUrl& url) const;
    Q_INVOKABLE QUrl localFileToUrl(const QString& path) const;
    Q_INVOKABLE void copyToClipboard(const QString& text);

    // Native title-bar tint (Windows 10/11 immersive dark mode; no-op elsewhere).
    void applyWindowTheme(QWindow* window, bool dark);

signals:
    void systemDarkModeChanged();
    void graphicsInfoChanged();
    // A file was handed to the app by the OS (macOS Finder "Open With", second launch...).
    void fileOpenRequested(const QString& filePath);

protected:
    bool eventFilter(QObject* watched, QEvent* event) override; // QFileOpenEvent

private:
    QString m_graphicsApi = QStringLiteral("Unknown");
    bool m_hardware = true;
    QString m_graphicsError;
};

} // namespace flipx

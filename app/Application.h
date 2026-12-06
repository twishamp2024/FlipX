#pragma once

#include <QElapsedTimer>
#include <QObject>
#include <QPointer>
#include <QQuickWindow>
#include <QSize>
#include <QString>
#include <QTimer>

#include <memory>

class QQmlApplicationEngine;

namespace flipx {

class AppSettings;
class AppState;
class BookmarkRepository;
class CaptureScript;
class DatabaseManager;
class DocumentRegistry;
class ISettingsStore;
class ImportController;
class LibraryManager;
class LibraryRepository;
class PageTextureCache;
class PageTurnSound;
class PdfRenderer;
class PlatformServices;
class ReaderController;
class ReadingHistoryRepository;
class RecentBooksManager;

// Command-line options (see main.cpp for the parser).
struct StartupOptions {
    QString file;            // positional PDF to open
    QString captureDir;      // --capture <dir>: scripted screenshots, then quit
    QSize captureSize{1440, 900};
    bool resetSettings = false;
    bool forceSoftware = false;
    bool captureMode() const { return !captureDir.isEmpty(); }
};

// The application shell: builds every service in dependency order, exposes
// them to QML, loads the UI and tears everything down in reverse order.
// See docs/modules/app.md for the startup sequence.
class Application : public QObject {
    Q_OBJECT
public:
    explicit Application(StartupOptions options, QObject* parent = nullptr);
    ~Application() override;

    // Initialises everything, loads Main.qml and runs the event loop.
    // Returns the process exit code.
    int run();

    // Pretty name of a scene-graph API ("Direct3D 11", "Vulkan", ...).
    static QString graphicsApiName(QSGRendererInterface::GraphicsApi api);
    // MSAA sample count for an animation quality setting.
    static int samplesForQuality(const QString& quality);

private:
    void logStartupInfo() const;
    void initStorage();
    void initSettings();
    void configureGraphics();
    void createServices();
    void connectServices();
    void registerQmlTypes();
    bool loadQml();
    void setupWindow(QQuickWindow* window);
    void onGraphicsInitialized(QSGRendererInterface::GraphicsApi api);
    void onSceneGraphError(QQuickWindow::SceneGraphError error, const QString& message);
    void applyWindowTheme();
    void playTurnSound();
    void onReaderPageChanged();
    void startCapture();
    void showFatalError(const QString& title, const QString& text) const;
    void shutdown();

    StartupOptions m_options;

    // Storage (destroyed last).
    std::unique_ptr<DatabaseManager> m_db;
    std::unique_ptr<ISettingsStore> m_settingsStore;
    std::unique_ptr<LibraryRepository> m_libraryRepo;
    std::unique_ptr<ReadingHistoryRepository> m_historyRepo;
    std::unique_ptr<BookmarkRepository> m_bookmarkRepo;
    std::unique_ptr<AppSettings> m_settings;

    // Rendering.
    std::unique_ptr<PdfRenderer> m_renderer;
    std::unique_ptr<PageTextureCache> m_cache;
    std::unique_ptr<DocumentRegistry> m_registry;

    // QML-facing services.
    std::unique_ptr<PlatformServices> m_platform;
    std::unique_ptr<ReaderController> m_reader;
    std::unique_ptr<LibraryManager> m_library;
    std::unique_ptr<RecentBooksManager> m_recent;
    std::unique_ptr<ImportController> m_importer;
    std::unique_ptr<PageTurnSound> m_sound;
    std::unique_ptr<AppState> m_state;

    // UI (destroyed first).
    std::unique_ptr<QQmlApplicationEngine> m_engine;
    std::unique_ptr<CaptureScript> m_capture;
    QPointer<QQuickWindow> m_window;

    QTimer m_libraryRefresh;          // coalesces refreshes after imports
    QElapsedTimer m_turnSoundClock;   // debounces the page-turn sound
    int m_soundPage = -1;             // page at the last instant-navigation check
    bool m_graphicsFailed = false;
    bool m_shutDown = false;
};

} // namespace flipx

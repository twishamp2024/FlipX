#include "Application.h"

#include "AppState.h"
#include "CaptureScript.h"

#include "animation/AnimationController.h"
#include "animation/PageCurlItem.h"
#include "animation/PageImageSource.h"
#include "animation/PageTextureCache.h"
#include "animation/TurnTypes.h"
#include "audio/PageTurnSound.h"
#include "core/AppPaths.h"
#include "core/AppSettings.h"
#include "core/ISettingsStore.h"
#include "core/Logger.h"
#include "library/ImportController.h"
#include "library/LibraryManager.h"
#include "pdf/PdfRenderer.h"
#include "platform/PlatformServices.h"
#include "reader/PdfImageProvider.h"
#include "reader/ReaderController.h"
#include "reader/ReaderModels.h"
#include "reader/ZoomController.h"
#include "storage/DatabaseManager.h"
#include "storage/Repositories.h"

#include <QCoreApplication>
#include <QDir>
#include <QMessageBox>
#include <QProcess>
#include <QPushButton>
#include <QQmlApplicationEngine>
#include <QQmlError>
#include <QSurfaceFormat>
#include <QSysInfo>
#include <QtQml>

#include <cstdlib>
namespace flipx {

namespace {

constexpr auto kBackendUri = "FlipX.Backend";
constexpr int kBackendMajor = 1;
constexpr int kBackendMinor = 0;
constexpr int kCaptureStartFallbackMs = 5000;
constexpr int kLibraryRefreshDelayMs = 150;
constexpr qint64 kTurnSoundDebounceMs = 90;

qint64 megabytes(int mb)
{
    return qint64(mb) * 1024 * 1024;
}

} // namespace

Application::Application(StartupOptions options, QObject* parent)
    : QObject(parent), m_options(std::move(options))
{
    m_libraryRefresh.setSingleShot(true);
    m_libraryRefresh.setInterval(kLibraryRefreshDelayMs);
}

Application::~Application()
{
    shutdown();
}

// ---------------------------------------------------------------- helpers

QString Application::graphicsApiName(QSGRendererInterface::GraphicsApi api)
{
    switch (api) {
    case QSGRendererInterface::Software: return QStringLiteral("Software");
    case QSGRendererInterface::OpenVG: return QStringLiteral("OpenVG");
    case QSGRendererInterface::OpenGL: return QStringLiteral("OpenGL");
    case QSGRendererInterface::Direct3D11: return QStringLiteral("Direct3D 11");
    case QSGRendererInterface::Direct3D12: return QStringLiteral("Direct3D 12");
    case QSGRendererInterface::Vulkan: return QStringLiteral("Vulkan");
    case QSGRendererInterface::Metal: return QStringLiteral("Metal");
    case QSGRendererInterface::Null: return QStringLiteral("Null");
    case QSGRendererInterface::Unknown: break;
    }
    return QStringLiteral("Unknown");
}

int Application::samplesForQuality(const QString& quality)
{
    if (quality == QLatin1String("high"))
        return 4;
    if (quality == QLatin1String("medium"))
        return 2;
    return 0;
}

// -------------------------------------------------------------------- run

int Application::run()
{
    m_platform = std::make_unique<PlatformServices>();
    logStartupInfo();

    initStorage();
    initSettings();
    configureGraphics();
    createServices();
    connectServices();
    registerQmlTypes();

    if (!loadQml())
        return 1;

    if (m_options.captureMode()) {
        startCapture();
    } else if (!m_options.file.isEmpty()) {
        const QString file = m_options.file;
        QTimer::singleShot(0, this, [this, file] {
            if (m_state)
                m_state->openPath(file);
        });
    }

    const int code = QCoreApplication::exec();
    qCInfo(lcApp) << "Event loop finished with exit code" << code;
    return code;
}

void Application::logStartupInfo() const
{
    qCInfo(lcApp).noquote() << QStringLiteral("FlipX %1 starting").arg(QCoreApplication::applicationVersion());
    qCInfo(lcApp).noquote() << QStringLiteral("Qt %1 (built with %2)").arg(QString::fromLatin1(qVersion()),
                                                                          QStringLiteral(QT_VERSION_STR));
    qCInfo(lcApp).noquote() << QStringLiteral("OS: %1, kernel %2 %3, CPU %4")
                                   .arg(QSysInfo::prettyProductName(), QSysInfo::kernelType(),
                                        QSysInfo::kernelVersion(), QSysInfo::currentCpuArchitecture());
    qCInfo(lcApp).noquote() << QStringLiteral("PDFium: %1").arg(m_platform->pdfiumVersion());
    qCInfo(lcApp).noquote() << QStringLiteral("Data: %1").arg(QDir::toNativeSeparators(AppPaths::dataDir()));
    qCInfo(lcApp).noquote() << QStringLiteral("Log: %1").arg(QDir::toNativeSeparators(Logger::logFilePath()));
    if (!m_options.file.isEmpty())
        qCInfo(lcApp).noquote() << QStringLiteral("Startup file: %1").arg(m_options.file);
    if (m_options.captureMode())
        qCInfo(lcApp).noquote() << QStringLiteral("Capture mode: %1 (%2x%3)")
                                       .arg(m_options.captureDir)
                                       .arg(m_options.captureSize.width())
                                       .arg(m_options.captureSize.height());
}

void Application::initStorage()
{
    m_db = std::make_unique<DatabaseManager>();
    const QString path = AppPaths::databasePath();
    const Result<void> opened = m_db->open(path);
    if (opened.ok()) {
        qCInfo(lcApp).noquote() << QStringLiteral("Database: %1 (schema v%2)")
                                       .arg(QDir::toNativeSeparators(path))
                                       .arg(m_db->schemaVersion());
        m_settingsStore = std::make_unique<SettingsRepository>(m_db.get());
    } else {
        const QString message = QStringLiteral("The library database could not be opened (%1): %2")
                                    .arg(QDir::toNativeSeparators(path), opened.error().message);
        qCCritical(lcApp).noquote() << message;
        qCCritical(lcApp) << "Continuing with default settings; nothing will be saved this session.";
        m_settingsStore = std::make_unique<InMemorySettingsStore>();

        // Keep the library usable for this session with a private in-memory
        // database (same schema), so imports and reading still work.
        m_db = std::make_unique<DatabaseManager>();
        const Result<void> memory = m_db->open(QStringLiteral(":memory:"));
        if (!memory.ok())
            qCCritical(lcApp).noquote() << "In-memory fallback database failed too:" << memory.error().message;

        m_state = std::make_unique<AppState>();
        m_state->setDatabaseError(message);
    }

    m_libraryRepo = std::make_unique<LibraryRepository>(m_db.get());
    m_historyRepo = std::make_unique<ReadingHistoryRepository>(m_db.get());
    m_bookmarkRepo = std::make_unique<BookmarkRepository>(m_db.get());
}

void Application::initSettings()
{
    m_settings = std::make_unique<AppSettings>(m_settingsStore.get());
    m_settings->load();
    if (m_options.resetSettings) {
        qCInfo(lcApp) << "--reset-settings: restoring every preference and shortcut to its default";
        m_settings->resetToDefaults();
        m_settings->resetShortcuts();
    }
}

void Application::configureGraphics()
{
    const bool software = m_options.forceSoftware || m_settings->forceSoftwareRendering();
    if (software) {
        qCInfo(lcApp) << "Using the Qt Quick software renderer"
                      << (m_options.forceSoftware ? "(--software)" : "(forceSoftwareRendering setting)");
        QQuickWindow::setGraphicsApi(QSGRendererInterface::Software);
        return;
    }

    // Default RHI backend for the platform: Direct3D 11 on Windows, Metal on
    // macOS, OpenGL (or Vulkan when requested via QSG_RHI_BACKEND) on Linux.
    const int samples = samplesForQuality(m_settings->animationQuality());
    QSurfaceFormat format = QSurfaceFormat::defaultFormat();
    format.setSamples(samples);
    QSurfaceFormat::setDefaultFormat(format);
    qCInfo(lcApp) << "Hardware rendering requested; MSAA samples:" << samples << "(quality"
                  << m_settings->animationQuality() << ")";
}

void Application::createServices()
{
    m_renderer = std::make_unique<PdfRenderer>();
    m_renderer->setMaxThreads(m_settings->renderThreads());
    m_cache = std::make_unique<PageTextureCache>(megabytes(m_settings->textureCacheMB()));
    m_registry = std::make_unique<DocumentRegistry>();

    ReaderController::Dependencies deps;
    deps.settings = m_settings.get();
    deps.renderer = m_renderer.get();
    deps.cache = m_cache.get();
    deps.registry = m_registry.get();
    deps.library = m_libraryRepo.get();
    deps.history = m_historyRepo.get();
    deps.bookmarks = m_bookmarkRepo.get();
    m_reader = std::make_unique<ReaderController>(deps);

    m_library = std::make_unique<LibraryManager>(m_libraryRepo.get(), m_historyRepo.get());
    m_library->setSortMode(m_settings->librarySort());
    m_library->refresh();
    m_recent = std::make_unique<RecentBooksManager>(m_libraryRepo.get(), m_historyRepo.get());
    m_recent->refresh();
    m_importer = std::make_unique<ImportController>(m_libraryRepo.get());

    m_sound = std::make_unique<PageTurnSound>();
    m_sound->setEnabled(m_settings->soundEnabled());
    m_sound->setVolume(m_settings->soundVolume());
    m_sound->setSoundName(m_settings->soundName());

    if (!m_state)
        m_state = std::make_unique<AppState>();
    m_state->setCaptureMode(m_options.captureMode());
    m_state->setStartupFile(m_options.file);
    m_state->setServices(m_importer.get(), m_reader.get());
}

void Application::connectServices()
{
    AppSettings* settings = m_settings.get();

    // Performance settings apply live.
    connect(settings, &AppSettings::renderThreadsChanged, this,
            [this] { m_renderer->setMaxThreads(m_settings->renderThreads()); });
    connect(settings, &AppSettings::textureCacheMBChanged, this,
            [this] { m_cache->setByteLimit(megabytes(m_settings->textureCacheMB())); });

    // Sound follows the settings.
    connect(settings, &AppSettings::soundEnabledChanged, this,
            [this] { m_sound->setEnabled(m_settings->soundEnabled()); });
    connect(settings, &AppSettings::soundVolumeChanged, this,
            [this] { m_sound->setVolume(m_settings->soundVolume()); });
    connect(settings, &AppSettings::soundNameChanged, this,
            [this] { m_sound->setSoundName(m_settings->soundName()); });

    // Page-turn sound, once per turn (playTurnSound() debounces):
    //  * animated turns play when they start, at the current speed;
    //  * instant turns of the controller (setInstant) emit turnStarted and
    //    turnCompleted synchronously; turnCompleted is the safety net;
    //  * with animations off the reader navigates without the controller,
    //    so adjacent page changes in paged layouts play it as well.
    AnimationController* animation = m_reader->animation();
    connect(animation, &AnimationController::turnStarted, this, &Application::playTurnSound);
    connect(animation, &AnimationController::turnCompleted, this, [this, animation] {
        if (animation->instant())
            playTurnSound();
    });
    connect(m_reader.get(), &ReaderController::currentPageChanged, this, &Application::onReaderPageChanged);
    connect(m_reader.get(), &ReaderController::documentChanged, this,
            [this] { m_soundPage = m_reader->documentOpen() ? m_reader->currentPage() : -1; });

    // Library <-> reader bookkeeping.
    connect(m_reader.get(), &ReaderController::progressSaved, this, [this](qint64 libraryId, int, int) {
        if (libraryId >= 0)
            m_library->refreshEntry(libraryId);
        m_recent->refresh();
    });
    connect(m_reader.get(), &ReaderController::documentOpened, this, [this] {
        if (m_reader->libraryId() >= 0)
            m_library->refreshEntry(m_reader->libraryId());
        m_recent->refresh();
    });
    connect(m_importer.get(), &ImportController::imported, this, [this] { m_libraryRefresh.start(); });
    connect(m_importer.get(), &ImportController::finished, this, [this] {
        m_libraryRefresh.stop();
        m_library->refresh();
        m_recent->refresh();
    });
    connect(&m_libraryRefresh, &QTimer::timeout, this, [this] { m_library->refresh(); });
    connect(m_library.get(), &LibraryManager::entryRemoved, this, [this] { m_recent->refresh(); });

    // Library sort mode is a persisted preference; keep both in sync.
    connect(settings, &AppSettings::librarySortChanged, this,
            [this] { m_library->setSortMode(m_settings->librarySort()); });
    connect(m_library.get(), &LibraryManager::sortModeChanged, this,
            [this] { m_settings->setLibrarySort(m_library->sortMode()); });

    // Files handed over by the OS (Finder "Open With", file associations).
    connect(m_platform.get(), &PlatformServices::fileOpenRequested, this, [this](const QString& path) {
        if (m_state)
            m_state->openPath(path);
    });
    QCoreApplication::instance()->installEventFilter(m_platform.get());

    // Window title-bar tint.
    connect(settings, &AppSettings::themeChanged, this, &Application::applyWindowTheme);
    connect(m_platform.get(), &PlatformServices::systemDarkModeChanged, this, &Application::applyWindowTheme);

    connect(QCoreApplication::instance(), &QCoreApplication::aboutToQuit, this, [this] {
        qCInfo(lcApp) << "Shutting down: saving reading progress";
        if (m_reader)
            m_reader->saveProgress();
    });
}

void Application::registerQmlTypes()
{
    // Singletons (ownership stays with Application).
    qmlRegisterSingletonInstance(kBackendUri, kBackendMajor, kBackendMinor, "Settings", m_settings.get());
    qmlRegisterSingletonInstance(kBackendUri, kBackendMajor, kBackendMinor, "Reader", m_reader.get());
    qmlRegisterSingletonInstance(kBackendUri, kBackendMajor, kBackendMinor, "Library", m_library.get());
    qmlRegisterSingletonInstance(kBackendUri, kBackendMajor, kBackendMinor, "Recent", m_recent.get());
    qmlRegisterSingletonInstance(kBackendUri, kBackendMajor, kBackendMinor, "Importer", m_importer.get());
    qmlRegisterSingletonInstance(kBackendUri, kBackendMajor, kBackendMinor, "Platform", m_platform.get());
    qmlRegisterSingletonInstance(kBackendUri, kBackendMajor, kBackendMinor, "Sound", m_sound.get());
    qmlRegisterSingletonInstance(kBackendUri, kBackendMajor, kBackendMinor, "App", m_state.get());

    // Creatable item.
    qmlRegisterType<PageCurlItem>(kBackendUri, kBackendMajor, kBackendMinor, "PageCurlItem");

    // Types QML sees through properties only.
    const QString provided = QStringLiteral("Provided by the Reader singleton");
    qmlRegisterUncreatableType<AnimationController>(kBackendUri, kBackendMajor, kBackendMinor,
                                                    "AnimationController", provided);
    qmlRegisterUncreatableType<ZoomController>(kBackendUri, kBackendMajor, kBackendMinor, "ZoomController",
                                               provided);
    qmlRegisterUncreatableType<OutlineModel>(kBackendUri, kBackendMajor, kBackendMinor, "OutlineModel", provided);
    qmlRegisterUncreatableType<SearchResultsModel>(kBackendUri, kBackendMajor, kBackendMinor,
                                                   "SearchResultsModel", provided);
    qmlRegisterUncreatableType<BookmarkModel>(kBackendUri, kBackendMajor, kBackendMinor, "BookmarkModel",
                                              provided);
    qmlRegisterUncreatableType<PageImageSource>(kBackendUri, kBackendMajor, kBackendMinor, "PageImageSource",
                                                provided);

    // Enumerations: Turn.Forward, Turn.Backward, Turn.Bottom, ...
    qmlRegisterUncreatableMetaObject(turn::staticMetaObject, kBackendUri, kBackendMajor, kBackendMinor, "Turn",
                                     QStringLiteral("enums only"));
}

bool Application::loadQml()
{
    m_engine = std::make_unique<QQmlApplicationEngine>();
    // The engine takes ownership of the provider.
    m_engine->addImageProvider(QStringLiteral("flipx"),
                               new PdfImageProvider(m_registry.get(), m_renderer.get(), m_cache.get()));

    QStringList loadErrors;
    const QMetaObject::Connection warningsConnection =
        connect(m_engine.get(), &QQmlEngine::warnings, this, [&loadErrors](const QList<QQmlError>& warnings) {
            for (const QQmlError& warning : warnings)
                loadErrors << warning.toString();
        });

    qCInfo(lcApp) << "Loading QML module FlipX / Main";
    m_engine->loadFromModule("FlipX", "Main");
    disconnect(warningsConnection);

    QString failure;
    if (m_engine->rootObjects().isEmpty()) {
        failure = QStringLiteral("The user interface (FlipX/Main.qml) could not be loaded.");
    } else if (auto* window = qobject_cast<QQuickWindow*>(m_engine->rootObjects().constFirst())) {
        setupWindow(window);
        return true;
    } else {
        failure = QStringLiteral("The root object of FlipX/Main.qml is not a Window.");
    }

    qCCritical(lcApp).noquote() << failure;
    for (const QString& error : std::as_const(loadErrors))
        qCCritical(lcApp).noquote() << "  " << error;

    QString details = loadErrors.mid(0, 8).join(QLatin1Char('\n'));
    if (loadErrors.size() > 8)
        details += QStringLiteral("\n(%1 more, see the log)").arg(loadErrors.size() - 8);
    showFatalError(QStringLiteral("FlipX could not start"),
                   failure + QStringLiteral("\n\n") + details + QStringLiteral("\n\nLog file: ")
                       + QDir::toNativeSeparators(Logger::logFilePath()));
    return false;
}

void Application::setupWindow(QQuickWindow* window)
{
    m_window = window;

    // sceneGraphInitialized is emitted on the render thread for the threaded
    // render loop: read the API there, report it on the GUI thread.
    connect(
        window, &QQuickWindow::sceneGraphInitialized, this,
        [this, window] {
            const QSGRendererInterface* ri = window->rendererInterface();
            const auto api = ri ? ri->graphicsApi() : QSGRendererInterface::Unknown;
            QMetaObject::invokeMethod(this, [this, api] { onGraphicsInitialized(api); }, Qt::QueuedConnection);
        },
        Qt::DirectConnection);
    connect(window, &QQuickWindow::sceneGraphError, this, &Application::onSceneGraphError);
    if (window->isSceneGraphInitialized() && window->rendererInterface())
        onGraphicsInitialized(window->rendererInterface()->graphicsApi());

    applyWindowTheme();

    if (m_options.captureMode()) {
        window->resize(m_options.captureSize);
        if (window->visibility() != QWindow::Windowed)
            window->setVisibility(QWindow::Windowed);
    }
    if (!window->isVisible())
        window->show();
}

void Application::onGraphicsInitialized(QSGRendererInterface::GraphicsApi api)
{
    const QString name = graphicsApiName(api);
    const bool hardware = api != QSGRendererInterface::Software && api != QSGRendererInterface::OpenVG
                          && api != QSGRendererInterface::Null && api != QSGRendererInterface::Unknown;
    qCInfo(lcApp).noquote() << QStringLiteral("Scene graph initialised: %1 (%2)")
                                   .arg(name, hardware ? QStringLiteral("hardware accelerated")
                                                       : QStringLiteral("no GPU acceleration"));
    m_platform->setGraphicsInfo(name, hardware);
    if (api == QSGRendererInterface::Software && m_reader)
        m_reader->setCurlAvailable(false); // the curl needs custom shaders
}

void Application::onSceneGraphError(QQuickWindow::SceneGraphError error, const QString& message)
{
    if (m_graphicsFailed)
        return;
    m_graphicsFailed = true;

    const QString api = graphicsApiName(QQuickWindow::graphicsApi());
    const QString detail = message.isEmpty() ? QStringLiteral("unknown error") : message;
    qCCritical(lcApp).noquote() << QStringLiteral("Scene graph error %1 on %2: %3").arg(int(error)).arg(api, detail);
    m_platform->setGraphicsError(detail);
    // Next start uses the software renderer (Settings shows why).
    m_settings->setForceSoftwareRendering(true);

    if (m_options.captureMode()) {
        qCCritical(lcApp) << "Capture aborted: graphics initialisation failed";
        QCoreApplication::exit(1);
        return;
    }

    // Show the dialog outside the scene-graph signal emission.
    QTimer::singleShot(0, this, [this, detail] {
        QMessageBox box(QMessageBox::Critical, QStringLiteral("FlipX - graphics problem"),
                        QStringLiteral("FlipX could not initialise hardware-accelerated graphics.\n\n"
                                       "It will use software rendering from now on (page-turn animations "
                                       "are replaced by instant page changes). You can switch back in "
                                       "Settings > Performance."),
                        QMessageBox::NoButton);
        box.setInformativeText(detail);
        QAbstractButton* restart =
            box.addButton(QStringLiteral("Restart in software mode"), QMessageBox::AcceptRole);
        box.addButton(QStringLiteral("Quit"), QMessageBox::RejectRole);
        box.exec();
        if (box.clickedButton() == restart) {
            QStringList args{QStringLiteral("--software")};
            const QString current = m_reader ? m_reader->filePath() : QString();
            if (!current.isEmpty())
                args << current;
            if (!QProcess::startDetached(QCoreApplication::applicationFilePath(), args))
                qCCritical(lcApp) << "Could not restart FlipX in software mode";
            QCoreApplication::exit(0);
            return;
        }
        QCoreApplication::exit(1);
    });
}

void Application::applyWindowTheme()
{
    if (!m_window || !m_platform || !m_settings)
        return;
    const QString theme = m_settings->theme();
    const bool dark = theme == QLatin1String("dark")
                      || (theme == QLatin1String("system") && m_platform->systemDarkMode());
    m_platform->applyWindowTheme(m_window, dark);
}

void Application::playTurnSound()
{
    if (!m_sound || !m_reader || m_options.captureMode())
        return;
    // Several signals can describe the same turn; one sound per turn.
    if (m_turnSoundClock.isValid() && m_turnSoundClock.elapsed() < kTurnSoundDebounceMs)
        return;
    m_turnSoundClock.start();
    m_sound->play(m_reader->animation()->speed());
}

void Application::onReaderPageChanged()
{
    const int previous = m_soundPage;
    const int page = m_reader->documentOpen() ? m_reader->currentPage() : -1;
    m_soundPage = page;
    if (previous < 0 || page < 0 || page == previous)
        return;
    if (m_reader->animationsEnabled() || m_reader->loading()
        || m_reader->layoutMode() == QLatin1String("continuous"))
        return; // animated turns have their own signals; scrolling is silent
    // One spread forward or back (two pages in double layout).
    if (std::abs(page - previous) <= 2)
        playTurnSound();
}

void Application::startCapture()
{
    if (!m_window)
        return;
    CaptureScript::Context context;
    context.window = m_window;
    context.app = m_state.get();
    context.reader = m_reader.get();
    context.settings = m_settings.get();
    context.renderer = m_renderer.get();
    context.cache = m_cache.get();
    m_capture = std::make_unique<CaptureScript>(context, m_options.captureDir, m_options.file);
    connect(m_capture.get(), &CaptureScript::finished, this, [](int code) {
        qCInfo(lcApp) << "Capture finished, exit code" << code;
        QCoreApplication::exit(code);
    });

    // Start once the first frame is on screen; the fallback covers render
    // loops that never report frameSwapped (start() is idempotent).
    CaptureScript* capture = m_capture.get();
    connect(m_window, &QQuickWindow::frameSwapped, capture, &CaptureScript::start,
            Qt::ConnectionType(Qt::QueuedConnection | Qt::SingleShotConnection));
    QTimer::singleShot(kCaptureStartFallbackMs, capture, &CaptureScript::start);
}

void Application::showFatalError(const QString& title, const QString& text) const
{
    if (m_options.captureMode())
        return; // non-interactive run: the log has everything
    QMessageBox::critical(nullptr, title, text);
}

void Application::shutdown()
{
    if (m_shutDown)
        return;
    m_shutDown = true;

    // 1. UI: the engine owns the window and every QML object that references
    //    the singletons below.
    m_capture.reset();
    m_engine.reset();

    // 2. QML-facing services.
    m_state.reset();
    m_sound.reset();
    m_reader.reset();
    m_importer.reset(); // waits for a running import
    m_recent.reset();
    m_library.reset();
    m_platform.reset();

    // 3. Rendering (waits for the worker pool).
    m_renderer.reset();
    m_cache.reset();
    m_registry.reset();

    // 4. Storage.
    m_settings.reset();
    m_bookmarkRepo.reset();
    m_historyRepo.reset();
    m_libraryRepo.reset();
    m_settingsStore.reset();
    if (m_db)
        m_db->close();
    m_db.reset();
}

} // namespace flipx

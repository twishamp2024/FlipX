#include "CaptureScript.h"

#include "AppState.h"
#include "Application.h"

#include "animation/AnimationController.h"
#include "animation/PageTextureCache.h"
#include "core/AppSettings.h"
#include "core/Logger.h"
#include "pdf/PdfRenderer.h"
#include "reader/PageManager.h"
#include "reader/ReaderController.h"
#include "reader/ZoomController.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QSaveFile>

#include <memory>

namespace flipx {

namespace {

constexpr int kOpenTimeoutMs = 45000;
constexpr int kPagesTimeoutMs = 20000;
constexpr int kIdleTimeoutMs = 8000;
constexpr int kFrameTimeoutMs = 4000;
constexpr int kAdvanceStepMs = 2;
constexpr int kMaxAdvanceSteps = 10000;

QString pct(qreal v)
{
    return QString::number(v, 'f', 3);
}

} // namespace

CaptureScript::CaptureScript(const Context& context, const QString& outputDir, const QString& pdfPath,
                             QObject* parent)
    : QObject(parent),
      m_ctx(context),
      m_window(context.window),
      m_outputDir(QDir::cleanPath(QFileInfo(outputDir).absoluteFilePath())),
      m_pdfPath(pdfPath.isEmpty() ? QString() : AppState::normalizedPath(pdfPath))
{
    m_pollTimer.setSingleShot(true);
    connect(&m_pollTimer, &QTimer::timeout, this, &CaptureScript::poll);
    m_watchdog.setSingleShot(true);
    connect(&m_watchdog, &QTimer::timeout, this, [this] {
        qCCritical(lcApp) << "capture: watchdog expired after" << kWatchdogMs << "ms, aborting";
        note(QStringLiteral("[abort] watchdog expired after %1 ms").arg(kWatchdogMs));
        finish(3);
    });
}

CaptureScript::~CaptureScript()
{
    // Never leave the user's theme / book position modified, even if the
    // application quits in the middle of the run.
    if (m_started)
        restoreUserState();
}

void CaptureScript::start()
{
    if (m_started)
        return;
    m_started = true;
    m_totalClock.start();

    if (!m_window || !m_ctx.app || !m_ctx.reader || !m_ctx.settings || !m_ctx.renderer || !m_ctx.cache) {
        qCCritical(lcApp) << "capture: incomplete context, cannot run";
        finish(2);
        return;
    }
    if (!QDir().mkpath(m_outputDir)) {
        qCCritical(lcApp).noquote() << "capture: cannot create output directory" << m_outputDir;
        finish(2);
        return;
    }

    m_userTheme = m_ctx.settings->theme();
    m_userStateSaved = true;

    connect(m_ctx.reader, &ReaderController::passwordRequested, this, [this] {
        if (m_done)
            return;
        note(QStringLiteral("[fail] the PDF is password protected; capture continues without it"));
        m_documentFailed = true;
        m_ctx.reader->cancelPassword();
    });

    qCInfo(lcApp).noquote() << "capture: writing screenshots to" << QDir::toNativeSeparators(m_outputDir);
    buildSteps();
    m_watchdog.start(kWatchdogMs);
    m_index = 0;
    runCurrentStep();
}

// ------------------------------------------------------------------ steps

void CaptureScript::addStep(Step step)
{
    m_steps.append(std::move(step));
}

void CaptureScript::addGrab(const QString& fileName, bool needsDocument)
{
    addStep({QStringLiteral("grab %1").arg(fileName), [this, fileName] { grab(fileName); }, {}, 0, 0,
             needsDocument});
}

std::function<bool()> CaptureScript::stable(std::function<bool()> condition, int polls)
{
    auto hits = std::make_shared<int>(0);
    return [condition = std::move(condition), polls, hits] {
        *hits = condition() ? *hits + 1 : 0;
        return *hits >= polls;
    };
}

void CaptureScript::buildSteps()
{
    ReaderController* reader = m_ctx.reader;
    AppSettings* settings = m_ctx.settings;
    AppState* app = m_ctx.app;
    const auto idle = [this] { return rendererIdle(); };
    const auto pagesReady = [this] { return documentReady() && rendererIdle() && visiblePagesRendered(); };

    // 01 — library
    addStep({QStringLiteral("show library"), [app] { emit app->requestScreen(QStringLiteral("library")); },
             stable(idle), kIdleTimeoutMs, 900, false});
    addGrab(QStringLiteral("01-library.png"), false);

    if (!m_pdfPath.isEmpty()) {
        // Open (imports into the library first if needed).
        addStep({QStringLiteral("open %1").arg(QFileInfo(m_pdfPath).fileName()),
                 [this, app] {
                     if (!QFileInfo(m_pdfPath).isFile()) {
                         note(QStringLiteral("[fail] %1 does not exist").arg(m_pdfPath));
                         m_documentFailed = true;
                         return;
                     }
                     app->openPath(m_pdfPath);
                 },
                 [this, reader, app] {
                     if (m_documentFailed)
                         return true;
                     if (documentReady() && AppState::samePath(reader->filePath(), m_pdfPath))
                         return true;
                     if (!reader->loading() && !app->openingFile() && !reader->errorMessage().isEmpty()) {
                         note(QStringLiteral("[fail] open: %1").arg(reader->errorMessage()));
                         m_documentFailed = true;
                         return true;
                     }
                     return false;
                 },
                 kOpenTimeoutMs, 200, false});

        // Deterministic starting point: double layout, fit page, an inner spread.
        addStep({QStringLiteral("prepare double-page spread"),
                 [this, reader, app] {
                     m_bookLayout = reader->layoutMode();
                     m_bookPage = reader->currentPage();
                     emit app->requestScreen(QStringLiteral("reader"));
                     reader->setLayoutMode(QStringLiteral("double"));
                     reader->zoom()->fitPage();
                     const int startPage = reader->pageCount() > 6 ? 2 : 0;
                     reader->goToPage(startPage, false);
                     note(QStringLiteral("[info] %1 pages, starting at page %2 (book was at page %3, layout %4)")
                              .arg(reader->pageCount())
                              .arg(startPage + 1)
                              .arg(m_bookPage + 1)
                              .arg(m_bookLayout));
                 },
                 stable(pagesReady), kPagesTimeoutMs, 500, true});
        addGrab(QStringLiteral("02-reader-double.png"), true);

        addTurnFrames();

        // 06/07 — single page
        addStep({QStringLiteral("single-page layout"),
                 [reader] { reader->setLayoutMode(QStringLiteral("single")); }, stable(pagesReady),
                 kPagesTimeoutMs, 400, true});
        addGrab(QStringLiteral("06-single.png"), true);
        addStep({QStringLiteral("single-page turn: start"),
                 [this, reader] {
                     const bool ok = reader->next();
                     note(QStringLiteral("[info] single-page forward turn %1").arg(ok ? "started" : "refused"));
                 },
                 stable(idle), kIdleTimeoutMs, 100, true});
        addStep({QStringLiteral("single-page turn: model progress 0.5"),
                 [this, reader] {
                     AnimationController* anim = reader->animation();
                     const qreal reached = advanceTurnTo([anim] { return anim->modelProgress(); }, 0.5);
                     note(QStringLiteral("[info] single-page turn at model progress %1").arg(pct(reached)));
                 },
                 stable(idle, 2), kFrameTimeoutMs, 80, true});
        addGrab(QStringLiteral("07-single-turn.png"), true);
        addStep({QStringLiteral("single-page turn: finish"), [reader] { reader->animation()->finishNow(); },
                 stable(pagesReady), kPagesTimeoutMs, 200, true});

        // 08 — continuous
        addStep({QStringLiteral("continuous layout"),
                 [reader] { reader->setLayoutMode(QStringLiteral("continuous")); }, stable(idle, 6),
                 kPagesTimeoutMs, 900, true});
        addGrab(QStringLiteral("08-continuous.png"), true);

        // Themes are shown on the double-page reader.
        addStep({QStringLiteral("back to double-page layout"),
                 [reader] {
                     reader->animation()->setManualClock(false);
                     reader->setLayoutMode(QStringLiteral("double"));
                 },
                 stable(pagesReady), kPagesTimeoutMs, 400, true});
    }

    // 09/10 — themes
    addStep({QStringLiteral("dark theme"), [settings] { settings->setTheme(QStringLiteral("dark")); },
             stable(idle), kIdleTimeoutMs, 800, false});
    addGrab(QStringLiteral("09-dark.png"), false);
    addStep({QStringLiteral("sepia theme"), [settings] { settings->setTheme(QStringLiteral("sepia")); },
             stable(idle), kIdleTimeoutMs, 800, false});
    addGrab(QStringLiteral("10-sepia.png"), false);
    addStep({QStringLiteral("restore theme"),
             [this, settings] {
                 settings->setTheme(m_userTheme);
                 note(QStringLiteral("[info] theme restored to '%1'").arg(m_userTheme));
             },
             {}, 0, 400, false});

    // 11 — settings
    addStep({QStringLiteral("show settings"), [app] { emit app->requestScreen(QStringLiteral("settings")); },
             stable(idle), kIdleTimeoutMs, 900, false});
    addGrab(QStringLiteral("11-settings.png"), false);

    // 12 — library again, now with the imported book on the shelf
    if (!m_pdfPath.isEmpty()) {
        addStep({QStringLiteral("library with books"),
                 [app] { emit app->requestScreen(QStringLiteral("library")); }, stable(idle), kIdleTimeoutMs, 900,
                 false});
        addGrab(QStringLiteral("12-library-shelf.png"), false);
    }

    addStep({QStringLiteral("restore user state"),
             [this, app] {
                 restoreUserState();
                 emit app->requestScreen(documentReady() ? QStringLiteral("reader") : QStringLiteral("library"));
             },
             {}, 0, 300, false});
}

void CaptureScript::addTurnFrames()
{
    ReaderController* reader = m_ctx.reader;
    const auto idle = [this] { return rendererIdle(); };
    const auto pagesReady = [this] { return documentReady() && rendererIdle() && visiblePagesRendered(); };

    addStep({QStringLiteral("forward turn: start"),
             [this, reader] {
                 AnimationController* anim = reader->animation();
                 anim->setManualClock(true);
                 if (anim->instant())
                     note(QStringLiteral("[info] animation controller is in instant mode (software renderer or "
                                         "animations off): turn frames show the finished turn"));
                 const bool ok = reader->next();
                 note(QStringLiteral("[info] forward turn %1").arg(ok ? "started" : "refused (last page?)"));
             },
             stable(idle), kIdleTimeoutMs, 120, true});

    for (const qreal target : {0.15, 0.35, 0.5, 0.7, 0.9}) {
        const QString label = QStringLiteral("%1").arg(qRound(target * 100), 2, 10, QLatin1Char('0'));
        addStep({QStringLiteral("forward turn: model progress %1").arg(target),
                 [this, reader, target] {
                     AnimationController* anim = reader->animation();
                     const qreal reached = advanceTurnTo([anim] { return anim->modelProgress(); }, target);
                     note(QStringLiteral("[info] forward turn at model progress %1 (target %2)")
                              .arg(pct(reached), pct(target)));
                 },
                 stable(idle, 2), kFrameTimeoutMs, 80, true});
        addGrab(QStringLiteral("03-turn-%1.png").arg(label), true);
    }

    addStep({QStringLiteral("forward turn: finish"), [reader] { reader->animation()->finishNow(); },
             stable(pagesReady), kPagesTimeoutMs, 300, true});
    addGrab(QStringLiteral("04-after-turn.png"), true);

    addStep({QStringLiteral("backward turn: start"),
             [this, reader] {
                 const bool ok = reader->previous();
                 note(QStringLiteral("[info] backward turn %1").arg(ok ? "started" : "refused"));
             },
             stable(idle), kIdleTimeoutMs, 120, true});
    addStep({QStringLiteral("backward turn: progress 0.4"),
             [this, reader] {
                 AnimationController* anim = reader->animation();
                 const qreal reached = advanceTurnTo([anim] { return anim->progress(); }, 0.4);
                 note(QStringLiteral("[info] backward turn at progress %1 (model progress %2)")
                          .arg(pct(reached), pct(anim->modelProgress())));
             },
             stable(idle, 2), kFrameTimeoutMs, 80, true});
    addGrab(QStringLiteral("05-back-turn.png"), true);
    addStep({QStringLiteral("backward turn: finish"), [reader] { reader->animation()->finishNow(); },
             stable(pagesReady), kPagesTimeoutMs, 300, true});
}

// ----------------------------------------------------------------- runner

void CaptureScript::runCurrentStep()
{
    if (m_done)
        return;
    ++m_generation;
    if (m_index < 0 || m_index >= m_steps.size()) {
        finish(0);
        return;
    }
    const Step& step = m_steps.at(m_index);
    if (step.needsDocument && !documentReady()) {
        note(QStringLiteral("[skip] %1 (no document open)").arg(step.name));
        advanceToNextStep();
        return;
    }
    qCInfo(lcApp).noquote() << QStringLiteral("capture: step %1/%2: %3").arg(m_index + 1).arg(m_steps.size()).arg(step.name);
    m_stepClock.start();
    if (step.action)
        step.action();
    if (m_done)
        return;
    poll();
}

void CaptureScript::poll()
{
    if (m_done || m_index < 0 || m_index >= m_steps.size())
        return;
    const Step& step = m_steps.at(m_index);
    if (!step.ready || step.ready()) {
        stepDone(false);
        return;
    }
    if (m_stepClock.elapsed() >= step.timeoutMs) {
        stepDone(true);
        return;
    }
    m_pollTimer.start(kPollIntervalMs);
}

void CaptureScript::stepDone(bool timedOut)
{
    const Step& step = m_steps.at(m_index);
    if (timedOut) {
        ++m_timeouts;
        qCWarning(lcApp).noquote() << QStringLiteral("capture: step '%1' timed out after %2 ms, continuing")
                                          .arg(step.name)
                                          .arg(step.timeoutMs);
        note(QStringLiteral("[timeout] %1 (%2 ms)").arg(step.name).arg(step.timeoutMs));
    }
    const quint64 generation = m_generation;
    QTimer::singleShot(step.settleMs, this, [this, generation] {
        if (!m_done && generation == m_generation)
            advanceToNextStep();
    });
}

void CaptureScript::advanceToNextStep()
{
    ++m_index;
    const quint64 generation = ++m_generation;
    // Always through the event loop: lets QML react and avoids recursion
    // when several steps are skipped.
    QTimer::singleShot(0, this, [this, generation] {
        if (!m_done && generation == m_generation)
            runCurrentStep();
    });
}

void CaptureScript::finish(int exitCode)
{
    if (m_done)
        return;
    m_done = true;
    ++m_generation;
    m_pollTimer.stop();
    m_watchdog.stop();
    restoreUserState();

    int code = exitCode;
    if (code == 0 && (m_grabFailures > 0 || m_documentFailed))
        code = 2;

    QStringList header;
    header << QStringLiteral("FlipX capture report");
    header << QStringLiteral("date: %1").arg(QDateTime::currentDateTime().toString(Qt::ISODate));
    header << QStringLiteral("version: %1, Qt %2").arg(QCoreApplication::applicationVersion(),
                                                       QString::fromLatin1(qVersion()));
    if (m_window) {
        const QSGRendererInterface* ri = m_window->rendererInterface();
        header << QStringLiteral("graphics: %1")
                      .arg(Application::graphicsApiName(ri ? ri->graphicsApi() : QSGRendererInterface::Unknown));
        header << QStringLiteral("window: %1x%2 @ %3x")
                      .arg(m_window->width())
                      .arg(m_window->height())
                      .arg(m_window->devicePixelRatio());
    }
    header << QStringLiteral("pdf: %1").arg(m_pdfPath.isEmpty() ? QStringLiteral("(none)") : m_pdfPath);
    header << QStringLiteral("result: exit %1, %2 images, %3 failed grabs, %4 timeouts, %5 ms")
                  .arg(code)
                  .arg(m_grabbed)
                  .arg(m_grabFailures)
                  .arg(m_timeouts)
                  .arg(m_totalClock.isValid() ? m_totalClock.elapsed() : 0);
    header << QString();

    if (QDir().mkpath(m_outputDir)) {
        QSaveFile report(QDir(m_outputDir).filePath(QStringLiteral("capture-report.txt")));
        if (report.open(QIODevice::WriteOnly | QIODevice::Text)) {
            report.write((header + m_report).join(QLatin1Char('\n')).toUtf8());
            report.write("\n");
            if (!report.commit())
                qCWarning(lcApp) << "capture: could not write capture-report.txt:" << report.errorString();
        }
    }

    qCInfo(lcApp).noquote() << QStringLiteral("capture: done - %1 images, %2 failed, %3 timeouts, exit code %4")
                                   .arg(m_grabbed)
                                   .arg(m_grabFailures)
                                   .arg(m_timeouts)
                                   .arg(code);
    emit finished(code);
}

void CaptureScript::restoreUserState()
{
    if (!m_userStateSaved || m_userStateRestored)
        return;
    m_userStateRestored = true;

    if (m_ctx.reader) {
        AnimationController* anim = m_ctx.reader->animation();
        if (anim->isBusy())
            anim->finishNow();
        anim->setManualClock(false);
        if (documentReady() && !m_bookLayout.isEmpty()) {
            m_ctx.reader->setLayoutMode(m_bookLayout);
            if (m_bookPage >= 0)
                m_ctx.reader->goToPage(m_bookPage, false);
            m_ctx.reader->saveProgress();
        }
    }
    if (m_ctx.settings && !m_userTheme.isEmpty() && m_ctx.settings->theme() != m_userTheme)
        m_ctx.settings->setTheme(m_userTheme);
}

// ---------------------------------------------------------------- helpers

void CaptureScript::grab(const QString& fileName)
{
    if (!m_window) {
        ++m_grabFailures;
        note(QStringLiteral("[fail] %1: window is gone").arg(fileName));
        return;
    }
    const QImage image = m_window->grabWindow();
    if (image.isNull()) {
        ++m_grabFailures;
        qCWarning(lcApp).noquote() << "capture: grabWindow() returned a null image for" << fileName;
        note(QStringLiteral("[fail] %1: grabWindow() returned a null image").arg(fileName));
        return;
    }
    const QString path = QDir(m_outputDir).filePath(fileName);
    if (!image.save(path, "PNG")) {
        ++m_grabFailures;
        qCWarning(lcApp).noquote() << "capture: cannot write" << QDir::toNativeSeparators(path);
        note(QStringLiteral("[fail] %1: cannot write file").arg(fileName));
        return;
    }
    ++m_grabbed;
    qCInfo(lcApp).noquote() << QStringLiteral("capture: saved %1 (%2x%3)").arg(fileName).arg(image.width()).arg(image.height());
    note(QStringLiteral("[ok] %1 %2x%3").arg(fileName).arg(image.width()).arg(image.height()));
}

void CaptureScript::note(const QString& line)
{
    const qint64 t = m_totalClock.isValid() ? m_totalClock.elapsed() : 0;
    m_report << QStringLiteral("%1 ms  %2").arg(t, 7).arg(line);
}

qreal CaptureScript::advanceTurnTo(const std::function<qreal()>& measure, qreal target)
{
    AnimationController* anim = m_ctx.reader->animation();
    for (int i = 0; i < kMaxAdvanceSteps && anim->isBusy() && measure() < target; ++i)
        anim->advance(kAdvanceStepMs);
    return measure();
}

bool CaptureScript::documentReady() const
{
    return m_ctx.reader && m_ctx.reader->documentOpen() && !m_ctx.reader->loading();
}

bool CaptureScript::visiblePagesRendered() const
{
    auto* pages = qobject_cast<PageManager*>(m_ctx.reader->pageSource());
    if (!pages || !documentReady())
        return false;
    for (const int page : {m_ctx.reader->firstVisiblePage(), m_ctx.reader->secondVisiblePage()}) {
        if (page < 0)
            continue;
        if (m_ctx.cache->best(pages->documentId(), page, pages->viewRotation(), 1).isNull())
            return false;
    }
    return true;
}

bool CaptureScript::rendererIdle() const
{
    return m_ctx.renderer && m_ctx.renderer->pendingCount() == 0;
}

} // namespace flipx

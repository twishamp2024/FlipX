#pragma once

#include <QElapsedTimer>
#include <QList>
#include <QObject>
#include <QPointer>
#include <QQuickWindow>
#include <QString>
#include <QStringList>
#include <QTimer>

#include <functional>

namespace flipx {

class AppSettings;
class AppState;
class PageTextureCache;
class PdfRenderer;
class ReaderController;

// ===========================================================================
// CaptureScript — scripted screenshots for visual verification (--capture).
// ===========================================================================
// Runs a fixed sequence of steps on the live application and saves
// QQuickWindow::grabWindow() images into the output directory:
//
//   01-library.png          library screen
//   02-reader-double.png    PDF open, double-page spread fully rendered
//   03-turn-15.png .. 03-turn-90.png
//                           forward turn frozen at model progress
//                           0.15, 0.35, 0.50, 0.70, 0.90 (manual clock)
//   04-after-turn.png       turn completed
//   05-back-turn.png        backward turn at progress ~0.4
//   06-single.png           single-page layout
//   07-single-turn.png      single-page forward turn at model progress 0.5
//   08-continuous.png       continuous layout
//   09-dark.png, 10-sepia.png
//                           themes (the user's theme is restored afterwards)
//   11-settings.png         settings screen (App.requestScreen("settings"))
//   12-library-shelf.png    library again with the opened book (only with [file.pdf])
//   capture-report.txt      what each step did, timeouts, image sizes
//
// Steps 02-08 need a PDF; without one they are skipped. Every step is driven
// by timers (the event loop never blocks), has a timeout and is logged. The
// user's theme, the book's layout and reading position are restored before
// finished() is emitted. exit code: 0 all images written, 2 otherwise.
// ===========================================================================
class CaptureScript : public QObject {
    Q_OBJECT
public:
    struct Context {
        QQuickWindow* window = nullptr;
        AppState* app = nullptr;
        ReaderController* reader = nullptr;
        AppSettings* settings = nullptr;
        PdfRenderer* renderer = nullptr;
        PageTextureCache* cache = nullptr;
    };

    static constexpr int kPollIntervalMs = 50;
    static constexpr int kWatchdogMs = 240000;

    CaptureScript(const Context& context, const QString& outputDir, const QString& pdfPath,
                  QObject* parent = nullptr);
    ~CaptureScript() override;

    // Starts the sequence (idempotent).
    void start();
    bool isRunning() const { return m_started && !m_done; }

signals:
    void finished(int exitCode);

private:
    struct Step {
        QString name;
        std::function<void()> action;   // run once when the step starts
        std::function<bool()> ready;    // polled until true (null = ready at once)
        int timeoutMs = 0;
        int settleMs = 0;               // extra wait after `ready`
        bool needsDocument = false;     // skipped when no document is open
    };

    void buildSteps();
    void addStep(Step step);
    void addGrab(const QString& fileName, bool needsDocument);
    void addTurnFrames();

    void runCurrentStep();
    void poll();
    void stepDone(bool timedOut);
    void advanceToNextStep();
    void finish(int exitCode);
    void restoreUserState();

    void grab(const QString& fileName);
    void note(const QString& line);
    // Advances the manual clock in small increments until `measure` reaches
    // `target` (or the turn ends). Returns the reached value.
    qreal advanceTurnTo(const std::function<qreal()>& measure, qreal target);

    bool documentReady() const;
    bool visiblePagesRendered() const;
    bool rendererIdle() const;
    // True when `condition` held on `polls` consecutive polls.
    std::function<bool()> stable(std::function<bool()> condition, int polls = 3);

    Context m_ctx;
    QPointer<QQuickWindow> m_window;
    QString m_outputDir;
    QString m_pdfPath;

    QList<Step> m_steps;
    int m_index = -1;
    bool m_started = false;
    bool m_done = false;
    quint64 m_generation = 0;    // invalidates stale timer callbacks
    QTimer m_pollTimer;
    QTimer m_watchdog;
    QElapsedTimer m_stepClock;
    QElapsedTimer m_totalClock;

    int m_grabbed = 0;
    int m_grabFailures = 0;
    int m_timeouts = 0;
    bool m_documentFailed = false;
    QStringList m_report;

    // user state to restore
    bool m_userStateSaved = false;
    bool m_userStateRestored = false;
    QString m_userTheme;
    QString m_bookLayout;
    int m_bookPage = -1;
};

} // namespace flipx

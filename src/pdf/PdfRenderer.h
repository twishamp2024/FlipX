#pragma once

#include "IPdfDocument.h"

#include <QImage>
#include <QObject>
#include <QSize>

#include <functional>
#include <memory>

namespace flipx {

enum class RenderPriority : int {
    Visible = 0,   // on screen right now
    Adjacent = 1,  // next/previous spread (needed for the page-turn)
    Prefetch = 2,  // further ahead
    Thumbnail = 3, // sidebar thumbnails, covers
};

struct RenderRequest {
    PdfDocumentPtr document;   // required
    quint64 documentId = 0;    // caller-defined identity used for dedup/cancel
    int page = -1;
    QSize pixelSize;           // exact output size (device pixels)
    int viewRotation = 0;
    RenderPriority priority = RenderPriority::Visible;
};

// Asynchronous page rasteriser backed by a private worker pool.
//
// * Jobs run highest-priority first (FIFO within a priority).
// * A request identical to a queued/running job (same documentId, page,
//   pixelSize, rotation) is coalesced: the existing job id is returned and its
//   priority raised if the new one is more urgent.
// * Cancelled jobs that have not started are dropped; jobs already inside
//   PDFium finish but their result is discarded.
// * All signals are emitted on the thread that owns the PdfRenderer (GUI).
// * Images are delivered without copies (implicit sharing).
class PdfRenderer : public QObject {
    Q_OBJECT
public:
    explicit PdfRenderer(QObject* parent = nullptr);
    ~PdfRenderer() override; // cancels everything and waits for workers

    void setMaxThreads(int threads); // clamped to 1..8
    int maxThreads() const;

    quint64 request(const RenderRequest& request); // returns job id (never 0)
    void cancel(quint64 jobId);
    void cancelDocument(quint64 documentId);
    // Cancels pending jobs for which predicate returns true.
    void cancelIf(const std::function<bool(const RenderRequest&)>& predicate);
    void cancelAll();

    int pendingCount() const;  // queued + running
    bool waitForIdle(int timeoutMs); // test helper; processes no events

signals:
    void pageRendered(quint64 jobId, quint64 documentId, int page, QSize pixelSize, int viewRotation,
                      const QImage& image);
    void renderFailed(quint64 jobId, quint64 documentId, int page, const QString& message);

private:
    struct Impl;
    std::shared_ptr<Impl> d;
};

} // namespace flipx

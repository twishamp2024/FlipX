#pragma once

#include "IPdfDocument.h"

#include <QList>
#include <QObject>
#include <QString>

#include <memory>

namespace flipx {

// Background full-text search across a document.
//
// start() cancels any running search, then scans pages on a worker thread,
// beginning at `startPage` and wrapping around. Results stream back in
// batches (one batch per page that has hits) on the owner's thread, in the
// order pages were scanned. A search for an empty/whitespace query finishes
// immediately with zero hits.
class PdfSearchEngine : public QObject {
    Q_OBJECT
public:
    explicit PdfSearchEngine(QObject* parent = nullptr);
    ~PdfSearchEngine() override; // cancels and waits

    void start(PdfDocumentPtr document, const QString& query, SearchFlags flags = SearchFlag::None,
               int startPage = 0, int viewRotation = 0);
    void cancel();
    bool isRunning() const;
    quint64 currentSearchId() const;

    // Synchronous helper (tests / small docs): all hits in page order.
    static QList<PdfSearchHit> searchAll(IPdfDocument& document, const QString& query,
                                         SearchFlags flags = SearchFlag::None, int viewRotation = 0);

signals:
    void started(quint64 searchId, const QString& query);
    void hitsFound(quint64 searchId, const QList<flipx::PdfSearchHit>& hits);
    void progress(quint64 searchId, int pagesSearched, int pageCount);
    void finished(quint64 searchId, int totalHits, bool cancelled);

private:
    struct Impl;
    std::shared_ptr<Impl> d;
};

} // namespace flipx

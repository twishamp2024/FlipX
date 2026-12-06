#pragma once

#include "animation/PageTextureCache.h"
#include "pdf/PdfRenderer.h"

#include <QHash>
#include <QMutex>
#include <QPointer>
#include <QQuickAsyncImageProvider>

namespace flipx {

// Process-wide registry of open documents addressable from QML image URLs.
// Thread-safe (the image provider is called from QML's loader threads).
class DocumentRegistry {
public:
    // Returns a token (decimal string of a new unique id) for the document.
    quint64 add(PdfDocumentPtr document);
    void remove(quint64 id);
    PdfDocumentPtr find(quint64 id) const;

private:
    mutable QMutex m_mutex;
    QHash<quint64, PdfDocumentPtr> m_docs;
    quint64 m_next = 1;
};

// Async image provider registered as "flipx".
//
//   image://flipx/<docId>/<page>/<width>[/<rotation>]
//
// Renders through the shared PdfRenderer (priority Thumbnail for widths up to
// 320 px, Visible otherwise) and consults/fills the PageTextureCache for exact
// matches. Unknown documents or bad pages produce an error response, never a
// crash. Cancelled responses cancel their render job.
class PdfImageProvider : public QQuickAsyncImageProvider {
public:
    PdfImageProvider(DocumentRegistry* registry, PdfRenderer* renderer, PageTextureCache* cache);
    ~PdfImageProvider() override;

    QQuickImageResponse* requestImageResponse(const QString& id, const QSize& requestedSize) override;

    // Parses "<docId>/<page>/<width>[/<rotation>]"; returns false if malformed.
    static bool parseId(const QString& id, quint64* docId, int* page, int* width, int* rotation);

private:
    DocumentRegistry* m_registry;
    QPointer<PdfRenderer> m_renderer;
    PageTextureCache* m_cache; // GUI-thread only: accessed via queued calls
};

} // namespace flipx

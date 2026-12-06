#include "pdf/pdfium/PdfiumLibrary.h"

#include "core/Logger.h"

#include <fpdfview.h>

#include <QtGlobal>

namespace flipx::pdfium {

namespace {

thread_local bool t_lockHeld = false;

// Guards s_instance and s_initCount. Never held while calling into PDFium
// except for Init/Destroy, which additionally take the engine lock.
std::mutex& lifetimeMutex()
{
    static auto* m = new std::mutex; // leaked on purpose: outlives static dtors
    return *m;
}

std::weak_ptr<PdfiumLibrary>& weakInstance()
{
    static auto* w = new std::weak_ptr<PdfiumLibrary>; // leaked on purpose
    return *w;
}

// Number of constructed-but-not-destroyed PdfiumLibrary objects. PDFium is
// initialised on the 0 -> 1 transition and destroyed on 1 -> 0. Using a count
// (rather than the weak_ptr alone) makes acquire() racing with the destructor
// of the previous instance safe: the new instance bumps the count to 2 before
// the old destructor decrements it, so PDFium is never torn down underneath it.
int s_initCount = 0;

} // namespace

std::mutex& PdfiumLibrary::engineMutex()
{
    static auto* m = new std::mutex; // leaked on purpose: outlives static dtors
    return *m;
}

std::shared_ptr<PdfiumLibrary> PdfiumLibrary::acquire()
{
    Q_ASSERT_X(!t_lockHeld, "PdfiumLibrary::acquire", "must not be called with the engine lock held");
    std::lock_guard guard(lifetimeMutex());
    if (auto existing = weakInstance().lock())
        return existing;
    std::shared_ptr<PdfiumLibrary> created(new PdfiumLibrary);
    weakInstance() = created;
    return created;
}

PdfiumLibrary::PdfiumLibrary()
{
    // Called with lifetimeMutex() held (from acquire()).
    if (s_initCount++ == 0) {
        PdfiumLock lock;
        FPDF_LIBRARY_CONFIG config{};
        config.version = 2;
        config.m_pUserFontPaths = nullptr; // platform default font paths
        config.m_pIsolate = nullptr;       // no V8 in this build
        config.m_v8EmbedderSlot = 0;
        FPDF_InitLibraryWithConfig(&config);
        qCDebug(lcPdf) << "PDFium initialised";
    }
}

PdfiumLibrary::~PdfiumLibrary()
{
    Q_ASSERT_X(!t_lockHeld, "~PdfiumLibrary", "last reference released with the engine lock held");
    std::lock_guard guard(lifetimeMutex());
    if (--s_initCount == 0) {
        PdfiumLock lock;
        FPDF_DestroyLibrary();
        qCDebug(lcPdf) << "PDFium destroyed";
    }
}

int PdfiumLibrary::liveInstances()
{
    std::lock_guard guard(lifetimeMutex());
    return s_initCount;
}

namespace {
// Checks for recursive locking *before* blocking on the mutex, so a misuse
// asserts in debug builds instead of deadlocking silently.
std::mutex& checkedEngineMutex()
{
    Q_ASSERT_X(!t_lockHeld, "PdfiumLock", "PDFium engine lock is not recursive");
    return PdfiumLibrary::engineMutex();
}
} // namespace

PdfiumLock::PdfiumLock() : m_lock(checkedEngineMutex())
{
    t_lockHeld = true;
}

PdfiumLock::~PdfiumLock()
{
    t_lockHeld = false;
}

bool PdfiumLock::isHeldByCurrentThread()
{
    return t_lockHeld;
}

} // namespace flipx::pdfium

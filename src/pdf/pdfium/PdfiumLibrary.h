#pragma once

// Process-wide PDFium lifetime and locking.
//
// This header deliberately does NOT include any PDFium header so that code
// outside the private pdfium/ folder (e.g. tests that need to hold the engine
// lock to make a race deterministic) can use it without PDFium include paths.

#include <memory>
#include <mutex>

namespace flipx::pdfium {

// Owns the process-wide PDFium initialisation.
//
// PDFium has global state (font manager, page-module singletons, codec
// caches) that is created by FPDF_InitLibraryWithConfig and torn down by
// FPDF_DestroyLibrary. Every object that calls into PDFium holds a
// std::shared_ptr<PdfiumLibrary> obtained from acquire(); the library is
// initialised when the first user appears and destroyed when the last one
// goes away (acquire() keeps only a weak reference).
//
// WHY ONE GLOBAL LOCK: PDFium is not thread-safe. Even calls on *different*
// FPDF_DOCUMENTs share unsynchronised globals (font cache, CPDF_ModuleMgr,
// the last-error variable, the FreeType library instance), so two threads
// may never be inside PDFium at the same time. engineMutex() is that single
// lock; every PDFium call in FlipX happens while a PdfiumLock is held.
class PdfiumLibrary {
public:
    // Returns the live library instance, initialising PDFium if necessary.
    // Thread-safe. Must NOT be called while holding a PdfiumLock.
    static std::shared_ptr<PdfiumLibrary> acquire();

    // The single lock serialising every PDFium call in the process.
    // (Intentionally leaked so it outlives static destructors.)
    static std::mutex& engineMutex();

    ~PdfiumLibrary();
    PdfiumLibrary(const PdfiumLibrary&) = delete;
    PdfiumLibrary& operator=(const PdfiumLibrary&) = delete;

    // Number of PdfiumLibrary objects alive (0 or 1 normally; can briefly be
    // 2 while one is being destroyed and a new one acquired). Test helper.
    static int liveInstances();

private:
    PdfiumLibrary();
};

// RAII guard for PdfiumLibrary::engineMutex(). Not recursive: taking it twice
// on the same thread is a programming error (asserted in debug builds).
class PdfiumLock {
public:
    PdfiumLock();
    ~PdfiumLock();
    PdfiumLock(const PdfiumLock&) = delete;
    PdfiumLock& operator=(const PdfiumLock&) = delete;

    // True if the calling thread currently holds the engine lock.
    static bool isHeldByCurrentThread();

private:
    std::unique_lock<std::mutex> m_lock;
};

} // namespace flipx::pdfium

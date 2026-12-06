#pragma once

#include <QString>

namespace flipx {

// Central place for every on-disk location FlipX writes to.
// All directories are created on first access.
class AppPaths {
public:
    // Overrides the root used for data/cache (tests use a QTemporaryDir).
    // Pass an empty string to restore the platform defaults.
    static void setRootOverride(const QString& root);

    static QString dataDir();      // QStandardPaths::AppDataLocation
    static QString cacheDir();     // QStandardPaths::CacheLocation
    static QString coversDir();    // <data>/covers
    static QString soundsDir();    // <cache>/sounds (synthesised WAVs)
    static QString logsDir();      // <data>/logs
    static QString databasePath(); // <data>/flipx.sqlite3

private:
    static QString ensure(const QString& path);
};

} // namespace flipx

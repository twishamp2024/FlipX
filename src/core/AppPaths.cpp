#include "AppPaths.h"

#include <QDir>
#include <QMutex>
#include <QMutexLocker>
#include <QStandardPaths>

namespace flipx {

namespace {
QMutex g_mutex;
QString g_rootOverride; // guarded by g_mutex

QString rootOverride()
{
    QMutexLocker lock(&g_mutex);
    return g_rootOverride;
}
} // namespace

void AppPaths::setRootOverride(const QString& root)
{
    QMutexLocker lock(&g_mutex);
    g_rootOverride = root;
}

QString AppPaths::ensure(const QString& path)
{
    QDir().mkpath(path);
    return QDir::cleanPath(path);
}

QString AppPaths::dataDir()
{
    const QString root = rootOverride();
    if (!root.isEmpty())
        return ensure(root + QStringLiteral("/data"));
    QString dir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    if (dir.isEmpty())
        dir = QDir::homePath() + QStringLiteral("/.flipx");
    return ensure(dir);
}

QString AppPaths::cacheDir()
{
    const QString root = rootOverride();
    if (!root.isEmpty())
        return ensure(root + QStringLiteral("/cache"));
    QString dir = QStandardPaths::writableLocation(QStandardPaths::CacheLocation);
    if (dir.isEmpty())
        dir = dataDir() + QStringLiteral("/cache");
    return ensure(dir);
}

QString AppPaths::coversDir() { return ensure(dataDir() + QStringLiteral("/covers")); }
QString AppPaths::soundsDir() { return ensure(cacheDir() + QStringLiteral("/sounds")); }
QString AppPaths::logsDir() { return ensure(dataDir() + QStringLiteral("/logs")); }
QString AppPaths::databasePath() { return dataDir() + QStringLiteral("/flipx.sqlite3"); }

} // namespace flipx

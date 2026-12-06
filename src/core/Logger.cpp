#include "Logger.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QMutex>
#include <QMutexLocker>
#include <QTextStream>

#include <cstdio>

Q_LOGGING_CATEGORY(lcApp, "flipx.app")
Q_LOGGING_CATEGORY(lcPdf, "flipx.pdf")
Q_LOGGING_CATEGORY(lcRender, "flipx.render")
Q_LOGGING_CATEGORY(lcAnim, "flipx.anim", QtInfoMsg)
Q_LOGGING_CATEGORY(lcReader, "flipx.reader")
Q_LOGGING_CATEGORY(lcLibrary, "flipx.library")
Q_LOGGING_CATEGORY(lcStorage, "flipx.storage")
Q_LOGGING_CATEGORY(lcAudio, "flipx.audio")
Q_LOGGING_CATEGORY(lcPlatform, "flipx.platform")

namespace flipx {

namespace {

constexpr qint64 kMaxLogBytes = 2 * 1024 * 1024;

struct LogState {
    QMutex mutex;
    QFile file;
    QString path;
    QtMessageHandler previous = nullptr;
    bool installed = false;
};

LogState& state()
{
    static LogState s;
    return s;
}

const char* levelName(QtMsgType type)
{
    switch (type) {
    case QtDebugMsg: return "DEBUG";
    case QtInfoMsg: return "INFO ";
    case QtWarningMsg: return "WARN ";
    case QtCriticalMsg: return "ERROR";
    case QtFatalMsg: return "FATAL";
    }
    return "?????";
}

void rotateIfNeeded(LogState& s)
{
    if (!s.file.isOpen() || s.file.size() < kMaxLogBytes)
        return;
    s.file.close();
    const QString rotated = QFileInfo(s.path).absolutePath() + QStringLiteral("/flipx.1.log");
    QFile::remove(rotated);
    QFile::rename(s.path, rotated);
    s.file.setFileName(s.path);
    if (!s.file.open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text))
        std::fputs("FlipX: cannot reopen log file after rotation\n", stderr);
}

void handler(QtMsgType type, const QMessageLogContext& context, const QString& message)
{
    LogState& s = state();
    const QByteArray line = QStringLiteral("%1 %2 [%3] %4\n")
                                .arg(QDateTime::currentDateTime().toString(Qt::ISODateWithMs),
                                     QString::fromLatin1(levelName(type)),
                                     QString::fromLatin1(context.category ? context.category : "default"),
                                     message)
                                .toUtf8();
    {
        QMutexLocker lock(&s.mutex);
        std::fwrite(line.constData(), 1, size_t(line.size()), stderr);
        std::fflush(stderr);
        if (s.file.isOpen()) {
            s.file.write(line);
            s.file.flush();
            rotateIfNeeded(s);
        }
    }
    if (type == QtFatalMsg)
        std::abort();
}

} // namespace

void Logger::install(const QString& logDirectory)
{
    LogState& s = state();
    QMutexLocker lock(&s.mutex);
    if (s.installed)
        return;
    QDir().mkpath(logDirectory);
    s.path = QDir(logDirectory).filePath(QStringLiteral("flipx.log"));
    s.file.setFileName(s.path);
    if (!s.file.open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text))
        std::fprintf(stderr, "FlipX: cannot open log file %s\n", qPrintable(s.path));
    s.previous = qInstallMessageHandler(handler);
    s.installed = true;
}

void Logger::uninstall()
{
    LogState& s = state();
    QMutexLocker lock(&s.mutex);
    if (!s.installed)
        return;
    qInstallMessageHandler(s.previous);
    s.file.close();
    s.installed = false;
}

QString Logger::logFilePath()
{
    LogState& s = state();
    QMutexLocker lock(&s.mutex);
    return s.path;
}

} // namespace flipx

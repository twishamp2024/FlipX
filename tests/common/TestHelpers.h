#pragma once

#include <QString>
#include <QTemporaryDir>

#include <memory>

namespace flipx::test {

// A temporary directory that lives for the whole test process; also points
// AppPaths at it so tests never touch the user's real data/cache.
class TestEnvironment {
public:
    static TestEnvironment& instance();
    QString path() const { return m_dir.path(); }
    // Absolute path for a file inside the temp directory (sub-dirs created).
    QString filePath(const QString& relative) const;

private:
    TestEnvironment();
    QTemporaryDir m_dir;
};

inline QString tempFile(const QString& relative) { return TestEnvironment::instance().filePath(relative); }

} // namespace flipx::test

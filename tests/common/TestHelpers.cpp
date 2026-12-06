#include "TestHelpers.h"

#include "core/AppPaths.h"

#include <QDir>
#include <QFileInfo>

namespace flipx::test {

TestEnvironment& TestEnvironment::instance()
{
    static TestEnvironment env;
    return env;
}

TestEnvironment::TestEnvironment()
{
    m_dir.setAutoRemove(true);
    AppPaths::setRootOverride(m_dir.path() + QStringLiteral("/appdata"));
}

QString TestEnvironment::filePath(const QString& relative) const
{
    const QString full = QDir(m_dir.path()).filePath(relative);
    QDir().mkpath(QFileInfo(full).absolutePath());
    return full;
}

} // namespace flipx::test

#include "platform/PlatformServices.h"

#include <gtest/gtest.h>

#include <QCoreApplication>
#include <QFileOpenEvent>
#include <QSignalSpy>

using flipx::PlatformServices;

TEST(PlatformServicesUrl, AcceptsWebAndMailLinks)
{
    EXPECT_TRUE(PlatformServices::isSafeExternalUrl(QStringLiteral("https://example.com")));
    EXPECT_TRUE(PlatformServices::isSafeExternalUrl(QStringLiteral("http://example.com/path?q=1#frag")));
    EXPECT_TRUE(PlatformServices::isSafeExternalUrl(QStringLiteral("HTTPS://Example.COM/a/b")));
    EXPECT_TRUE(PlatformServices::isSafeExternalUrl(QStringLiteral("https://example.com:8443/x")));
    EXPECT_TRUE(PlatformServices::isSafeExternalUrl(QStringLiteral("https://example.com/search?q=a@b")));
    EXPECT_TRUE(PlatformServices::isSafeExternalUrl(QStringLiteral("  https://example.com  ")));
    EXPECT_TRUE(PlatformServices::isSafeExternalUrl(QStringLiteral("mailto:someone@example.com")));
    EXPECT_TRUE(PlatformServices::isSafeExternalUrl(QStringLiteral("mailto:someone@example.com?subject=Hi")));
}

TEST(PlatformServicesUrl, RefusesOtherSchemes)
{
    const char* const unsafe[] = {
        "file:///C:/Windows/System32/calc.exe",
        "file:///etc/passwd",
        "javascript:alert(1)",
        "JavaScript:alert(1)",
        "data:text/html,<script>alert(1)</script>",
        "vbscript:msgbox",
        "ftp://example.com/file",
        "smb://server/share",
        "ms-settings:privacy",
        "search-ms:query=x",
        "C:\\Windows\\notepad.exe",
        "/usr/bin/xterm",
        "calc.exe",
        "example.com",
        "//example.com/path",
        "",
        "   ",
    };
    for (const char* url : unsafe)
        EXPECT_FALSE(PlatformServices::isSafeExternalUrl(QString::fromLatin1(url))) << url;
}

TEST(PlatformServicesUrl, RefusesMalformedOrDeceptiveWebLinks)
{
    const char* const unsafe[] = {
        "http://",
        "https:///path-only",
        "https://user:password@example.com/",
        "https://user@example.com/",
        "https://exa mple.com/",
        "https://example.com/\nfile:///etc/passwd",
        "https://example.com/\tx",
        "http://exa<mple.com/",
        "mailto:",
        "mailto:not-an-address",
    };
    for (const char* url : unsafe)
        EXPECT_FALSE(PlatformServices::isSafeExternalUrl(QString::fromLatin1(url))) << url;

    const QString veryLong = QStringLiteral("https://example.com/") + QString(5000, QLatin1Char('a'));
    EXPECT_FALSE(PlatformServices::isSafeExternalUrl(veryLong));
    // Zero-width / bidi format characters can disguise the real target.
    EXPECT_FALSE(PlatformServices::isSafeExternalUrl(QStringLiteral("https://exa\u200Bmple.com/")));
    EXPECT_FALSE(PlatformServices::isSafeExternalUrl(QStringLiteral("https://example.com/\u202Efdp.exe")));
}

TEST(PlatformServicesUrl, OpenExternalUrlRefusesUnsafe)
{
    PlatformServices services;
    EXPECT_FALSE(services.openExternalUrl(QStringLiteral("file:///C:/Windows/System32/calc.exe")));
    EXPECT_FALSE(services.openExternalUrl(QStringLiteral("javascript:alert(1)")));
}

TEST(PlatformServices, Versions)
{
    PlatformServices services;
    EXPECT_EQ(services.pdfiumVersion(), QStringLiteral("160.0.8193.0"));
    EXPECT_EQ(services.qtVersion(), QString::fromLatin1(qVersion()));
    EXPECT_FALSE(services.appVersion().isEmpty());
#ifdef Q_OS_WIN
    EXPECT_EQ(services.osName(), QStringLiteral("Windows"));
#endif
}

TEST(PlatformServices, UrlHelpers)
{
    PlatformServices services;
#ifdef Q_OS_WIN
    const QString path = QStringLiteral("C:/Books/My Book.pdf");
#else
    const QString path = QStringLiteral("/home/reader/Books/My Book.pdf");
#endif
    const QUrl url = services.localFileToUrl(path);
    EXPECT_TRUE(url.isLocalFile());
    EXPECT_EQ(services.urlToLocalFile(url), path);
    EXPECT_TRUE(services.urlToLocalFile(QUrl(QStringLiteral("https://example.com/a.pdf"))).isEmpty());
    EXPECT_TRUE(services.localFileToUrl(QString()).isEmpty());
}

TEST(PlatformServices, GraphicsInfoSignals)
{
    PlatformServices services;
    QSignalSpy spy(&services, &PlatformServices::graphicsInfoChanged);
    services.setGraphicsInfo(QStringLiteral("Direct3D 11"), true);
    services.setGraphicsInfo(QStringLiteral("Direct3D 11"), true); // unchanged
    services.setGraphicsError(QStringLiteral("boom"));
    EXPECT_EQ(spy.count(), 2);
    EXPECT_EQ(services.graphicsApi(), QStringLiteral("Direct3D 11"));
    EXPECT_EQ(services.graphicsError(), QStringLiteral("boom"));
}

TEST(PlatformServices, FileOpenEventIsForwarded)
{
    PlatformServices services;
    QSignalSpy spy(&services, &PlatformServices::fileOpenRequested);
    QFileOpenEvent event(QStringLiteral("C:/Books/opened.pdf"));
    QCoreApplication::sendEvent(QCoreApplication::instance(), &event);
    ASSERT_EQ(spy.count(), 1);
    EXPECT_EQ(spy.at(0).at(0).toString(), QStringLiteral("C:/Books/opened.pdf"));
}

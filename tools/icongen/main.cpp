// flipx_icongen — renders the FlipX SVG application icon into every raster
// format the platforms need.
//
//   flipx_icongen --input flipx-app.svg [--small flipx-app-small.svg]
//                 [--small-max 32] --output <dir>
//       <dir>/flipx.ico                       Windows (16..64 BMP, 128/256 PNG)
//       <dir>/flipx-<N>.png                   N = 16..1024 (flat PNG set, used by
//                                             the Linux install rules)
//       <dir>/flipx.iconset/icon_*.png        macOS iconutil input
//       <dir>/hicolor/<N>x<N>/apps/flipx.png  Linux icon theme
//       <dir>/hicolor/scalable/apps/flipx.svg
//
//   flipx_icongen --verify <file.ico>         re-parses and validates an .ico
//
//   flipx_icongen --sheet <out.png> [--cell 24,48] <icon.svg>...
//       contact sheet of line icons (developer preview of resources/icons)

#include "IconWriter.h"

#include <QCommandLineParser>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QPainter>
#include <QSaveFile>
#include <QSvgRenderer>
#include <QTextStream>

#include <cstdio>
#include <map>
#include <memory>

using namespace flipx::icongen;

namespace {

QTextStream& out()
{
    static QTextStream stream(stdout);
    return stream;
}

QTextStream& err()
{
    static QTextStream stream(stderr);
    return stream;
}

bool writeFile(const QString& path, const QByteArray& bytes)
{
    if (!QDir().mkpath(QFileInfo(path).absolutePath())) {
        err() << "error: cannot create directory for " << path << Qt::endl;
        return false;
    }
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) {
        err() << "error: cannot write " << path << ": " << file.errorString() << Qt::endl;
        return false;
    }
    file.write(bytes);
    if (!file.commit()) {
        err() << "error: cannot commit " << path << ": " << file.errorString() << Qt::endl;
        return false;
    }
    return true;
}

std::unique_ptr<QSvgRenderer> loadSvg(const QString& path)
{
    auto renderer = std::make_unique<QSvgRenderer>(path);
    if (!renderer->isValid()) {
        err() << "error: " << path << " is not a valid SVG document" << Qt::endl;
        return nullptr;
    }
    return renderer;
}

class IconRenderer {
public:
    IconRenderer(QSvgRenderer* full, QSvgRenderer* small, int smallMax)
        : m_full(full), m_small(small), m_smallMax(smallMax) {}

    const QImage& image(int size)
    {
        auto it = m_cache.find(size);
        if (it == m_cache.end()) {
            QSvgRenderer* source = (m_small && size <= m_smallMax) ? m_small : m_full;
            it = m_cache.emplace(size, renderSvg(*source, size)).first;
        }
        return it->second;
    }

private:
    QSvgRenderer* m_full;
    QSvgRenderer* m_small;
    int m_smallMax;
    std::map<int, QImage> m_cache;
};

int generate(const QString& input, const QString& smallInput, int smallMax, const QString& outputDir)
{
    auto full = loadSvg(input);
    if (!full)
        return 1;
    std::unique_ptr<QSvgRenderer> small;
    if (!smallInput.isEmpty()) {
        small = loadSvg(smallInput);
        if (!small)
            return 1;
    }
    IconRenderer icons(full.get(), small.get(), smallMax);
    const QDir dir(outputDir);
    int written = 0;

    auto writePng = [&](const QString& relPath, int size) {
        const QByteArray png = encodePng(icons.image(size));
        if (png.isEmpty()) {
            err() << "error: PNG encoding failed for " << size << " px" << Qt::endl;
            return false;
        }
        if (!writeFile(dir.filePath(relPath), png))
            return false;
        ++written;
        return true;
    };

    // Plain PNG set.
    for (int size : {16, 20, 22, 24, 32, 40, 48, 64, 128, 256, 512, 1024}) {
        if (!writePng(QStringLiteral("flipx-%1.png").arg(size), size))
            return 1;
    }

    // macOS iconset (iconutil -c icns flipx.iconset).
    struct IconsetEntry { int points; int scale; };
    for (const IconsetEntry e : {IconsetEntry{16, 1}, {16, 2}, {32, 1}, {32, 2}, {128, 1},
                                 {128, 2}, {256, 1}, {256, 2}, {512, 1}, {512, 2}}) {
        const QString name = e.scale == 1
            ? QStringLiteral("flipx.iconset/icon_%1x%1.png").arg(e.points)
            : QStringLiteral("flipx.iconset/icon_%1x%1@2x.png").arg(e.points);
        if (!writePng(name, e.points * e.scale))
            return 1;
    }

    // Linux hicolor theme.
    for (int size : {16, 22, 24, 32, 48, 64, 128, 256, 512}) {
        if (!writePng(QStringLiteral("hicolor/%1x%1/apps/flipx.png").arg(size), size))
            return 1;
    }
    {
        QFile svg(input);
        if (!svg.open(QIODevice::ReadOnly)) {
            err() << "error: cannot read " << input << Qt::endl;
            return 1;
        }
        if (!writeFile(dir.filePath(QStringLiteral("hicolor/scalable/apps/flipx.svg")), svg.readAll()))
            return 1;
        ++written;
    }

    // Windows .ico: classic DIBs for the small sizes (best compatibility with
    // the shell, resource compilers and old APIs), PNG for 128 and 256.
    QList<IcoImage> entries;
    for (int size : {16, 20, 24, 32, 40, 48, 64})
        entries.append(IcoImage{size, encodeIcoDib(icons.image(size)), false});
    for (int size : {128, 256})
        entries.append(IcoImage{size, encodePng(icons.image(size)), true});
    const QByteArray ico = buildIco(entries);
    QString summary;
    QString problem;
    if (!verifyIco(ico, &summary, &problem)) {
        err() << "error: generated icon failed verification: " << problem << Qt::endl;
        return 1;
    }
    if (!writeFile(dir.filePath(QStringLiteral("flipx.ico")), ico))
        return 1;
    ++written;

    out() << "flipx_icongen: wrote " << written << " files to " << QDir::toNativeSeparators(dir.absolutePath())
          << Qt::endl;
    out() << "flipx.ico (" << ico.size() << " bytes):\n" << summary << Qt::endl;
    return 0;
}

int verify(const QString& path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        err() << "error: cannot read " << path << Qt::endl;
        return 1;
    }
    QString summary;
    QString problem;
    if (!verifyIco(file.readAll(), &summary, &problem)) {
        err() << path << ": INVALID: " << problem << Qt::endl;
        return 1;
    }
    out() << path << ": OK\n" << summary << Qt::endl;
    return 0;
}

int sheet(const QString& outPath, const QList<int>& cellSizes, const QStringList& files)
{
    if (files.isEmpty() || cellSizes.isEmpty()) {
        err() << "error: --sheet needs at least one SVG file and one cell size" << Qt::endl;
        return 1;
    }
    constexpr int kColumns = 10;
    constexpr int kPad = 12;
    constexpr int kLabel = 14;
    int blockW = 0;
    int blockH = 0;
    for (int s : cellSizes) {
        blockW += s + kPad;
        blockH = std::max(blockH, s);
    }
    blockW = std::max(blockW + kPad, 110);
    blockH += kPad * 2 + kLabel;
    const int rows = int((files.size() + kColumns - 1) / kColumns);
    QImage image(kColumns * blockW, rows * blockH, QImage::Format_ARGB32_Premultiplied);
    image.fill(QColor(0xFA, 0xF7, 0xF2));
    QPainter p(&image);
    p.setRenderHint(QPainter::Antialiasing);
    int failures = 0;
    for (int i = 0; i < files.size(); ++i) {
        const int bx = (i % kColumns) * blockW;
        const int by = (i / kColumns) * blockH;
        QSvgRenderer renderer(files.at(i));
        if (!renderer.isValid()) {
            err() << "warning: invalid SVG " << files.at(i) << Qt::endl;
            ++failures;
            continue;
        }
        int x = bx + kPad;
        for (int s : cellSizes) {
            p.drawImage(QPoint(x, by + kPad), renderSvg(renderer, s));
            x += s + kPad;
        }
        p.setPen(QColor(0x55, 0x55, 0x55));
        QFont font = p.font();
        font.setPixelSize(10);
        p.setFont(font);
        p.drawText(QRect(bx, by + blockH - kLabel - 4, blockW, kLabel), Qt::AlignCenter,
                   QFileInfo(files.at(i)).completeBaseName());
    }
    p.end();
    if (!image.save(outPath, "PNG")) {
        err() << "error: cannot write " << outPath << Qt::endl;
        return 1;
    }
    out() << "flipx_icongen: sheet with " << files.size() << " icons written to " << outPath << Qt::endl;
    return failures == 0 ? 0 : 1;
}

} // namespace

int main(int argc, char* argv[])
{
    // Generating icons needs no GUI; only the contact sheet draws text, which
    // requires QGuiApplication (run on the offscreen platform, no window).
    bool wantsSheet = false;
    for (int i = 1; i < argc; ++i) {
        if (qstrcmp(argv[i], "--sheet") == 0 || qstrncmp(argv[i], "--sheet=", 8) == 0)
            wantsSheet = true;
    }
    std::unique_ptr<QCoreApplication> appHolder;
    if (wantsSheet) {
        if (!qEnvironmentVariableIsSet("QT_QPA_PLATFORM"))
            qputenv("QT_QPA_PLATFORM", "offscreen");
        appHolder = std::make_unique<QGuiApplication>(argc, argv);
    } else {
        appHolder = std::make_unique<QCoreApplication>(argc, argv);
    }
    QCoreApplication& app = *appHolder;
    QCoreApplication::setApplicationName(QStringLiteral("flipx_icongen"));

    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral("Renders the FlipX application icon into .ico/.png/.iconset."));
    parser.addHelpOption();
    const QCommandLineOption inputOpt(QStringLiteral("input"), QStringLiteral("Application icon SVG."),
                                      QStringLiteral("svg"));
    const QCommandLineOption smallOpt(QStringLiteral("small"),
                                      QStringLiteral("Simplified SVG used for small sizes."), QStringLiteral("svg"));
    const QCommandLineOption smallMaxOpt(QStringLiteral("small-max"),
                                         QStringLiteral("Largest size rendered from --small (default 32)."),
                                         QStringLiteral("px"), QStringLiteral("32"));
    const QCommandLineOption outputOpt(QStringLiteral("output"), QStringLiteral("Output directory."),
                                       QStringLiteral("dir"));
    const QCommandLineOption verifyOpt(QStringLiteral("verify"), QStringLiteral("Validate an existing .ico file."),
                                       QStringLiteral("ico"));
    const QCommandLineOption sheetOpt(QStringLiteral("sheet"),
                                      QStringLiteral("Write a contact sheet of the given SVG icons."),
                                      QStringLiteral("png"));
    const QCommandLineOption cellOpt(QStringLiteral("cell"),
                                     QStringLiteral("Comma-separated preview sizes for --sheet (default 24,48)."),
                                     QStringLiteral("sizes"), QStringLiteral("24,48"));
    parser.addOptions({inputOpt, smallOpt, smallMaxOpt, outputOpt, verifyOpt, sheetOpt, cellOpt});
    parser.addPositionalArgument(QStringLiteral("svg"), QStringLiteral("Icons for --sheet."), QStringLiteral("[svg...]"));
    parser.process(app);

    if (parser.isSet(verifyOpt))
        return verify(parser.value(verifyOpt));

    if (parser.isSet(sheetOpt)) {
        QList<int> sizes;
        const QStringList parts = parser.value(cellOpt).split(QLatin1Char(','), Qt::SkipEmptyParts);
        for (const QString& part : parts) {
            bool ok = false;
            const int v = part.trimmed().toInt(&ok);
            if (!ok || v < 8 || v > 512) {
                err() << "error: bad --cell size '" << part << "'" << Qt::endl;
                return 2;
            }
            sizes << v;
        }
        return sheet(parser.value(sheetOpt), sizes, parser.positionalArguments());
    }

    if (!parser.isSet(inputOpt) || !parser.isSet(outputOpt)) {
        err() << "error: --input and --output are required (see --help)" << Qt::endl;
        return 2;
    }
    bool ok = false;
    const int smallMax = parser.value(smallMaxOpt).toInt(&ok);
    if (!ok || smallMax < 0 || smallMax > 256) {
        err() << "error: bad --small-max value" << Qt::endl;
        return 2;
    }
    return generate(parser.value(inputOpt), parser.value(smallOpt), smallMax, parser.value(outputOpt));
}

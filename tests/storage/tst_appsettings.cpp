// Tests for flipx::AppSettings: defaults, validation, NOTIFY semantics,
// persistence (in-memory and SQLite) and keyboard shortcuts.
#include "core/AppSettings.h"
#include "storage/DatabaseManager.h"
#include "storage/Repositories.h"

#include <QMetaProperty>
#include <QSignalSpy>
#include <QTest>

#include <limits>
#include <memory>
#include <vector>

using namespace flipx;

namespace {

// A non-default, valid value for every persisted property.
QVariantMap changedValues()
{
    return {
        {QStringLiteral("theme"), QStringLiteral("dark")},
        {QStringLiteral("accentColor"), QColor(0x12, 0x34, 0x56)},
        {QStringLiteral("readingBackground"), QStringLiteral("paper")},
        {QStringLiteral("customBackground"), QColor(0x10, 0x20, 0x30, 0x40)},
        {QStringLiteral("uiDensity"), QStringLiteral("compact")},
        {QStringLiteral("defaultLayout"), QStringLiteral("single")},
        {QStringLiteral("defaultZoom"), QStringLiteral("fitWidth")},
        {QStringLiteral("rememberLastPosition"), false},
        {QStringLiteral("pageSpacing"), 8},
        {QStringLiteral("pageShadows"), false},
        {QStringLiteral("coverMode"), QStringLiteral("noCover")},
        {QStringLiteral("fullscreenBehavior"), QStringLiteral("keepControls")},
        {QStringLiteral("smoothAnimation"), false},
        {QStringLiteral("animationSpeed"), 1.5},
        {QStringLiteral("dragToTurn"), false},
        {QStringLiteral("cornerInteraction"), false},
        {QStringLiteral("animationQuality"), QStringLiteral("low")},
        {QStringLiteral("turnThreshold"), 0.5},
        {QStringLiteral("cornerSize"), 0.25},
        {QStringLiteral("soundEnabled"), true},
        {QStringLiteral("soundVolume"), 0.8},
        {QStringLiteral("soundName"), QStringLiteral("crisp")},
        {QStringLiteral("textureCacheMB"), 512},
        {QStringLiteral("renderThreads"), 4},
        {QStringLiteral("backgroundPrerender"), false},
        {QStringLiteral("prerenderDistance"), 3},
        {QStringLiteral("forceSoftwareRendering"), true},
        {QStringLiteral("libraryView"), QStringLiteral("list")},
        {QStringLiteral("librarySort"), QStringLiteral("title")},
    };
}

QList<QMetaProperty> persistedProperties()
{
    QList<QMetaProperty> props;
    const QMetaObject& mo = AppSettings::staticMetaObject;
    for (int i = mo.propertyOffset(); i < mo.propertyCount(); ++i)
        props << mo.property(i);
    return props;
}

bool sameValue(const QVariant& a, const QVariant& b)
{
    if (a.typeId() == QMetaType::Double || b.typeId() == QMetaType::Double)
        return qAbs(a.toDouble() - b.toDouble()) < 1e-9;
    if (a.typeId() == QMetaType::QColor || b.typeId() == QMetaType::QColor)
        return a.value<QColor>().rgba() == b.value<QColor>().rgba();
    return a == b;
}

// One QSignalSpy per property NOTIFY signal, plus shortcutsChanged.
class AllSpies {
public:
    explicit AllSpies(AppSettings* s)
    {
        for (const QMetaProperty& p : persistedProperties())
            m_spies.emplace_back(QString::fromLatin1(p.name()), std::make_unique<QSignalSpy>(s, p.notifySignal()));
        m_shortcuts = std::make_unique<QSignalSpy>(s, &AppSettings::shortcutsChanged);
    }
    int count(const QString& property) const
    {
        for (const auto& [name, spy] : m_spies) {
            if (name == property)
                return int(spy->count());
        }
        return -1;
    }
    int total() const
    {
        int n = 0;
        for (const auto& entry : m_spies)
            n += int(entry.second->count());
        return n;
    }
    int shortcuts() const { return int(m_shortcuts->count()); }

private:
    std::vector<std::pair<QString, std::unique_ptr<QSignalSpy>>> m_spies;
    std::unique_ptr<QSignalSpy> m_shortcuts;
};

} // namespace

class TestAppSettings : public QObject {
    Q_OBJECT

private slots:
    void defaults();
    void loadFromEmptyStoreEmitsNothing();
    void changeTableCoversEveryProperty();
    void notifyOncePerRealChange();
    void numericClamping();
    void nonFiniteRealsIgnored();
    void choiceValidation();
    void colorValidationAndFormat();
    void persistsImmediately();
    void roundTripInMemory();
    void roundTripThroughSettingsRepository();
    void loadIgnoresInvalidStoredValues();
    void loadAcceptsLooselyTypedValues();
    void resetToDefaults();
    void shortcutDefaults();
    void shortcutOverrideAndReset();
    void shortcutInvalidRejected();
    void shortcutLoadFromStore();
    void worksWithoutStore();
};

void TestAppSettings::defaults()
{
    InMemorySettingsStore store;
    AppSettings s(&store);
    QCOMPARE(s.theme(), QStringLiteral("light"));
    QCOMPARE(s.accentColor(), QColor(0xB4, 0x6A, 0x3C));
    QCOMPARE(s.readingBackground(), QStringLiteral("theme"));
    QCOMPARE(s.customBackground(), QColor(0x3A, 0x3A, 0x3C));
    QCOMPARE(s.uiDensity(), QStringLiteral("comfortable"));
    QCOMPARE(s.defaultLayout(), QStringLiteral("double"));
    QCOMPARE(s.defaultZoom(), QStringLiteral("fitPage"));
    QCOMPARE(s.rememberLastPosition(), true);
    QCOMPARE(s.pageSpacing(), 16);
    QCOMPARE(s.pageShadows(), true);
    QCOMPARE(s.coverMode(), QStringLiteral("auto"));
    QCOMPARE(s.fullscreenBehavior(), QStringLiteral("hideControls"));
    QCOMPARE(s.smoothAnimation(), true);
    QCOMPARE(s.animationSpeed(), 1.0);
    QCOMPARE(s.dragToTurn(), true);
    QCOMPARE(s.cornerInteraction(), true);
    QCOMPARE(s.animationQuality(), QStringLiteral("high"));
    QCOMPARE(s.turnThreshold(), 0.35);
    QCOMPARE(s.cornerSize(), 0.18);
    QCOMPARE(s.soundEnabled(), false);
    QCOMPARE(s.soundVolume(), 0.5);
    QCOMPARE(s.soundName(), QStringLiteral("soft"));
    QCOMPARE(s.textureCacheMB(), 384);
    QCOMPARE(s.renderThreads(), 2);
    QCOMPARE(s.backgroundPrerender(), true);
    QCOMPARE(s.prerenderDistance(), 2);
    QCOMPARE(s.forceSoftwareRendering(), false);
    QCOMPARE(s.libraryView(), QStringLiteral("grid"));
    QCOMPARE(s.librarySort(), QStringLiteral("recent"));
    QVERIFY(store.loadAll().isEmpty()); // construction writes nothing
}

void TestAppSettings::loadFromEmptyStoreEmitsNothing()
{
    InMemorySettingsStore store;
    AppSettings s(&store);
    AllSpies spies(&s);
    s.load();
    QCOMPARE(spies.total(), 0);
    QCOMPARE(spies.shortcuts(), 0);
    QVERIFY(store.loadAll().isEmpty());
}

void TestAppSettings::changeTableCoversEveryProperty()
{
    const QVariantMap table = changedValues();
    const auto props = persistedProperties();
    QCOMPARE(qsizetype(props.size()), table.size());
    InMemorySettingsStore store;
    AppSettings s(&store);
    for (const QMetaProperty& p : props) {
        QVERIFY2(table.contains(QString::fromLatin1(p.name())), p.name());
        QVERIFY2(p.hasNotifySignal(), p.name());
        QVERIFY2(!sameValue(p.read(&s), table.value(QString::fromLatin1(p.name()))), p.name());
    }
}

void TestAppSettings::notifyOncePerRealChange()
{
    InMemorySettingsStore store;
    AppSettings s(&store);
    const QVariantMap table = changedValues();
    for (const QMetaProperty& p : persistedProperties()) {
        const QString name = QString::fromLatin1(p.name());
        AllSpies spies(&s);
        QVERIFY2(p.write(&s, table.value(name)), p.name());
        QVERIFY2(sameValue(p.read(&s), table.value(name)), p.name());
        QCOMPARE(spies.count(name), 1);
        QCOMPARE(spies.total(), 1); // no other property signalled
        QVERIFY2(p.write(&s, table.value(name)), p.name());
        QCOMPARE(spies.count(name), 1); // same value: no signal
    }
}

void TestAppSettings::numericClamping()
{
    InMemorySettingsStore store;
    AppSettings s(&store);

    s.setPageSpacing(-5);
    QCOMPARE(s.pageSpacing(), 0);
    s.setPageSpacing(1000);
    QCOMPARE(s.pageSpacing(), 64);

    s.setAnimationSpeed(0.01);
    QCOMPARE(s.animationSpeed(), 0.25);
    s.setAnimationSpeed(10.0);
    QCOMPARE(s.animationSpeed(), 3.0);

    s.setTurnThreshold(0.0);
    QCOMPARE(s.turnThreshold(), 0.1);
    s.setTurnThreshold(1.0);
    QCOMPARE(s.turnThreshold(), 0.9);

    s.setCornerSize(0.0);
    QCOMPARE(s.cornerSize(), 0.05);
    s.setCornerSize(0.9);
    QCOMPARE(s.cornerSize(), 0.4);

    s.setSoundVolume(-1.0);
    QCOMPARE(s.soundVolume(), 0.0);
    s.setSoundVolume(2.0);
    QCOMPARE(s.soundVolume(), 1.0);

    s.setTextureCacheMB(1);
    QCOMPARE(s.textureCacheMB(), 64);
    s.setTextureCacheMB(1 << 20);
    QCOMPARE(s.textureCacheMB(), 2048);

    s.setRenderThreads(0);
    QCOMPARE(s.renderThreads(), 1);
    s.setRenderThreads(64);
    QCOMPARE(s.renderThreads(), 8);

    s.setPrerenderDistance(-3);
    QCOMPARE(s.prerenderDistance(), 0);
    s.setPrerenderDistance(99);
    QCOMPARE(s.prerenderDistance(), 4);

    // Clamped values are what gets persisted.
    QCOMPARE(store.loadAll().value(QStringLiteral("prerenderDistance")).toInt(), 4);
    QCOMPARE(store.loadAll().value(QStringLiteral("animationSpeed")).toDouble(), 3.0);

    // Clamping to the current value is not a change.
    QSignalSpy spy(&s, &AppSettings::pageSpacingChanged);
    s.setPageSpacing(5000);
    QCOMPARE(spy.count(), 0);
}

void TestAppSettings::nonFiniteRealsIgnored()
{
    InMemorySettingsStore store;
    AppSettings s(&store);
    AllSpies spies(&s);
    s.setAnimationSpeed(std::numeric_limits<qreal>::quiet_NaN());
    s.setSoundVolume(std::numeric_limits<qreal>::infinity());
    s.setTurnThreshold(-std::numeric_limits<qreal>::infinity());
    s.setCornerSize(std::numeric_limits<qreal>::quiet_NaN());
    QCOMPARE(spies.total(), 0);
    QCOMPARE(s.animationSpeed(), 1.0);
    QCOMPARE(s.soundVolume(), 0.5);
    QVERIFY(store.loadAll().isEmpty());
}

void TestAppSettings::choiceValidation()
{
    InMemorySettingsStore store;
    AppSettings s(&store);

    struct Case {
        const char* property;
        QStringList valid;
    };
    const QList<Case> cases{
        {"theme", {"light", "dark", "sepia", "system"}},
        {"readingBackground", {"theme", "paper", "linen", "slate", "night", "custom"}},
        {"uiDensity", {"compact", "comfortable", "spacious"}},
        {"defaultLayout", {"single", "double", "continuous"}},
        {"defaultZoom", {"fitPage", "fitWidth", "100"}},
        {"coverMode", {"auto", "coverAlone", "noCover"}},
        {"fullscreenBehavior", {"hideControls", "keepControls"}},
        {"animationQuality", {"low", "medium", "high"}},
        {"soundName", {"soft", "crisp", "heavy"}},
        {"libraryView", {"grid", "list"}},
        {"librarySort", {"recent", "title", "author", "added"}},
    };

    const AppSettings pristine(nullptr);
    const QMetaObject& mo = AppSettings::staticMetaObject;
    for (const Case& c : cases) {
        const QMetaProperty p = mo.property(mo.indexOfProperty(c.property));
        QVERIFY2(p.isValid(), c.property);
        const QString key = QString::fromLatin1(c.property);
        for (const QString& v : c.valid) {
            QVERIFY(p.write(&s, v));
            QCOMPARE(p.read(&s).toString(), v);
            // Writing the (unchanged) default persists nothing; any real
            // change is persisted immediately.
            QCOMPARE(store.loadAll().value(key, p.read(&pristine)).toString(), v);
            // Case/whitespace variants are normalised to the canonical spelling.
            QVERIFY(p.write(&s, QStringLiteral("  ") + v.toUpper() + QStringLiteral(" ")));
            QCOMPARE(p.read(&s).toString(), v);
        }
        const QString before = p.read(&s).toString();
        QSignalSpy spy(&s, p.notifySignal());
        for (const char* invalid : {"", "bogus", "lightish", "fit Page"}) {
            p.write(&s, QString::fromLatin1(invalid));
            QCOMPARE(p.read(&s).toString(), before);
        }
        QCOMPARE(spy.count(), 0);
        QCOMPARE(store.loadAll().value(QString::fromLatin1(c.property)).toString(), before);
    }
}

void TestAppSettings::colorValidationAndFormat()
{
    InMemorySettingsStore store;
    AppSettings s(&store);
    QSignalSpy spy(&s, &AppSettings::accentColorChanged);

    s.setAccentColor(QColor()); // invalid
    QCOMPARE(spy.count(), 0);
    QCOMPARE(s.accentColor(), QColor(0xB4, 0x6A, 0x3C));

    s.setAccentColor(QColor(0x11, 0x22, 0x33, 0x44));
    QCOMPARE(spy.count(), 1);
    const QVariant stored = store.loadAll().value(QStringLiteral("accentColor"));
    QCOMPARE(stored.typeId(), int(QMetaType::QString));
    QCOMPARE(stored.toString(), QStringLiteral("#44112233"));

    // An equal color in another spec is not a change.
    s.setAccentColor(QColor(0x11, 0x22, 0x33, 0x44).toHsv());
    QCOMPARE(spy.count(), 1);

    s.setCustomBackground(QColor(Qt::white));
    QCOMPARE(store.loadAll().value(QStringLiteral("customBackground")).toString(), QStringLiteral("#FFFFFFFF"));
}

void TestAppSettings::persistsImmediately()
{
    InMemorySettingsStore store;
    AppSettings s(&store);
    s.setTheme(QStringLiteral("sepia"));
    s.setPageSpacing(20);
    s.setSoundEnabled(true);
    s.setSoundVolume(0.25);
    const QVariantMap all = store.loadAll();
    QCOMPARE(all.value(QStringLiteral("theme")).toString(), QStringLiteral("sepia"));
    QCOMPARE(all.value(QStringLiteral("pageSpacing")).toInt(), 20);
    QCOMPARE(all.value(QStringLiteral("soundEnabled")).toBool(), true);
    QCOMPARE(all.value(QStringLiteral("soundVolume")).toDouble(), 0.25);
    QCOMPARE(all.size(), 4);
}

void TestAppSettings::roundTripInMemory()
{
    InMemorySettingsStore store;
    const QVariantMap table = changedValues();
    {
        AppSettings s(&store);
        for (const QMetaProperty& p : persistedProperties())
            QVERIFY(p.write(&s, table.value(QString::fromLatin1(p.name()))));
        s.setShortcut(QStringLiteral("search"), QStringLiteral("Ctrl+Shift+F"));
    }
    AppSettings reloaded(&store);
    AllSpies spies(&reloaded);
    reloaded.load();
    for (const QMetaProperty& p : persistedProperties()) {
        const QString name = QString::fromLatin1(p.name());
        QVERIFY2(sameValue(p.read(&reloaded), table.value(name)), p.name());
        QCOMPARE(spies.count(name), 1); // load signals every change from the defaults
    }
    QCOMPARE(reloaded.shortcut(QStringLiteral("search")), QStringLiteral("Ctrl+Shift+F"));
    QCOMPARE(spies.shortcuts(), 1);

    // Loading again with the same data changes nothing.
    AllSpies again(&reloaded);
    reloaded.load();
    QCOMPARE(again.total(), 0);
    QCOMPARE(again.shortcuts(), 0);
}

void TestAppSettings::roundTripThroughSettingsRepository()
{
    DatabaseManager db;
    QVERIFY2(db.open(QStringLiteral(":memory:")).ok(), qPrintable(db.lastError()));
    SettingsRepository repo(&db);
    const QVariantMap table = changedValues();
    {
        AppSettings s(&repo);
        s.load();
        for (const QMetaProperty& p : persistedProperties())
            QVERIFY(p.write(&s, table.value(QString::fromLatin1(p.name()))));
        s.setShortcut(QStringLiteral("zoomIn"), QStringLiteral("Ctrl+="));
    }

    // Stored representation: colors as #AARRGGBB, numbers/bools typed.
    QCOMPARE(repo.value(QStringLiteral("accentColor")), std::optional<QVariant>(QStringLiteral("#FF123456")));
    QCOMPARE(repo.value(QStringLiteral("customBackground")), std::optional<QVariant>(QStringLiteral("#40102030")));
    QCOMPARE(repo.value(QStringLiteral("pageSpacing"))->typeId(), int(QMetaType::Int));
    QCOMPARE(repo.value(QStringLiteral("animationSpeed"))->typeId(), int(QMetaType::Double));
    QCOMPARE(repo.value(QStringLiteral("soundEnabled"))->typeId(), int(QMetaType::Bool));
    QCOMPARE(repo.value(QStringLiteral("shortcut.zoomIn")), std::optional<QVariant>(QStringLiteral("Ctrl+=")));

    AppSettings reloaded(&repo);
    reloaded.load();
    for (const QMetaProperty& p : persistedProperties()) {
        const QString name = QString::fromLatin1(p.name());
        QVERIFY2(sameValue(p.read(&reloaded), table.value(name)), p.name());
    }
    QCOMPARE(reloaded.shortcut(QStringLiteral("zoomIn")), QStringLiteral("Ctrl+="));

    // Reset removes the persisted preferences from the database.
    reloaded.resetToDefaults();
    const QVariantMap remaining = repo.loadAll();
    QCOMPARE(remaining.size(), 1);
    QVERIFY(remaining.contains(QStringLiteral("shortcut.zoomIn")));
    AppSettings fresh(&repo);
    fresh.load();
    QCOMPARE(fresh.theme(), QStringLiteral("light"));
    QCOMPARE(fresh.animationSpeed(), 1.0);
}

void TestAppSettings::loadIgnoresInvalidStoredValues()
{
    InMemorySettingsStore store;
    store.save(QStringLiteral("theme"), QStringLiteral("neon"));
    store.save(QStringLiteral("defaultLayout"), 3);
    store.save(QStringLiteral("pageSpacing"), QStringLiteral("abc"));
    store.save(QStringLiteral("animationSpeed"), 99.0);          // clamped, not ignored
    store.save(QStringLiteral("turnThreshold"), std::numeric_limits<double>::quiet_NaN());
    store.save(QStringLiteral("soundEnabled"), QStringLiteral("maybe"));
    store.save(QStringLiteral("pageShadows"), 7);
    store.save(QStringLiteral("accentColor"), QStringLiteral("not-a-color"));
    store.save(QStringLiteral("customBackground"), 12);
    store.save(QStringLiteral("textureCacheMB"), QVariantList{1, 2});
    store.save(QStringLiteral("unrelated.key"), 1);

    AppSettings s(&store);
    AllSpies spies(&s);
    s.load();
    QCOMPARE(s.theme(), QStringLiteral("light"));
    QCOMPARE(s.defaultLayout(), QStringLiteral("double"));
    QCOMPARE(s.pageSpacing(), 16);
    QCOMPARE(s.animationSpeed(), 3.0);
    QCOMPARE(s.turnThreshold(), 0.35);
    QCOMPARE(s.soundEnabled(), false);
    QCOMPARE(s.pageShadows(), true);
    QCOMPARE(s.accentColor(), QColor(0xB4, 0x6A, 0x3C));
    QCOMPARE(s.customBackground(), QColor(0x3A, 0x3A, 0x3C));
    QCOMPARE(s.textureCacheMB(), 384);
    QCOMPARE(spies.total(), 1); // only animationSpeed changed
    QCOMPARE(spies.count(QStringLiteral("animationSpeed")), 1);

    // An invalid stored value reverts a previously loaded value to its default.
    s.setTheme(QStringLiteral("dark"));
    store.save(QStringLiteral("theme"), QStringLiteral("neon"));
    s.load();
    QCOMPARE(s.theme(), QStringLiteral("light"));
}

void TestAppSettings::loadAcceptsLooselyTypedValues()
{
    InMemorySettingsStore store;
    store.save(QStringLiteral("theme"), QStringLiteral("DARK"));
    store.save(QStringLiteral("pageSpacing"), 24.4);                       // rounded
    store.save(QStringLiteral("renderThreads"), QStringLiteral("6"));
    store.save(QStringLiteral("soundVolume"), 1);                          // int for a real
    store.save(QStringLiteral("soundEnabled"), QStringLiteral("true"));
    store.save(QStringLiteral("pageShadows"), 0);
    store.save(QStringLiteral("accentColor"), QColor(1, 2, 3));            // QColor variant
    store.save(QStringLiteral("customBackground"), QStringLiteral("#80FF0000"));
    store.save(QStringLiteral("textureCacheMB"), qlonglong(1) << 40);      // clamped

    AppSettings s(&store);
    s.load();
    QCOMPARE(s.theme(), QStringLiteral("dark"));
    QCOMPARE(s.pageSpacing(), 24);
    QCOMPARE(s.renderThreads(), 6);
    QCOMPARE(s.soundVolume(), 1.0);
    QCOMPARE(s.soundEnabled(), true);
    QCOMPARE(s.pageShadows(), false);
    QCOMPARE(s.accentColor(), QColor(1, 2, 3));
    QCOMPARE(s.customBackground(), QColor(0xFF, 0, 0, 0x80));
    QCOMPARE(s.textureCacheMB(), 2048);
}

void TestAppSettings::resetToDefaults()
{
    InMemorySettingsStore store;
    AppSettings s(&store);
    s.setTheme(QStringLiteral("dark"));
    s.setPageSpacing(30);
    s.setSoundVolume(0.9);
    s.setAccentColor(QColor(Qt::red));
    s.setShortcut(QStringLiteral("open"), QStringLiteral("Ctrl+Shift+O"));

    AllSpies spies(&s);
    s.resetToDefaults();
    QCOMPARE(s.theme(), QStringLiteral("light"));
    QCOMPARE(s.pageSpacing(), 16);
    QCOMPARE(s.soundVolume(), 0.5);
    QCOMPARE(s.accentColor(), QColor(0xB4, 0x6A, 0x3C));
    QCOMPARE(spies.count(QStringLiteral("theme")), 1);
    QCOMPARE(spies.count(QStringLiteral("pageSpacing")), 1);
    QCOMPARE(spies.count(QStringLiteral("soundVolume")), 1);
    QCOMPARE(spies.count(QStringLiteral("accentColor")), 1);
    QCOMPARE(spies.total(), 4);
    QCOMPARE(spies.shortcuts(), 0);

    // Shortcuts are not preferences reset by resetToDefaults().
    QCOMPARE(s.shortcut(QStringLiteral("open")), QStringLiteral("Ctrl+Shift+O"));
    const QVariantMap remaining = store.loadAll();
    QCOMPARE(remaining.size(), 1);
    QVERIFY(remaining.contains(QStringLiteral("shortcut.open")));

    // A second reset changes nothing.
    AllSpies again(&s);
    s.resetToDefaults();
    QCOMPARE(again.total(), 0);
}

void TestAppSettings::shortcutDefaults()
{
    AppSettings s(nullptr);
    const QStringList expectedActions{"open",     "search",     "bookmark",   "zoomIn",       "zoomOut",
                                      "previousPage", "nextPage", "firstPage", "lastPage",   "fullscreen",
                                      "escape",   "toggleLayout", "thumbnails", "contents"};
    QCOMPARE(s.shortcutActions(), expectedActions);

    const QList<QPair<QString, QString>> expected{
        {"open", "Ctrl+O"},        {"search", "Ctrl+F"},      {"bookmark", "Ctrl+B"},
        {"zoomIn", "Ctrl++"},      {"zoomOut", "Ctrl+-"},     {"previousPage", "Left"},
        {"nextPage", "Right"},     {"firstPage", "Home"},     {"lastPage", "End"},
        {"fullscreen", "F11"},     {"escape", "Esc"},         {"toggleLayout", "Ctrl+L"},
        {"thumbnails", "Ctrl+T"},  {"contents", "Ctrl+Shift+O"},
    };
    for (const auto& [action, sequence] : expected) {
        QCOMPARE(s.defaultShortcut(action), sequence);
        QCOMPARE(s.shortcut(action), sequence);
    }
    QCOMPARE(s.shortcut(QStringLiteral("nope")), QString());
    QCOMPARE(s.defaultShortcut(QStringLiteral("nope")), QString());
}

void TestAppSettings::shortcutOverrideAndReset()
{
    InMemorySettingsStore store;
    AppSettings s(&store);
    QSignalSpy spy(&s, &AppSettings::shortcutsChanged);

    s.setShortcut(QStringLiteral("open"), QStringLiteral("Ctrl+Shift+K"));
    QCOMPARE(spy.count(), 1);
    QCOMPARE(s.shortcut(QStringLiteral("open")), QStringLiteral("Ctrl+Shift+K"));
    QCOMPARE(store.loadAll().value(QStringLiteral("shortcut.open")).toString(), QStringLiteral("Ctrl+Shift+K"));

    // Same sequence (also in another spelling) is not a change.
    s.setShortcut(QStringLiteral("open"), QStringLiteral("Ctrl+Shift+K"));
    s.setShortcut(QStringLiteral("open"), QStringLiteral("shift+ctrl+k"));
    QCOMPARE(spy.count(), 1);

    // Multi-chord sequences are allowed.
    s.setShortcut(QStringLiteral("bookmark"), QStringLiteral("Ctrl+K, Ctrl+B"));
    QCOMPARE(spy.count(), 2);
    QCOMPARE(s.shortcut(QStringLiteral("bookmark")), QStringLiteral("Ctrl+K, Ctrl+B"));

    // Setting the default value removes the override.
    s.setShortcut(QStringLiteral("open"), QStringLiteral("Ctrl+O"));
    QCOMPARE(spy.count(), 3);
    QCOMPARE(s.shortcut(QStringLiteral("open")), QStringLiteral("Ctrl+O"));
    QVERIFY(!store.loadAll().contains(QStringLiteral("shortcut.open")));
    s.setShortcut(QStringLiteral("open"), QStringLiteral("Ctrl+O")); // already default
    QCOMPARE(spy.count(), 3);

    s.resetShortcuts();
    QCOMPARE(spy.count(), 4);
    QCOMPARE(s.shortcut(QStringLiteral("bookmark")), QStringLiteral("Ctrl+B"));
    QVERIFY(store.loadAll().isEmpty());
    s.resetShortcuts(); // nothing to reset
    QCOMPARE(spy.count(), 4);
}

void TestAppSettings::shortcutInvalidRejected()
{
    InMemorySettingsStore store;
    AppSettings s(&store);
    QSignalSpy spy(&s, &AppSettings::shortcutsChanged);
    for (const char* invalid : {"", "   ", "Ctrl+", "Ctrl+Bogus", "NotAKey", "Ctrl+O, Garbage+X", "Ctrl"}) {
        s.setShortcut(QStringLiteral("open"), QString::fromLatin1(invalid));
        QVERIFY2(s.shortcut(QStringLiteral("open")) == QStringLiteral("Ctrl+O"), invalid);
    }
    s.setShortcut(QStringLiteral("unknownAction"), QStringLiteral("Ctrl+J"));
    QCOMPARE(spy.count(), 0);
    QVERIFY(store.loadAll().isEmpty());
}

void TestAppSettings::shortcutLoadFromStore()
{
    InMemorySettingsStore store;
    store.save(QStringLiteral("shortcut.nextPage"), QStringLiteral("PgDown"));
    store.save(QStringLiteral("shortcut.zoomOut"), QStringLiteral("Ctrl+-")); // equals default
    store.save(QStringLiteral("shortcut.open"), QStringLiteral("Ctrl+Bogus")); // invalid
    store.save(QStringLiteral("shortcut.notAnAction"), QStringLiteral("Ctrl+J"));
    store.save(QStringLiteral("shortcut.search"), 5); // wrong type

    AppSettings s(&store);
    QSignalSpy spy(&s, &AppSettings::shortcutsChanged);
    s.load();
    QCOMPARE(spy.count(), 1);
    QCOMPARE(s.shortcut(QStringLiteral("nextPage")), QStringLiteral("PgDown"));
    QCOMPARE(s.shortcut(QStringLiteral("zoomOut")), QStringLiteral("Ctrl+-"));
    QCOMPARE(s.shortcut(QStringLiteral("open")), QStringLiteral("Ctrl+O"));
    QCOMPARE(s.shortcut(QStringLiteral("search")), QStringLiteral("Ctrl+F"));

    // resetShortcuts also clears stale/invalid keys from the store.
    s.resetShortcuts();
    const QVariantMap remaining = store.loadAll();
    for (auto it = remaining.constBegin(); it != remaining.constEnd(); ++it)
        QVERIFY2(!it.key().startsWith(QStringLiteral("shortcut.")), qPrintable(it.key()));
}

void TestAppSettings::worksWithoutStore()
{
    AppSettings s(nullptr);
    s.load();
    QSignalSpy spy(&s, &AppSettings::themeChanged);
    s.setTheme(QStringLiteral("system"));
    QCOMPARE(spy.count(), 1);
    QCOMPARE(s.theme(), QStringLiteral("system"));
    s.setShortcut(QStringLiteral("open"), QStringLiteral("F2"));
    QCOMPARE(s.shortcut(QStringLiteral("open")), QStringLiteral("F2"));
    s.resetToDefaults();
    s.resetShortcuts();
    QCOMPARE(s.theme(), QStringLiteral("light"));
    QCOMPARE(s.shortcut(QStringLiteral("open")), QStringLiteral("Ctrl+O"));
}

QTEST_GUILESS_MAIN(TestAppSettings)
#include "tst_appsettings.moc"

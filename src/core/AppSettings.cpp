#include "AppSettings.h"

#include "Logger.h"

#include <QHash>
#include <QKeySequence>
#include <QMetaProperty>
#include <QScopedValueRollback>

#include <algorithm>
#include <cmath>
#include <limits>
#include <optional>

namespace flipx {

namespace {

constexpr qreal kRealEpsilon = 1e-9;
constexpr QLatin1StringView kShortcutPrefix("shortcut.");

// ---------------------------------------------------------------- choices
const QStringList& themeChoices()
{
    static const QStringList v{QStringLiteral("light"), QStringLiteral("dark"), QStringLiteral("sepia"),
                               QStringLiteral("system")};
    return v;
}
const QStringList& readingBackgroundChoices()
{
    static const QStringList v{QStringLiteral("theme"), QStringLiteral("paper"), QStringLiteral("linen"),
                               QStringLiteral("slate"), QStringLiteral("night"), QStringLiteral("custom")};
    return v;
}
const QStringList& uiDensityChoices()
{
    static const QStringList v{QStringLiteral("compact"), QStringLiteral("comfortable"),
                               QStringLiteral("spacious")};
    return v;
}
const QStringList& layoutChoices()
{
    static const QStringList v{QStringLiteral("single"), QStringLiteral("double"), QStringLiteral("continuous")};
    return v;
}
const QStringList& zoomChoices()
{
    static const QStringList v{QStringLiteral("fitPage"), QStringLiteral("fitWidth"), QStringLiteral("100")};
    return v;
}
const QStringList& coverModeChoices()
{
    static const QStringList v{QStringLiteral("auto"), QStringLiteral("coverAlone"), QStringLiteral("noCover")};
    return v;
}
const QStringList& fullscreenChoices()
{
    static const QStringList v{QStringLiteral("hideControls"), QStringLiteral("keepControls")};
    return v;
}
const QStringList& qualityChoices()
{
    static const QStringList v{QStringLiteral("low"), QStringLiteral("medium"), QStringLiteral("high")};
    return v;
}
const QStringList& soundChoices()
{
    static const QStringList v{QStringLiteral("soft"), QStringLiteral("crisp"), QStringLiteral("heavy")};
    return v;
}
const QStringList& libraryViewChoices()
{
    static const QStringList v{QStringLiteral("grid"), QStringLiteral("list")};
    return v;
}
const QStringList& librarySortChoices()
{
    static const QStringList v{QStringLiteral("recent"), QStringLiteral("title"), QStringLiteral("author"),
                               QStringLiteral("added")};
    return v;
}

// Property name -> allowed values, used to validate values read from the store.
const QHash<QByteArray, QStringList>& choiceTable()
{
    static const QHash<QByteArray, QStringList> table{
        {"theme", themeChoices()},
        {"readingBackground", readingBackgroundChoices()},
        {"uiDensity", uiDensityChoices()},
        {"defaultLayout", layoutChoices()},
        {"defaultZoom", zoomChoices()},
        {"coverMode", coverModeChoices()},
        {"fullscreenBehavior", fullscreenChoices()},
        {"animationQuality", qualityChoices()},
        {"soundName", soundChoices()},
        {"libraryView", libraryViewChoices()},
        {"librarySort", librarySortChoices()},
    };
    return table;
}

// Case-insensitive, whitespace-tolerant match returning the canonical spelling.
std::optional<QString> matchChoice(const QString& value, const QStringList& allowed)
{
    const QString trimmed = value.trimmed();
    for (const QString& candidate : allowed) {
        if (trimmed.compare(candidate, Qt::CaseInsensitive) == 0)
            return candidate;
    }
    return std::nullopt;
}

// -------------------------------------------------------------- shortcuts
struct ShortcutDefault {
    const char* action;
    const char* sequence;
};

constexpr ShortcutDefault kShortcutDefaults[] = {
    {"open", "Ctrl+O"},
    {"search", "Ctrl+F"},
    {"bookmark", "Ctrl+B"},
    {"zoomIn", "Ctrl++"},
    {"zoomOut", "Ctrl+-"},
    {"previousPage", "Left"},
    {"nextPage", "Right"},
    {"firstPage", "Home"},
    {"lastPage", "End"},
    {"fullscreen", "F11"},
    {"escape", "Esc"},
    {"toggleLayout", "Ctrl+L"},
    {"thumbnails", "Ctrl+T"},
    {"contents", "Ctrl+Shift+O"},
};

const ShortcutDefault* findShortcutDefault(const QString& action)
{
    for (const ShortcutDefault& entry : kShortcutDefaults) {
        if (action == QLatin1StringView(entry.action))
            return &entry;
    }
    return nullptr;
}

bool isModifierKey(Qt::Key key)
{
    switch (key) {
    case Qt::Key_Shift:
    case Qt::Key_Control:
    case Qt::Key_Meta:
    case Qt::Key_Alt:
    case Qt::Key_AltGr:
    case Qt::Key_CapsLock:
    case Qt::Key_NumLock:
    case Qt::Key_ScrollLock:
        return true;
    default:
        return false;
    }
}

// Parses `text` as a portable key sequence and returns its canonical portable
// text, or an empty string when the sequence is empty or invalid.
QString normalizeSequence(const QString& text)
{
    const QString trimmed = text.trimmed();
    if (trimmed.isEmpty())
        return {};
    const QKeySequence sequence = QKeySequence::fromString(trimmed, QKeySequence::PortableText);
    if (sequence.isEmpty())
        return {};
    for (int i = 0; i < sequence.count(); ++i) {
        const Qt::Key key = sequence[i].key();
        if (key == Qt::Key_unknown || key == 0 || isModifierKey(key))
            return {};
    }
    const QString canonical = sequence.toString(QKeySequence::PortableText);
    // Reject partial parses: the canonical form must parse back identically.
    if (canonical.isEmpty() || QKeySequence::fromString(canonical, QKeySequence::PortableText) != sequence)
        return {};
    return canonical;
}

// ------------------------------------------------------------- conversions
QString colorToString(const QColor& color)
{
    return color.name(QColor::HexArgb).toUpper();
}

QVariant storedValue(bool v) { return v; }
QVariant storedValue(int v) { return v; }
QVariant storedValue(double v) { return v; }
QVariant storedValue(const QString& v) { return v; }
QVariant storedValue(const QColor& v) { return colorToString(v); }

bool isNumericType(int typeId)
{
    switch (typeId) {
    case QMetaType::Int:
    case QMetaType::UInt:
    case QMetaType::LongLong:
    case QMetaType::ULongLong:
    case QMetaType::Double:
    case QMetaType::Float:
    case QMetaType::Short:
    case QMetaType::UShort:
    case QMetaType::Long:
    case QMetaType::ULong:
        return true;
    default:
        return false;
    }
}

std::optional<double> toFiniteNumber(const QVariant& raw)
{
    double d = 0.0;
    if (isNumericType(raw.typeId())) {
        d = raw.toDouble();
    } else if (raw.typeId() == QMetaType::QString) {
        bool ok = false;
        d = raw.toString().trimmed().toDouble(&ok);
        if (!ok)
            return std::nullopt;
    } else {
        return std::nullopt;
    }
    if (!std::isfinite(d))
        return std::nullopt;
    return d;
}

// Strictly converts a value read from the store into the property's type.
// Range clamping is left to the setters; choice properties are validated
// here so that an invalid stored value falls back to the default.
std::optional<QVariant> coerce(const QByteArray& name, const QVariant& raw, int typeId)
{
    switch (typeId) {
    case QMetaType::Bool: {
        if (raw.typeId() == QMetaType::Bool)
            return raw;
        if (isNumericType(raw.typeId())) {
            const double d = raw.toDouble();
            if (d == 0.0)
                return QVariant(false);
            if (d == 1.0)
                return QVariant(true);
            return std::nullopt;
        }
        if (raw.typeId() == QMetaType::QString) {
            const QString s = raw.toString().trimmed().toLower();
            if (s == QLatin1StringView("true") || s == QLatin1StringView("1"))
                return QVariant(true);
            if (s == QLatin1StringView("false") || s == QLatin1StringView("0"))
                return QVariant(false);
        }
        return std::nullopt;
    }
    case QMetaType::Int: {
        const auto d = toFiniteNumber(raw);
        if (!d)
            return std::nullopt;
        const double clamped = std::clamp(*d, double(std::numeric_limits<int>::min()),
                                          double(std::numeric_limits<int>::max()));
        return QVariant(static_cast<int>(std::lround(clamped)));
    }
    case QMetaType::Double: {
        const auto d = toFiniteNumber(raw);
        if (!d)
            return std::nullopt;
        return QVariant(*d);
    }
    case QMetaType::QString: {
        if (raw.typeId() != QMetaType::QString)
            return std::nullopt;
        const auto& table = choiceTable();
        const auto it = table.constFind(name);
        if (it == table.constEnd())
            return raw;
        if (const auto match = matchChoice(raw.toString(), *it))
            return QVariant(*match);
        return std::nullopt;
    }
    case QMetaType::QColor: {
        QColor color;
        if (raw.typeId() == QMetaType::QColor)
            color = raw.value<QColor>();
        else if (raw.typeId() == QMetaType::QString)
            color = QColor::fromString(raw.toString().trimmed());
        if (!color.isValid())
            return std::nullopt;
        return QVariant::fromValue(color);
    }
    default:
        return std::nullopt;
    }
}

} // namespace

// =================================================================== core

AppSettings::AppSettings(ISettingsStore* store, QObject* parent)
    : QObject(parent), m_store(store)
{
}

void AppSettings::persist(const char* key, const QVariant& value)
{
    if (!m_store || m_suppressPersist)
        return;
    if (!m_store->save(QString::fromLatin1(key), value))
        qCWarning(lcApp) << "Failed to persist setting" << key;
}

template <typename T>
void AppSettings::commit(T& member, const T& value, const char* key, Notify notify)
{
    if (member == value)
        return;
    member = value;
    persist(key, storedValue(value));
    emit(this->*notify)();
}

void AppSettings::setChoice(QString& member, const QString& value, const QStringList& allowed,
                            const char* key, Notify notify)
{
    const auto match = matchChoice(value, allowed);
    if (!match) {
        qCWarning(lcApp).noquote() << "Ignoring invalid value" << value << "for setting" << key
                                   << "- allowed:" << allowed.join(QStringLiteral(", "));
        return;
    }
    commit(member, *match, key, notify);
}

void AppSettings::setBounded(int& member, int value, int lo, int hi, const char* key, Notify notify)
{
    const int clamped = std::clamp(value, lo, hi);
    if (clamped != value)
        qCDebug(lcApp) << "Clamped setting" << key << "from" << value << "to" << clamped;
    commit(member, clamped, key, notify);
}

void AppSettings::setBounded(qreal& member, qreal value, qreal lo, qreal hi, const char* key, Notify notify)
{
    if (!std::isfinite(value)) {
        qCWarning(lcApp) << "Ignoring non-finite value for setting" << key;
        return;
    }
    const qreal clamped = std::clamp(value, lo, hi);
    if (clamped != value)
        qCDebug(lcApp) << "Clamped setting" << key << "from" << value << "to" << clamped;
    if (std::abs(member - clamped) <= kRealEpsilon)
        return;
    commit(member, clamped, key, notify);
}

void AppSettings::setColor(QColor& member, const QColor& value, const char* key, Notify notify)
{
    if (!value.isValid()) {
        qCWarning(lcApp) << "Ignoring invalid color for setting" << key;
        return;
    }
    // Normalise to 8-bit RGB so the in-memory value equals what is persisted.
    commit(member, QColor::fromRgba(value.rgba()), key, notify);
}

const QVariantMap& AppSettings::defaultValues()
{
    static const QVariantMap defaults = [] {
        const AppSettings pristine(nullptr);
        QVariantMap map;
        const QMetaObject* mo = &AppSettings::staticMetaObject;
        for (int i = mo->propertyOffset(); i < mo->propertyCount(); ++i) {
            const QMetaProperty prop = mo->property(i);
            map.insert(QString::fromLatin1(prop.name()), prop.read(&pristine));
        }
        return map;
    }();
    return defaults;
}

void AppSettings::applyWithoutPersist(const QVariantMap& values)
{
    const QScopedValueRollback<bool> guard(m_suppressPersist, true);
    const QVariantMap& defaults = defaultValues();
    const QMetaObject* mo = metaObject();
    for (int i = AppSettings::staticMetaObject.propertyOffset(); i < mo->propertyCount(); ++i) {
        const QMetaProperty prop = mo->property(i);
        const QString name = QString::fromLatin1(prop.name());
        const QVariant value = values.contains(name) ? values.value(name) : defaults.value(name);
        if (!prop.write(this, value))
            qCWarning(lcApp) << "Could not apply setting" << prop.name();
    }
}

void AppSettings::load()
{
    const QVariantMap stored = m_store ? m_store->loadAll() : QVariantMap{};

    QVariantMap values;
    const QMetaObject* mo = metaObject();
    for (int i = AppSettings::staticMetaObject.propertyOffset(); i < mo->propertyCount(); ++i) {
        const QMetaProperty prop = mo->property(i);
        const QString name = QString::fromLatin1(prop.name());
        const auto it = stored.constFind(name);
        if (it == stored.constEnd())
            continue;
        if (const auto value = coerce(QByteArray(prop.name()), *it, prop.metaType().id()))
            values.insert(name, *value);
        else
            qCWarning(lcApp) << "Ignoring invalid stored value for setting" << prop.name() << *it;
    }
    applyWithoutPersist(values);
    loadShortcuts(stored);
}

void AppSettings::resetToDefaults()
{
    applyWithoutPersist({});
    if (!m_store)
        return;
    // Removing the keys (rather than writing the defaults) lets future
    // versions change a default without being shadowed by stale values.
    const QMetaObject* mo = metaObject();
    for (int i = AppSettings::staticMetaObject.propertyOffset(); i < mo->propertyCount(); ++i)
        m_store->remove(QString::fromLatin1(mo->property(i).name()));
}

// ============================================================== shortcuts

QStringList AppSettings::shortcutActions() const
{
    QStringList actions;
    actions.reserve(int(std::size(kShortcutDefaults)));
    for (const ShortcutDefault& entry : kShortcutDefaults)
        actions.append(QString::fromLatin1(entry.action));
    return actions;
}

QString AppSettings::defaultShortcut(const QString& action) const
{
    const ShortcutDefault* entry = findShortcutDefault(action);
    if (!entry)
        return {};
    return normalizeSequence(QString::fromLatin1(entry->sequence));
}

QString AppSettings::shortcut(const QString& action) const
{
    const auto it = m_shortcuts.constFind(action);
    if (it != m_shortcuts.constEnd())
        return it->toString();
    return defaultShortcut(action);
}

void AppSettings::setShortcut(const QString& action, const QString& sequence)
{
    if (!findShortcutDefault(action)) {
        qCWarning(lcApp) << "Ignoring shortcut for unknown action" << action;
        return;
    }
    const QString normalized = normalizeSequence(sequence);
    if (normalized.isEmpty()) {
        qCWarning(lcApp) << "Ignoring invalid key sequence" << sequence << "for action" << action;
        return;
    }

    const QString key = kShortcutPrefix + action;
    if (normalized == defaultShortcut(action)) {
        if (m_shortcuts.remove(action) == 0)
            return;
        if (m_store && !m_suppressPersist)
            m_store->remove(key);
        emit shortcutsChanged();
        return;
    }

    const auto it = m_shortcuts.constFind(action);
    if (it != m_shortcuts.constEnd() && it->toString() == normalized)
        return;
    m_shortcuts.insert(action, normalized);
    persist(key.toUtf8().constData(), normalized);
    emit shortcutsChanged();
}

void AppSettings::resetShortcuts()
{
    const bool hadOverrides = !m_shortcuts.isEmpty();
    m_shortcuts.clear();
    if (m_store && !m_suppressPersist) {
        // Remove every possible override key, including stale/invalid ones.
        const QVariantMap stored = m_store->loadAll();
        for (auto it = stored.constBegin(); it != stored.constEnd(); ++it) {
            if (it.key().startsWith(kShortcutPrefix))
                m_store->remove(it.key());
        }
    }
    if (hadOverrides)
        emit shortcutsChanged();
}

void AppSettings::loadShortcuts(const QVariantMap& stored)
{
    QVariantMap next;
    for (auto it = stored.constBegin(); it != stored.constEnd(); ++it) {
        if (!it.key().startsWith(kShortcutPrefix))
            continue;
        const QString action = it.key().mid(kShortcutPrefix.size());
        if (!findShortcutDefault(action)) {
            qCWarning(lcApp) << "Ignoring stored shortcut for unknown action" << action;
            continue;
        }
        const QString normalized =
            it->typeId() == QMetaType::QString ? normalizeSequence(it->toString()) : QString();
        if (normalized.isEmpty()) {
            qCWarning(lcApp) << "Ignoring invalid stored shortcut" << *it << "for action" << action;
            continue;
        }
        if (normalized != defaultShortcut(action))
            next.insert(action, normalized);
    }
    if (next != m_shortcuts) {
        m_shortcuts = next;
        emit shortcutsChanged();
    }
}

// ================================================================ setters

void AppSettings::setTheme(const QString& v)
{
    setChoice(m_theme, v, themeChoices(), "theme", &AppSettings::themeChanged);
}
void AppSettings::setAccentColor(const QColor& v)
{
    setColor(m_accentColor, v, "accentColor", &AppSettings::accentColorChanged);
}
void AppSettings::setReadingBackground(const QString& v)
{
    setChoice(m_readingBackground, v, readingBackgroundChoices(), "readingBackground",
              &AppSettings::readingBackgroundChanged);
}
void AppSettings::setCustomBackground(const QColor& v)
{
    setColor(m_customBackground, v, "customBackground", &AppSettings::customBackgroundChanged);
}
void AppSettings::setUiDensity(const QString& v)
{
    setChoice(m_uiDensity, v, uiDensityChoices(), "uiDensity", &AppSettings::uiDensityChanged);
}

void AppSettings::setDefaultLayout(const QString& v)
{
    setChoice(m_defaultLayout, v, layoutChoices(), "defaultLayout", &AppSettings::defaultLayoutChanged);
}
void AppSettings::setDefaultZoom(const QString& v)
{
    setChoice(m_defaultZoom, v, zoomChoices(), "defaultZoom", &AppSettings::defaultZoomChanged);
}
void AppSettings::setRememberLastPosition(bool v)
{
    commit(m_rememberLastPosition, v, "rememberLastPosition", &AppSettings::rememberLastPositionChanged);
}
void AppSettings::setPageSpacing(int v)
{
    setBounded(m_pageSpacing, v, 0, 64, "pageSpacing", &AppSettings::pageSpacingChanged);
}
void AppSettings::setPageShadows(bool v)
{
    commit(m_pageShadows, v, "pageShadows", &AppSettings::pageShadowsChanged);
}
void AppSettings::setCoverMode(const QString& v)
{
    setChoice(m_coverMode, v, coverModeChoices(), "coverMode", &AppSettings::coverModeChanged);
}
void AppSettings::setFullscreenBehavior(const QString& v)
{
    setChoice(m_fullscreenBehavior, v, fullscreenChoices(), "fullscreenBehavior",
              &AppSettings::fullscreenBehaviorChanged);
}

void AppSettings::setSmoothAnimation(bool v)
{
    commit(m_smoothAnimation, v, "smoothAnimation", &AppSettings::smoothAnimationChanged);
}
void AppSettings::setAnimationSpeed(qreal v)
{
    setBounded(m_animationSpeed, v, 0.25, 3.0, "animationSpeed", &AppSettings::animationSpeedChanged);
}
void AppSettings::setDragToTurn(bool v)
{
    commit(m_dragToTurn, v, "dragToTurn", &AppSettings::dragToTurnChanged);
}
void AppSettings::setCornerInteraction(bool v)
{
    commit(m_cornerInteraction, v, "cornerInteraction", &AppSettings::cornerInteractionChanged);
}
void AppSettings::setAnimationQuality(const QString& v)
{
    setChoice(m_animationQuality, v, qualityChoices(), "animationQuality", &AppSettings::animationQualityChanged);
}
void AppSettings::setTurnThreshold(qreal v)
{
    setBounded(m_turnThreshold, v, 0.1, 0.9, "turnThreshold", &AppSettings::turnThresholdChanged);
}
void AppSettings::setCornerSize(qreal v)
{
    setBounded(m_cornerSize, v, 0.05, 0.4, "cornerSize", &AppSettings::cornerSizeChanged);
}

void AppSettings::setSoundEnabled(bool v)
{
    commit(m_soundEnabled, v, "soundEnabled", &AppSettings::soundEnabledChanged);
}
void AppSettings::setSoundVolume(qreal v)
{
    setBounded(m_soundVolume, v, 0.0, 1.0, "soundVolume", &AppSettings::soundVolumeChanged);
}
void AppSettings::setSoundName(const QString& v)
{
    setChoice(m_soundName, v, soundChoices(), "soundName", &AppSettings::soundNameChanged);
}

void AppSettings::setTextureCacheMB(int v)
{
    setBounded(m_textureCacheMB, v, 64, 2048, "textureCacheMB", &AppSettings::textureCacheMBChanged);
}
void AppSettings::setRenderThreads(int v)
{
    setBounded(m_renderThreads, v, 1, 8, "renderThreads", &AppSettings::renderThreadsChanged);
}
void AppSettings::setBackgroundPrerender(bool v)
{
    commit(m_backgroundPrerender, v, "backgroundPrerender", &AppSettings::backgroundPrerenderChanged);
}
void AppSettings::setPrerenderDistance(int v)
{
    setBounded(m_prerenderDistance, v, 0, 4, "prerenderDistance", &AppSettings::prerenderDistanceChanged);
}
void AppSettings::setForceSoftwareRendering(bool v)
{
    commit(m_forceSoftwareRendering, v, "forceSoftwareRendering", &AppSettings::forceSoftwareRenderingChanged);
}

void AppSettings::setLibraryView(const QString& v)
{
    setChoice(m_libraryView, v, libraryViewChoices(), "libraryView", &AppSettings::libraryViewChanged);
}
void AppSettings::setLibrarySort(const QString& v)
{
    setChoice(m_librarySort, v, librarySortChoices(), "librarySort", &AppSettings::librarySortChanged);
}

} // namespace flipx

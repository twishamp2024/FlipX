#pragma once

#include "ISettingsStore.h"

#include <QColor>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QVariantMap>

namespace flipx {

// Application preferences, exposed to QML as the singleton `Settings`
// (module FlipX.Backend). Every setter validates/clamps its input, persists
// the value through the ISettingsStore immediately and emits the NOTIFY
// signal only when the value actually changed.
//
// Persisted key names are the property names (e.g. "animationSpeed").
// Shortcuts are stored as "shortcut.<action>" keys.
class AppSettings : public QObject {
    Q_OBJECT

    // ---- Appearance ----
    // "light" | "dark" | "sepia" | "system"
    Q_PROPERTY(QString theme READ theme WRITE setTheme NOTIFY themeChanged)
    Q_PROPERTY(QColor accentColor READ accentColor WRITE setAccentColor NOTIFY accentColorChanged)
    // "theme" (follow theme) | "paper" | "linen" | "slate" | "night" | "custom"
    Q_PROPERTY(QString readingBackground READ readingBackground WRITE setReadingBackground NOTIFY readingBackgroundChanged)
    Q_PROPERTY(QColor customBackground READ customBackground WRITE setCustomBackground NOTIFY customBackgroundChanged)
    // "compact" | "comfortable" | "spacious"
    Q_PROPERTY(QString uiDensity READ uiDensity WRITE setUiDensity NOTIFY uiDensityChanged)

    // ---- Reading ----
    // "single" | "double" | "continuous"
    Q_PROPERTY(QString defaultLayout READ defaultLayout WRITE setDefaultLayout NOTIFY defaultLayoutChanged)
    // "fitPage" | "fitWidth" | "100"
    Q_PROPERTY(QString defaultZoom READ defaultZoom WRITE setDefaultZoom NOTIFY defaultZoomChanged)
    Q_PROPERTY(bool rememberLastPosition READ rememberLastPosition WRITE setRememberLastPosition NOTIFY rememberLastPositionChanged)
    Q_PROPERTY(int pageSpacing READ pageSpacing WRITE setPageSpacing NOTIFY pageSpacingChanged)          // px, 0..64 (continuous mode gap)
    Q_PROPERTY(bool pageShadows READ pageShadows WRITE setPageShadows NOTIFY pageShadowsChanged)
    // "auto" | "coverAlone" | "noCover"  (double-page first-page behaviour)
    Q_PROPERTY(QString coverMode READ coverMode WRITE setCoverMode NOTIFY coverModeChanged)
    // "hideControls" | "keepControls"
    Q_PROPERTY(QString fullscreenBehavior READ fullscreenBehavior WRITE setFullscreenBehavior NOTIFY fullscreenBehaviorChanged)

    // ---- Animation ----
    Q_PROPERTY(bool smoothAnimation READ smoothAnimation WRITE setSmoothAnimation NOTIFY smoothAnimationChanged) // false = instant navigation
    Q_PROPERTY(qreal animationSpeed READ animationSpeed WRITE setAnimationSpeed NOTIFY animationSpeedChanged)    // 0.25..3.0, 1 = default
    Q_PROPERTY(bool dragToTurn READ dragToTurn WRITE setDragToTurn NOTIFY dragToTurnChanged)
    Q_PROPERTY(bool cornerInteraction READ cornerInteraction WRITE setCornerInteraction NOTIFY cornerInteractionChanged)
    // "low" | "medium" | "high"
    Q_PROPERTY(QString animationQuality READ animationQuality WRITE setAnimationQuality NOTIFY animationQualityChanged)
    Q_PROPERTY(qreal turnThreshold READ turnThreshold WRITE setTurnThreshold NOTIFY turnThresholdChanged)        // 0.1..0.9 progress needed on release
    Q_PROPERTY(qreal cornerSize READ cornerSize WRITE setCornerSize NOTIFY cornerSizeChanged)                    // 0.05..0.4 fraction of page width

    // ---- Audio ----
    Q_PROPERTY(bool soundEnabled READ soundEnabled WRITE setSoundEnabled NOTIFY soundEnabledChanged)
    Q_PROPERTY(qreal soundVolume READ soundVolume WRITE setSoundVolume NOTIFY soundVolumeChanged)  // 0..1
    // "soft" | "crisp" | "heavy"
    Q_PROPERTY(QString soundName READ soundName WRITE setSoundName NOTIFY soundNameChanged)

    // ---- Performance ----
    Q_PROPERTY(int textureCacheMB READ textureCacheMB WRITE setTextureCacheMB NOTIFY textureCacheMBChanged)      // 64..2048
    Q_PROPERTY(int renderThreads READ renderThreads WRITE setRenderThreads NOTIFY renderThreadsChanged)          // 1..8
    Q_PROPERTY(bool backgroundPrerender READ backgroundPrerender WRITE setBackgroundPrerender NOTIFY backgroundPrerenderChanged)
    Q_PROPERTY(int prerenderDistance READ prerenderDistance WRITE setPrerenderDistance NOTIFY prerenderDistanceChanged) // spreads, 0..4
    // Forces Qt Quick's software renderer at next start (curl animation unavailable).
    Q_PROPERTY(bool forceSoftwareRendering READ forceSoftwareRendering WRITE setForceSoftwareRendering NOTIFY forceSoftwareRenderingChanged)

    // ---- Library ----
    Q_PROPERTY(QString libraryView READ libraryView WRITE setLibraryView NOTIFY libraryViewChanged) // "grid" | "list"
    Q_PROPERTY(QString librarySort READ librarySort WRITE setLibrarySort NOTIFY librarySortChanged) // "recent" | "title" | "author" | "added"

public:
    explicit AppSettings(ISettingsStore* store, QObject* parent = nullptr);

    // Re-reads every value from the store (called once at startup).
    void load();
    // Restores every preference (except shortcuts) to its default.
    Q_INVOKABLE void resetToDefaults();

    // Keyboard shortcuts: action ids are "open", "search", "bookmark", "zoomIn",
    // "zoomOut", "previousPage", "nextPage", "firstPage", "lastPage",
    // "fullscreen", "escape", "toggleLayout", "thumbnails", "contents".
    Q_INVOKABLE QString shortcut(const QString& action) const;
    Q_INVOKABLE void setShortcut(const QString& action, const QString& sequence);
    Q_INVOKABLE void resetShortcuts();
    Q_INVOKABLE QStringList shortcutActions() const;
    Q_INVOKABLE QString defaultShortcut(const QString& action) const;

    QString theme() const { return m_theme; }
    void setTheme(const QString& v);
    QColor accentColor() const { return m_accentColor; }
    void setAccentColor(const QColor& v);
    QString readingBackground() const { return m_readingBackground; }
    void setReadingBackground(const QString& v);
    QColor customBackground() const { return m_customBackground; }
    void setCustomBackground(const QColor& v);
    QString uiDensity() const { return m_uiDensity; }
    void setUiDensity(const QString& v);

    QString defaultLayout() const { return m_defaultLayout; }
    void setDefaultLayout(const QString& v);
    QString defaultZoom() const { return m_defaultZoom; }
    void setDefaultZoom(const QString& v);
    bool rememberLastPosition() const { return m_rememberLastPosition; }
    void setRememberLastPosition(bool v);
    int pageSpacing() const { return m_pageSpacing; }
    void setPageSpacing(int v);
    bool pageShadows() const { return m_pageShadows; }
    void setPageShadows(bool v);
    QString coverMode() const { return m_coverMode; }
    void setCoverMode(const QString& v);
    QString fullscreenBehavior() const { return m_fullscreenBehavior; }
    void setFullscreenBehavior(const QString& v);

    bool smoothAnimation() const { return m_smoothAnimation; }
    void setSmoothAnimation(bool v);
    qreal animationSpeed() const { return m_animationSpeed; }
    void setAnimationSpeed(qreal v);
    bool dragToTurn() const { return m_dragToTurn; }
    void setDragToTurn(bool v);
    bool cornerInteraction() const { return m_cornerInteraction; }
    void setCornerInteraction(bool v);
    QString animationQuality() const { return m_animationQuality; }
    void setAnimationQuality(const QString& v);
    qreal turnThreshold() const { return m_turnThreshold; }
    void setTurnThreshold(qreal v);
    qreal cornerSize() const { return m_cornerSize; }
    void setCornerSize(qreal v);

    bool soundEnabled() const { return m_soundEnabled; }
    void setSoundEnabled(bool v);
    qreal soundVolume() const { return m_soundVolume; }
    void setSoundVolume(qreal v);
    QString soundName() const { return m_soundName; }
    void setSoundName(const QString& v);

    int textureCacheMB() const { return m_textureCacheMB; }
    void setTextureCacheMB(int v);
    int renderThreads() const { return m_renderThreads; }
    void setRenderThreads(int v);
    bool backgroundPrerender() const { return m_backgroundPrerender; }
    void setBackgroundPrerender(bool v);
    int prerenderDistance() const { return m_prerenderDistance; }
    void setPrerenderDistance(int v);
    bool forceSoftwareRendering() const { return m_forceSoftwareRendering; }
    void setForceSoftwareRendering(bool v);

    QString libraryView() const { return m_libraryView; }
    void setLibraryView(const QString& v);
    QString librarySort() const { return m_librarySort; }
    void setLibrarySort(const QString& v);

signals:
    void themeChanged();
    void accentColorChanged();
    void readingBackgroundChanged();
    void customBackgroundChanged();
    void uiDensityChanged();
    void defaultLayoutChanged();
    void defaultZoomChanged();
    void rememberLastPositionChanged();
    void pageSpacingChanged();
    void pageShadowsChanged();
    void coverModeChanged();
    void fullscreenBehaviorChanged();
    void smoothAnimationChanged();
    void animationSpeedChanged();
    void dragToTurnChanged();
    void cornerInteractionChanged();
    void animationQualityChanged();
    void turnThresholdChanged();
    void cornerSizeChanged();
    void soundEnabledChanged();
    void soundVolumeChanged();
    void soundNameChanged();
    void textureCacheMBChanged();
    void renderThreadsChanged();
    void backgroundPrerenderChanged();
    void prerenderDistanceChanged();
    void forceSoftwareRenderingChanged();
    void libraryViewChanged();
    void librarySortChanged();
    void shortcutsChanged();

private:
    using Notify = void (AppSettings::*)();

    void persist(const char* key, const QVariant& value);

    // Assigns `value` to `member` when it differs, persists it under `key`
    // (unless persistence is suppressed) and emits `notify`.
    template <typename T>
    void commit(T& member, const T& value, const char* key, Notify notify);
    // Validated setters shared by the public setters.
    void setChoice(QString& member, const QString& value, const QStringList& allowed,
                   const char* key, Notify notify);
    void setBounded(int& member, int value, int lo, int hi, const char* key, Notify notify);
    void setBounded(qreal& member, qreal value, qreal lo, qreal hi, const char* key, Notify notify);
    void setColor(QColor& member, const QColor& value, const char* key, Notify notify);

    // Property name -> default value for every persisted property.
    static const QVariantMap& defaultValues();
    // Writes `values` (property name -> typed value) through the setters
    // without touching the store; properties missing from `values` get their
    // default.
    void applyWithoutPersist(const QVariantMap& values);
    void loadShortcuts(const QVariantMap& stored);

    ISettingsStore* m_store = nullptr;
    bool m_suppressPersist = false;
    QVariantMap m_shortcuts; // action -> sequence (only overrides)

    QString m_theme = QStringLiteral("light");
    QColor m_accentColor = QColor(0xB4, 0x6A, 0x3C); // warm copper
    QString m_readingBackground = QStringLiteral("theme");
    QColor m_customBackground = QColor(0x3A, 0x3A, 0x3C);
    QString m_uiDensity = QStringLiteral("comfortable");

    QString m_defaultLayout = QStringLiteral("double");
    QString m_defaultZoom = QStringLiteral("fitPage");
    bool m_rememberLastPosition = true;
    int m_pageSpacing = 16;
    bool m_pageShadows = true;
    QString m_coverMode = QStringLiteral("auto");
    QString m_fullscreenBehavior = QStringLiteral("hideControls");

    bool m_smoothAnimation = true;
    qreal m_animationSpeed = 1.0;
    bool m_dragToTurn = true;
    bool m_cornerInteraction = true;
    QString m_animationQuality = QStringLiteral("high");
    qreal m_turnThreshold = 0.35;
    qreal m_cornerSize = 0.18;

    bool m_soundEnabled = false;
    qreal m_soundVolume = 0.5;
    QString m_soundName = QStringLiteral("soft");

    int m_textureCacheMB = 384;
    int m_renderThreads = 2;
    bool m_backgroundPrerender = true;
    int m_prerenderDistance = 2;
    bool m_forceSoftwareRendering = false;

    QString m_libraryView = QStringLiteral("grid");
    QString m_librarySort = QStringLiteral("recent");
};

} // namespace flipx

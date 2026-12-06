#pragma once

#include <QByteArray>
#include <QHash>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QStringList>

class QSoundEffect;

namespace flipx {

// Page-turn sound effect, exposed as singleton `Sound`.
//
// The sounds are synthesised at first use (no third-party audio assets, so no
// licensing burden): band-passed noise shaped like paper friction plus a soft
// low "flap", rendered to 16-bit mono 44.1 kHz WAV files in
// AppPaths::soundsDir() and played through QSoundEffect (Qt Multimedia).
// Three variants: "soft", "crisp", "heavy". Missing audio devices or a failed
// Qt Multimedia backend disable playback gracefully (available = false).
class PageTurnSound : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool enabled READ enabled WRITE setEnabled NOTIFY changed)
    Q_PROPERTY(qreal volume READ volume WRITE setVolume NOTIFY changed)
    Q_PROPERTY(QString soundName READ soundName WRITE setSoundName NOTIFY changed)
    Q_PROPERTY(QStringList availableSounds READ availableSounds CONSTANT)
    Q_PROPERTY(bool available READ available NOTIFY changed)

public:
    explicit PageTurnSound(QObject* parent = nullptr);
    ~PageTurnSound() override;

    bool enabled() const { return m_enabled; }
    void setEnabled(bool on);
    qreal volume() const { return m_volume; }
    void setVolume(qreal v);
    QString soundName() const { return m_name; }
    void setSoundName(const QString& name);
    QStringList availableSounds() const;
    bool available() const { return m_available; }

    // Plays the current sound if enabled (no-op otherwise). `speed` (0.25..3)
    // slightly shortens/raises the sound for fast turns.
    Q_INVOKABLE void play(qreal speed = 1.0);
    // Plays regardless of `enabled` (settings preview).
    Q_INVOKABLE void preview();

    // Deterministic synthesis, public for tests: complete RIFF/WAVE bytes.
    static QByteArray synthesizeWav(const QString& name, int sampleRate = 44100);

signals:
    void changed();

private:
    // Returns the (lazily created) effect playing `name`, or nullptr when
    // audio is unavailable.
    QSoundEffect* ensureEffect(const QString& name);
    QString wavPath(const QString& name) const;
    bool writeWavIfNeeded(const QString& name, const QString& path) const;
    void startPlayback(qreal speed);
    void markUnavailable(const QString& reason);
    float effectVolume() const;

    bool m_enabled = false;
    qreal m_volume = 0.5;
    QString m_name = QStringLiteral("soft");
    bool m_available = true;
    QHash<QString, QPointer<QSoundEffect>> m_effects; // variant name -> effect
    QPointer<QObject> m_deviceWatcher;                // QMediaDevices, created once audio failed
};

} // namespace flipx

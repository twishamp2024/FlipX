#include "PageTurnSound.h"

#include "core/AppPaths.h"
#include "core/Logger.h"

#include <QAudioDevice>
#include <QDir>
#include <QFileInfo>
#include <QMediaDevices>
#include <QSaveFile>
#include <QSoundEffect>
#include <QUrl>
#include <QtAudio>
#include <QtEndian>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <numbers>
#include <vector>

namespace flipx {

namespace {

// ---------------------------------------------------------------- DSP bits

// Deterministic PRNG (xorshift64*): identical output on every platform and
// every run, so the generated WAV files are byte-for-byte reproducible.
class Prng {
public:
    explicit Prng(std::uint64_t seed) : m_state(seed ? seed : 0x9E3779B97F4A7C15ULL) {}

    // Uniform in [-1, 1).
    double nextSigned()
    {
        m_state ^= m_state >> 12;
        m_state ^= m_state << 25;
        m_state ^= m_state >> 27;
        const std::uint64_t r = m_state * 0x2545F4914F6CDD1DULL;
        return double(r >> 11) * (2.0 / 9007199254740992.0) - 1.0; // 2^53
    }

private:
    std::uint64_t m_state;
};

// Second-order IIR section (RBJ "Audio EQ Cookbook" coefficients),
// transposed direct form II. Coefficients may be changed while running
// (slow sweeps), the state is kept.
class Biquad {
public:
    void setBandPass(double sampleRate, double centreHz, double q)
    {
        // Constant 0 dB peak gain band-pass.
        const Coeffs c = prepare(sampleRate, centreHz, q);
        set(c.alpha, 0.0, -c.alpha, 1.0 + c.alpha, -2.0 * c.cosw, 1.0 - c.alpha);
    }
    void setLowPass(double sampleRate, double cutoffHz, double q)
    {
        const Coeffs c = prepare(sampleRate, cutoffHz, q);
        const double b = (1.0 - c.cosw) / 2.0;
        set(b, 1.0 - c.cosw, b, 1.0 + c.alpha, -2.0 * c.cosw, 1.0 - c.alpha);
    }
    void setHighPass(double sampleRate, double cutoffHz, double q)
    {
        const Coeffs c = prepare(sampleRate, cutoffHz, q);
        const double b = (1.0 + c.cosw) / 2.0;
        set(b, -(1.0 + c.cosw), b, 1.0 + c.alpha, -2.0 * c.cosw, 1.0 - c.alpha);
    }

    double process(double x)
    {
        const double y = m_b0 * x + m_z1;
        m_z1 = m_b1 * x - m_a1 * y + m_z2;
        m_z2 = m_b2 * x - m_a2 * y;
        return y;
    }

private:
    struct Coeffs {
        double cosw;
        double alpha;
    };
    static Coeffs prepare(double sampleRate, double freq, double q)
    {
        const double nyquistSafe = 0.45 * sampleRate;
        const double f = std::clamp(freq, 10.0, nyquistSafe);
        const double w0 = 2.0 * std::numbers::pi * f / sampleRate;
        return {std::cos(w0), std::sin(w0) / (2.0 * std::max(q, 0.05))};
    }
    void set(double b0, double b1, double b2, double a0, double a1, double a2)
    {
        m_b0 = b0 / a0;
        m_b1 = b1 / a0;
        m_b2 = b2 / a0;
        m_a1 = a1 / a0;
        m_a2 = a2 / a0;
    }

    double m_b0 = 1.0, m_b1 = 0.0, m_b2 = 0.0, m_a1 = 0.0, m_a2 = 0.0;
    double m_z1 = 0.0, m_z2 = 0.0;
};

// ------------------------------------------------------------ the voices

struct Voice {
    double duration;     // seconds
    double attack;       // friction rise time
    double decayTau;     // friction exponential decay after the attack
    double sweepStartHz; // paper-friction band centre at t = 0 ...
    double sweepEndHz;   // ... and at the end (exponential glide)
    double q;
    double textureHz;    // second, brighter band: the "grain" of the paper
    double textureMix;
    double amRate;       // slight amplitude modulation (Hz) ...
    double amDepth;      // ... and depth (0..1)
    double flapTime;     // the page lands: soft low thump
    double flapHz;
    double flapDecay;
    double flapGain;
    double whooshGain;   // low-passed noise around the flap
    std::uint64_t seed;
};

const Voice* voiceFor(const QString& name)
{
    // soft: gentle paper slide, ~0.42 s
    static constexpr Voice soft{0.42, 0.070, 0.160, 3200.0, 1800.0, 0.9, 6500.0, 0.18,
                                17.0, 0.18, 0.310, 85.0, 0.045, 0.55, 0.25, 0x50F7C0DEULL};
    // crisp: brighter, faster snap, ~0.32 s
    static constexpr Voice crisp{0.32, 0.025, 0.090, 5200.0, 3400.0, 1.3, 9000.0, 0.35,
                                 29.0, 0.25, 0.235, 140.0, 0.025, 0.35, 0.15, 0xC815B0A7ULL};
    // heavy: deeper whoosh and a stronger thump, ~0.55 s
    static constexpr Voice heavy{0.55, 0.110, 0.220, 2000.0, 900.0, 0.75, 4200.0, 0.12,
                                 11.0, 0.20, 0.430, 62.0, 0.070, 0.90, 0.45, 0x4EA7F00DULL};
    if (name == QLatin1String("soft"))
        return &soft;
    if (name == QLatin1String("crisp"))
        return &crisp;
    if (name == QLatin1String("heavy"))
        return &heavy;
    return nullptr;
}

std::vector<double> render(const Voice& v, int sampleRate)
{
    const double fs = double(sampleRate);
    const auto count = std::size_t(std::lround(v.duration * fs));
    std::vector<double> out(count, 0.0);

    Prng noise(v.seed);
    Biquad friction;
    Biquad frictionHp; // removes rumble below the friction band
    Biquad texture;
    Biquad whooshLp;
    frictionHp.setHighPass(fs, 250.0, 0.707);
    texture.setBandPass(fs, v.textureHz, 1.6);
    whooshLp.setLowPass(fs, 480.0, 0.8);

    constexpr std::size_t kCoeffBlock = 32;
    constexpr double kTwoPi = 2.0 * std::numbers::pi;
    const double fadeOut = 0.012; // seconds, avoids a click at the end
    double flapPhase = 0.0;

    for (std::size_t i = 0; i < count; ++i) {
        const double t = double(i) / fs;
        if (i % kCoeffBlock == 0) {
            const double progress = t / v.duration;
            const double centre = v.sweepStartHz * std::pow(v.sweepEndHz / v.sweepStartHz, progress);
            friction.setBandPass(fs, centre, v.q);
        }

        // Paper friction: band-passed noise with an attack/decay envelope.
        double env;
        if (t < v.attack) {
            const double x = t / v.attack;
            env = x * x * (3.0 - 2.0 * x); // smoothstep
        } else {
            env = std::exp(-(t - v.attack) / v.decayTau);
        }
        const double am = 1.0
            + v.amDepth * (0.6 * std::sin(kTwoPi * v.amRate * t)
                           + 0.4 * std::sin(kTwoPi * v.amRate * 1.73 * t + 1.3));

        const double n = noise.nextSigned();
        const double rustle = frictionHp.process(friction.process(n)) + v.textureMix * texture.process(n);
        double sample = rustle * env * am;

        // Air pushed by the landing page: low-passed noise bump before the flap.
        const double w = (t - v.flapTime + 0.03) / 0.035;
        sample += v.whooshGain * whooshLp.process(n) * std::exp(-w * w);

        // The flap itself: a short, slightly pitch-dropping low sine thump.
        const double tau = t - v.flapTime;
        if (tau >= 0.0) {
            const double freq = v.flapHz * (1.0 + 0.6 * std::exp(-tau / 0.012));
            flapPhase += kTwoPi * freq / fs;
            const double flapEnv = (1.0 - std::exp(-tau / 0.003)) * std::exp(-tau / v.flapDecay);
            sample += v.flapGain * flapEnv * std::sin(flapPhase);
        }

        const double remaining = v.duration - t;
        if (remaining < fadeOut)
            sample *= std::max(0.0, remaining / fadeOut);
        out[i] = sample;
    }
    return out;
}

void putU16(QByteArray& out, quint16 v)
{
    char b[2];
    qToLittleEndian<quint16>(v, b);
    out.append(b, 2);
}

void putU32(QByteArray& out, quint32 v)
{
    char b[4];
    qToLittleEndian<quint32>(v, b);
    out.append(b, 4);
}

} // namespace

// ------------------------------------------------------------- synthesis

QByteArray PageTurnSound::synthesizeWav(const QString& name, int sampleRate)
{
    const Voice* voice = voiceFor(name);
    if (!voice) {
        qCWarning(lcAudio) << "Unknown page-turn sound" << name;
        return {};
    }
    if (sampleRate < 8000 || sampleRate > 192000) {
        qCWarning(lcAudio) << "Unsupported sample rate" << sampleRate;
        return {};
    }

    std::vector<double> samples = render(*voice, sampleRate);
    double peak = 0.0;
    for (const double s : samples)
        peak = std::max(peak, std::abs(s));

    // Normalise to -3 dBFS.
    const double target = std::pow(10.0, -3.0 / 20.0);
    const double gain = peak > 1e-12 ? target / peak : 0.0;

    const auto dataBytes = quint32(samples.size() * 2);
    QByteArray wav;
    wav.reserve(44 + qsizetype(dataBytes));
    wav.append("RIFF", 4);
    putU32(wav, 36 + dataBytes);
    wav.append("WAVE", 4);
    wav.append("fmt ", 4);
    putU32(wav, 16);                     // PCM fmt chunk size
    putU16(wav, 1);                      // PCM
    putU16(wav, 1);                      // mono
    putU32(wav, quint32(sampleRate));    // sample rate
    putU32(wav, quint32(sampleRate) * 2); // byte rate
    putU16(wav, 2);                      // block align
    putU16(wav, 16);                     // bits per sample
    wav.append("data", 4);
    putU32(wav, dataBytes);
    for (const double s : samples) {
        const long q = std::lround(std::clamp(s * gain, -1.0, 1.0) * 32767.0);
        putU16(wav, quint16(qint16(std::clamp<long>(q, -32767, 32767))));
    }
    return wav;
}

// ------------------------------------------------------------- playback

PageTurnSound::PageTurnSound(QObject* parent) : QObject(parent) {}

PageTurnSound::~PageTurnSound() = default; // effects are QObject children

void PageTurnSound::setEnabled(bool on)
{
    if (on == m_enabled)
        return;
    m_enabled = on;
    emit changed();
}

void PageTurnSound::setVolume(qreal v)
{
    const qreal clamped = std::isfinite(v) ? std::clamp<qreal>(v, 0.0, 1.0) : m_volume;
    if (qFuzzyCompare(1.0 + clamped, 1.0 + m_volume))
        return;
    m_volume = clamped;
    for (const QPointer<QSoundEffect>& effect : std::as_const(m_effects)) {
        if (effect)
            effect->setVolume(effectVolume());
    }
    emit changed();
}

void PageTurnSound::setSoundName(const QString& name)
{
    if (name == m_name)
        return;
    if (!availableSounds().contains(name)) {
        qCWarning(lcAudio) << "Ignoring unknown page-turn sound" << name;
        return;
    }
    m_name = name;
    emit changed();
}

QStringList PageTurnSound::availableSounds() const
{
    return {QStringLiteral("soft"), QStringLiteral("crisp"), QStringLiteral("heavy")};
}

void PageTurnSound::play(qreal speed)
{
    if (!m_enabled)
        return;
    startPlayback(speed);
}

void PageTurnSound::preview()
{
    startPlayback(1.0);
}

float PageTurnSound::effectVolume() const
{
    // The slider is perceptual (logarithmic); QSoundEffect wants linear gain.
    return QtAudio::convertVolume(float(m_volume), QtAudio::LogarithmicVolumeScale, QtAudio::LinearVolumeScale);
}

void PageTurnSound::startPlayback(qreal speed)
{
    if (!m_available || m_volume <= 0.0)
        return;
    // QSoundEffect cannot change the playback rate, so very fast turns
    // (speed > 1.5) use the short, bright "crisp" variant instead.
    const QString variant = speed > 1.5 ? QStringLiteral("crisp") : m_name;
    QSoundEffect* effect = ensureEffect(variant);
    if (!effect)
        return;
    for (auto it = m_effects.cbegin(); it != m_effects.cend(); ++it) {
        if (it.value() && it.value() != effect && it.value()->isPlaying())
            it.value()->stop();
    }
    effect->setVolume(effectVolume());
    if (effect->isPlaying())
        effect->stop(); // restart from the beginning
    effect->play();
}

QString PageTurnSound::wavPath(const QString& name) const
{
    return QDir(AppPaths::soundsDir()).filePath(QStringLiteral("pageturn-%1.wav").arg(name));
}

bool PageTurnSound::writeWavIfNeeded(const QString& name, const QString& path) const
{
    const QByteArray wav = synthesizeWav(name);
    if (wav.isEmpty())
        return false;
    const QFileInfo existing(path);
    if (existing.isFile() && existing.size() == wav.size())
        return true;
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(wav) != wav.size() || !file.commit()) {
        qCWarning(lcAudio) << "Cannot write" << path << "-" << file.errorString();
        return false;
    }
    return true;
}

QSoundEffect* PageTurnSound::ensureEffect(const QString& name)
{
    if (!m_available)
        return nullptr;
    if (QSoundEffect* existing = m_effects.value(name))
        return existing;

    if (QMediaDevices::audioOutputs().isEmpty()) {
        markUnavailable(QStringLiteral("no audio output device"));
        return nullptr;
    }
    const QString path = wavPath(name);
    if (!writeWavIfNeeded(name, path)) {
        markUnavailable(QStringLiteral("the sound file could not be written"));
        return nullptr;
    }

    auto* effect = new QSoundEffect(this);
    connect(effect, &QSoundEffect::statusChanged, this, [this, effect] {
        if (effect->status() == QSoundEffect::Error)
            markUnavailable(QStringLiteral("Qt Multimedia cannot play %1").arg(effect->source().toLocalFile()));
    });
    effect->setLoopCount(1);
    effect->setVolume(effectVolume());
    effect->setSource(QUrl::fromLocalFile(path));
    m_effects.insert(name, effect);
    return effect;
}

void PageTurnSound::markUnavailable(const QString& reason)
{
    if (!m_available)
        return;
    m_available = false;
    qCWarning(lcAudio) << "Page-turn sound disabled:" << reason;

    for (const QPointer<QSoundEffect>& effect : std::as_const(m_effects)) {
        if (effect)
            effect->deleteLater();
    }
    m_effects.clear();

    // Recover when an audio device appears later (headphones plugged in...).
    if (!m_deviceWatcher) {
        auto* devices = new QMediaDevices(this);
        m_deviceWatcher = devices;
        connect(devices, &QMediaDevices::audioOutputsChanged, this, [this] {
            if (m_available || QMediaDevices::audioOutputs().isEmpty())
                return;
            qCInfo(lcAudio) << "Audio output available again; re-enabling page-turn sound";
            m_available = true;
            emit changed();
        });
    }
    emit changed();
}

} // namespace flipx

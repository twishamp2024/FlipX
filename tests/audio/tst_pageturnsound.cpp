#include "audio/PageTurnSound.h"

#include <gtest/gtest.h>

#include <QtEndian>

#include <cmath>
#include <cstdlib>

using flipx::PageTurnSound;

namespace {

quint16 u16(const QByteArray& b, int offset)
{
    return qFromLittleEndian<quint16>(b.constData() + offset);
}
quint32 u32(const QByteArray& b, int offset)
{
    return qFromLittleEndian<quint32>(b.constData() + offset);
}
qint16 sampleAt(const QByteArray& b, qsizetype index)
{
    return qFromLittleEndian<qint16>(b.constData() + 44 + index * 2);
}

struct Expectation {
    const char* name;
    double minSeconds;
    double maxSeconds;
};

class SynthesisTest : public ::testing::TestWithParam<Expectation> {};

} // namespace

TEST_P(SynthesisTest, ProducesValidPcmWav)
{
    const Expectation e = GetParam();
    const QByteArray wav = PageTurnSound::synthesizeWav(QString::fromLatin1(e.name));
    ASSERT_GT(wav.size(), 44);

    // RIFF/WAVE container.
    EXPECT_EQ(wav.left(4), QByteArray("RIFF"));
    EXPECT_EQ(u32(wav, 4), quint32(wav.size() - 8));
    EXPECT_EQ(wav.mid(8, 4), QByteArray("WAVE"));
    // fmt chunk: PCM, mono, 44.1 kHz, 16-bit.
    EXPECT_EQ(wav.mid(12, 4), QByteArray("fmt "));
    EXPECT_EQ(u32(wav, 16), 16u);
    EXPECT_EQ(u16(wav, 20), 1u);      // PCM
    EXPECT_EQ(u16(wav, 22), 1u);      // mono
    EXPECT_EQ(u32(wav, 24), 44100u);  // sample rate
    EXPECT_EQ(u32(wav, 28), 88200u);  // byte rate
    EXPECT_EQ(u16(wav, 32), 2u);      // block align
    EXPECT_EQ(u16(wav, 34), 16u);     // bits per sample
    // data chunk.
    EXPECT_EQ(wav.mid(36, 4), QByteArray("data"));
    const quint32 dataBytes = u32(wav, 40);
    EXPECT_EQ(dataBytes, quint32(wav.size() - 44));
    EXPECT_EQ(dataBytes % 2, 0u);

    const qsizetype samples = dataBytes / 2;
    const double seconds = double(samples) / 44100.0;
    EXPECT_GE(seconds, e.minSeconds);
    EXPECT_LE(seconds, e.maxSeconds);

    int peak = 0;
    double sumSquares = 0.0;
    for (qsizetype i = 0; i < samples; ++i) {
        const int s = sampleAt(wav, i);
        peak = std::max(peak, std::abs(s));
        sumSquares += double(s) * double(s);
    }
    const double peakDb = 20.0 * std::log10(double(peak) / 32768.0);
    EXPECT_LE(peakDb, -3.0 + 0.05) << "peak " << peak;
    EXPECT_GE(peakDb, -3.5) << "normalisation should reach about -3 dBFS";
    const double rms = std::sqrt(sumSquares / double(samples));
    EXPECT_GT(rms, 300.0) << "sound is (nearly) silent";

    // No click: starts and ends at (nearly) zero.
    EXPECT_LE(std::abs(sampleAt(wav, 0)), 64);
    EXPECT_LE(std::abs(sampleAt(wav, samples - 1)), 64);
}

TEST_P(SynthesisTest, IsDeterministic)
{
    const QString name = QString::fromLatin1(GetParam().name);
    const QByteArray a = PageTurnSound::synthesizeWav(name);
    const QByteArray b = PageTurnSound::synthesizeWav(name);
    ASSERT_FALSE(a.isEmpty());
    EXPECT_EQ(a, b);
}

INSTANTIATE_TEST_SUITE_P(Variants, SynthesisTest,
                         ::testing::Values(Expectation{"soft", 0.38, 0.46},
                                           Expectation{"crisp", 0.28, 0.36},
                                           Expectation{"heavy", 0.50, 0.60}),
                         [](const ::testing::TestParamInfo<Expectation>& paramInfo) {
                             return std::string(paramInfo.param.name);
                         });

TEST(PageTurnSoundSynthesis, VariantsDiffer)
{
    const QByteArray soft = PageTurnSound::synthesizeWav(QStringLiteral("soft"));
    const QByteArray crisp = PageTurnSound::synthesizeWav(QStringLiteral("crisp"));
    const QByteArray heavy = PageTurnSound::synthesizeWav(QStringLiteral("heavy"));
    EXPECT_NE(soft, crisp);
    EXPECT_NE(soft, heavy);
    EXPECT_NE(crisp, heavy);
    EXPECT_LT(crisp.size(), soft.size());
    EXPECT_LT(soft.size(), heavy.size());
}

TEST(PageTurnSoundSynthesis, HonoursSampleRate)
{
    const QByteArray wav = PageTurnSound::synthesizeWav(QStringLiteral("soft"), 22050);
    ASSERT_GT(wav.size(), 44);
    EXPECT_EQ(u32(wav, 24), 22050u);
    EXPECT_EQ(u32(wav, 28), 44100u);
    const double seconds = double(u32(wav, 40) / 2) / 22050.0;
    EXPECT_NEAR(seconds, 0.42, 0.01);
}

TEST(PageTurnSoundSynthesis, RejectsUnknownNameAndBadRate)
{
    EXPECT_TRUE(PageTurnSound::synthesizeWav(QStringLiteral("trumpet")).isEmpty());
    EXPECT_TRUE(PageTurnSound::synthesizeWav(QString()).isEmpty());
    EXPECT_TRUE(PageTurnSound::synthesizeWav(QStringLiteral("soft"), 100).isEmpty());
    EXPECT_TRUE(PageTurnSound::synthesizeWav(QStringLiteral("soft"), 10'000'000).isEmpty());
}

TEST(PageTurnSoundObject, PropertiesValidateInput)
{
    PageTurnSound sound;
    EXPECT_EQ(sound.availableSounds(), (QStringList{"soft", "crisp", "heavy"}));
    EXPECT_FALSE(sound.enabled());

    int changes = 0;
    QObject::connect(&sound, &PageTurnSound::changed, [&changes] { ++changes; });

    sound.setSoundName(QStringLiteral("heavy"));
    EXPECT_EQ(sound.soundName(), QStringLiteral("heavy"));
    sound.setSoundName(QStringLiteral("bogus"));
    EXPECT_EQ(sound.soundName(), QStringLiteral("heavy"));

    sound.setVolume(2.0);
    EXPECT_DOUBLE_EQ(sound.volume(), 1.0);
    sound.setVolume(-1.0);
    EXPECT_DOUBLE_EQ(sound.volume(), 0.0);
    sound.setVolume(std::nan(""));
    EXPECT_DOUBLE_EQ(sound.volume(), 0.0);

    sound.setEnabled(true);
    EXPECT_TRUE(sound.enabled());
    EXPECT_EQ(changes, 4); // name, volume x2, enabled

    // Playing at volume 0 is a no-op and must not touch the audio backend.
    sound.play();
}

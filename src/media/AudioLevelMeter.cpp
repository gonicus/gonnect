#include "AudioLevelMeter.h"
#include "AudioLevel.h"
#include "AudioManager.h"

#include <QLoggingCategory>

Q_LOGGING_CATEGORY(lcAudioLevelMeter, "gonnect.media.AudioLevelMeter")

using namespace std::chrono_literals;

namespace {
constexpr qreal levelDecay = 0.7;
}

AudioLevelMeter::AudioLevelMeter(QObject *parent) : QObject(parent)
{
    m_readTimer.setInterval(50ms);
    m_readTimer.callOnTimeout(this, &AudioLevelMeter::readLevel);

    connect(&AudioManager::instance(), &AudioManager::captureDeviceIdChanged, this,
            &AudioLevelMeter::restart);
}

AudioLevelMeter::~AudioLevelMeter()
{
    stop();
}

void AudioLevelMeter::setActive(bool isActive)
{
    if (m_isActive == isActive) {
        return;
    }

    m_isActive = isActive;

    if (m_isActive) {
        start();
    } else {
        stop();
    }

    Q_EMIT isActiveChanged();
}

void AudioLevelMeter::start()
{
    const auto &audioManager = AudioManager::instance();
    const auto device = audioManager.captureDeviceForHash(audioManager.captureDeviceId());

    QAudioFormat format;
    format.setSampleRate(16000);
    format.setChannelConfig(QAudioFormat::ChannelConfigMono);
    format.setSampleFormat(QAudioFormat::Int16);

    if (!device.isFormatSupported(format)) {
        format = device.preferredFormat();
        format.setSampleFormat(QAudioFormat::Int16);
    }

    m_source = new QAudioSource(device, format, this);
    m_io = m_source->start();

    if (!m_io) {
        qCWarning(lcAudioLevelMeter)
                << "Unable to open" << device.description() << "-" << m_source->error();
        stop();
        return;
    }

    m_readTimer.start();

    qCInfo(lcAudioLevelMeter) << "Measuring" << device.description() << device.id() << "mode"
                              << device.mode() << "format" << m_source->format();
}

void AudioLevelMeter::stop()
{
    m_readTimer.stop();
    m_io = nullptr;

    if (m_source) {
        m_source->stop();
        delete m_source;
    }

    setLevel(0.0);
}

void AudioLevelMeter::restart()
{
    if (m_isActive) {
        stop();
        start();
    }
}

void AudioLevelMeter::readLevel()
{
    if (!m_io) {
        return;
    }

    const auto data = m_io->readAll();
    setLevel(std::max(AudioLevel::peakLevel(data), m_level * levelDecay));
}

void AudioLevelMeter::setLevel(qreal level)
{
    if (m_level != level) {
        m_level = level;
        Q_EMIT levelChanged();
    }
}

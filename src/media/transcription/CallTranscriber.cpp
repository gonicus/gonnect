#include <QtEndian>
#include <QLoggingCategory>
#include <pjmedia/port.h>
#include "AiPlugin.h"
#include "CallTranscriber.h"
#include "TranscriptionWorker.h"
#include "ITranscriber.h"

Q_LOGGING_CATEGORY(lcTranscriber, "gonnect.sip.transcriber")

namespace {

// By default assume 16 bit signed integer linear PCM with 16kHz sampling
// rate and 20ms frame time. These settings are identical to the
// implementation of the G.722 codec in pjsip, see
// https://docs.pjsip.org/en/latest/api/generated/pjmedia/group/group__PJMED__G722.html
constexpr unsigned SampleRate = ITranscriber::SampleRate;
constexpr unsigned FrameTimeUsec = 20000;

constexpr qsizetype ChunkSamples = SampleRate / 10;
constexpr qint64 MaxBacklogSamples = 60 * SampleRate;

QString formatTime(double seconds)
{
    const int total = static_cast<int>(seconds);
    return QStringLiteral("%1:%2")
            .arg(total / 60, 2, 10, QLatin1Char('0'))
            .arg(total % 60, 2, 10, QLatin1Char('0'));
}
} // namespace

CallTranscriber *CallTranscriber::create(QObject *parent)
{
    const auto *factory = AiPlugin::instance().capability<ITranscriberFactory>();
    if (!factory) {
        qCInfo(lcTranscriber) << "transcription is not available";
        return nullptr;
    }

    return new CallTranscriber(factory, parent);
}

CallTranscriber::CallTranscriber(const ITranscriberFactory *factory, QObject *parent)
    : QObject(parent), m_backlog(std::make_shared<std::atomic<qint64>>(0))
{
    m_pending.reserve(ChunkSamples);

    m_worker = new TranscriptionWorker(factory, m_backlog);
    m_worker->moveToThread(&m_thread);
    connect(&m_thread, &QThread::finished, m_worker, &QObject::deleteLater);

    connect(m_worker, &TranscriptionWorker::loaded, this,
            [this](bool ok, const QString &description, const QString &error, double seconds) {
                if (!ok) {
                    m_isModelUsable = false;
                    setActive(false, nullptr);
                    qCWarning(lcTranscriber)
                            << "transcription is not available - failed to load model:" << error;
                    return;
                }

                qCInfo(lcTranscriber) << "transcription model" << description << "loaded in"
                                      << seconds << "seconds";
            });

    connect(m_worker, &TranscriptionWorker::finalResult, this,
            [](const QString &text, double start, double) {
                qCInfo(lcTranscriber).noquote()
                        << QStringLiteral("[%1] %2").arg(formatTime(start), text);
            });

    connect(m_worker, &TranscriptionWorker::partialResult, this, [](const QString &text) {
        qCInfo(lcTranscriber).noquote() << QStringLiteral("[partial] %1").arg(text);
    });

    connect(m_worker, &TranscriptionWorker::ended, this,
            [](double audioSeconds, double realtimeFactor) {
                qCInfo(lcTranscriber) << "transcription ended after" << audioSeconds
                                      << "seconds, realtime factor" << realtimeFactor;
            });

    m_thread.setObjectName("transcription");
    m_thread.start(QThread::LowPriority);

    qCInfo(lcTranscriber) << "loading the transcription model";
    QMetaObject::invokeMethod(m_worker, &TranscriptionWorker::load);
}

CallTranscriber::~CallTranscriber()
{
    setActive(false, nullptr);

    m_thread.quit();
    m_thread.wait();
}

bool CallTranscriber::initialize()
{
    if (m_isPortCreated) {
        return true;
    }

    pj::MediaFormatAudio format;
    format.init(PJMEDIA_FORMAT_L16, SampleRate, 1, FrameTimeUsec, 16);

    try {
        createPort("transcription", format);
    } catch (const pj::Error &err) {
        qCCritical(lcTranscriber) << "failed to create transcriber port:"
                                  << QString::fromStdString(err.info());
        return false;
    }

    m_isPortCreated = true;
    return true;
}

void CallTranscriber::setActive(bool active, pj::AudioMedia *media)
{
    if (active && (!m_isModelUsable || !media)) {
        active = false;
    }

    if (active == m_isActive && (!active || media == m_media)) {
        return;
    }

    if (m_isActive) {
        try {
            m_media->stopTransmit(*this);
        } catch (pj::Error &err) {
            qCWarning(lcTranscriber)
                    << "failed to disconnect media:" << QString::fromStdString(err.info());
        }

        m_isActive = false;
        m_media = nullptr;
        QMetaObject::invokeMethod(m_worker, &TranscriptionWorker::end);
    }

    if (!active || !initialize()) {
        return;
    }

    m_discardPending = true;
    QMetaObject::invokeMethod(m_worker, &TranscriptionWorker::begin);

    try {
        media->startTransmit(*this);
    } catch (pj::Error &err) {
        qCCritical(lcTranscriber) << "failed to connect media:"
                                  << QString::fromStdString(err.info());
        QMetaObject::invokeMethod(m_worker, &TranscriptionWorker::end);
        return;
    }

    m_isActive = true;
    m_media = media;
    qCInfo(lcTranscriber) << "media transcription stated";
}

void CallTranscriber::onFrameRequested(pj::MediaFrame &frame)
{
    Q_UNUSED(frame)
}

void CallTranscriber::onFrameReceived(pj::MediaFrame &frame)
{
    if (m_discardPending.exchange(false)) {
        m_pending.clear();
    }

    if (frame.type != PJMEDIA_FRAME_TYPE_AUDIO) {
        return;
    }

    const auto *data = reinterpret_cast<const char *>(frame.buf.data());
    const qsizetype sampleCount =
            static_cast<qsizetype>(std::min<size_t>(frame.size, frame.buf.size()) / sizeof(qint16));

    for (auto i = 0; i < sampleCount; ++i) {
        const qint16 sample = qFromLittleEndian<qint16>(data + i * sizeof(qint16));
        m_pending.append(static_cast<float>(sample) / 32768.0f);
    }

    if (m_pending.size() < ChunkSamples) {
        return;
    }

    if (m_backlog->load() + m_pending.size() > MaxBacklogSamples) {
        if (m_droppedChunks++ % 50 == 0) {
            qCWarning(lcTranscriber) << "decoding is too slow, dropping audio";
            m_pending.clear();
            return;
        }
    }

    m_backlog->fetch_add(m_pending.size());
    QMetaObject::invokeMethod(m_worker, [worker = m_worker, chunk = std::move(m_pending)]() {
        worker->process(chunk);
    });

    m_pending = QList<float>();
    m_pending.reserve(ChunkSamples);
}

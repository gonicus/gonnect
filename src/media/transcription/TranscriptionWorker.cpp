#include <QElapsedTimer>
#include "ITranscriber.h"
#include "TranscriptionWorker.h"

TranscriptionWorker::TranscriptionWorker(const ITranscriberFactory *factory,
                                         std::shared_ptr<std::atomic<qint64>> backlog)
    : m_factory(factory), m_backlog(std::move(backlog))
{
}

void TranscriptionWorker::load()
{
    m_engine.reset();

    QElapsedTimer timer;
    timer.start();

    QString description;
    QString error;

    m_engine = m_factory->createTranscriber(
            [this](const QString &text, double start, double end) {
                Q_EMIT finalResult(text, start - m_sectionStart, end - m_sectionStart);
            },
            [this](const QString &text) { Q_EMIT partialResult(text); }, &description, &error);

    Q_EMIT loaded(m_engine != nullptr, description, error, timer.elapsed() / 1000.0);
}

void TranscriptionWorker::begin()
{
    m_sectionStart = m_fedSeconds;
    m_sectionDecodeSeconds = 0.0;
}

void TranscriptionWorker::process(const QList<float> &samples)
{
    m_backlog->fetch_sub(samples.size());

    if (!m_engine) {
        return;
    }

    QElapsedTimer timer;
    timer.start();

    m_engine->accept(samples.constData(), static_cast<int>(samples.size()));

    m_sectionDecodeSeconds += timer.elapsed() / 1000.0;
    m_fedSeconds += static_cast<double>(samples.size()) / ITranscriber::SampleRate;
}

void TranscriptionWorker::end()
{
    if (!m_engine) {
        return;
    }

    QElapsedTimer timer;
    timer.start();

    m_engine->flush();
    m_sectionDecodeSeconds += timer.elapsed() / 1000.0;

    const double audioSeconds = m_fedSeconds - m_sectionStart;
    Q_EMIT ended(audioSeconds, audioSeconds > 0.0 ? m_sectionDecodeSeconds / audioSeconds : 0.0);
}

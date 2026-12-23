#pragma once

#include <QObject>
#include <QList>
#include <QString>
#include <memory>
#include <atomic>
#include "ITranscriber.h"

// Transcription worker in it's own QThread, keeping the transcriber instance.
class TranscriptionWorker : public QObject
{
    Q_OBJECT

public:
    TranscriptionWorker(const ITranscriberFactory *factory,
                        std::shared_ptr<std::atomic<qint64>> backlog);
    ~TranscriptionWorker() override = default;

    void load();

    void begin();
    void process(const QList<float> &samples);
    void end();

Q_SIGNALS:
    void loaded(bool ok, const QString &description, const QString &error, double seconds);
    void finalResult(const QString &test, double start, double end);
    void partialResult(const QString &test);
    void ended(double duration, double realtimeFactor);

private:
    const ITranscriberFactory *m_factory = nullptr;
    std::unique_ptr<ITranscriber> m_engine;
    std::shared_ptr<std::atomic<qint64>> m_backlog;

    double m_fedSeconds = 0.0;
    double m_sectionStart = 0.0;
    double m_sectionDecodeSeconds = 0.0;
};

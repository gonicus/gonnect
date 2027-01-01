#pragma once
#include <QObject>
#include <QThread>
#include <QList>
#include <memory>
#include <atomic>
#include <pjsua2.hpp>

class ITranscriberFactory;
class TranscriptionWorker;

class CallTranscriber : public QObject, public pj::AudioMediaPort
{
    Q_OBJECT
    Q_DISABLE_COPY(CallTranscriber)

public:
    static CallTranscriber *create(QObject *parent = nullptr);

    void setActive(bool active, pj::AudioMedia *media);
    bool isActive() const { return m_isActive; }

    void onFrameRequested(pj::MediaFrame &frame) override;
    void onFrameReceived(pj::MediaFrame &frame) override;

    ~CallTranscriber() override;

private:
    CallTranscriber(const ITranscriberFactory *factory, QObject *parent);

    bool initialize();

    QThread m_thread;
    TranscriptionWorker *m_worker = nullptr;
    std::shared_ptr<std::atomic<qint64>> m_backlog;

    pj::AudioMedia *m_media = nullptr;
    bool m_isPortCreated = false;
    bool m_isModelUsable = true;
    bool m_isActive = false;

    // Media thread members
    QList<float> m_pending;
    std::atomic<bool> m_discardPending = false;
    quint64 m_droppedChunks = 0;
};

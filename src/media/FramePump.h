#pragma once

#include <QObject>
#include <QMutex>
#include <QPointer>
#include <QVideoFrame>
#include <QVideoSink>

// Make sure only the latest frame is kept. Sinks from GUI thread only.
class FramePump : public QObject
{
    Q_OBJECT

public:
    explicit FramePump(QObject *parent = nullptr);

    /// Replaces all sinks
    void setSink(QVideoSink *sink);
    void addSink(QVideoSink *sink);
    void removeSink(QVideoSink *sink);

    /// Callable from any thread
    void push(QVideoFrame frame);

    /// Drop pending frames and empty sink
    /// Must be called from sink's thread
    void clear();

    quint64 droppedFrames() const;

private:
    void deliver();

    QList<QPointer<QVideoSink>> m_sinks;
    mutable QMutex m_mutex;
    QVideoFrame m_pending;
    bool m_deliveryScheduled = false;
    quint64 m_dropped = 0;
};

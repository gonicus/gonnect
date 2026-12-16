#pragma once

#include <QObject>
#include <QMutex>
#include <QPointer>
#include <QVideoFrame>
#include <QVideoSink>

// Make sure only the latest frame is kept.
class FramePump : public QObject
{
    Q_OBJECT

public:
    explicit FramePump(QObject *parent = nullptr);

    void setSink(QVideoSink *sink);
    QVideoSink *sink() const { return m_sink; }

    /// Callable from any thread
    void push(QVideoFrame frame);

    /// Drop pending frames and empty sink
    /// Must be called from sink's thread
    void clear();

    quint64 droppedFrames() const;

private:
    void deliver();

    QPointer<QVideoSink> m_sink;
    mutable QMutex m_mutex;
    QVideoFrame m_pending;
    bool m_deliveryScheduled = false;
    quint64 m_dropped = 0;
};

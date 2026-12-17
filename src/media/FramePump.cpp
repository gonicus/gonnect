#include "FramePump.h"

#include <QVideoSink>

FramePump::FramePump(QObject *parent) : QObject{ parent } { }

void FramePump::setSink(QVideoSink *sink)
{
    m_sinks.clear();
    addSink(sink);
}

void FramePump::addSink(QVideoSink *sink)
{
    if (sink && !m_sinks.contains(sink)) {
        m_sinks.append(sink);
    }
}

void FramePump::removeSink(QVideoSink *sink)
{
    m_sinks.removeIf([sink](const QPointer<QVideoSink> &existing) {
        return existing.isNull() || existing == sink;
    });
}

void FramePump::push(QVideoFrame frame)
{
    {
        QMutexLocker locker(&m_mutex);

        if (m_pending.isValid()) {
            ++m_dropped;
        }

        m_pending = std::move(frame);

        if (m_deliveryScheduled) {
            return;
        }
        m_deliveryScheduled = true;
    }

    QMetaObject::invokeMethod(this, &FramePump::deliver, Qt::QueuedConnection);
}

void FramePump::clear()
{
    {
        QMutexLocker locker(&m_mutex);
        m_pending = QVideoFrame();
    }

    for (const auto &sink : std::as_const(m_sinks)) {
        if (sink) {
            sink->setVideoFrame(QVideoFrame());
        }
    }
}

quint64 FramePump::droppedFrames() const
{
    QMutexLocker locker(&m_mutex);
    return m_dropped;
}

void FramePump::deliver()
{
    QVideoFrame frame;
    {
        QMutexLocker locker(&m_mutex);
        frame = std::exchange(m_pending, QVideoFrame());
        m_deliveryScheduled = false;
    }

    for (const auto &sink : std::as_const(m_sinks)) {
        if (sink) {
            sink->setVideoFrame(frame);
        }
    }
}

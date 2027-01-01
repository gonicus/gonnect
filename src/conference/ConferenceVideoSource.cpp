#include "ConferenceVideoSource.h"

#include <algorithm>

ConferenceVideoSource::ConferenceVideoSource(const QString &id, const QString &userId, Type type,
                                             QObject *parent)
    : QObject{ parent },
      m_id{ id },
      m_userId{ userId },
      m_type{ type },
      m_framePump{ new FramePump, [](FramePump *pump) { pump->deleteLater(); } }
{
}

ConferenceVideoSource::~ConferenceVideoSource()
{
    m_framePump->setSink(nullptr);
}

void ConferenceVideoSource::setIsMuted(bool value)
{
    if (m_isMuted != value) {
        m_isMuted = value;
        Q_EMIT isMutedChanged();
    }
}

void ConferenceVideoSource::setRequestedHeight(const QObject *output, int height)
{
    if (height > 0) {
        m_outputHeights.insert(output, height);
    } else {
        m_outputHeights.remove(output);
    }

    const auto heights = m_outputHeights.values();
    const int maxHeight = heights.isEmpty() ? 0 : *std::ranges::max_element(heights);

    if (m_requestedHeight != maxHeight) {
        m_requestedHeight = maxHeight;
        Q_EMIT requestedHeightChanged();
    }
}

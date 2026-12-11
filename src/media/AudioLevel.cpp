#include "AudioLevel.h"

#include <QAudio>
#include <QtEndian>
#include <algorithm>
#include <limits>

qreal AudioLevel::peakLevel(QByteArrayView data)
{
    static constexpr qreal positiveRange = std::numeric_limits<qint16>::max();
    static constexpr qsizetype sampleSize = static_cast<qsizetype>(sizeof(qint16));

    qreal peak = 0.0;
    const qsizetype sampleCount = data.size() / sampleSize;

    for (qsizetype i = 0; i < sampleCount; ++i) {
        const qint16 sample = qFromLittleEndian<qint16>(data.data() + i * sampleSize);
        peak = std::max(peak, std::abs(static_cast<qreal>(sample)) / positiveRange);
    }

    return QtAudio::convertVolume(peak, QtAudio::LinearVolumeScale,
                                  QtAudio::LogarithmicVolumeScale);
}

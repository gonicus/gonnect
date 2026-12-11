#pragma once

#include <QByteArrayView>

namespace AudioLevel {

/// Peak of 16 bit PCM samples between 0 and 1 (log scale)
qreal peakLevel(QByteArrayView data);
} // namespace AudioLevel

#include "SentryEnvelope.h"

#include <QJsonDocument>

using namespace Qt::StringLiterals;

std::optional<SentryEnvelope> SentryEnvelope::fromData(const QByteArray &data)
{
    const qsizetype headerEnd = data.indexOf('\n');
    if (headerEnd < 0) {
        return std::nullopt;
    }

    SentryEnvelope envelope;
    envelope.m_header = data.first(headerEnd);

    qsizetype position = headerEnd + 1;
    while (position < data.size()) {
        const qsizetype itemHeaderEnd = data.indexOf('\n', position);
        if (itemHeaderEnd < 0) {
            return std::nullopt;
        }

        Item item;
        item.header =
                QJsonDocument::fromJson(data.sliced(position, itemHeaderEnd - position)).object();
        position = itemHeaderEnd + 1;

        qsizetype length = 0;
        if (item.header.contains("length"_L1)) {
            length = item.header.value("length"_L1).toInteger();
        } else {
            const qsizetype payloadEnd = data.indexOf('\n', position);
            length = (payloadEnd < 0 ? data.size() : payloadEnd) - position;
        }

        if (length < 0 || position + length > data.size()) {
            return std::nullopt;
        }

        item.payload = data.sliced(position, length);
        position += length;

        while (position < data.size() && data.at(position) == '\n') {
            ++position;
        }

        envelope.m_items.append(item);
    }

    return envelope;
}

QByteArray SentryEnvelope::toData() const
{
    QByteArray data = m_header + '\n';

    for (const auto &item : std::as_const(m_items)) {
        QJsonObject header = item.header;
        header.insert("length"_L1, item.payload.size());
        data += QJsonDocument(header).toJson(QJsonDocument::Compact) + '\n' + item.payload + '\n';
    }

    return data;
}

bool SentryEnvelope::isCrashReport() const
{
    return std::ranges::any_of(m_items, isEventItem)
            && std::ranges::any_of(m_items, isMinidumpItem);
}

QJsonObject SentryEnvelope::event() const
{
    for (const auto &item : std::as_const(m_items)) {
        if (isEventItem(item)) {
            return QJsonDocument::fromJson(item.payload).object();
        }
    }
    return {};
}

void SentryEnvelope::setEvent(const QJsonObject &event)
{
    for (auto &item : m_items) {
        if (isEventItem(item)) {
            item.payload = QJsonDocument(event).toJson(QJsonDocument::Compact);
        }
    }
}

qint64 SentryEnvelope::minidumpSize() const
{
    for (const auto &item : std::as_const(m_items)) {
        if (isMinidumpItem(item)) {
            return item.payload.size();
        }
    }

    return 0;
}

void SentryEnvelope::removeMinidump()
{
    m_items.removeIf(isMinidumpItem);
}

bool SentryEnvelope::isEventItem(const Item &item)
{
    return item.header.value("type"_L1).toString() == "event"_L1;
}

bool SentryEnvelope::isMinidumpItem(const Item &item)
{
    return item.header.value("attachment_type"_L1).toString() == "event.minidump"_L1;
}

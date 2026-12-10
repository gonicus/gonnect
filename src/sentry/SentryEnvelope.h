#pragma once

#include <QByteArray>
#include <QJsonObject>
#include <QList>

#include <optional>

/// Reader/writer for Sentry envelopes
/// see https://develop.sentry.dev/sdk/data-model/envelopes/
class SentryEnvelope
{
public:
    static std::optional<SentryEnvelope> fromData(const QByteArray &data);

    QByteArray toData() const;

    bool isCrashReport() const;

    QJsonObject event() const;
    void setEvent(const QJsonObject &event);

private:
    struct Item
    {
        QJsonObject header;
        QByteArray payload;
    };

    static bool isEventItem(const Item &item);

    QByteArray m_header;
    QList<Item> m_items;
};

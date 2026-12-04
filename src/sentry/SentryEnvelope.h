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

    qint64 minidumpSize() const;
    void removeMinidump();

private:
    struct Item
    {
        QJsonObject header;
        QByteArray payload;
    };

    static bool isEventItem(const Item &item);
    static bool isMinidumpItem(const Item &item);

    QByteArray m_header;
    QList<Item> m_items;
};

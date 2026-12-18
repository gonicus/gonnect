#pragma once

#include <QAbstractListModel>
#include <QObject>
#include <QQmlEngine>
#include <QSet>

struct NumberStat;
class Contact;

class HistoryModel : public QAbstractListModel
{
    Q_OBJECT
    QML_ELEMENT

    Q_PROPERTY(int limit MEMBER m_limit NOTIFY limitChanged FINAL)

public:
    enum class Roles {
        Id = Qt::UserRole + 1,
        ContactId,
        Day,
        Time,
        Account,
        ContactName,
        Company,
        Location,
        HasAvatar,
        AvatarPath,
        RemoteUrl,
        RemotePhoneNumber,
        DurationSeconds,
        WasEstablished,
        IsMissed,
        IsAnonymous,
        IsFavorite,
        IsBlocked,
        Type,
        HasBuddyState,
        Hops
    };

    explicit HistoryModel(QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    Q_INVOKABLE void removeEntry(qint64 id);

private Q_SLOTS:
    void handleFavoriteToggle(const NumberStat *item);
    void resetModel();

private:
    int m_limit = -1;
    QSet<Contact *> m_avatarTrackedContacts;

Q_SIGNALS:
    void limitChanged();
};

#pragma once

#include "UsersModel.h"

#include <QPointer>
#include <QQmlEngine>

/// Like UsersModel but with additional rows for remote screen share
class ConferenceTileModel : public UsersModel
{
    Q_OBJECT
    QML_ELEMENT

    Q_PROPERTY(bool isScreenShareIncluded MEMBER m_isScreenShareIncluded NOTIFY
                       isScreenShareIncludedChanged FINAL)

public:
    enum class TileRoles { IsScreenShare = static_cast<int>(UsersModel::Roles::LastRole) + 1 };

    explicit ConferenceTileModel(QObject *parent = nullptr);

    QHash<int, QByteArray> roleNames() const override;
    int rowCount(const QModelIndex &parent) const override;
    QVariant data(const QModelIndex &index, int role) const override;

Q_SIGNALS:
    void isScreenShareIncludedChanged();

private:
    QList<QPointer<ConferenceVideoSource>> includedScreenShares() const;
    void updateScreenShares();
    void connectVideoModel();

    QList<QPointer<ConferenceVideoSource>> m_screenShares;
    QObject *m_videoModelContext = nullptr;
    bool m_isScreenShareIncluded = false;
};

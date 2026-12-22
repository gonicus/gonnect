#pragma once
#include <QString>
#include <QtPlugin>
#include <QUrl>
#include <QList>
#include <QHash>

// Root interface for the AI plugin. The plugin object additionally implements
// the capability interface it supports (transcription, segmenter, semantic search)

#define IAiPlugin_iid "de.gonicus.gonnect.IAiPlugin/1"

struct ModelEntry
{
    QString id;
    QString displayName;
    QString license;

    QUrl url;
    bool archive = false;
    qint64 downloadSize = 0;
    QString sha256;

    QString installedPath;
};

class IAiPlugin
{
public:
    virtual ~IAiPlugin() = default;

    virtual QString version() const = 0;

    virtual QString modelPath() const = 0;
    virtual QHash<QString, QList<ModelEntry>> requiredModels() const = 0;
};

Q_DECLARE_INTERFACE(IAiPlugin, IAiPlugin_iid)

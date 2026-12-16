#pragma once
#include <QString>
#include <QtPlugin>

// Root interface for the AI plugin. The plugin object additionally implements
// the capability interface it supports (transcription, segmenter, semantic search)

#define IAiPlugin_iid "de.gonicus.gonnect.IAiPlugin/1"

class IAiPlugin
{
public:
    virtual  ~IAiPlugin() = default;

    virtual QString version() const = 0;
};

Q_DECLARE_INTERFACE(IAiPlugin, IAiPlugin_iid)

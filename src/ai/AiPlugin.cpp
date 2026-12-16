#include <QLoggingCategory>
#include <QDir>
#include "AiPlugin.h"
#include "IAiPlugin.h"
#include "PluginManager.h"

Q_LOGGING_CATEGORY(lcAiPlugin, "gonnect.app.plugin.ai")

AiPlugin::AiPlugin(QObject *parent) : QObject(parent) { }

bool AiPlugin::isAvailable()
{
    return pluginObject() != nullptr;
}

QObject *AiPlugin::pluginObject()
{
    if (!m_isLoaded) {
        load();
    }

    return m_plugin;
}

void AiPlugin::load()
{
    m_isLoaded = true;

    QString path = qEnvironmentVariable("GONNECT_AI_PLUGIN");
    if (path.isEmpty()) {
        if (const auto *info = PluginManager::instance().pluginByType("ai")) {
            path = info->libPath;
        }
    }

    if (path.isEmpty()) {
        qCInfo(lcAiPlugin) << "AI plugin not found";
        return;
    }

    path = QDir(path).filePath("gonnect-ai");

    m_loader = new QPluginLoader(path, this);
    QObject *plugin = m_loader->instance();
    if (!plugin) {
        qCInfo(lcAiPlugin) << "failed to load AI plugin:" << m_loader->errorString();
        return;
    }

    const auto *root = qobject_cast<IAiPlugin *>(plugin);
    if (!root) {
        qCWarning(lcAiPlugin) << m_loader->fileName() << "does not implement" << IAiPlugin_iid << "- ignoring";
        return;
    }

    m_plugin = plugin;
    qCInfo(lcAiPlugin).noquote().nospace() << "loaded AI plugin " << m_loader->fileName() << ", version " << root->version();
}

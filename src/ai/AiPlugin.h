#pragma once

#include <QObject>
#include <QPluginLoader>

class AiPlugin : public QObject
{
    Q_OBJECT
    Q_DISABLE_COPY(AiPlugin)

public:
    Q_REQUIRED_RESULT static AiPlugin &instance()
    {
        static AiPlugin *_instance = nullptr;

        if (_instance == nullptr) {
            _instance = new AiPlugin();
        }

        return *_instance;
    }

    bool isAvailable();

    template <typename T>
    T *capability()
    {
        return qobject_cast<T *>(pluginObject());
    }

private:
    explicit AiPlugin(QObject *parent = nullptr);

    QObject *pluginObject();
    void load();

    bool m_isLoaded = false;
    QPluginLoader *m_loader = nullptr;
    QPointer<QObject> m_plugin;
};

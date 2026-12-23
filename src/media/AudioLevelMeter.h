#pragma once

#include <QAudioSource>
#include <QObject>
#include <QPointer>
#include <QQmlEngine>
#include <QTimer>

/// Measures input level of selected capture device
class AudioLevelMeter : public QObject
{
    Q_OBJECT
    QML_ELEMENT

    Q_PROPERTY(bool isActive READ isActive WRITE setActive NOTIFY isActiveChanged FINAL)
    Q_PROPERTY(qreal level READ level NOTIFY levelChanged FINAL)

public:
    explicit AudioLevelMeter(QObject *parent = nullptr);
    ~AudioLevelMeter() override;

    bool isActive() const { return m_isActive; }
    void setActive(bool isActive);

    qreal level() const { return m_level; }

Q_SIGNALS:
    void isActiveChanged();
    void levelChanged();

private Q_SLOTS:
    void readLevel();
    void restart();

private:
    void start();
    void stop();
    void setLevel(qreal level);

    bool m_isActive = false;
    qreal m_level = 0.0;

    QPointer<QAudioSource> m_source;
    QPointer<QIODevice> m_io;
    QTimer m_readTimer;
};

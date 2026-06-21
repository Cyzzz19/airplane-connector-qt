#pragma once

#include <QObject>
#include <QVariantList>
#include <QVariantMap>
#include <QStringList>

class RestreamGuiBackend : public QObject
{
    Q_OBJECT

    Q_PROPERTY(QVariantList channelModel READ channelModel NOTIFY channelModelChanged)
    Q_PROPERTY(QStringList protocolNames READ protocolNames CONSTANT)
    Q_PROPERTY(QStringList modeNames READ modeNames CONSTANT)

public:
    explicit RestreamGuiBackend(QObject* parent = nullptr);

    QVariantList channelModel() const;
    QStringList protocolNames() const;
    QStringList modeNames() const;

    Q_INVOKABLE QString addChannel();
    Q_INVOKABLE void removeChannel(const QString& channelId);
    Q_INVOKABLE void updateChannel(const QVariantMap& cfg);
    Q_INVOKABLE QVariantMap getChannel(const QString& channelId);

    Q_INVOKABLE void startChannel(const QString& channelId);
    Q_INVOKABLE void stopChannel(const QString& channelId);
    Q_INVOKABLE void stopAll();

    Q_INVOKABLE void refreshChannelModel();

signals:
    void channelModelChanged();
    void channelStatusChanged(const QString& channelId, const QString& status);
    void errorOccurred(const QString& message);

private slots:
    void onManagerChannelStatusChanged(const QString& channelId, const QString& status);
};

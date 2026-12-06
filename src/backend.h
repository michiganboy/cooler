#pragma once

#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QObject>
#include <QVariantList>

class Backend : public QObject {
    Q_OBJECT
    Q_PROPERTY(double cpu READ cpu NOTIFY changed)
    Q_PROPERTY(QVariantList channels READ channels NOTIFY changed)
    Q_PROPERTY(QString status READ status NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)

public:
    explicit Backend(QObject *parent = nullptr);
    double cpu() const { return m_cpu; }
    QVariantList channels() const { return m_channels; }
    QString status() const { return m_status; }
    bool busy() const { return m_busy; }
    static double readCpu(const QString &root);
    Q_INVOKABLE void refresh();
    Q_INVOKABLE void preset(int channel, int preset);
    Q_INVOKABLE void solidColor(int channel, const QString &hex);
    Q_INVOKABLE void lighting(int channel, int effect);
    Q_INVOKABLE void display(int channel, int mode);
    Q_INVOKABLE void dashboard(const QString &page);
    Q_INVOKABLE void deviceDashboard(int channel);

signals:
    void changed();

private:
    void apply(int channel, const QString &path, QJsonObject values, bool selectStatic = false);
    void finishChange(bool success);
    void loadChannels(const QJsonObject &devices);
    QNetworkAccessManager m_network;
    QVariantList m_channels;
    double m_cpu = -1;
    QString m_status;
    bool m_busy = false;
};

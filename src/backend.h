#pragma once

#include "portalfilepicker.h"

#include <QEventLoopLocker>
#include <QJsonObject>
#include <functional>
#include <memory>
#include <QNetworkAccessManager>
#include <QObject>
#include <QVariantList>

class Backend : public QObject {
    Q_OBJECT
    Q_PROPERTY(double cpu READ cpu NOTIFY changed)
    Q_PROPERTY(QVariantList channels READ channels NOTIFY changed)
    Q_PROPERTY(QString status READ status NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(QVariantList fanCurve READ fanCurve NOTIFY fanCurveChanged)
    Q_PROPERTY(int fanCurveSensor READ fanCurveSensor NOTIFY fanCurveChanged)

public:
    explicit Backend(QObject *parent = nullptr);
    explicit Backend(const QUrl &engineUrl, QObject *parent = nullptr);
    double cpu() const { return m_cpu; }
    QVariantList channels() const { return m_channels; }
    QString status() const { return m_status; }
    bool busy() const { return m_busy; }
    QVariantList fanCurve() const { return m_fanCurve; }
    int fanCurveSensor() const { return m_fanCurveSensor; }
    static double readCpu(const QString &root);
    Q_INVOKABLE void refresh();
    Q_INVOKABLE void preset(const QString &target, int preset);
    Q_INVOKABLE void loadFanCurve(const QString &profile);
    Q_INVOKABLE QStringList lightingEffects(const QString &target) const;
    Q_INVOKABLE void lighting(const QString &target, const QString &effect, const QString &hex);
    Q_INVOKABLE void display(int channel, int mode);
    Q_INVOKABLE void fanSettings(const QString &target, bool fixed, int low, int medium, int high);
    Q_INVOKABLE void chooseLcdImage(int channel);

signals:
    void changed();
    void fanCurveChanged();

private:
    void apply(int channel, const QString &path, QJsonObject values);
    QList<QVariantMap> lightingTargets(const QString &target) const;
    void applyLighting(QList<QJsonObject> pending, int completed, int failed);
    QList<QJsonObject> fanProfileRequests(const QString &target) const;
    void applyFanProfile(const QString &profile, QList<QJsonObject> pending, int completed = 0, int failed = 0);
    void finishChange(bool success, bool partial = false);
    void startChange();
    void sendJson(const QString &path, const QJsonObject &body,
                  std::function<void(bool)> done, const QByteArray &verb = "POST");
    void uploadLcdImage(const QUrl &url);
    PortalFilePicker m_picker;
    QVariantMap m_imageTarget;
    std::unique_ptr<QEventLoopLocker> m_change;
    void loadChannels(const QJsonObject &devices);
    const QUrl m_engineUrl;
    QNetworkAccessManager m_network;
    QVariantList m_channels;
    QVariantList m_fanCurve;
    int m_fanCurveSensor = -1;
    QNetworkReply *m_curveReply = nullptr;
    double m_cpu = -1;
    QString m_status;
    bool m_busy = false;
};

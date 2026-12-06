#include "backend.h"

#include <QColor>
#include <QDesktopServices>
#include <QDir>
#include <QEventLoopLocker>
#include <QFile>
#include <QJsonDocument>
#include <QNetworkProxy>
#include <QNetworkReply>
#include <QRegularExpression>

namespace {
const QString origin = QStringLiteral("http://127.0.0.1:27003");

QByteArray read(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.read(64).trimmed() : QByteArray();
}

QNetworkRequest request(const QString &path) {
    QNetworkRequest result(QUrl(origin + path));
    result.setTransferTimeout(2000);
    result.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    result.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
    return result;
}

QJsonObject response(QNetworkReply *reply) {
    auto result = QJsonDocument::fromJson(reply->readAll()).object();
    reply->deleteLater();
    return result;
}

void bound(QNetworkReply *reply) {
    QObject::connect(reply, &QNetworkReply::readyRead, reply, [reply] {
        if (reply->bytesAvailable() > 1024 * 1024)
            reply->abort();
    });
}
}

Backend::Backend(QObject *parent) : QObject(parent), m_status("checking") {
    m_network.setProxy(QNetworkProxy::NoProxy);
}

double Backend::readCpu(const QString &root) {
    const QDir directory(root);
    for (const auto &hwmon : directory.entryList({"hwmon*"}, QDir::Dirs)) {
        const QString path = directory.filePath(hwmon) + "/";
        const auto driver = read(path + "name");
        if (driver != "k10temp" && driver != "coretemp")
            continue;

        double fallback = -1;
        for (const auto &input : QDir(path).entryList({"temp*_input"}, QDir::Files)) {
            bool valid = false;
            const double current = read(path + input).toInt(&valid) / 1000.0;
            if (!valid || current < 0 || current > 150)
                continue;
            const auto label = read(path + input.chopped(5) + "label");
            if (label == "Tctl" || label.startsWith("Package id"))
                return current;
            fallback = qMax(fallback, current);
        }
        if (fallback >= 0)
            return fallback;
    }
    return -1;
}

void Backend::refresh() {
    if (m_busy)
        return;
    m_cpu = readCpu("/sys/class/hwmon");
    m_busy = true;
    emit changed();
    auto *reply = m_network.get(request("/api/devices/"));
    bound(reply);
    connect(reply, &QNetworkReply::finished, this, [this, reply] {
        const bool success = reply->error() == QNetworkReply::NoError;
        const auto devices = response(reply).value("devices").toObject();
        loadChannels(success ? devices : QJsonObject());
        if (!success)
            m_status = "offline";
        else if (m_channels.isEmpty())
            m_status = "empty";
        else if (m_status != "applied" && m_status != "failed")
            m_status.clear();
        m_busy = false;
        emit changed();
    });
}

void Backend::loadChannels(const QJsonObject &devices) {
    QVariantList channels;
    static const QRegularExpression serialPattern("^[a-zA-Z0-9]{1,64}$");
    int hubNumber = 0;
    for (auto hub = devices.begin(); hub != devices.end(); ++hub) {
        const auto device = hub.value().toObject();
        if (device.value("Product").toString() != "iCUE LINK System Hub"
            || !serialPattern.match(hub.key()).hasMatch())
            continue;
        ++hubNumber;
        const auto entries = device.value("GetDevice").toObject().value("devices").toObject();
        for (const auto &entry : entries) {
            const auto item = entry.toObject();
            const int id = item.value("channelId").toInt(-1);
            const bool lcd = !item.value("LCDSerial").toString().isEmpty();
            const bool fan = item.value("HasSpeed").toBool() && !item.value("AIO").toBool()
                && item.value("description").toString() == "Fan";
            const bool rgb = !item.value("rgb").toString().isEmpty();
            if (id < 0 || (!lcd && !fan && !rgb))
                continue;
            const auto label = item.value("label").toString().left(60);
            const auto override = device.value("GetDevice").toObject().value("DeviceProfile")
                .toObject().value("RGBOverride").toObject().value(QString::number(id))
                .toObject().value("0").toObject();
            const auto startColor = override.value("RGBStartColor").toObject();
            const QColor color(startColor.value("red").toInt(), startColor.value("green").toInt(),
                               startColor.value("blue").toInt());
            channels.append(QVariantMap{
                {"color", override.value("Enabled").toBool() && color.isValid() ? color.name() : QString("#ffffff")},
                {"device", hub.key()}, {"hub", hubNumber}, {"id", id}, {"fan", fan},
                {"rgb", rgb}, {"effect", item.value("rgb").toString().left(40)}, {"lcd", lcd}, {"rpm", item.value("rpm").toInt()},
                {"temperature", item.value("HasTemps").toBool() ? item.value("temperature").toDouble(-1) : -1},
                {"profile", item.value("profile").toString().left(40)},
                {"name", label.isEmpty() || label == "Set Label" ? item.value("name").toString().left(60) : label}
            });
        }
    }
    m_channels = channels;
}

void Backend::apply(int channel, const QString &path, QJsonObject values, bool selectStatic) {
    if (m_busy || channel < 0 || channel >= m_channels.size())
        return;
    const auto target = m_channels.at(channel).toMap();
    values.insert("deviceId", target.value("device").toString());
    values.insert("channelId", target.value("id").toInt());
    m_busy = true;
    m_status = "applying";
    emit changed();
    auto *reply = m_network.post(request(path), QJsonDocument(values).toJson(QJsonDocument::Compact));
    auto *locker = new QEventLoopLocker;
    connect(reply, &QObject::destroyed, this, [locker] { delete locker; });
    bound(reply);
    connect(reply, &QNetworkReply::finished, this, [this, reply, selectStatic, values] {
        const bool ok = reply->error() == QNetworkReply::NoError;
        const bool applied = response(reply).value("status").toInt() == 1 && ok;
        if (!applied || !selectStatic) {
            finishChange(applied);
            return;
        }

        const QJsonObject profile{{"deviceId", values.value("deviceId")},
                                  {"channelId", values.value("channelId")}, {"profile", "static"}};
        auto *effect = m_network.post(request("/api/color"), QJsonDocument(profile).toJson(QJsonDocument::Compact));
        auto *effectLocker = new QEventLoopLocker;
        connect(effect, &QObject::destroyed, this, [effectLocker] { delete effectLocker; });
        bound(effect);
        connect(effect, &QNetworkReply::finished, this, [this, effect] {
            const bool ok = effect->error() == QNetworkReply::NoError;
            finishChange(response(effect).value("status").toInt() == 1 && ok);
        });
    });
}

void Backend::finishChange(bool success) {
    m_status = success ? "applied" : "failed";
    m_busy = false;
    refresh();
}

void Backend::solidColor(int channel, const QString &hex) {
    static const QRegularExpression pattern("^#[0-9a-fA-F]{6}$");
    const auto target = m_channels.value(channel).toMap();
    if (!target.value("rgb").toBool() || !pattern.match(hex).hasMatch())
        return;

    const QColor color = QColor::fromString(hex);
    const QJsonObject rgb{{"red", color.red()}, {"green", color.green()}, {"blue", color.blue()}};
    apply(channel, "/api/color/setOverride",
          {{"subDeviceId", 0}, {"enabled", true}, {"startColor", rgb}, {"middleColor", rgb},
           {"endColor", rgb}, {"speed", 1}}, target.value("effect").toString() != "static");
}

void Backend::preset(int channel, int presetIndex) {
    static const QStringList profiles{"Quiet", "Normal", "Performance"};
    if (presetIndex >= 0 && presetIndex < profiles.size()
        && m_channels.value(channel).toMap().value("fan").toBool())
        apply(channel, "/api/speed", {{"profile", profiles.at(presetIndex)}});
}

void Backend::lighting(int channel, int effect) {
    static const QStringList profiles{"off", "static", "rainbow"};
    if (effect >= 0 && effect < profiles.size()
        && m_channels.value(channel).toMap().value("rgb").toBool())
        apply(channel, "/api/color", {{"profile", profiles.at(effect)}});
}

void Backend::display(int channel, int mode) {
    if ((mode == 0 || mode == 2 || mode == 3 || mode == 4 || mode == 9)
        && m_channels.value(channel).toMap().value("lcd").toBool())
        apply(channel, "/api/lcd", {{"mode", mode}});
}

void Backend::dashboard(const QString &page) {
    if (page == "/temperatureGraphs")
        QDesktopServices::openUrl(QUrl(origin + page));
}

void Backend::deviceDashboard(int channel) {
    const auto target = m_channels.value(channel).toMap();
    if (target.value("lcd").toBool())
        QDesktopServices::openUrl(QUrl(origin + "/device/" + target.value("device").toString()));
}

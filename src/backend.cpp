#include "backend.h"

#include <QColor>
#include <QFileInfo>
#include <QHttpMultiPart>
#include <QJsonArray>
#include <QUuid>
#include <QDir>
#include <QEventLoopLocker>
#include <QFile>
#include <QJsonDocument>
#include <QNetworkProxy>
#include <QNetworkReply>
#include <QRegularExpression>
#include <algorithm>
#include <utility>

namespace {
QString profileColor(const QJsonObject &color) {
    const int red = color.value("red").toInt(-1);
    const int green = color.value("green").toInt(-1);
    const int blue = color.value("blue").toInt(-1);
    if (red < 0 || red > 255 || green < 0 || green > 255 || blue < 0 || blue > 255)
        return {};
    return QColor(red, green, blue).name();
}

QByteArray read(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.read(64).trimmed() : QByteArray();
}

QNetworkRequest request(const QUrl &engineUrl, const QString &path) {
    QUrl url(engineUrl);
    url.setPath(path);
    QNetworkRequest result(url);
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

Backend::Backend(QObject *parent) : Backend(QUrl(QStringLiteral("http://127.0.0.1:27003")), parent) {}

Backend::Backend(const QUrl &engineUrl, QObject *parent)
    : QObject(parent), m_engineUrl(engineUrl), m_status("checking") {
    m_network.setProxy(QNetworkProxy::NoProxy);
    connect(&m_picker, &PortalFilePicker::openSelected, this, &Backend::uploadLcdImage);
    connect(&m_picker, &PortalFilePicker::failed, this, [this] {
        m_status = "picker";
        emit changed();
    });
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
    auto *reply = m_network.get(request(m_engineUrl, "/api/devices/"));
    bound(reply);
    connect(reply, &QNetworkReply::finished, this, [this, reply] {
        const bool success = reply->error() == QNetworkReply::NoError;
        const auto devices = response(reply).value("devices").toObject();
        loadChannels(success ? devices : QJsonObject());
        if (!success)
            m_status = "offline";
        else if (m_channels.isEmpty())
            m_status = "empty";
        else if (m_status != "applied" && m_status != "failed" && m_status != "partial")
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
        const auto hubData = device.value("GetDevice").toObject();
        const auto entries = hubData.value("devices").toObject();
        const auto profiles = hubData.value("Rgb").toObject().value("profiles").toObject();
        const bool hasPump = std::any_of(entries.begin(), entries.end(), [](const QJsonValue &entry) {
            return entry.toObject().value("AIO").toBool();
        });
        QStringList effects;
        QVariantMap palettes;
        for (const auto &mode : hubData.value("RGBModes").toArray()) {
            const auto name = mode.toString();
            // Per-LED and external probe profiles require setup beyond the effect itself.
            if (name.isEmpty() || !profiles.contains(name) || name == "led" || name == "probe-temperature"
                || (name == "liquid-temperature" && !hasPump))
                continue;
            effects.append(name);
            const auto effect = profiles.value(name).toObject();
            palettes.insert(name, QVariantMap{
                {"first", profileColor(effect.value("start").toObject())},
                {"middle", profileColor(effect.value("middle").toObject())},
                {"last", profileColor(effect.value("end").toObject())}
            });
        }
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
                {"key", hub.key() + "/" + QString::number(id)}, {"effects", effects}, {"palettes", palettes},
                {"override", override.toVariantMap()},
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

void Backend::apply(int channel, const QString &path, QJsonObject values) {
    if (m_busy || channel < 0 || channel >= m_channels.size())
        return;
    const auto target = m_channels.at(channel).toMap();
    values.insert("deviceId", target.value("device").toString());
    values.insert("channelId", target.value("id").toInt());
    startChange();
    sendJson(path, values, [this](bool ok) { finishChange(ok); });
}

void Backend::startChange() {
    m_change = std::make_unique<QEventLoopLocker>();
    m_busy = true;
    m_status = "applying";
    emit changed();
}

void Backend::sendJson(const QString &path, const QJsonObject &body,
                       std::function<void(bool)> done, const QByteArray &verb) {
    auto *reply = m_network.sendCustomRequest(request(m_engineUrl, path), verb, QJsonDocument(body).toJson(QJsonDocument::Compact));
    bound(reply);
    connect(reply, &QNetworkReply::finished, this, [reply, done = std::move(done)] {
        const bool ok = reply->error() == QNetworkReply::NoError;
        done(response(reply).value("status").toInt() == 1 && ok);
    });
}

void Backend::finishChange(bool success, bool partial) {
    m_status = partial ? "partial" : success ? "applied" : "failed";
    m_busy = false;
    m_change.reset();
    refresh();
}

QList<QVariantMap> Backend::lightingTargets(const QString &target) const {
    QList<QVariantMap> targets;
    for (const auto &channel : m_channels) {
        const auto item = channel.toMap();
        if (!item.value("rgb").toBool())
            continue;
        const bool matches = target == "all" || item.value("key") == target
            || target == "hub/" + item.value("device").toString();
        if (matches)
            targets.append(item);
    }
    return targets;
}

QStringList Backend::lightingEffects(const QString &target) const {
    const auto targets = lightingTargets(target);
    if (targets.isEmpty())
        return {};

    auto effects = targets.first().value("effects").toStringList();
    for (const auto &item : targets) {
        const auto supported = item.value("effects").toStringList();
        effects.removeIf([&](const QString &effect) { return !supported.contains(effect); });
    }
    return effects;
}

void Backend::lighting(const QString &target, const QString &effect, const QString &hex) {
    const auto targets = lightingTargets(target);
    if (m_busy || !lightingEffects(target).contains(effect))
        return;

    const bool solid = effect == "static";
    static const QRegularExpression pattern("^#[0-9a-fA-F]{6}$");
    if (solid && !pattern.match(hex).hasMatch())
        return;
    const QColor color = solid ? QColor::fromString(hex) : QColor();
    QMap<QString, QJsonArray> hubs;
    QList<QJsonObject> pending;
    for (const auto &channel : targets) {
        const auto device = channel.value("device").toString();
        const auto id = channel.value("id").toInt();
        if (solid) {
            const QJsonObject rgb{{"red", color.red()}, {"green", color.green()}, {"blue", color.blue()}};
            const bool selectStatic = channel.value("effect").toString() != "static";
            pending.append({{"deviceId", device}, {"channelId", id}, {"subDeviceId", 0},
                            {"enabled", true}, {"startColor", rgb}, {"middleColor", rgb},
                            {"endColor", rgb}, {"speed", 1}, {"selectStatic", selectStatic}});
        } else {
            const auto previous = QJsonObject::fromVariantMap(channel.value("override").toMap());
            if (effect != "off" && previous.value("Enabled").toBool()) {
                // A solid override would otherwise replace an animation's palette.
                pending.append({{"deviceId", device}, {"channelId", id}, {"subDeviceId", 0},
                                {"enabled", false}, {"startColor", previous.value("RGBStartColor")},
                                {"middleColor", previous.value("RGBMiddleColor")}, {"endColor", previous.value("RGBEndColor")},
                                {"speed", previous.value("RgbModeSpeed")}});
            }
            hubs[device].append(id);
        }
    }
    for (auto hub = hubs.cbegin(); hub != hubs.cend(); ++hub)
        pending.append({{"deviceId", hub.key()}, {"channelIds", hub.value()}, {"profile", effect}});

    startChange();
    applyLighting(std::move(pending), 0, 0);
}

void Backend::applyLighting(QList<QJsonObject> pending, int completed, int failed) {
    if (pending.isEmpty()) {
        finishChange(failed == 0, completed > 0 && failed > 0);
        return;
    }

    auto command = pending.takeFirst();
    const bool override = command.contains("startColor");
    const bool selectStatic = command.take("selectStatic").toBool();
    auto next = [this, pending = std::move(pending), completed, failed](bool saved) mutable {
        applyLighting(std::move(pending), completed + (saved ? 1 : 0), failed + (saved ? 0 : 1));
    };
    const QJsonObject profile{{"deviceId", command.value("deviceId")},
                              {"channelId", command.value("channelId")}, {"profile", "static"}};
    sendJson(override ? "/api/color/setOverride" : "/api/color", command,
             [this, next = std::move(next), profile, selectStatic](bool saved) mutable {
        if (saved && selectStatic)
            sendJson("/api/color", profile, std::move(next));
        else
            next(saved);
    });
}

QList<QJsonObject> Backend::fanProfileRequests(const QString &target) const {
    QMap<QString, QJsonArray> hubs;
    for (const auto &channel : m_channels) {
        const auto item = channel.toMap();
        const auto hub = item.value("device").toString();
        const bool matches = target == "all" || target == "hub/" + hub || item.value("key") == target;
        if (matches && item.value("fan").toBool())
            hubs[hub].append(item.value("id").toInt());
    }

    QList<QJsonObject> requests;
    for (auto hub = hubs.cbegin(); hub != hubs.cend(); ++hub)
        requests.append({{"deviceId", hub.key()}, {"channelIds", hub.value()}});
    return requests;
}

void Backend::applyFanProfile(const QString &profile, QList<QJsonObject> pending, int completed, int failed) {
    if (pending.isEmpty()) {
        finishChange(failed == 0, completed > 0 && failed > 0);
        return;
    }

    auto settings = pending.takeFirst();
    settings.insert("profile", profile);
    sendJson("/api/speed", settings, [this, profile, pending = std::move(pending), completed, failed](bool ok) mutable {
        applyFanProfile(profile, std::move(pending), completed + (ok ? 1 : 0), failed + (ok ? 0 : 1));
    });
}

void Backend::preset(const QString &target, int presetIndex) {
    static const QStringList profiles{"Quiet", "Normal", "Performance"};
    if (m_busy || presetIndex < 0 || presetIndex >= profiles.size())
        return;
    auto requests = fanProfileRequests(target);
    if (requests.isEmpty())
        return;

    startChange();
    applyFanProfile(profiles.at(presetIndex), std::move(requests));
}

void Backend::loadFanCurve(const QString &profile) {
    if (m_curveReply) {
        auto *previous = std::exchange(m_curveReply, nullptr);
        previous->abort();
    }
    m_fanCurve.clear();
    m_fanCurveSensor = -1;
    emit fanCurveChanged();

    static const QRegularExpression namePattern("^[A-Za-z0-9_-]{1,40}$");
    if (!namePattern.match(profile).hasMatch())
        return;

    auto *reply = m_network.get(request(m_engineUrl, "/api/temperatures/graph/" + profile));
    m_curveReply = reply;
    bound(reply);
    connect(reply, &QNetworkReply::finished, this, [this, reply] {
        if (reply != m_curveReply) {
            reply->deleteLater();
            return;
        }
        m_curveReply = nullptr;
        const bool ok = reply->error() == QNetworkReply::NoError;
        const auto data = response(reply);
        if (!ok || data.value("status").toInt() != 1)
            return;
        const auto fan = data.value("data").toObject().value("1").toObject();
        const auto points = fan.value("points").toArray();
        if (points.size() < 2 || points.size() > 256)
            return;

        QVariantList curve;
        double previousX = -1;
        for (const auto &entry : points) {
            const auto point = entry.toObject();
            const double x = point.value("x").toDouble(-1);
            const double y = point.value("y").toDouble(-1);
            if (x < 0 || x > 250 || x < previousX || y < 0 || y > 100)
                return;
            previousX = x;
            curve.append(QVariantMap{{"x", x}, {"y", y}});
        }
        m_fanCurve = curve;
        m_fanCurveSensor = fan.value("sensor").toInt(-1);
        emit fanCurveChanged();
    });
}

void Backend::display(int channel, int mode) {
    if ((mode == 0 || mode == 2 || mode == 3 || mode == 4 || mode == 9)
        && m_channels.value(channel).toMap().value("lcd").toBool())
        apply(channel, "/api/lcd", {{"mode", mode}});
}

void Backend::fanSettings(const QString &target, bool fixed, int low, int medium, int high) {
    if (m_busy || low < 20 || low > 100 || (!fixed && (medium < low || high < medium || high > 100)))
        return;
    const auto requests = fanProfileRequests(target);
    if (requests.isEmpty())
        return;

    const QString profile = fixed ? QString("CoolerFixed%1").arg(low)
        : QString("CoolerCurve%1X%2X%3").arg(low).arg(medium).arg(high);
    const QJsonArray points{
        QJsonObject{{"x", 0}, {"y", low}},
        QJsonObject{{"x", 35}, {"y", low}},
        QJsonObject{{"x", 55}, {"y", fixed ? low : medium}},
        QJsonObject{{"x", 70}, {"y", fixed ? low : high}},
        QJsonObject{{"x", 85}, {"y", fixed ? low : 100}},
        QJsonObject{{"x", 100}, {"y", fixed ? low : 100}}
    };

    startChange();
    // An existing profile also works. Updating the points must succeed before
    // the selected fans move away from their current curves.
    sendJson("/api/temperatures/new", {{"profile", profile}, {"sensor", 0}, {"static", true}},
             [this, requests, profile, points](bool) {
        sendJson("/api/temperatures/updateGraph",
                 {{"profile", profile}, {"updateType", 1}, {"points", points}},
                 [this, requests, profile](bool saved) {
            if (!saved) {
                finishChange(false);
                return;
            }
            applyFanProfile(profile, requests);
        }, "PUT");
    });
}

void Backend::chooseLcdImage(int channel) {
    const auto target = m_channels.value(channel).toMap();
    if (m_busy || !target.value("lcd").toBool())
        return;
    m_imageTarget = target;
    m_picker.openImage();
}

void Backend::uploadLcdImage(const QUrl &url) {
    const auto target = m_imageTarget;
    if (m_busy || !target.value("lcd").toBool())
        return;

    const QString path = url.toLocalFile();
    const QFileInfo info(path);
    const auto extension = info.suffix().toLower();
    const QMap<QString, QString> formats{{"jpg", "image/jpeg"}, {"jpeg", "image/jpeg"}, {"gif", "image/gif"},
                                         {"webp", "image/webp"}, {"bmp", "image/bmp"}};
    auto multi = std::make_unique<QHttpMultiPart>(QHttpMultiPart::FormDataType);
    auto *file = new QFile(path, multi.get());
    if (!formats.contains(extension) || !info.isFile() || info.size() > 5 * 1024 * 1024 - 4096
        || !file->open(QIODevice::ReadOnly)) {
        m_status = "image";
        emit changed();
        return;
    }

    const auto imageName = QString("Cooler%1").arg(QUuid::createUuid().toString(QUuid::Id128));
    QHttpPart part;
    part.setHeader(QNetworkRequest::ContentTypeHeader, formats.value(extension));
    part.setHeader(QNetworkRequest::ContentDispositionHeader,
                   QString("form-data; name=\"animationFile\"; filename=\"%1.%2\"").arg(imageName, extension));
    part.setBodyDevice(file);
    multi->append(part);

    startChange();
    auto upload = request(m_engineUrl, "/api/lcd/upload");
    upload.setHeader(QNetworkRequest::ContentTypeHeader, QVariant());
    upload.setTransferTimeout(15000);
    auto *reply = m_network.post(upload, multi.release());
    file->parent()->setParent(reply);
    bound(reply);
    connect(reply, &QNetworkReply::finished, this, [this, reply, target, imageName] {
        const bool ok = reply->error() == QNetworkReply::NoError;
        if (response(reply).value("status").toInt() != 1 || !ok) {
            finishChange(false);
            return;
        }

        const QJsonObject channel{{"deviceId", target.value("device").toString()},
                                  {"channelId", target.value("id").toInt()}};
        auto settings = channel;
        settings.insert("image", imageName);
        sendJson("/api/lcd/image", settings, [this, channel](bool selected) {
            if (!selected) {
                finishChange(false);
                return;
            }
            auto mode = channel;
            mode.insert("mode", 10);
            sendJson("/api/lcd", mode, [this](bool applied) { finishChange(applied); });
        });
    });
}

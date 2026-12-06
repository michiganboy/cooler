#include "backend.h"
#include "sapphirelighting.h"

#include <QFutureWatcher>
#include <QtConcurrentRun>

#include <QColor>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDesktopServices>
#include <QImageReader>
#include <QStandardPaths>
#include <QTimer>
#include <cmath>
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
#include <QProcess>
#include <QSaveFile>
#include <QUrlQuery>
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

namespace {
QString giphyKeyPath() {
    return QDir::home().filePath(".local/share/cooler/giphy.key");
}
}

Backend::Backend(QObject *parent) : Backend(QUrl(QStringLiteral("http://127.0.0.1:27003")), parent) {
    m_detectGpu = true;
}

Backend::Backend(const QUrl &engineUrl, QObject *parent, const QString &gifDirectory,
                 const QString &lcdImageDirectory)
    : QObject(parent), m_savedGifPath(gifDirectory.isEmpty()
        ? QDir::home().filePath(".local/share/cooler/saved-gifs") : gifDirectory), m_engineUrl(engineUrl),
      m_lcdImageDirectory(lcdImageDirectory.isEmpty()
          ? QStringLiteral(COOLER_HARDWARE_STATE "/database/lcd/images") : lcdImageDirectory),
      m_status("checking") {
    QFile key(giphyKeyPath());
    if (key.open(QIODevice::ReadOnly))
        m_giphyKey = QString::fromUtf8(key.read(256)).trimmed();
    m_network.setProxy(QNetworkProxy::NoProxy);
    connect(&m_picker, &PortalFilePicker::openSelected, this, [this](const QUrl &url) {
        m_status = stageLcdMedia(url, false, QFileInfo(url.toLocalFile()).completeBaseName()) ? QString() : QStringLiteral("image");
        emit changed();
    });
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

double Backend::readGpu(const QString &root) {
    const QDir monitors(root);
    double temperature = -1;
    qulonglong largestVram = 0;
    for (const auto &monitor : monitors.entryList({"hwmon*"}, QDir::Dirs)) {
        const QDir path(monitors.filePath(monitor));
        if (read(path.filePath("name")) != "amdgpu")
            continue;
        // Prefer the board with more dedicated memory on systems with both an iGPU and a PCIe card.
        const auto vram = read(path.filePath("device/mem_info_vram_total")).toULongLong();
        if (temperature >= 0 && vram <= largestVram)
            continue;
        const auto label = read(path.filePath("temp1_label"));
        if (!label.isEmpty() && label != "edge")
            continue;
        bool valid = false;
        const double reading = read(path.filePath("temp1_input")).toInt(&valid) / 1000.0;
        if (valid && reading > 0 && reading <= 150) {
            temperature = reading;
            largestVram = vram;
        }
    }
    return temperature;
}

double Backend::coolant() const {
    for (const auto &channel : m_channels) {
        const auto item = channel.toMap();
        const double temperature = item.value("temperature", -1).toDouble();
        if (item.value("pump").toBool() && temperature > 0 && temperature <= 150)
            return temperature;
    }
    return -1;
}

QJsonObject Backend::metrics() const {
    QMap<int, QMap<int, int>> fans;
    int pump = -1;
    for (const auto &channel : m_channels) {
        const auto item = channel.toMap();
        const int rpm = item.value("rpm", -1).toInt();
        if (rpm < 0 || rpm > 30000)
            continue;
        if (item.value("pump").toBool() && pump < 0)
            pump = rpm;
        if (item.value("fan").toBool())
            fans[item.value("hub").toInt()].insert(item.value("id").toInt(), rpm);
    }
    QJsonArray hubs;
    for (auto hub = fans.cbegin(); hub != fans.cend(); ++hub) {
        QJsonArray speeds;
        for (auto rpm : hub.value())
            speeds.append(rpm);
        hubs.append(QJsonObject{{"hub", hub.key()}, {"rpm", speeds}});
    }
    return {{"cpu", cpu()}, {"gpu", gpu()}, {"coolant", coolant()}, {"pump", pump}, {"fans", hubs}};
}

void Backend::refresh() {
    if (m_busy)
        return;
    if (m_detectGpu) {
        m_detectGpu = false;
        auto *probe = new QFutureWatcher<QVariantList>(this);
        connect(probe, &QFutureWatcher<QVariantList>::finished, this, [this, probe] {
            m_gpuChannels = probe->result();
            probe->deleteLater();
            emit changed();
        });
        probe->setFuture(QtConcurrent::run(SapphireLighting::discover));
    }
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
        else if (m_status == "checking" || m_status == "offline" || m_status == "empty")
            m_status.clear();
        m_busy = false;
        emit changed();
    });
}

namespace {
constexpr int lcdImageMode = 10;
constexpr int lcdOverlayMode = 102;
const QMap<int, QList<int>> lcdOverlaySensors{
    {0, {2}}, {1, {5}}, {2, {0}}, {3, {1}}, {4, {0, 1, 2}}, {6, {0, 1}}, {9, {21}}
};

QUrl appliedLcdImage(const QDir &directory, const QString &name) {
    static const QRegularExpression validName("^[A-Za-z0-9_-]+$");
    if (!validName.match(name).hasMatch())
        return {};

    static const QStringList extensions{"gif", "jpg", "jpeg", "webp", "bmp"};
    const auto candidates = directory.entryInfoList({name + ".*"}, QDir::Files | QDir::Readable | QDir::NoSymLinks, QDir::Name);
    for (const auto &image : candidates) {
        if (image.completeBaseName() == name && extensions.contains(image.suffix().toLower()))
            return QUrl::fromLocalFile(image.absoluteFilePath());
    }
    return {};
}
}

void Backend::loadChannels(const QJsonObject &devices) {
    QVariantList channels;
    m_gpu = -1;
    QVariantMap arc;
    QFile arcProfile(QDir(m_lcdImageDirectory).filePath("../arc.json"));
    if (arcProfile.open(QIODevice::ReadOnly)) {
        const auto profile = QJsonDocument::fromJson(arcProfile.read(4096)).object();
        const QStringList sensors{"cpu", "gpu", "coolant"};
        const int sensor = profile.value("sensor").toInt(-1);
        if (sensor >= 0 && sensor < sensors.size()) {
            const auto color = [&profile](const QString &key) {
                const auto value = profile.value(key).toObject();
                return QColor(value.value("red").toInt(), value.value("green").toInt(), value.value("blue").toInt()).name();
            };
            const QJsonObject design{{"sensor", sensors.at(sensor)}, {"background", color("background")},
                {"track", color("borderColor")}, {"start", color("startColor")}, {"end", color("endColor")}};
            arc = parseLcdDesign(QJsonDocument(design).toJson(QJsonDocument::Compact));
        }
    }
    QJsonObject overlayProfile;
    QFile overlayFile(QDir(m_lcdImageDirectory).filePath("../animation.json"));
    if (overlayFile.open(QIODevice::ReadOnly))
        overlayProfile = QJsonDocument::fromJson(overlayFile.read(8192)).object();
    QList<int> enabledSensors;
    const auto overlaySensors = overlayProfile.value("sensors").toObject();
    for (const auto &entry : overlaySensors) {
        const auto sensor = entry.toObject();
        if (sensor.value("enabled").toBool())
            enabledSensors.append(sensor.value("sensor").toInt(-1));
    }
    const int overlayMode = lcdOverlaySensors.key(enabledSensors, -1);
    static const QRegularExpression serialPattern("^[a-zA-Z0-9]{1,64}$");
    int hubNumber = 0;
    for (auto hub = devices.begin(); hub != devices.end(); ++hub) {
        const auto device = hub.value().toObject();
        if (device.value("Product").toString() != "iCUE LINK System Hub"
            || !serialPattern.match(hub.key()).hasMatch())
            continue;
        ++hubNumber;
        const auto hubData = device.value("GetDevice").toObject();
        const auto gpuTemperature = hubData.value("GpuTemp").toDouble(-1);
        if (m_gpu < 0 && gpuTemperature > 0 && gpuTemperature <= 150)
            m_gpu = gpuTemperature;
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
            const bool pump = item.value("AIO").toBool();
            const bool fan = item.value("HasSpeed").toBool() && !pump
                && item.value("description").toString() == "Fan";
            const bool rgb = !item.value("rgb").toString().isEmpty();
            if (id < 0 || (!lcd && !fan && !rgb && !pump))
                continue;
            const auto label = item.value("label").toString().left(60);
            const auto hardwareName = item.value("name").toString().left(60);
            const auto deviceProfile = hubData.value("DeviceProfile").toObject();
            const auto channelKey = QString::number(id);
            const auto lcdMode = deviceProfile.value("LCDModes").toObject().value(channelKey).toInt(-1);
            const auto imageName = lcdMode == lcdOverlayMode ? overlayProfile.value("background").toString()
                : deviceProfile.value("LCDImages").toObject().value(channelKey).toString();
            const auto lcdImage = lcd && (lcdMode == lcdImageMode || lcdMode == lcdOverlayMode)
                ? appliedLcdImage(QDir(m_lcdImageDirectory), imageName) : QUrl();
            const auto override = deviceProfile.value("RGBOverride").toObject().value(channelKey)
                .toObject().value("0").toObject();
            const auto startColor = override.value("RGBStartColor").toObject();
            const QColor color(startColor.value("red").toInt(), startColor.value("green").toInt(),
                               startColor.value("blue").toInt());
            channels.append(QVariantMap{
                {"color", override.value("Enabled").toBool() && color.isValid() ? color.name() : QString("#ffffff")},
                {"key", hub.key() + "/" + QString::number(id)}, {"effects", effects}, {"palettes", palettes},
                {"override", override.toVariantMap()},
                {"device", hub.key()}, {"hub", hubNumber}, {"id", id}, {"fan", fan},
                {"rgb", rgb}, {"effect", item.value("rgb").toString().left(40)}, {"lcd", lcd},
                {"pump", pump}, {"rpm", item.value("rpm").toInt(-1)},
                {"lcdMode", lcdMode}, {"lcdImage", lcdImage}, {"lcdArc", arc},
                {"lcdImageAnimated", lcdMode == lcdImageMode && lcdImage.path().endsWith(".gif", Qt::CaseInsensitive)},
                {"lcdOverlay", lcdMode == lcdOverlayMode ? overlayMode : -1},
                {"lcdOverlayMargin", lcdMode == lcdOverlayMode ? qBound(10, overlayProfile.value("margin").toInt(60), 100) : 60},
                {"lcdRotation", deviceProfile.value("LCDRotations").toObject().value(channelKey).toInt(0)},
                {"temperature", item.value("HasTemps").toBool() ? item.value("temperature").toDouble(-1) : -1},
                {"profile", item.value("profile").toString().left(40)},
                {"hardwareName", hardwareName},
                {"name", label.isEmpty() || label == "Set Label" ? hardwareName : label}
            });
        }
    }
    if (m_gpu < 0)
        m_gpu = readGpu("/sys/class/hwmon");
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

void Backend::startChange(const QString &status) {
    m_change = std::make_unique<QEventLoopLocker>();
    m_busy = true;
    m_status = status;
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
    for (const auto &channel : channels()) {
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
    QStringList effects;
    for (const auto &item : lightingTargets(target)) {
        for (const auto &effect : item.value("effects").toStringList()) {
            if (!effects.contains(effect))
                effects.append(effect);
        }
    }
    return effects;
}

void Backend::lighting(const QString &target, const QString &effect, const QString &hex) {
    if (m_busy)
        return;
    auto targets = lightingTargets(target);
    targets.removeIf([&](const QVariantMap &item) {
        return !item.value("effects").toStringList().contains(effect);
    });
    if (targets.isEmpty())
        return;

    const bool solid = effect == "static";
    static const QRegularExpression pattern("^#[0-9a-fA-F]{6}$");
    if (solid && !pattern.match(hex).hasMatch())
        return;
    const QColor color = solid ? QColor::fromString(hex) : QColor();
    QMap<QString, QJsonArray> hubs;
    QList<QJsonObject> pending;
    QList<QJsonObject> gpuCommands;
    for (const auto &channel : targets) {
        if (channel.value("gpu").toBool()) {
            gpuCommands.append({{"gpu", channel.value("key").toString()}, {"profile", effect}, {"color", hex}});
            continue;
        }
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

    pending.append(gpuCommands);
    startChange();
    applyLighting(std::move(pending), 0, 0);
}

void Backend::applyLighting(QList<QJsonObject> pending, int completed, int failed) {
    if (pending.isEmpty()) {
        finishChange(failed == 0, completed > 0 && failed > 0);
        return;
    }

    auto command = pending.takeFirst();
    if (command.contains("gpu")) {
        const auto key = command.value("gpu").toString();
        auto *job = new QFutureWatcher<QVariantMap>(this);
        connect(job, &QFutureWatcher<QVariantMap>::finished, this,
                [this, job, key, pending = std::move(pending), completed, failed]() mutable {
            const auto updated = job->result();
            job->deleteLater();
            if (!updated.isEmpty()) {
                for (auto &channel : m_gpuChannels) {
                    if (channel.toMap().value("key") == key)
                        channel = updated;
                }
            }
            if (pending.isEmpty() && completed == 0 && failed == 0) {
                m_status = updated.isEmpty() ? "gpuLightingFailed" : "applied";
                m_busy = false;
                m_change.reset();
                emit changed();
                return;
            }
            applyLighting(std::move(pending), completed + !updated.isEmpty(), failed + updated.isEmpty());
        });
        job->setFuture(QtConcurrent::run(SapphireLighting::apply, key,
            command.value("profile").toString(), QColor::fromString(command.value("color").toString())));
        return;
    }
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
    if ((mode == 0 || mode == 1 || mode == 2 || mode == 3 || mode == 4 || mode == 6 || mode == 9)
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

namespace {
constexpr int lcdPixels = 480;
constexpr int maxSourceBytes = 16 * 1024 * 1024;
constexpr int maxUploadBytes = 5 * 1024 * 1024 - 4096;
}

namespace {
bool validSavedGifId(const QString &id) {
    static const QRegularExpression pattern("^[a-f0-9]{32}$");
    return pattern.match(id).hasMatch();
}

QJsonObject savedGifMetadata(const QDir &directory, const QString &id) {
    QFile metadata(directory.filePath(id + ".json"));
    return metadata.open(QIODevice::ReadOnly)
        ? QJsonDocument::fromJson(metadata.read(4096)).object() : QJsonObject();
}
}

QVariantList Backend::savedGifs() const {
    const QDir directory(m_savedGifPath);
    QVariantList results;
    for (const auto &filename : directory.entryList({"*.json"}, QDir::Files, QDir::Time)) {
        const auto id = QFileInfo(filename).completeBaseName();
        if (!validSavedGifId(id) || !directory.exists(id + ".gif"))
            continue;
        const auto name = savedGifMetadata(directory, id).value("name").toString();
        if (!name.isEmpty())
            results.append(QVariantMap{{"id", id}, {"name", name},
                                       {"media", QUrl::fromLocalFile(directory.filePath(id + ".gif"))}});
    }
    return results;
}

QVariantMap Backend::lcdFraming() const {
    return m_savedGifId.isEmpty() ? QVariantMap()
        : savedGifMetadata(QDir(m_savedGifPath), m_savedGifId).toVariantMap();
}

bool Backend::saveGif(const QString &name, double zoom, double x, double y) {
    const auto title = name.trimmed().left(80);
    if (!m_lcdMediaAnimated || title.isEmpty() || lcdFrame(zoom, x, y).isEmpty())
        return false;

    const QDir directory(m_savedGifPath);
    if (!QDir().mkpath(directory.path()))
        return false;
    auto id = m_savedGifId;
    if (id.isEmpty()) {
        QFile source(m_lcdMedia.toLocalFile());
        QCryptographicHash hash(QCryptographicHash::Sha256);
        if (!source.open(QIODevice::ReadOnly) || !hash.addData(&source))
            return false;
        id = QString::fromLatin1(hash.result().left(16).toHex());
    }
    const auto gifPath = directory.filePath(id + ".gif");
    const bool added = !QFile::exists(gifPath);
    if (added && !QFile::copy(m_lcdMedia.toLocalFile(), gifPath))
        return false;

    QSaveFile metadata(directory.filePath(id + ".json"));
    const auto bytes = QJsonDocument(QJsonObject{{"name", title}, {"zoom", zoom}, {"x", x}, {"y", y}})
                           .toJson(QJsonDocument::Compact);
    if (!metadata.open(QIODevice::WriteOnly) || metadata.write(bytes) != bytes.size() || !metadata.commit()) {
        if (added)
            QFile::remove(gifPath);
        return false;
    }

    m_savedGifId = id;
    emit savedGifsChanged();
    return true;
}

QVariantMap Backend::openSavedGif(const QString &id) {
    if (m_busy || !validSavedGifId(id))
        return {};
    const QDir directory(m_savedGifPath);
    const auto metadata = savedGifMetadata(directory, id);
    if (metadata.isEmpty() || !stageLcdMedia(QUrl::fromLocalFile(directory.filePath(id + ".gif")), true))
        return {};
    return metadata.toVariantMap();
}

bool Backend::removeSavedGif(const QString &id) {
    if (!validSavedGifId(id))
        return false;
    const QDir directory(m_savedGifPath);
    const auto path = directory.filePath(id + ".gif");
    if (m_lcdMedia.toLocalFile() == path) {
        // Keep a staged draft available until the window closes.
        if (!m_downloads)
            m_downloads = std::make_unique<QTemporaryDir>();
        if (!m_downloads->isValid())
            return false;
        const auto pathCopy = m_downloads->filePath(id + ".gif");
        if (!QFile::copy(path, pathCopy))
            return false;
        m_lcdMedia = QUrl::fromLocalFile(pathCopy);
        emit lcdMediaChanged();
    }
    if (QFile::exists(path) && !QFile::remove(path))
        return false;
    const bool removed = QFile::remove(directory.filePath(id + ".json"));
    if (id == m_savedGifId)
        m_savedGifId.clear();
    emit savedGifsChanged();
    return removed;
}

void Backend::chooseLcdImage() {
    if (!m_busy)
        m_picker.openImage();
}

bool Backend::stageLcdMedia(const QUrl &url, bool gifOnly, const QString &saveAs) {
    const QFileInfo file(url.toLocalFile());
    if (!url.isLocalFile() || !file.isFile() || !file.isReadable() || file.size() <= 0 || file.size() > maxSourceBytes)
        return false;

    QImageReader reader(file.absoluteFilePath());
    reader.setDecideFormatFromContent(true);
    const auto format = reader.format();
    static const QList<QByteArray> formats{"gif", "jpeg", "png", "webp", "bmp"};
    const auto size = reader.size();
    if (!formats.contains(format) || (gifOnly && format != "gif") || !size.isValid()
        || size.width() > 4096 || size.height() > 4096 || !reader.canRead())
        return false;

    const auto previous = m_lcdMedia.toLocalFile();
    m_lcdMedia = QUrl::fromLocalFile(file.absoluteFilePath());
    m_lcdMediaSize = size;
    m_lcdMediaAnimated = format == "gif";
    m_lcdMediaFormat = format;
    m_savedGifId.clear();
    if (m_lcdMediaAnimated) {
        if (file.absolutePath() == QDir(m_savedGifPath).absolutePath() && validSavedGifId(file.completeBaseName())) {
            m_savedGifId = file.completeBaseName();
        } else if (!saveAs.trimmed().isEmpty()) {
            QFile source(file.absoluteFilePath());
            QCryptographicHash hash(QCryptographicHash::Sha256);
            if (source.open(QIODevice::ReadOnly) && hash.addData(&source)) {
                const auto id = QString::fromLatin1(hash.result().left(16).toHex());
                if (!savedGifMetadata(QDir(m_savedGifPath), id).isEmpty())
                    m_savedGifId = id;
                else
                    saveGif(saveAs, 1, 0, 0);
            }
        }
    }
    emit lcdMediaChanged();
    if (m_downloads && previous != file.absoluteFilePath() && previous.startsWith(m_downloads->path() + "/"))
        QFile::remove(previous);
    return true;
}

QUrl Backend::giphyMediaUrl(const QString &link) {
    const QUrl url(link.trimmed(), QUrl::StrictMode);
    if (!url.isValid() || url.scheme() != "https" || !url.userInfo().isEmpty() || url.port(443) != 443)
        return {};

    static const QRegularExpression mediaHost("^media[0-9]*\\.giphy\\.com$");
    static const QRegularExpression mediaPath("^/media/(?:v1\\.[A-Za-z0-9_-]+/)?([A-Za-z0-9]{1,64})/[A-Za-z0-9_-]+\\.gif$");
    static const QRegularExpression pagePath("^/(?:gifs|stickers)/(?:[A-Za-z0-9_-]*-)?([A-Za-z0-9]{1,64})/?$");
    QString id;
    if (mediaHost.match(url.host()).hasMatch()) {
        id = mediaPath.match(url.path()).captured(1);
    } else if (url.host() == "giphy.com" || url.host() == "www.giphy.com") {
        id = pagePath.match(url.path()).captured(1);
    }
    if (id.isEmpty())
        return {};
    return QUrl("https://media.giphy.com/media/" + id + "/giphy.gif");
}

bool Backend::packagedInstall() const {
    return QCoreApplication::applicationFilePath() == QStringLiteral("/usr/bin/cooler");
}

bool Backend::uninstall() {
    if (m_busy)
        return false;
    const QString installer = packagedInstall() ? QStringLiteral("/usr/lib/cooler/uninstall")
        : QDir::home().filePath(".local/share/cooler/uninstall");
    const auto launcher = QStandardPaths::findExecutable("omarchy-launch-tui");
    if (!QFileInfo(installer).isExecutable() || launcher.isEmpty())
        return false;
    return QProcess::startDetached(launcher, {"--app-id=org.omarchy.cooler-uninstall", "/usr/bin/bash",
        "-c", R"(if ! "$1"; then printf '\nPress Enter to close. '; read -r _; fi)", "cooler-uninstall", installer});
}

void Backend::giphyDeveloper() {
    QDesktopServices::openUrl(QUrl("https://developers.giphy.com/dashboard/"));
}

void Backend::setGiphyKey(const QString &key) {
    if (m_giphyStatus == "searching")
        return;
    const auto value = key.trimmed();
    if (value.isEmpty() || value.size() > 256)
        return;

    const auto path = giphyKeyPath();
    QDir().mkpath(QFileInfo(path).absolutePath());
    QSaveFile file(path);
    const auto bytes = value.toUtf8();
    if (!file.open(QIODevice::WriteOnly) || !file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner)
        || file.write(bytes) != bytes.size() || !file.commit()) {
        m_giphyStatus = "saveFailed";
    } else {
        m_giphyKey = value;
        m_giphyStatus.clear();
    }
    emit giphyChanged();
}

QVariantList Backend::giphySearchResults(const QJsonArray &entries) {
    QVariantList results;
    for (const auto &entry : entries) {
        const auto gif = entry.toObject();
        const auto link = giphyMediaUrl(gif.value("url").toString());
        const QUrl thumbnail(gif.value("images").toObject().value("fixed_width_small")
                                 .toObject().value("url").toString());
        static const QRegularExpression host("^media[0-9]*\\.giphy\\.com$");
        if (!link.isEmpty() && thumbnail.scheme() == "https" && thumbnail.userInfo().isEmpty()
            && thumbnail.port(443) == 443 && host.match(thumbnail.host()).hasMatch()) {
            results.append(QVariantMap{{"title", gif.value("title").toString()},
                                            {"thumbnail", thumbnail}, {"link", link.toString()}});
        }
    }
    return results;
}

void Backend::searchGiphy(const QString &query) {
    if (!giphyReady() || m_giphyStatus == "searching" || query.trimmed().isEmpty() || query.size() > 50)
        return;

    m_giphyResults.clear();
    m_giphyStatus = "searching";
    emit giphyChanged();

    QUrl url("https://api.giphy.com/v1/gifs/search");
    url.setQuery(QUrlQuery{{"api_key", m_giphyKey}, {"q", QString::fromLatin1(QUrl::toPercentEncoding(query))},
                           {"limit", "24"}, {"rating", "pg-13"}});
    QNetworkRequest search(url);
    search.setTransferTimeout(12000);
    search.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    auto *reply = m_network.get(search);
    QTimer::singleShot(15000, reply, [reply] { if (reply->isRunning()) reply->abort(); });
    connect(reply, &QNetworkReply::readyRead, this, [reply] {
        if (reply->bytesAvailable() > 2 * 1024 * 1024)
            reply->abort();
    });
    connect(reply, &QNetworkReply::finished, this, [this, reply] {
        const int code = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const auto data = QJsonDocument::fromJson(reply->read(2 * 1024 * 1024)).object().value("data");
        if (code == 401 || code == 403) {
            m_giphyStatus = "keyRejected";
        } else if (code == 429) {
            m_giphyStatus = "rateLimited";
        } else if (code != 200 || reply->error() != QNetworkReply::NoError || !data.isArray()) {
            m_giphyStatus = "searchFailed";
        } else {
            m_giphyResults = giphySearchResults(data.toArray());
            m_giphyStatus = m_giphyResults.isEmpty() ? "empty" : "";
        }
        reply->deleteLater();
        emit giphyChanged();
    });
}

void Backend::downloadGiphy(const QString &link, const QString &title) {
    if (m_busy)
        return;
    const auto url = giphyMediaUrl(link);
    if (url.isEmpty()) {
        m_status = "giphy";
        emit changed();
        return;
    }

    if (!m_downloads)
        m_downloads = std::make_unique<QTemporaryDir>();
    if (!m_downloads->isValid()) {
        m_status = "giphy";
        emit changed();
        return;
    }

    startChange("downloading");
    QNetworkRequest download(url);
    download.setTransferTimeout(15000);
    download.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    auto *reply = m_network.get(download);
    auto buffer = std::make_shared<QByteArray>();
    auto collect = [reply, buffer] {
        const qint64 remaining = maxSourceBytes + 1 - buffer->size();
        if (remaining > 0)
            buffer->append(reply->read(remaining));
        if (buffer->size() > maxSourceBytes && reply->isRunning())
            reply->abort();
    };
    connect(reply, &QNetworkReply::readyRead, this, collect);
    connect(reply, &QNetworkReply::finished, this, [this, reply, buffer, collect, title] {
        collect();
        const bool downloaded = reply->error() == QNetworkReply::NoError
            && reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() == 200
            && buffer->size() <= maxSourceBytes;
        reply->deleteLater();

        bool staged = false;
        if (downloaded) {
            const auto path = m_downloads->filePath(QUuid::createUuid().toString(QUuid::Id128) + ".gif");
            QFile file(path);
            const bool saved = file.open(QIODevice::WriteOnly) && file.write(*buffer) == buffer->size();
            file.close();
            staged = saved && stageLcdMedia(QUrl::fromLocalFile(path), true, title);
            if (!staged)
                QFile::remove(path);
        }
        m_busy = false;
        m_change.reset();
        m_status = staged ? QString() : QStringLiteral("giphy");
        emit changed();
    });
}

QRect Backend::fitLcdMedia(const QSize &size, double zoom, double x, double y) {
    if (size.isEmpty() || !std::isfinite(zoom) || !std::isfinite(x) || !std::isfinite(y))
        return {};
    const auto scale = lcdPixels * qBound(0.5, zoom, 4.0) / qMax(size.width(), size.height());
    const int width = qMax(1, qRound(size.width() * scale));
    const int height = qMax(1, qRound(size.height() * scale));
    return {qRound((lcdPixels - width) / 2.0 + qBound(-2.0, x, 2.0) * lcdPixels),
            qRound((lcdPixels - height) / 2.0 + qBound(-2.0, y, 2.0) * lcdPixels), width, height};
}

QRect Backend::lcdFrame(double zoom, double x, double y) const {
    return fitLcdMedia(m_lcdMediaSize, zoom, x, y);
}

void Backend::applyLcdImage(int channel, double zoom, double x, double y, int overlay, bool appliedImage, int overlayMargin) {
    const auto target = m_channels.value(channel).toMap();
    if (m_busy || !target.value("lcd").toBool() || (overlay != -1 && !lcdOverlaySensors.contains(overlay)))
        return;
    const auto source = appliedImage ? target.value("lcdImage").toUrl() : m_lcdMedia;
    const bool animated = appliedImage ? target.value("lcdImageAnimated").toBool() : m_lcdMediaAnimated;
    const auto sensors = lcdOverlaySensors.value(overlay);
    if (source.isEmpty() || (animated && !sensors.isEmpty()))
        return;
    if (appliedImage && target.value("lcdMode").toInt() == lcdOverlayMode && !sensors.isEmpty()) {
        const QJsonObject channel{{"deviceId", target.value("device").toString()},
                                  {"channelId", target.value("id").toInt()}};
        startChange();
        configureLcdOverlay(channel, QFileInfo(source.toLocalFile()).completeBaseName(), sensors, overlayMargin);
        return;
    }
    const auto frame = appliedImage ? QRect(0, 0, lcdPixels, lcdPixels) : lcdFrame(zoom, x, y);
    if (frame.isEmpty())
        return;

    const auto ffmpeg = QStandardPaths::findExecutable("ffmpeg");
    if (ffmpeg.isEmpty()) {
        m_status = "ffmpeg";
        emit changed();
        return;
    }
    const auto staging = std::make_shared<QTemporaryDir>();
    if (!staging->isValid()) {
        m_status = "render";
        emit changed();
        return;
    }

    const int padX = qMax(0, frame.x());
    const int padY = qMax(0, frame.y());
    const int cropX = padX - frame.x();
    const int cropY = padY - frame.y();
    // Use the same integer rectangle as the QML preview. Padding keeps areas
    // that the image doesn't cover black on the panel.
    const auto transform = QString("scale=%1:%2:flags=lanczos,setsar=1,format=rgba,premultiply=inplace=1,format=rgb24,pad=%3:%4:%5:%6:color=black,crop=480:480:%7:%8")
        .arg(frame.width()).arg(frame.height())
        .arg(qMax(padX + frame.width(), cropX + lcdPixels)).arg(qMax(padY + frame.height(), cropY + lcdPixels))
        .arg(padX).arg(padY).arg(cropX).arg(cropY);

    // The controller's live overlay mode takes its background from the GIF catalog.
    // A one-frame GIF carries the still artwork. The controller draws live values on it.
    const bool gif = animated || !sensors.isEmpty();
    const auto output = staging->filePath(gif ? "frame.gif" : "frame.jpg");
    const auto format = appliedImage ? QImageReader::imageFormat(source.toLocalFile()) : m_lcdMediaFormat;
    if (format.isEmpty()) {
        m_status = "render";
        emit changed();
        return;
    }
    const auto demuxer = format == "gif" ? QByteArray("gif") : format + "_pipe";
    QStringList args{"-nostdin", "-hide_banner", "-v", "error", "-filter_threads", "1", "-filter_complex_threads", "1",
                     "-protocol_whitelist", "file,pipe", "-noautorotate", "-f", QString::fromLatin1(demuxer),
                     "-i", source.toLocalFile()};
    if (animated) {
        args << "-filter_complex" << ("[0:v]fps=15," + transform
            + ",split[a][b];[a]palettegen=max_colors=128[p];[b][p]paletteuse=dither=bayer:bayer_scale=3[out]")
            << "-map" << "[out]" << "-loop" << "0";
    } else if (gif) {
        args << "-filter_complex" << ("[0:v]" + transform
            + ",split[a][b];[a]palettegen[p];[b][p]paletteuse[out]")
            << "-map" << "[out]" << "-frames:v" << "1";
    } else {
        args << "-vf" << transform << "-frames:v" << "1" << "-q:v" << "2";
    }
    args << output;

    const auto savedName = appliedImage ? QString() : lcdFraming().value("name").toString();
    if (!savedName.isEmpty())
        saveGif(savedName, zoom, x, y);

    startChange("rendering");
    auto *process = new QProcess(this);
    process->setStandardOutputFile(QProcess::nullDevice());
    process->setStandardErrorFile(QProcess::nullDevice());
    connect(process, &QProcess::errorOccurred, this, [this, process](QProcess::ProcessError error) {
        if (error != QProcess::FailedToStart)
            return;
        process->deleteLater();
        finishChange(false);
    });
    connect(process, &QProcess::finished, this, [this, process, target, output, gif, sensors, overlayMargin, staging](int code, QProcess::ExitStatus exit) {
        process->deleteLater();
        const auto bytes = QFileInfo(output).size();
        if (bytes > maxUploadBytes) {
            m_busy = false;
            m_change.reset();
            m_status = "imageSize";
            emit changed();
        } else if (exit == QProcess::NormalExit && code == 0 && bytes > 0) {
            m_status = "applying";
            emit changed();
            uploadLcdImage(target, output, gif, sensors, overlayMargin, staging);
        } else {
            m_busy = false;
            m_change.reset();
            m_status = "render";
            emit changed();
        }
    });
    QTimer::singleShot(30000, process, [process] { process->kill(); });
    process->start(ffmpeg, args);
}

void Backend::uploadLcdImage(const QVariantMap &target, const QString &path, bool gif, const QList<int> &sensors,
                             int overlayMargin, const std::shared_ptr<QTemporaryDir> &staging) {
    const QString extension = gif ? "gif" : "jpg";
    auto multi = std::make_unique<QHttpMultiPart>(QHttpMultiPart::FormDataType);
    auto *file = new QFile(path, multi.get());
    if (!file->open(QIODevice::ReadOnly)) {
        finishChange(false);
        return;
    }

    const auto imageName = QString("Cooler%1").arg(QUuid::createUuid().toString(QUuid::Id128));
    QHttpPart part;
    part.setHeader(QNetworkRequest::ContentTypeHeader, gif ? "image/gif" : "image/jpeg");
    part.setHeader(QNetworkRequest::ContentDispositionHeader,
                   QString("form-data; name=\"animationFile\"; filename=\"%1.%2\"").arg(imageName, extension));
    part.setBodyDevice(file);
    multi->append(part);

    auto upload = request(m_engineUrl, "/api/lcd/upload");
    upload.setHeader(QNetworkRequest::ContentTypeHeader, QVariant());
    upload.setTransferTimeout(15000);
    auto *reply = m_network.post(upload, multi.release());
    file->parent()->setParent(reply);
    bound(reply);
    connect(reply, &QNetworkReply::finished, this, [this, reply, target, imageName, sensors, overlayMargin, staging] {
        const bool ok = reply->error() == QNetworkReply::NoError;
        if (response(reply).value("status").toInt() != 1 || !ok) {
            finishChange(false);
            return;
        }

        const QJsonObject channel{{"deviceId", target.value("device").toString()},
                                  {"channelId", target.value("id").toInt()}};
        if (!sensors.isEmpty()) {
            configureLcdOverlay(channel, imageName, sensors, overlayMargin);
            return;
        }
        auto settings = channel;
        settings.insert("image", imageName);
        sendJson("/api/lcd/image", settings, [this, channel](bool selected) {
            if (!selected) {
                finishChange(false);
                return;
            }
            auto mode = channel;
            mode.insert("mode", lcdImageMode);
            sendJson("/api/lcd", mode, [this](bool applied) { finishChange(applied); });
        });
    });
}

void Backend::configureLcdOverlay(const QJsonObject &channel, const QString &imageName,
                                  const QList<int> &sensors, int margin) {
    const QJsonObject white{{"red", 255}, {"green", 255}, {"blue", 255}};
    const QJsonObject transparent{{"red", 0}, {"green", 0}, {"blue", 0}, {"brightness", 0}};
    QJsonObject sensorSlots;
    for (int i = 0; i < 3; ++i) {
        sensorSlots.insert(QString::number(i), QJsonObject{{"enabled", i < sensors.size()},
                          {"sensor", sensors.value(i)}, {"textColor", white}});
    }
    const QJsonObject profile{{"profileId", lcdOverlayMode}, {"backgroundImage", imageName},
        {"margin", qBound(10, margin, 100)}, {"workers", 1}, {"frameDelay", 0}, {"separatorColor", transparent}, {"sensors", sensorSlots}};
    sendJson("/api/lcd/modes", profile, [this, channel](bool configured) {
        if (!configured) {
            finishChange(false);
            return;
        }
        auto mode = channel;
        mode.insert("mode", lcdOverlayMode);
        sendJson("/api/lcd", mode, [this](bool applied) { finishChange(applied); });
    }, "PUT");
}

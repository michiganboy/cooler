#include "sapphirelighting.h"

#include <QDir>
#include <QFile>
#include <QMap>

#ifdef Q_OS_LINUX
#include <linux/i2c-dev.h>
#include <linux/i2c.h>
#include <sys/ioctl.h>

namespace {
constexpr int address = 0x28;
constexpr int inputRegister = 0x0f;
constexpr int modeRegister = 0x10;
constexpr int redRegister = 0x1a;
constexpr int greenRegister = 0x1b;
constexpr int blueRegister = 0x1c;

// Nitro Glow V3 protocol, documented by OpenRGB's Sapphire detector and controller.
const QMap<QString, int> modes{{"static", 6}, {"off", 7}, {"rainbow", 0},
    {"gpu-runway", 1}, {"gpu-spectrum", 2}, {"gpu-serial", 3}, {"gpu-blue", 4},
    {"gpu-external", 255}};

QByteArray attribute(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.read(128).trimmed() : QByteArray();
}

QMap<QString, QString> lightingBuses() {
    QMap<QString, QString> buses;
    const QDir adapters("/sys/class/i2c-dev");
    for (const auto &adapter : adapters.entryList({"i2c-*"}, QDir::Dirs)) {
        const QString busPath = QFileInfo(adapters.filePath(adapter + "/device")).canonicalFilePath();
        if (busPath.isEmpty())
            continue;
        const QDir pci(QFileInfo(busPath).absolutePath());
        if (attribute(adapters.filePath(adapter + "/name")) != "AMDGPU DM i2c OEM bus"
            || attribute(pci.filePath("vendor")) != "0x1002"
            || attribute(pci.filePath("device")) != "0x7550"
            || attribute(pci.filePath("subsystem_vendor")) != "0x1da2"
            || attribute(pci.filePath("subsystem_device")) != "0xe489")
            continue;
        const QString pciId = QFileInfo(pci.absolutePath()).canonicalFilePath().section('/', -1);
        if (!pciId.isEmpty())
            buses.insert("gpu/" + pciId, "/dev/" + adapter);
    }
    return buses;
}

int transfer(int fd, int direction, int reg, int value = 0) {
    union i2c_smbus_data data{};
    data.byte = value;
    i2c_smbus_ioctl_data request{static_cast<__u8>(direction), static_cast<__u8>(reg),
        I2C_SMBUS_BYTE_DATA, &data};
    return ioctl(fd, I2C_SMBUS, &request) < 0 ? -1 : data.byte;
}

bool openController(QFile &file) {
    return file.open(QIODevice::ReadWrite | QIODevice::Unbuffered)
        && ioctl(file.handle(), I2C_SLAVE, address) == 0;
}

QVariantMap readChannel(int fd, const QString &key) {
    const int input = transfer(fd, I2C_SMBUS_READ, inputRegister);
    const int mode = transfer(fd, I2C_SMBUS_READ, modeRegister);
    const int red = transfer(fd, I2C_SMBUS_READ, redRegister);
    const int green = transfer(fd, I2C_SMBUS_READ, greenRegister);
    const int blue = transfer(fd, I2C_SMBUS_READ, blueRegister);
    if (input < 0 || mode < 0 || red < 0 || green < 0 || blue < 0)
        return {};
    return {{"key", key}, {"device", key}, {"gpu", true}, {"rgb", true},
        {"name", "Sapphire NITRO+ Radeon RX 9070 XT"}, {"effects", modes.keys()},
        {"effect", modes.key(input ? 255 : mode)}, {"color", QColor(red, green, blue).name()}};
}
}
#endif

QVariantList SapphireLighting::discover() {
    QVariantList channels;
#ifdef Q_OS_LINUX
    const auto buses = lightingBuses();
    for (auto bus = buses.cbegin(); bus != buses.cend(); ++bus) {
        QFile file(bus.value());
        if (openController(file)) {
            const auto channel = readChannel(file.handle(), bus.key());
            if (!channel.isEmpty())
                channels.append(channel);
        }
    }
#endif
    return channels;
}

QVariantMap SapphireLighting::apply(const QString &key, const QString &effect, const QColor &color) {
#ifdef Q_OS_LINUX
    const auto bus = lightingBuses().value(key);
    const int mode = modes.value(effect, -1);
    if (bus.isEmpty() || mode < 0 || (effect == "static" && !color.isValid()))
        return {};
    QFile file(bus);
    if (!openController(file))
        return {};
    const auto write = [&file](int reg, int value) {
        return transfer(file.handle(), I2C_SMBUS_WRITE, reg, value) >= 0;
    };
    if (effect == "static" && (!write(redRegister, color.red())
        || !write(greenRegister, color.green()) || !write(blueRegister, color.blue())))
        return {};
    if (!write(inputRegister, mode == 255) || (mode != 255 && !write(modeRegister, mode)))
        return {};
    const auto updated = readChannel(file.handle(), key);
    if (updated.value("effect") != effect || (effect == "static" && updated.value("color") != color.name()))
        return {};
    return updated;
#else
    Q_UNUSED(key)
    Q_UNUSED(effect)
    Q_UNUSED(color)
    return {};
#endif
}

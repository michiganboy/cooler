#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalServer>
#include <QLocalSocket>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QScopeGuard>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QtTest>

#include "backend.h"
#include "theme.h"
#include "translator.h"

namespace {

bool write(const QString &path, const QByteArray &contents) {
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(contents) == contents.size();
}

int lines(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll().count('\n') : 0;
}

// The window's item with this objectName. What a Repeater, ListView or Loader
// makes isn't a QObject child of the window, so findChild never finds it; walk
// the items instead. Popups aren't items: find those with findChild.
QQuickItem *item(QQuickItem *from, const QString &name) {
    for (auto *child : from->childItems()) {
        if (child->objectName() == name)
            return child;
        if (auto *found = item(child, name))
            return found;
    }
    return nullptr;
}

// A hyprctl that answers with response.json beside it and counts its calls.
QString fakeHyprctl(const QString &directory) {
    const QString command = directory + "/hyprctl";
    write(command, "#!/bin/bash\necho >> '" + directory.toUtf8() + "/calls'\ncat '" + directory.toUtf8()
                       + "/response.json'\n");
    QFile::setPermissions(command, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    return command;
}

QJsonObject readCatalog(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(file.readAll()).object() : QJsonObject();
}

// The placeholders in a text, sorted: %1 to %99, and the count (%n, %Ln).
QStringList placeholders(const QString &text) {
    static const QRegularExpression placeholder("%L?(?:[1-9][0-9]?|n)");
    QStringList found;
    for (auto it = placeholder.globalMatch(text); it.hasNext();)
        found << it.next().captured();
    found.sort();
    return found;
}

// Every text the sources hand to qsTr() or tr(), and whether a call passes it
// a count. It walks the code a token at a time, so a string never hides a
// comment or the other way round, C++'s adjacent literals join, and QML's
// single quotes count. A text that isn't a literal can't be in a catalog.
QMap<QString, bool> translatables(const QString &folder, QStringList *problems) {
    QMap<QString, bool> found;
    for (const QFileInfo &info : QDir(folder).entryInfoList({"*.qml", "*.js", "*.cpp", "*.h"}, QDir::Files)) {
        QFile file(info.filePath());
        if (!file.open(QIODevice::ReadOnly))
            continue;
        const QString code = QString::fromUtf8(file.readAll());
        qsizetype i = 0;
        auto literal = [&](QString *text) {
            const QChar quote = code[i++];
            for (; i < code.size() && code[i] != quote; ++i) {
                if (code[i] == '\\' && i + 1 < code.size()) {
                    const QChar escaped = code[++i];
                    const int digits = escaped == 'u' ? 4 : escaped == 'x' ? 2 : 0;
                    bool hex = false;
                    const ushort unit = code.mid(i + 1, digits).toUShort(&hex, 16);
                    if (digits && hex) {
                        *text += QChar(unit);
                        i += digits;
                    } else {
                        *text += escaped == 'n' ? QChar('\n') : escaped == 't' ? QChar('\t') : escaped;
                    }
                } else {
                    *text += code[i];
                }
            }
            ++i;
        };
        auto skipSpace = [&] {
            while (i < code.size() && code[i].isSpace())
                ++i;
        };
        while (i < code.size()) {
            const QChar c = code[i];
            if (code.mid(i, 2) == "//") {
                i = code.indexOf('\n', i);
                if (i < 0)
                    break;
            } else if (code.mid(i, 2) == "/*") {
                i = code.indexOf("*/", i + 2);
                if (i < 0)
                    break;
                i += 2;
            } else if (c == '"' || c == '\'') {
                QString skipped;
                literal(&skipped);
            } else if (c.isLetter() || c == '_') {
                const qsizetype start = i;
                while (i < code.size() && (code[i].isLetterOrNumber() || code[i] == '_'))
                    ++i;
                const QString word = code.mid(start, i - start);
                skipSpace();
                if ((word != "qsTr" && word != "tr") || i >= code.size() || code[i] != '(')
                    continue;
                ++i;
                skipSpace();
                if (i >= code.size() || (code[i] != '"' && code[i] != '\'')) {
                    *problems << info.fileName() + ": not a literal: " + code.mid(start, 40);
                    continue;
                }
                QString text;
                do {
                    literal(&text);
                    skipSpace();
                } while (i < code.size() && code[i] == '"');
                // The arguments after the text, to the call's closing parenthesis.
                int depth = 0, commas = 0;
                while (i < code.size()) {
                    const QChar d = code[i];
                    if (d == '"' || d == '\'') {
                        QString skipped;
                        literal(&skipped);
                        continue;
                    }
                    if (d == '(' || d == '[' || d == '{')
                        ++depth;
                    else if ((d == ')' || d == ']' || d == '}') && depth-- == 0)
                        break;
                    else if (d == ',' && depth == 0)
                        ++commas;
                    ++i;
                }
                found[text] = found.value(text) || commas >= 2;
            } else {
                ++i;
            }
        }
    }
    return found;
}

} // namespace

class CoolerTests : public QObject {
    Q_OBJECT

private slots:
    void initTestCase() { QQuickStyle::setStyle("Material"); }

    void validatesGeneratedGaugeAndHeadlessCommands() {
        const QJsonObject request{{"sensor", "gpu"}, {"background", "#000000"}, {"track", "#555555"},
                                  {"start", "#0088ff"}, {"end", "#45aaff"}};
        const auto gauge = Backend::parseLcdDesign(QJsonDocument(request).toJson());
        QCOMPARE(gauge.value("sensor").toInt(), 1);
        QCOMPARE(gauge.value("background").toString(), QString("#000000"));
        auto invalid = request;
        invalid.insert("start", "not a color");
        QVERIFY(Backend::parseLcdDesign(QJsonDocument(invalid).toJson()).isEmpty());
        QVERIFY(Backend::lcdAgentCommand("codex").contains("exec"));
        QCOMPARE(Backend::lcdAgentCommand("claude"), QStringList({"claude", "-p", "--no-session-persistence"}));
        QCOMPARE(Backend::lcdAgentCommand("opencode"), QStringList({"opencode", "run"}));
        QVERIFY(Backend::lcdAgentCommand("unknown").isEmpty());
    }

    void generatesLcdVisualsThroughIsolatedAgent() {
        if (!qEnvironmentVariableIsSet("COOLER_TEST_AGENT_ISOLATION"))
            QSKIP("Enable when Bubblewrap namespaces are available.");
        QTemporaryDir fixtures;
        QVERIFY(fixtures.isValid());
        const auto omarchy = fixtures.filePath("omarchy");
        const auto codex = fixtures.filePath("codex");
        QVERIFY(write(omarchy, "#!/bin/sh\nif [ \"$1\" = default ]; then printf 'codex\\n'; fi\n"));
        QVERIFY(write(codex, "#!/bin/sh\n"
            "sleep 0.2\ncase \"$*\" in\n"
            "  *MissingImage*) exit 0 ;;\n"
            "  *WallpaperSample*) case \"$*\" in *'--image /tmp/cooler-agent/wallpaper-reference.jpg'*'shuffled wallpaper texture samples'*'Create a new composition'*) "
            "test -s wallpaper-reference.jpg || exit 1 ;; *) exit 1 ;; esac ;;\n"
            "  *QuotaImage*) printf '%s' 'Image generation usage limit reached' ;;\n"
            "  *'A blue GPU gauge'*) case \"$*\" in *'fixture matte'*'accent #123456'*)"
            " printf '%s' '{\"sensor\":\"gpu\",\"background\":\"#101010\",\"track\":\"#555555\",\"start\":\"#123456\",\"end\":\"#45aaff\"}' ;;"
            " *) exit 1 ;; esac ;;\n"
            "  *'$imagegen'*lcd.png*) mkdir -p \"$HOME/.codex/generated_images/job\"; printf '%s' 'iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAIAAACQd1PeAAAADElEQVQI12NgYPgPAAEDAQDZqt2zAAAAAElFTkSuQmCC' | base64 -d > \"$HOME/.codex/generated_images/job/result.png\" ;;\n"
            "  *) printf '%s' '{\"sensor\":\"gpu\",\"background\":\"#101010\",\"track\":\"#555555\",\"start\":\"#0088ff\",\"end\":\"#45aaff\"}' ;;\n"
            "esac\n"));
        for (const auto &binary : {omarchy, codex})
            QVERIFY(QFile::setPermissions(binary, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner));

        const auto originalPath = qgetenv("PATH");
        auto restorePath = qScopeGuard([&] { qputenv("PATH", originalPath); });
        qputenv("PATH", QFile::encodeName(fixtures.path()) + ':' + originalPath);

        Backend backend(QUrl(), nullptr, fixtures.filePath("saved"));
        QVERIFY(QDir(fixtures.path()).mkdir("theme"));
        QVERIFY(write(fixtures.filePath("theme.name"), "fixture-matte\n"));
        QVERIFY(write(fixtures.filePath("theme/colors.toml"), "accent = \"#123456\"\n"));
        Theme theme(fixtures.path());
        Translator translator(fixtures.filePath("language"));
        QQmlApplicationEngine engine;
        engine.rootContext()->setContextProperty("translator", &translator);
        engine.rootContext()->setContextProperty("theme", &theme);
        engine.rootContext()->setContextProperty("backend", &backend);
        engine.load(QUrl("qrc:/Main.qml"));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(window);
        QVERIFY(QTest::qWaitForWindowExposed(window));
        QVERIFY(window->setProperty("section", 2));
        QTRY_VERIFY(!backend.busy());
        auto *dialog = window->findChild<QObject *>("aiDialog");
        QVERIFY(dialog);
        QVERIFY(QMetaObject::invokeMethod(dialog, "open"));
        QTRY_VERIFY(dialog->property("opened").toBool());
        auto *picker = item(window->contentItem(), "aiKind");
        auto *prompt = item(window->contentItem(), "aiPrompt");
        auto *generate = item(window->contentItem(), "generateLcdAction");
        auto *progress = item(window->contentItem(), "aiGenerationStatus");
        QVERIFY(picker && prompt && generate && progress);
        QVERIFY(picker->setProperty("currentIndex", 1));
        QVERIFY(prompt->setProperty("text", "A blue GPU gauge matching my Omarchy theme"));
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
                          generate->mapToScene(generate->boundingRect().center()).toPoint());
        QCOMPARE(backend.status(), QString("aiGenerating"));
        QVERIFY(dialog->property("opened").toBool());
        QVERIFY(progress->isVisible());
        QTRY_VERIFY(!dialog->property("visible").toBool());
        QCOMPARE(backend.status(), QString("aiReady"));
        QCOMPARE(backend.lcdDesign().value("sensor").toInt(), 1);
        QCOMPARE(backend.lcdDesign().value("start").toString(), QString("#123456"));

        QVERIFY(QMetaObject::invokeMethod(dialog, "open"));
        QTRY_VERIFY(dialog->property("opened").toBool());
        QVERIFY(picker->setProperty("currentIndex", 0));
        QVERIFY(prompt->setProperty("text", "MissingImage"));
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
                          generate->mapToScene(generate->boundingRect().center()).toPoint());
        QTRY_COMPARE(backend.status(), QString("aiNoImage"));
        QVERIFY(dialog->property("opened").toBool());
        QVERIFY(progress->property("text").toString().contains("did not produce an image"));
        QVERIFY(QMetaObject::invokeMethod(dialog, "close"));

        backend.generateLcd("image", "A blue sample");
        QTRY_VERIFY(!backend.busy());
        QCOMPARE(backend.status(), QString("aiReady"));
        QVERIFY(!backend.lcdMediaAnimated());
        QVERIFY(!backend.lcdMedia().isEmpty());
        QVERIFY(backend.savedGifs().isEmpty());
        QImage fixtureWallpaper(20, 10, QImage::Format_RGB32);
        fixtureWallpaper.fill(Qt::darkRed);
        QVERIFY(fixtureWallpaper.save(fixtures.filePath("wallpaper.png")));
        QVERIFY(QFile::link(fixtures.filePath("wallpaper.png"), fixtures.filePath("background")));
        QCOMPARE(theme.generationWallpaper(), fixtures.filePath("wallpaper.png"));
        QVERIFY(QMetaObject::invokeMethod(dialog, "open"));
        QTRY_VERIFY(dialog->property("opened").toBool());
        const auto *textures = item(window->contentItem(), "useWallpaperTextures");
        QVERIFY(textures);
        QVERIFY(!textures->property("checked").toBool());
        QVERIFY(QMetaObject::invokeMethod(dialog, "close"));
        backend.generateLcd("image", "WallpaperSample", theme.generationPalette(), theme.generationWallpaper());
        QTRY_COMPARE(backend.status(), QString("aiNoImage"));
        backend.generateLcd("image", "QuotaImage");
        QTRY_COMPARE(backend.status(), QString("aiImageLimit"));
    }

    void framesLcdMediaAndRecognizesGiphyLinks() {
        QCOMPARE(Backend::fitLcdMedia(QSize(640, 320), 1, 0, 0), QRect(0, 120, 480, 240));
        QCOMPARE(Backend::fitLcdMedia(QSize(640, 320), 2, 0.125, -0.25), QRect(-180, -120, 960, 480));
        QVERIFY(Backend::fitLcdMedia(QSize(), 1, 0, 0).isEmpty());

        const QUrl media("https://media.giphy.com/media/cZ7rmKfFYOvYI/giphy.gif");
        QCOMPARE(Backend::giphyMediaUrl("https://giphy.com/gifs/a-sample-cZ7rmKfFYOvYI"), media);
        QCOMPARE(Backend::giphyMediaUrl("https://media1.giphy.com/media/v1.abcd/cZ7rmKfFYOvYI/200.gif?cid=example"), media);
        QVERIFY(Backend::giphyMediaUrl("https://media.giphy.com.example.com/media/cZ7rmKfFYOvYI/giphy.gif").isEmpty());
        QVERIFY(Backend::giphyMediaUrl("https://giphy.com:444/gifs/cZ7rmKfFYOvYI").isEmpty());
    }

    void readsGiphySearchThumbnails() {
        const auto gif = [](const QString &title, const QString &url, const QString &thumbnail) {
            return QJsonObject{{"title", title}, {"url", url},
                               {"images", QJsonObject{{"fixed_width_small", QJsonObject{{"url", thumbnail}}}}}};
        };
        const QJsonArray entries{
            gif("A cat", "https://giphy.com/gifs/cat-ABC123", "https://media2.giphy.com/media/ABC123/100w_s.gif"),
            gif("Unexpected thumbnail", "https://giphy.com/gifs/dog-DEF456", "https://example.com/dog.gif")
        };
        const auto results = Backend::giphySearchResults(entries);
        QCOMPARE(results.size(), 1);
        QCOMPARE(results.first().toMap().value("title").toString(), QString("A cat"));
        QCOMPARE(results.first().toMap().value("link").toString(), QString("https://media.giphy.com/media/ABC123/giphy.gif"));
    }

    void savesAndRestoresGifFraming() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto source = dir.filePath("original.gif");
        QVERIFY(write(source, QByteArray::fromBase64("R0lGODlhAQABAIAAAAAAAP///yH5BAEAAAAALAAAAAABAAEAAAIBRAA7")));
        const auto saved = dir.filePath("saved-gifs");
        Backend backend(QUrl(), nullptr, saved);
        QVERIFY(backend.stageLcdMedia(QUrl::fromLocalFile(source), false, "Original name"));
        QCOMPARE(backend.savedGifs().size(), 1);
        QVERIFY(backend.saveGif("A favorite", 1.75, 0.2, -0.1));
        QVERIFY(backend.stageLcdMedia(QUrl::fromLocalFile(source), false, "Original name"));
        QCOMPARE(backend.lcdFraming().value("zoom").toDouble(), 1.75);
        QCOMPARE(backend.savedGifs().size(), 1);
        QVERIFY(QFile::remove(source));

        Backend reopened(QUrl(), nullptr, saved);
        const auto favorite = reopened.savedGifs().first().toMap();
        QCOMPARE(favorite.value("name").toString(), QString("A favorite"));
        QVERIFY(QFile::exists(favorite.value("media").toUrl().toLocalFile()));
        const auto id = favorite.value("id").toString();
        const auto framing = reopened.openSavedGif(id);
        QCOMPARE(framing.value("zoom").toDouble(), 1.75);
        QCOMPARE(framing.value("x").toDouble(), 0.2);
        QCOMPARE(framing.value("y").toDouble(), -0.1);
        QVERIFY(reopened.removeSavedGif(id));
        QVERIFY(reopened.savedGifs().isEmpty());
        QVERIFY(QFile::exists(reopened.lcdMedia().toLocalFile()));
    }

    void targetsLightingAndCoolingAcrossHubs() {
        QTcpServer server;
        QVERIFY(server.listen(QHostAddress::LocalHost));
        QList<QPair<QByteArray, QJsonObject>> writes;
        QByteArray lcdUpload;
        int refreshes = 0;
        auto hub = [](const QJsonObject &channels, const QJsonArray &modes, const QJsonObject &profiles) {
            return QJsonObject{{"Product", "iCUE LINK System Hub"}, {"GetDevice", QJsonObject{
                {"devices", channels}, {"GpuTemp", 48},
                {"DeviceProfile", QJsonObject{{"LCDModes", QJsonObject{{"1", 10}}}, {"LCDImages", QJsonObject{{"1", "Current"}}}}}, {"RGBModes", modes}, {"Rgb", QJsonObject{{"profiles", profiles}}}
            }}};
        };
        QTemporaryDir appliedImages;
        QVERIFY(appliedImages.isValid());
        const auto appliedPath = appliedImages.filePath("Current.gif");
        QVERIFY(write(appliedPath, QByteArray::fromBase64("R0lGODlhAQABAIAAAAAAAP///yH5BAEAAAAALAAAAAABAAEAAAIBRAA7")));
        const QJsonObject profiles{{"static", QJsonObject()}, {"wave", QJsonObject()},
                                   {"liquid-temperature", QJsonObject()}};
        const QJsonObject first{{"channelId", 1}, {"description", "Fan"}, {"HasSpeed", true}, {"rgb", "static"}, {"profile", "Normal"}, {"rpm", 1234}};
        const QJsonObject second{{"channelId", 2}, {"description", "Fan"}, {"HasSpeed", true}, {"rgb", "wave"}, {"rpm", 0}};
        const QJsonObject pump{{"channelId", 1}, {"AIO", true}, {"HasTemps", true}, {"temperature", 38.5}, {"rpm", 2300}, {"LCDSerial", "LCD"}, {"name", "iCUE LINK TITAN 360 LCD"}, {"rgb", "static"}};
        auto devices = QJsonDocument(QJsonObject{{"devices", QJsonObject{
            {"HubOne", hub({{"1", first}}, {"static", "wave", "liquid-temperature"}, profiles)},
            {"HubTwo", hub({{"1", pump}, {"2", second}}, {"static", "wave", "liquid-temperature"}, profiles)}
        }}}).toJson(QJsonDocument::Compact);
        connect(&server, &QTcpServer::newConnection, this, [&] {
            auto *socket = server.nextPendingConnection();
            connect(socket, &QTcpSocket::readyRead, socket, [&, socket, request = QByteArray()]() mutable {
                request += socket->readAll();
                const auto split = request.indexOf("\r\n\r\n");
                if (split < 0)
                    return;
                int length = 0;
                for (const auto &header : request.left(split).split('\n')) {
                    if (header.toLower().startsWith("content-length:"))
                        length = header.mid(15).trimmed().toInt();
                }
                if (request.size() < split + 4 + length)
                    return;

                const QByteArray path = request.split(' ').value(1);
                QByteArray body = "{\"status\":1}";
                if (path == "/api/devices/") {
                    ++refreshes;
                    body = devices;
                } else if (path == "/api/temperatures/graph/Normal") {
                    body = "{\"status\":1,\"data\":{\"1\":{\"sensor\":0,\"points\":[{\"x\":0,\"y\":35},{\"x\":90,\"y\":100}]}}}";
                } else if (path == "/api/lcd/upload") {
                    const auto payload = request.mid(split + 4, length);
                    const auto start = payload.indexOf("\r\n\r\n") + 4;
                    const auto boundary = payload.left(payload.indexOf("\r\n"));
                    const auto end = payload.indexOf("\r\n" + boundary, start);
                    lcdUpload = payload.mid(start, end - start);
                } else {
                    writes.append({path, QJsonDocument::fromJson(request.mid(split + 4, length)).object()});
                }
                socket->write("HTTP/1.1 200 OK\r\nConnection: close\r\nContent-Type: application/json\r\nContent-Length: "
                              + QByteArray::number(body.size()) + "\r\n\r\n" + body);
                socket->disconnectFromHost();
            });
        });

        QTemporaryDir savedGifs;
        QVERIFY(savedGifs.isValid());
        Backend backend(QUrl(QString("http://127.0.0.1:%1").arg(server.serverPort())), nullptr, savedGifs.path(), appliedImages.path());
        backend.refresh();
        QTRY_COMPARE(backend.channels().size(), 3);
        QCOMPARE(backend.coolant(), 38.5);
        QCOMPARE(backend.metrics().value("pump").toInt(), 2300);
        const auto fanReadings = backend.metrics().value("fans").toArray();
        QCOMPARE(fanReadings.size(), 2);
        QCOMPARE(fanReadings.at(0).toObject().value("rpm").toArray(), QJsonArray({1234}));
        QCOMPARE(fanReadings.at(1).toObject().value("rpm").toArray(), QJsonArray({0}));
        QCOMPARE(backend.lightingEffects("all"), QStringList({"static", "wave", "liquid-temperature"}));
        QVERIFY(backend.lightingEffects("HubTwo/1").contains("liquid-temperature"));

        backend.lighting("all", "wave", {});
        QTRY_VERIFY(!backend.busy());
        QCOMPARE(backend.status(), "applied");
        QCOMPARE(writes.size(), 2);
        QCOMPARE(writes.at(0).first, "/api/color");
        QCOMPARE(writes.at(0).second.value("deviceId").toString(), "HubOne");
        QCOMPARE(writes.at(0).second.value("channelIds").toArray(), QJsonArray({1}));
        QCOMPARE(writes.at(1).second.value("deviceId").toString(), "HubTwo");
        QCOMPARE(writes.at(1).second.value("channelIds").toArray(), QJsonArray({1, 2}));

        writes.clear();
        backend.lighting("all", "liquid-temperature", {});
        QTRY_VERIFY(!backend.busy());
        QCOMPARE(backend.status(), "applied");
        QCOMPARE(writes.size(), 1);
        QCOMPARE(writes.first().second.value("deviceId").toString(), "HubTwo");
        QCOMPARE(writes.first().second.value("channelIds").toArray(), QJsonArray({1, 2}));

        writes.clear();
        QVERIFY(backend.lightingEffects("hub/HubTwo").contains("liquid-temperature"));
        backend.lighting("hub/HubTwo", "wave", {});
        QTRY_VERIFY(!backend.busy());
        QCOMPARE(backend.status(), "applied");
        QCOMPARE(writes.size(), 1);
        QCOMPARE(writes.at(0).first, "/api/color");
        QCOMPARE(writes.at(0).second.value("deviceId").toString(), "HubTwo");
        QCOMPARE(writes.at(0).second.value("channelIds").toArray(), QJsonArray({1, 2}));

        writes.clear();
        backend.lighting("hub/HubTwo", "static", "#017fdd");
        QTRY_VERIFY(!backend.busy());
        QCOMPARE(backend.status(), "applied");
        QCOMPARE(writes.size(), 3);
        QCOMPARE(writes.at(0).second.value("deviceId").toString(), "HubTwo");
        QCOMPARE(writes.at(0).second.value("channelId").toInt(), 1);
        QCOMPARE(writes.at(1).second.value("deviceId").toString(), "HubTwo");
        QCOMPARE(writes.at(1).second.value("channelId").toInt(), 2);

        writes.clear();
        backend.lighting("all", "static", "#017fdd");
        QTRY_VERIFY(!backend.busy());
        QCOMPARE(backend.status(), "applied");
        QCOMPARE(writes.size(), 4);
        const QJsonObject expectedColor{{"red", 1}, {"green", 127}, {"blue", 221}};
        for (int i = 0; i < 3; ++i) {
            QCOMPARE(writes.at(i).first, "/api/color/setOverride");
            QCOMPARE(writes.at(i).second.value("startColor").toObject(), expectedColor);
        }
        QCOMPARE(writes.at(0).second.value("deviceId").toString(), "HubOne");
        QCOMPARE(writes.at(1).second.value("deviceId").toString(), "HubTwo");
        QCOMPARE(writes.at(1).second.value("channelId").toInt(), 1);
        QCOMPARE(writes.at(2).second.value("channelId").toInt(), 2);
        QCOMPARE(writes.at(3).first, "/api/color");
        QCOMPARE(writes.at(3).second.value("profile").toString(), "static");
        QCOMPARE(writes.at(3).second.value("channelId").toInt(), 2);

        writes.clear();
        backend.preset("all", 2);
        QTRY_VERIFY(!backend.busy());
        QCOMPARE(backend.status(), "applied");
        QCOMPARE(writes.size(), 2);
        QCOMPARE(writes.at(0).first, "/api/speed");
        QCOMPARE(writes.at(0).second.value("deviceId").toString(), "HubOne");
        QCOMPARE(writes.at(0).second.value("channelIds").toArray(), QJsonArray({1}));
        QCOMPARE(writes.at(1).second.value("deviceId").toString(), "HubTwo");
        QCOMPARE(writes.at(1).second.value("channelIds").toArray(), QJsonArray({2}));
        QCOMPARE(writes.at(1).second.value("profile").toString(), "Performance");

        writes.clear();
        backend.fanSettings("hub/HubTwo", true, 55, 0, 0);
        QTRY_VERIFY(!backend.busy());
        QCOMPARE(backend.status(), "applied");
        QCOMPARE(writes.size(), 3);
        QCOMPARE(writes.at(0).first, "/api/temperatures/new");
        QCOMPARE(writes.at(1).first, "/api/temperatures/updateGraph");
        QCOMPARE(writes.at(2).first, "/api/speed");
        QCOMPARE(writes.at(2).second.value("deviceId").toString(), "HubTwo");
        QCOMPARE(writes.at(2).second.value("channelIds").toArray(), QJsonArray({2}));
        QCOMPARE(writes.at(2).second.value("profile").toString(), "CoolerFixed55");

        QTemporaryDir dir;
        Theme theme(dir.path());
        Translator translator(dir.path() + "/language");
        QQmlApplicationEngine engine;
        engine.rootContext()->setContextProperty("translator", &translator);
        engine.rootContext()->setContextProperty("theme", &theme);
        engine.rootContext()->setContextProperty("backend", &backend);
        engine.load(QUrl("qrc:/Main.qml"));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(window);
        QVERIFY(QTest::qWaitForWindowExposed(window));
        window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(window));
        auto *tabScrollBar = item(window->contentItem(), "tabScrollBar");
        QVERIFY(tabScrollBar);
        QTRY_VERIFY(tabScrollBar->isVisible());
        QTRY_VERIFY(tabScrollBar->property("size").toReal() < 1);
        QVERIFY(tabScrollBar->height() > window->height() / 2);
        QVERIFY(tabScrollBar->mapToScene(QPointF()).x() > window->width() - 24);
        auto *targetPicker = item(window->contentItem(), "lightingTargetPicker");
        QVERIFY(targetPicker);
        QTRY_COMPARE(targetPicker->property("count").toInt(), 6);
        const QStringList expectedTargets{
            "All lighting", "Hub 1 · All lighting", "Hub 1 · Channel 1 · ",
            "Hub 2 · All lighting", "Hub 2 · Channel 1 · iCUE LINK TITAN 360 LCD", "Hub 2 · Channel 2 · "
        };
        for (int index = 0; index < expectedTargets.size(); ++index) {
            QString entry;
            QVERIFY(QMetaObject::invokeMethod(targetPicker, "textAt", Q_RETURN_ARG(QString, entry), Q_ARG(int, index)));
            QCOMPARE(entry, expectedTargets.at(index));
        }

        auto *picker = item(window->contentItem(), "effectPicker");
        auto *timer = window->findChild<QObject *>("hardwareRefresh");
        QVERIFY(picker && timer);
        auto *popup = picker->property("popup").value<QObject *>();
        QVERIFY(popup);
        QTRY_VERIFY(picker->isEnabled());
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
                          picker->mapToScene(picker->boundingRect().center()).toPoint());
        QTRY_VERIFY(popup->property("opened").toBool());

        timer->setProperty("interval", 50);
        const int beforeMenu = refreshes;
        QTest::qWait(200);
        QCOMPARE(refreshes, beforeMenu);
        QVERIFY(popup->property("opened").toBool());

        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!popup->property("visible").toBool());
        QTRY_VERIFY(refreshes > beforeMenu);

        auto *firstPreview = item(window->contentItem(), "lightingMonitor/HubOne/1");
        auto *secondPreview = item(window->contentItem(), "lightingMonitor/HubTwo/2");
        QVERIFY(firstPreview && secondPreview);
        QVERIFY(window->setProperty("lightingTarget", "hub/HubOne"));
        QVERIFY(window->setProperty("effectId", "wave"));
        QCOMPARE(firstPreview->property("previewEffect").toString(), QString("wave"));
        QCOMPARE(secondPreview->property("previewEffect").toString(), QString("off"));
        auto *previewLed = item(window->contentItem(), "lightingMonitor/HubOne/1/led");
        QVERIFY(previewLed);
        const auto initialLedColor = previewLed->property("color").value<QColor>();
        QTRY_VERIFY(firstPreview->property("previewTime").toDouble() > 0.0);
        QTRY_VERIFY(previewLed->property("color").value<QColor>() != initialLedColor);
        QVERIFY(window->setProperty("lightingTarget", "all"));

        QString effect;
        QVERIFY(QMetaObject::invokeMethod(picker, "textAt", Q_RETURN_ARG(QString, effect), Q_ARG(int, 1)));
        QCOMPARE(effect, QString("Theme accent"));
        QVERIFY(QMetaObject::invokeMethod(picker, "activated", Q_ARG(int, 1)));
        QCOMPARE(window->property("effectId").toString(), QString("theme-accent"));
        const auto accent = theme.accent();
        QCOMPARE(window->property("previewColor").value<QColor>(), accent);
        QCOMPARE(firstPreview->property("first").value<QColor>(), accent);
        QCOMPARE(secondPreview->property("first").value<QColor>(), accent);
        QCOMPARE(previewLed->property("color").value<QColor>(), accent);
        QTRY_VERIFY(!backend.busy());
        writes.clear();
        QVERIFY(QMetaObject::invokeMethod(window, "applyLighting"));
        QTRY_VERIFY(!backend.busy());
        QCOMPARE(writes.size(), 4);
        const QJsonObject accentRgb{{"red", accent.red()}, {"green", accent.green()}, {"blue", accent.blue()}};
        QCOMPARE(writes.at(0).first, "/api/color/setOverride");
        QCOMPARE(writes.at(0).second.value("startColor").toObject(), accentRgb);
        QCOMPARE(writes.at(3).second.value("profile").toString(), QString("static"));

        QTest::keyClick(window, Qt::Key_F);
        QCOMPARE(window->property("fanTarget").toString(), QString("all"));
        QVERIFY(window->property("mixedFanProfiles").toBool());

        QVERIFY(window->setProperty("fanTarget", "HubOne/1"));
        QTRY_COMPARE(backend.fanCurve().size(), 2);
        QCOMPARE(backend.fanCurveSensor(), 0);
        QCOMPARE(backend.fanCurve().first().toMap().value("y").toDouble(), 35.0);
        QCOMPARE(backend.fanCurve().last().toMap().value("x").toDouble(), 90.0);

        auto *runningFan = item(window->contentItem(), "fanMonitor/HubOne/1");
        auto *stoppedFan = item(window->contentItem(), "fanMonitor/HubTwo/2");
        QVERIFY(runningFan && stoppedFan);
        QCOMPARE(firstPreview->property("spinSpeed").toDouble(), runningFan->property("spinSpeed").toDouble());
        QCOMPARE(runningFan->property("speedText").toString(), QString("1,234 RPM"));
        QCOMPARE(stoppedFan->property("speedText").toString(), QString("0 RPM"));
        QVERIFY(runningFan->property("running").toBool());
        QVERIFY(!stoppedFan->property("running").toBool());
        QVERIFY(!item(window->contentItem(), "fanMonitor/HubTwo/1"));
        auto *runningRotor = item(window->contentItem(), "fanMonitor/HubOne/1/rotor");
        auto *stoppedRotor = item(window->contentItem(), "fanMonitor/HubTwo/2/rotor");
        QVERIFY(runningRotor && stoppedRotor);
        const double initialAngle = runningRotor->rotation();
        QTRY_VERIFY(runningRotor->rotation() != initialAngle);
        QCOMPARE(stoppedRotor->rotation(), 0.0);

        const double initialSpinSpeed = runningFan->property("spinSpeed").toDouble();
        const int beforeRpmRefresh = refreshes;
        devices.replace("\"rpm\":1234", "\"rpm\":2000");
        QTRY_VERIFY(refreshes > beforeRpmRefresh);
        QTRY_COMPARE(runningFan->property("speedText").toString(), QString("2,000 RPM"));
        QVERIFY(runningFan->property("spinSpeed").toDouble() > initialSpinSpeed);
        QCOMPARE(item(window->contentItem(), "fanMonitor/HubOne/1"), runningFan);

        QQuickWindow other;
        other.resize(100, 100);
        other.show();
        other.requestActivate();
        QTRY_VERIFY(!window->isActive());
        QVERIFY(runningFan->property("running").toBool());

        const double beforeHover = runningRotor->rotation();
        QTest::mouseMove(window, runningRotor->mapToScene(runningRotor->boundingRect().center()).toPoint());
        QTRY_VERIFY(runningRotor->rotation() != beforeHover);
        QCOMPARE(stoppedRotor->rotation(), 0.0);

        window->requestActivate();
        QTRY_VERIFY(window->isActive());
        QTest::keyClick(window, Qt::Key_L);
        QTRY_VERIFY(!runningFan->property("running").toBool());

        timer->setProperty("interval", 4000);
        QTest::keyClick(window, Qt::Key_D);
        QCOMPARE(window->property("section").toInt(), 2);
        const auto *lcdName = item(window->contentItem(), "lcdDeviceName");
        const auto *lcdPicker = item(window->contentItem(), "lcdChannelPicker");
        auto *preview = item(window->contentItem(), "lcdPreview");
        QVERIFY(lcdName && lcdPicker && preview);
        QCOMPARE(lcdName->property("text").toString(), QString("iCUE LINK TITAN 360 LCD"));
        QVERIFY(!lcdPicker->isVisible());
        QCOMPARE(preview->property("media").toUrl(), QUrl::fromLocalFile(appliedPath));
        QVERIFY(preview->property("showingImage").toBool());
        QVERIFY(preview->property("animated").toBool());
        QVERIFY(!preview->property("editable").toBool());
        QVERIFY(window->setProperty("lcdDraftMode", 3));
        QVERIFY(preview->property("reading").toString().contains("48"));
        QVERIFY(window->setProperty("lcdDraftMode", 6));
        QVERIFY(preview->property("reading").toString().contains("48"));


        const auto sourcePath = dir.filePath("framing.png");
        QImage source(400, 200, QImage::Format_RGB32);
        source.fill(Qt::red);
        QVERIFY(source.save(sourcePath));
        QVERIFY(backend.stageLcdMedia(QUrl::fromLocalFile(sourcePath)));
        QVERIFY(preview->property("editable").toBool());
        auto *overlayPicker = item(window->contentItem(), "lcdOverlayPicker");
        QVERIFY(overlayPicker);
        auto *overlayMenu = overlayPicker->property("popup").value<QObject *>();
        QVERIFY(overlayMenu);
        QTRY_VERIFY(overlayPicker->isEnabled());
        QVERIFY(QMetaObject::invokeMethod(overlayMenu, "open"));
        QTRY_VERIFY(overlayMenu->property("opened").toBool());
        timer->setProperty("interval", 50);
        const int beforeOverlayMenu = refreshes;
        QTest::qWait(200);
        QCOMPARE(refreshes, beforeOverlayMenu);
        QVERIFY(overlayMenu->property("opened").toBool());

        const auto *gpuOverlay = item(window->contentItem(), "lcdOverlayPicker/row/4");
        QVERIFY(gpuOverlay);
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
                          gpuOverlay->mapToScene(gpuOverlay->boundingRect().center()).toPoint());
        QCOMPARE(window->property("lcdOverlayChoice").toInt(), 3);
        QTRY_VERIFY(!overlayMenu->property("visible").toBool());
        QTRY_VERIFY(refreshes > beforeOverlayMenu);
        timer->setProperty("interval", 4000);
        QVERIFY(window->setProperty("lcdOverlayChoice", -1));
        QCOMPARE(preview->property("mediaRect").toRect(), QRect(0, 120, 480, 240));
        QVERIFY(preview->setProperty("zoom", 2.0));
        QVERIFY(preview->setProperty("panY", 0.25));
        QCOMPARE(preview->property("mediaRect").toRect(), QRect(-240, 120, 960, 480));
        const auto screenshotPixel = [window, preview](const QPointF &point) {
            const auto screenshot = window->grabWindow();
            const auto pixel = (preview->mapToScene(point) * screenshot.devicePixelRatio()).toPoint();
            return screenshot.rect().contains(pixel) ? screenshot.pixelColor(pixel) : QColor();
        };
        QTRY_VERIFY(screenshotPixel(preview->boundingRect().center()).red() > 245);
        QVERIFY(screenshotPixel(QPointF(12, preview->height() - 12)).red() < 245);


        if (!QStandardPaths::findExecutable("ffmpeg").isEmpty()) {
            QTRY_VERIFY(!backend.busy());
            writes.clear();
            backend.applyLcdImage(window->property("lcdIndex").toInt(), 2, 0, 0.25);
            QTRY_VERIFY(!backend.busy());
            QCOMPARE(backend.status(), QString("applied"));
            const auto frame = QImage::fromData(lcdUpload, "JPEG");
            QCOMPARE(frame.size(), QSize(480, 480));
            QVERIFY(frame.pixelColor(240, 100).red() < 5);
            QVERIFY(frame.pixelColor(240, 140).red() > 245);
            QCOMPARE(writes.size(), 2);
            QCOMPARE(writes.at(0).first, QByteArray("/api/lcd/image"));
            QCOMPARE(writes.at(1).first, QByteArray("/api/lcd"));
            QCOMPARE(writes.at(1).second.value("mode").toInt(), 10);

            QVERIFY(window->setProperty("lcdOverlayChoice", 6));
            QCOMPARE(preview->property("readings").toList().size(), 2);
            auto *content = item(window->contentItem(), "mainContent");
            QVERIFY(content);
            QTRY_VERIFY2(content->property("contentHeight").toReal() <= content->height() + 1,
                         qPrintable(QString("LCD content %1 exceeds viewport %2 at %3×%4")
                             .arg(content->property("contentHeight").toReal()).arg(content->height())
                             .arg(window->width()).arg(window->height())));
            QTRY_VERIFY(!tabScrollBar->isVisible());
            const QSize standardSize = window->size();
            window->resize(window->minimumWidth(), window->minimumHeight());
            QTRY_VERIFY2(content->property("contentHeight").toReal() <= content->height() + 1,
                         qPrintable(QString("LCD content %1 exceeds viewport %2 at %3×%4")
                             .arg(content->property("contentHeight").toReal()).arg(content->height())
                             .arg(window->width()).arg(window->height())));
            window->resize(standardSize);
            auto *position = item(window->contentItem(), "lcdOverlayPosition");
            QVERIFY(position && position->isVisible());
            QVERIFY(position->setProperty("value", 82));
            QVERIFY(QMetaObject::invokeMethod(position, "moved"));
            QCOMPARE(preview->property("overlayMargin").toInt(), 82);
            auto *resetPosition = item(window->contentItem(), "resetLcdOverlayPosition");
            QVERIFY(resetPosition && resetPosition->isEnabled());
            QVERIFY(QMetaObject::invokeMethod(resetPosition, "clicked"));
            QCOMPARE(preview->property("overlayMargin").toInt(), 60);
            QCOMPARE(position->property("value").toInt(), 60);
            QVERIFY(!resetPosition->isEnabled());
            QVERIFY(position->setProperty("value", 82));
            QVERIFY(QMetaObject::invokeMethod(position, "moved"));
            writes.clear();
            backend.applyLcdImage(window->property("lcdIndex").toInt(), 2, 0, 0.25, 6, false,
                                  window->property("lcdOverlayMargin").toInt());
            QTRY_VERIFY(!backend.busy());
            QCOMPARE(backend.status(), QString("applied"));
            QCOMPARE(QImage::fromData(lcdUpload, "GIF").size(), QSize(480, 480));
            QCOMPARE(writes.size(), 2);
            QCOMPARE(writes.at(0).first, QByteArray("/api/lcd/modes"));
            const auto profile = writes.at(0).second;
            QCOMPARE(profile.value("profileId").toInt(), 102);
            QCOMPARE(profile.value("margin").toInt(), 82);
            QVERIFY(!profile.value("backgroundImage").toString().isEmpty());
            const auto sensors = profile.value("sensors").toObject();
            QCOMPARE(sensors.value("0").toObject().value("sensor").toInt(-1), 0);
            QCOMPARE(sensors.value("1").toObject().value("sensor").toInt(-1), 1);
            QVERIFY(!sensors.value("2").toObject().value("enabled").toBool());
            QCOMPARE(writes.at(1).first, QByteArray("/api/lcd"));
            QCOMPARE(writes.at(1).second.value("mode").toInt(), 102);
        }

        const auto animation = dir.filePath("two-frames.gif");
        QVERIFY(write(animation, QByteArray::fromBase64(
            "R0lGODlhAQABAPAAAP8AAAAAACH/C05FVFNDQVBFMi4wAwEAAAAh+QQAKAAAACwAAAAAAQABAAACAkQBACH5BAAoAAAALAAAAAABAAEAgAAA/wAAAAICRAEAOw==")));
        QVERIFY(backend.stageLcdMedia(QUrl::fromLocalFile(animation)));
        QVERIFY(backend.saveGif("Two frames", 1.5, 0.2, -0.1));
        auto *openGallery = item(window->contentItem(), "openSavedGifs");
        QVERIFY(openGallery);
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
                          openGallery->mapToScene(openGallery->boundingRect().center()).toPoint());
        const auto animationProperty = [window](const char *name) {
            const auto *thumbnail = item(window->contentItem(), "savedGifAnimation");
            return thumbnail ? thumbnail->property(name).toInt() : -1;
        };
        QTRY_COMPARE(animationProperty("frameCount"), 2);
        const int initialFrame = animationProperty("currentFrame");
        QTRY_VERIFY(animationProperty("currentFrame") >= 0 && animationProperty("currentFrame") != initialFrame);
        auto *thumbnail = item(window->contentItem(), "savedGifAnimation");
        QVERIFY(thumbnail);
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
                          thumbnail->mapToScene(thumbnail->boundingRect().center()).toPoint());
        QCOMPARE(preview->property("zoom").toDouble(), 1.5);
        QCOMPARE(preview->property("panX").toDouble(), 0.2);
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
                          openGallery->mapToScene(openGallery->boundingRect().center()).toPoint());
        QTRY_VERIFY(item(window->contentItem(), "deleteSavedGif"));
        auto *deleteIcon = item(window->contentItem(), "deleteSavedGif");
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
                          deleteIcon->mapToScene(deleteIcon->boundingRect().center()).toPoint());
        QTRY_VERIFY(item(window->contentItem(), "confirmDeleteSavedGif"));
        QCOMPARE(backend.savedGifs().size(), 1);
        QTest::keyClick(window, Qt::Key_Escape);
        QCOMPARE(backend.savedGifs().size(), 1);
        QTRY_VERIFY(item(window->contentItem(), "deleteSavedGif"));
        deleteIcon = item(window->contentItem(), "deleteSavedGif");
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
                          deleteIcon->mapToScene(deleteIcon->boundingRect().center()).toPoint());
        QTRY_VERIFY(item(window->contentItem(), "confirmDeleteSavedGif"));
        auto *confirmDelete = item(window->contentItem(), "confirmDeleteSavedGif");
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
                          confirmDelete->mapToScene(confirmDelete->boundingRect().center()).toPoint());
        QTRY_VERIFY(backend.savedGifs().isEmpty());
    }

    void readsCpuPackageTemperature() {
        QTemporaryDir dir;
        QVERIFY(QDir(dir.path()).mkdir("hwmon7"));
        auto save = [&](const QString &name, const QByteArray &data) {
            QFile file(dir.path() + "/hwmon7/" + name);
            return file.open(QIODevice::WriteOnly) && file.write(data) == data.size();
        };
        QCOMPARE(Backend::readCpu(dir.path()), -1.0);
        QVERIFY(save("name", "k10temp\n"));
        QVERIFY(save("temp1_label", "Tctl\n"));
        QVERIFY(save("temp1_input", "47500\n"));
        QVERIFY(save("temp2_input", "89000\n"));
        QCOMPARE(Backend::readCpu(dir.path()), 47.5);
    }

    void readsDiscreteGpuEdgeTemperature() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto addGpu = [&](const QString &name, const QByteArray &vram, const QByteArray &temperature) {
            const auto path = dir.filePath(name);
            return QDir().mkpath(path + "/device")
                && write(path + "/name", "amdgpu\n")
                && write(path + "/device/mem_info_vram_total", vram)
                && write(path + "/temp1_label", "edge\n")
                && write(path + "/temp1_input", temperature)
                && write(path + "/temp2_input", "91000\n");
        };
        QCOMPARE(Backend::readGpu(dir.path()), -1.0);
        QVERIFY(addGpu("hwmon0", "2147483648\n", "41000\n"));
        QVERIFY(addGpu("hwmon1", "17179869184\n", "57500\n"));
        QCOMPARE(Backend::readGpu(dir.path()), 57.5);
    }

    void themeFallsBack() {
        QTemporaryDir dir;
        Theme theme(dir.path());
        QCOMPARE(theme.accent(), QColor("#FFD60A"));
        QCOMPARE(theme.accentForeground(), QColor("black"));
        QVERIFY(!theme.light());
        QCOMPARE(theme.radius(), 0);
    }

    void themeReadsThePalette() {
        QTemporaryDir dir;
        QVERIFY(QDir(dir.path()).mkpath("theme"));
        QVERIFY(write(dir.path() + "/theme/colors.toml", "mode = \"light\"\n"
                                                         "theme_type = \"dark\"\n"
                                                         "accent = \"#112233\"\n"
                                                         "bg = #fafafa # paper\n"
                                                         "foreground = '#202020'\n"
                                                         "color1 = \"#aa0000\"\n"));

        QVERIFY(write(dir.filePath("theme.name"), "sample-matte\n"));
        Theme theme(dir.path());
        QCOMPARE(theme.accent(), QColor("#112233"));
        QCOMPARE(theme.accentForeground(), QColor("white"));
        QCOMPARE(theme.background(), QColor("#fafafa"));
        QCOMPARE(theme.foreground(), QColor("#202020"));
        QCOMPARE(theme.colors().value("red").value<QColor>(), QColor("#aa0000"));
        const auto palette = theme.generationPalette();
        QVERIFY(palette.startsWith("sample matte (light)."));
        QVERIFY(palette.contains("background #fafafa"));
        QVERIFY(palette.contains("accent #112233"));
        QVERIFY(write(dir.filePath("theme.name"), "another-theme\n"));
        QTRY_VERIFY(theme.generationPalette().startsWith("another theme (light)."));
        QVERIFY(theme.light());
    }

    void themeAsksHyprlandAgainOnlyWhenItReloads() {
        // The fake Hyprland lives outside the theme directory, whose changes
        // the Theme also follows.
        QTemporaryDir dir, hypr;
        const QString command = fakeHyprctl(hypr.path());
        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":4}"));
        QLocalServer events;
        QVERIFY(events.listen(hypr.filePath("events.sock")));

        // Once on start, and once more when the event socket connects.
        Theme theme(dir.path(), nullptr, command, events.fullServerName());
        QTRY_VERIFY(events.hasPendingConnections());
        QLocalSocket *hyprland = events.nextPendingConnection();
        QTRY_COMPARE(lines(hypr.filePath("calls")), 2);
        QTRY_COMPARE(theme.radius(), 4);

        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":10}"));
        QTest::qWait(300);
        QCOMPARE(lines(hypr.filePath("calls")), 2);
        // Events arrive in pieces; only a whole configreloaded line counts.
        hyprland->write("activewindow>>kitty,~\nconfigrel");
        hyprland->flush();
        QTest::qWait(100);
        QCOMPARE(lines(hypr.filePath("calls")), 2);
        hyprland->write("oaded>>\n");
        QTRY_COMPARE(theme.radius(), 10);
        QCOMPARE(lines(hypr.filePath("calls")), 3);
    }

    void themeReachesHyprlandOnceItListens() {
        QTemporaryDir dir, hypr;
        const QString command = fakeHyprctl(hypr.path());
        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":4}"));
        Theme theme(dir.path(), nullptr, command, hypr.filePath("events.sock"));
        QTRY_COMPARE(theme.radius(), 4);

        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":8}"));
        QLocalServer events;
        QVERIFY(events.listen(hypr.filePath("events.sock")));
        QTRY_VERIFY_WITH_TIMEOUT(events.hasPendingConnections(), 5000);
        QTRY_COMPARE(theme.radius(), 8);
    }

    void translatorFallsBackToEnglish() {
        QTemporaryDir dir;
        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.language(), QString("en"));
        QVERIFY(translator.translate("Main", "Save").isNull());
    }

    void translatorFollowsTheLanguageFile() {
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/language", "pt-BR\n"));
        QVERIFY(write(dir.path() + "/pt.json", R"({"Save": "Guardar", "Open": "Abrir"})"));
        QVERIFY(write(dir.path() + "/pt-BR.json", R"({"Save": "Salvar"})"));

        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.language(), QString("pt-BR"));
        QCOMPARE(translator.translate("Main", "Save"), QString("Salvar"));
        QCOMPARE(translator.translate("Main", "Open"), QString("Abrir"));
        QVERIFY(translator.translate("Main", "Quit").isNull());
    }

    void translatorSeesAFirstPick() {
        // Before the first pick there is no ~/.config/omarchy to watch.
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/da.json", R"({"Save": "Gem"})"));
        Translator translator(dir.path() + "/omarchy/language", dir.path());
        QVERIFY(QDir(dir.path()).mkpath("omarchy"));
        QVERIFY(write(dir.path() + "/omarchy/language", "da\n"));
        QTRY_COMPARE(translator.translate("Main", "Save"), QString("Gem"));
    }

    void translatorPicksPluralForms() {
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/language", "ru\n"));
        QVERIFY(write(dir.path() + "/en.json", R"({"%n clips": {"one": "%n clip", "other": "%n clips"},
                                                   "%n files": {"one": "%n file", "other": "%n files"}})"));
        QVERIFY(write(dir.path() + "/ru.json", R"({"%n clips": {"one": "%n клип", "few": "%n клипа", "many": "%n клипов", "other": "%n клипа"}})"));

        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.translate("Main", "%n clips", nullptr, 21), QString("%n клип"));
        QCOMPARE(translator.translate("Main", "%n clips", nullptr, 22), QString("%n клипа"));
        QCOMPARE(translator.translate("Main", "%n clips", nullptr, 25), QString("%n клипов"));
        // An untranslated counted string falls back to English, with English rules.
        QCOMPARE(translator.translate("Main", "%n files", nullptr, 21), QString("%n files"));
    }

    void englishCatalogListsEveryString() {
        // en.json is what translators work from: every text the sources
        // translate is in it, as itself or, when counted, as its English
        // plural forms, and nothing else is.
        const QString sources = QFileInfo(QFINDTESTDATA("../src/Main.qml")).absolutePath();
        QStringList problems;
        const QMap<QString, bool> used = translatables(sources, &problems);
        const QJsonObject english = readCatalog(sources + "/i18n/en.json");
        for (auto it = used.begin(); it != used.end(); ++it) {
            const QJsonValue value = english.value(it.key());
            if (value.isUndefined())
                problems << "missing from en.json: " + it.key();
            else if (it.value() && (value.toObject().keys() != QStringList{"one", "other"}
                                    || value.toObject().value("other").toString() != it.key()))
                problems << "counted, so needs its one and other forms: " + it.key();
            else if (!it.value() && value.toString() != it.key())
                problems << "should be itself: " + it.key();
        }
        for (const QString &key : english.keys())
            if (!used.contains(key))
                problems << "in en.json but no source translates it: " + key;
        QVERIFY2(problems.isEmpty(), qPrintable(problems.join('\n')));
    }

    void catalogsMatchTheEnglishOne() {
        // A catalog may lack a string (it shows in English meanwhile), but what
        // it has translates something in en.json, with the same placeholders,
        // and a counted string has every form its language uses.
        const QString folder = QFileInfo(QFINDTESTDATA("../src/i18n/en.json")).absolutePath();
        const QJsonObject english = readCatalog(folder + "/en.json");
        QStringList problems;
        for (const QFileInfo &file : QDir(folder).entryInfoList({"*.json"}, QDir::Files)) {
            const QString code = file.completeBaseName();
            const QJsonObject catalog = readCatalog(file.filePath());
            if (catalog.isEmpty())
                problems << code + ": not a JSON object, or empty";
            // Some languages reach a form only at a million ("many" in French).
            QSet<QString> categories{"other", Translator::pluralCategory(code, 1000000)};
            for (long long n = 0; n <= 1000; ++n)
                categories << Translator::pluralCategory(code, n);
            for (auto it = catalog.begin(); it != catalog.end(); ++it) {
                const QString where = code + ": " + it.key() + ": ";
                const QJsonValue source = english.value(it.key());
                if (source.isUndefined()) {
                    problems << where + "not in en.json";
                } else if (source.isString()) {
                    if (!it.value().isString() || it.value().toString().isEmpty())
                        problems << where + "needs a translation";
                    else if (placeholders(it.value().toString()) != placeholders(it.key()))
                        problems << where + "has other placeholders than the English";
                } else {
                    const QJsonObject forms = it.value().toObject();
                    const QStringList wanted = placeholders(source.toObject().value("other").toString());
                    for (const QString &category : categories)
                        if (forms.value(category).toString().isEmpty())
                            problems << where + "needs its " + category + " form";
                    // A form other than "other" may say its number in words.
                    for (auto form = forms.begin(); form != forms.end(); ++form) {
                        const QStringList has = placeholders(form.value().toString());
                        QStringList needed = wanted;
                        if (form.key() != "other")
                            needed.removeIf([&](const QString &p) { return p.endsWith('n') && !has.contains(p); });
                        if (has != needed)
                            problems << where + form.key() + " has other placeholders than the English";
                    }
                }
            }
        }
        QVERIFY2(problems.isEmpty(), qPrintable(problems.join('\n')));
    }

    void windowLoadsAndAnswersTheKeyboard() {
        // A temp language and theme, so the test never depends on the desktop's.
        QTemporaryDir dir;
        Translator translator(dir.path() + "/language");
        QCoreApplication::installTranslator(&translator);
        Theme theme(dir.path());
        Backend backend(QUrl("http://127.0.0.1:1"));

        QQmlApplicationEngine engine;
        QStringList warnings;
        connect(&engine, &QQmlEngine::warnings, this, [&](const QList<QQmlError> &errors) {
            for (const auto &error : errors)
                warnings << error.toString();
        });
        engine.rootContext()->setContextProperty("translator", &translator);
        engine.rootContext()->setContextProperty("theme", &theme);
        engine.rootContext()->setContextProperty("backend", &backend);
        engine.load(QUrl("qrc:/Main.qml"));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(window);
        QVERIFY(QTest::qWaitForWindowExposed(window));
        window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(window));

        QVERIFY(item(window->contentItem(), "status"));
        auto *settings = item(window->contentItem(), "settingsButton");
        QVERIFY(settings && settings->isVisible());
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
                          settings->mapToScene(settings->boundingRect().center()).toPoint());
        QTRY_COMPARE(window->property("section").toInt(), 3);
        auto *key = item(window->contentItem(), "settingsGiphyKey");
        QVERIFY(key && key->isVisible());
        QVERIFY(key->setProperty("text", "test-entry"));
        auto *uninstall = item(window->contentItem(), "uninstallButton");
        auto *confirm = window->findChild<QObject *>("confirmUninstall");
        QVERIFY(uninstall && confirm);
        QTRY_VERIFY(uninstall->isEnabled());
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
                          uninstall->mapToScene(uninstall->boundingRect().center()).toPoint());
        QTRY_VERIFY(confirm->property("opened").toBool());
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!confirm->property("visible").toBool());
        QVERIFY(window->isVisible());
        QVERIFY(window->setProperty("section", 0));
        QCOMPARE(key->property("text").toString(), QString());


        auto *help = window->findChild<QObject *>("help");
        QTest::keyClick(window, '?');
        QTRY_VERIFY(help->property("opened").toBool());
        // A Material popup animates out: `opened` drops at once, `visible` after.
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!help->property("visible").toBool());

        auto *hex = item(window->contentItem(), "hexField");
        auto *red = item(window->contentItem(), "redField");
        auto *green = item(window->contentItem(), "greenField");
        auto *blue = item(window->contentItem(), "blueField");
        QVERIFY(hex && red && green && blue);
        hex->setProperty("text", "#127f3");
        hex->setProperty("cursorPosition", 6);
        hex->forceActiveFocus();
        QTest::keyClick(window, Qt::Key_4);
        QCOMPARE(red->property("text").toString(), QString("18"));
        QCOMPARE(green->property("text").toString(), QString("127"));
        QCOMPARE(blue->property("text").toString(), QString("52"));

        red->forceActiveFocus();
        QTest::keyClick(window, Qt::Key_A, Qt::ControlModifier);
        QTest::keyClick(window, Qt::Key_3);
        QCOMPARE(hex->property("text").toString(), QString("#037f34"));

        QTest::keyClick(window, Qt::Key_Backspace);
        QCOMPARE(red->property("text").toString(), QString("0"));
        QCOMPARE(hex->property("text").toString(), QString("#007f34"));
        QTest::keyClick(window, Qt::Key_5);
        QCOMPARE(red->property("text").toString(), QString("5"));
        QCOMPARE(hex->property("text").toString(), QString("#057f34"));

        QVERIFY(window->setProperty("section", 2));
        auto *aiDialog = window->findChild<QObject *>("aiDialog");
        QVERIFY(aiDialog);
        QVERIFY(QMetaObject::invokeMethod(aiDialog, "open"));
        QTRY_VERIFY(aiDialog->property("opened").toBool());
        QVERIFY(item(window->contentItem(), "aiKind"));
        auto *aiKind = item(window->contentItem(), "aiKind");
        QCOMPARE(aiKind->property("count").toInt(), 2);
        const QStringList captions{"Still image", "Live temperature gauge"};
        const QStringList modes{"image", "dashboard"};
        auto *menu = aiKind->property("popup").value<QObject *>();
        QVERIFY(menu);
        for (int index : {1, 0}) {
            QTRY_VERIFY(!menu->property("visible").toBool());
            QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
                              aiKind->mapToScene(aiKind->boundingRect().center()).toPoint());
            QTRY_VERIFY(menu->property("opened").toBool());
            QVERIFY(window->property("menuOpen").toBool());
            const auto rowName = QString("aiKind/row/%1").arg(index);
            QTRY_VERIFY(item(window->contentItem(), rowName));
            const auto *row = item(window->contentItem(), rowName);
            const auto *label = row->property("contentItem").value<QObject *>();
            QVERIFY(label);
            QCOMPARE(label->property("text").toString(), captions.at(index));
            QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
                              row->mapToScene(row->boundingRect().center()).toPoint());
            QTRY_COMPARE(aiKind->property("currentValue").toString(), modes.at(index));
        }

        QTRY_VERIFY(!window->property("menuOpen").toBool());

        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join('\n')));
        QCoreApplication::removeTranslator(&translator);
    }
};

QTEST_MAIN(CoolerTests)
#include "cooler_tests.moc"

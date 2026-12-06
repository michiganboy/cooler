#include "backend.h"

#include <QColor>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QImageReader>
#include <QPainter>
#include <QProcess>
#include <QProcessEnvironment>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QTimer>
#include <QUuid>

namespace {
QJsonObject rgb(const QString &value) {
    const QColor color(value);
    return {{"red", color.red()}, {"green", color.green()}, {"blue", color.blue()}, {"hex", color.name()}};
}
QByteArray usableStillFormat(const QFileInfo &file, const QString &jobDirectory) {
    if (!file.isFile() || file.isSymLink() || file.size() <= 0 || file.size() > 16 * 1024 * 1024
        || !file.canonicalFilePath().startsWith(jobDirectory + '/'))
        return {};
    QImageReader reader(file.absoluteFilePath());
    reader.setDecideFormatFromContent(true);
    const auto format = reader.format();
    const auto size = reader.size();
    if ((format != "png" && format != "jpeg" && format != "webp")
        || size.isEmpty() || size.width() > 4096 || size.height() > 4096 || !reader.canRead())
        return {};
    return format;
}

QFileInfo generatedStill(const QDir &job, bool codex) {
    const auto directory = job.canonicalPath();
    const QFileInfo requested(job.filePath("lcd.png"));
    if (!usableStillFormat(requested, directory).isEmpty())
        return requested;
    const auto outputs = job.entryInfoList({"*.png", "*.jpg", "*.jpeg", "*.webp"},
                                           QDir::Files | QDir::NoSymLinks, QDir::Time);
    for (const auto &output : outputs) {
        if (output.fileName() != "wallpaper-reference.jpg" && !usableStillFormat(output, directory).isEmpty())
            return output;
    }
    if (!codex)
        return {};

    // The image tool may save its asset without copying it into the workspace.
    // Inspect only this job's private Codex image directory.
    const QFileInfo imageDirectory(job.filePath("home/.codex/generated_images"));
    if (!imageDirectory.isDir() || !imageDirectory.canonicalFilePath().startsWith(directory + '/'))
        return {};
    QFileInfo newest;
    QDirIterator images(imageDirectory.absoluteFilePath(), QDir::Files | QDir::NoSymLinks, QDirIterator::Subdirectories);
    while (images.hasNext()) {
        images.next();
        const auto candidate = images.fileInfo();
        if (!usableStillFormat(candidate, directory).isEmpty()
            && (!newest.exists() || candidate.lastModified() > newest.lastModified()))
            newest = candidate;
    }
    return newest;
}

bool saveWallpaperReference(const QString &source, const QString &destination) {
    const QFileInfo wallpaper(source);
    if (!wallpaper.isFile() || wallpaper.size() > 64 * 1024 * 1024)
        return false;
    QImageReader reader(wallpaper.absoluteFilePath());
    const auto size = reader.size();
    if (size.isEmpty() || size.width() > 16384 || size.height() > 16384)
        return false;
    reader.setAutoTransform(true);
    if (size.width() > 1280 || size.height() > 1280)
        reader.setScaledSize(size.scaled(1280, 1280, Qt::KeepAspectRatio));
    const auto image = reader.read();
    if (image.isNull())
        return false;
    // Small, rearranged samples convey color and texture without giving
    // the model the wallpaper's subject, framing, or scene layout.
    constexpr int tile = 96;
    constexpr int order[] = {4, 8, 1, 6, 2, 7, 0, 5, 3};
    const int sample = qMax(1, qMin(image.width(), image.height()) / 9);
    QImage reference(tile * 3, tile * 3, QImage::Format_RGB32);
    reference.fill(Qt::black);
    QPainter painter(&reference);
    painter.setRenderHint(QPainter::SmoothPixmapTransform);
    for (int i = 0; i < 9; ++i) {
        const int column = order[i] % 3;
        const int row = order[i] / 3;
        const int x = ((2 * column + 1) * image.width() / 6) - sample / 2;
        const int y = ((2 * row + 1) * image.height() / 6) - sample / 2;
        painter.drawImage(QRect(i % 3 * tile, i / 3 * tile, tile, tile), image, QRect(x, y, sample, sample));
    }
    painter.end();
    return reference.save(destination, "JPEG", 88);
}

QString imageGenerationFailure(const QByteArray &output) {
    const auto message = output.toLower();
    if (message.contains("rate limit") || message.contains("usage limit") || message.contains("too many requests"))
        return "aiImageLimit";
    if (message.contains("image_gen tool is not available") || message.contains("image generation is unavailable")
        || message.contains("image generation tool is unavailable") || message.contains("image generation is not enabled"))
        return "aiImageUnavailable";
    return "aiNoImage";
}
}

QStringList Backend::lcdAgentCommand(const QString &agent) {
    if (agent == "codex")
        return {"codex", "exec", "--ephemeral", "--skip-git-repo-check", "--sandbox", "workspace-write"};
    if (agent == "claude")
        return {"claude", "-p", "--no-session-persistence"};
    if (agent == "pi")
        return {"pi", "--print", "--no-session", "--tools", "read,write"};
    if (agent == "opencode")
        return {"opencode", "run"};
    if (agent == "copilot")
        return {"copilot", "-p"};
    if (agent == "cursor-agent")
        return {"cursor-agent", "--print"};
    if (agent == "grok")
        return {"grok", "-p"};
    if (agent == "agy" || agent == "antigravity")
        return {"agy", "-p"};
    if (agent == "gemini")
        return {"gemini", "-p"};
    return {};
}

QVariantMap Backend::parseLcdDesign(const QByteArray &data) {
    const auto design = QJsonDocument::fromJson(data).object();
    const QStringList sensors{"cpu", "gpu", "coolant"};
    const int sensor = sensors.indexOf(design.value("sensor").toString());
    if (sensor < 0)
        return {};
    QVariantMap result{{"sensor", sensor}};
    static const QRegularExpression hex("^#[0-9a-fA-F]{6}$");
    for (const auto &key : {"background", "track", "start", "end"}) {
        const auto color = design.value(key).toString();
        if (!hex.match(color).hasMatch())
            return {};
        result.insert(key, color);
    }
    return result;
}

void Backend::generateLcd(const QString &kind, const QString &prompt, const QString &themePalette,
                          const QString &wallpaper) {
    if (m_busy || prompt.trimmed().isEmpty() || prompt.size() > 2000
        || (kind != "image" && kind != "dashboard"))
        return;
    auto request = prompt.trimmed();
    if (!themePalette.isEmpty()) {
        request += "\n\nActive Omarchy theme and measured palette: " + themePalette.left(640)
            + "\nUse these colors as the visual direction. Keep any subject requested above.";
    }
    startChange("aiGenerating");
    m_lcdAgentCancelled = false;
    auto *process = m_lcdAgent = new QProcess(this);
    process->setStandardErrorFile(QProcess::nullDevice());
    connect(process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart)
            completeLcdGeneration("aiNoAgent");
    });
    connect(process, &QProcess::finished, this, [this, process, kind, request, wallpaper](int code, QProcess::ExitStatus exit) {
        const auto agent = QString::fromUtf8(process->readAllStandardOutput()).trimmed();
        if (m_lcdAgentCancelled || exit != QProcess::NormalExit || code != 0 || agent.isEmpty()) {
            completeLcdGeneration("aiNoAgent");
        } else {
            process->deleteLater();
            m_lcdAgent = nullptr;
            resolveLcdAccount(agent, kind, request, wallpaper);
        }
    });
    QTimer::singleShot(5000, process, [process] { if (process->state() != QProcess::NotRunning) process->kill(); });
    const auto launcher = QStandardPaths::findExecutable("omarchy");
    process->start(launcher.isEmpty() ? QString("/usr/share/omarchy/bin/omarchy") : launcher, {"default", "agent"});
}

void Backend::resolveLcdAccount(const QString &agent, const QString &kind, const QString &prompt, const QString &wallpaper) {
    if (agent != "codex" && agent != "claude" && agent != "grok") {
        runLcdAgent(agent, kind, prompt, wallpaper);
        return;
    }

    auto *process = m_lcdAgent = new QProcess(this);
    process->setStandardErrorFile(QProcess::nullDevice());
    connect(process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart)
            completeLcdGeneration("aiNoAgent");
    });
    connect(process, &QProcess::finished, this, [this, process, agent, kind, prompt, wallpaper](int code, QProcess::ExitStatus exit) {
        const auto account = QString::fromUtf8(process->readAllStandardOutput()).trimmed();
        if (m_lcdAgentCancelled || code != 0 || exit != QProcess::NormalExit
            || (!account.isEmpty() && !QDir::isAbsolutePath(account))) {
            completeLcdGeneration("aiNoAgent");
            return;
        }
        process->deleteLater();
        m_lcdAgent = nullptr;
        runLcdAgent(agent, kind, prompt, wallpaper, account);
    });
    QTimer::singleShot(5000, process, [process] { if (process->state() != QProcess::NotRunning) process->kill(); });
    const auto launcher = QStandardPaths::findExecutable("omarchy");
    process->start(launcher.isEmpty() ? QString("/usr/share/omarchy/bin/omarchy") : launcher,
                   {"agent", "account", "home", agent});
}

void Backend::runLcdAgent(const QString &agent, const QString &kind, const QString &prompt,
                          const QString &wallpaper, const QString &accountHome) {
    auto command = lcdAgentCommand(agent);
    if (command.isEmpty()) {
        completeLcdGeneration("aiUnsupported");
        return;
    }
    const auto name = command.takeFirst();
    auto searchPath = qEnvironmentVariable("PATH").split(':', Qt::SkipEmptyParts);
    searchPath << "/usr/bin" << "/usr/local/bin";
    searchPath.removeAll(QDir::home().filePath(".local/state/omarchy/agent-accounts/bin"));
    const auto binary = QStandardPaths::findExecutable(name, searchPath);
    if (binary.isEmpty()) {
        completeLcdGeneration("aiMissingCli");
        return;
    }
    const auto isolation = QStandardPaths::findExecutable("bwrap");
    if (isolation.isEmpty()) {
        completeLcdGeneration("aiMissingSandbox");
        return;
    }

    const auto scratch = std::make_shared<QTemporaryDir>();
    if (!scratch->isValid()) {
        completeLcdGeneration("aiFailed");
        return;
    }
    const bool dashboard = kind == "dashboard";
    QString task;
    if (dashboard) {
        task = "Design a live temperature gauge. Return only a JSON object with exactly these "
               "keys: sensor (one of cpu, gpu, coolant), background, track, start, end. "
               "The four colors must be strings in #RRGGBB format. Ensure white text is readable against the background. "
               "Do not invent readings. The app supplies them.";
    } else {
        task = "Use an available image generation tool to create a square image and copy the generated file to /tmp/cooler-agent/lcd.png, "
               "at most 4096 by 4096 pixels and 16 MiB. Compose it for a circular display. "
               "If the image tool is unavailable, stop without creating a file. Do not substitute a drawing made with code.";
    }
    if (!dashboard && !wallpaper.isEmpty()
        && saveWallpaperReference(wallpaper, scratch->filePath("wallpaper-reference.jpg"))) {
        const QString reference("/tmp/cooler-agent/wallpaper-reference.jpg");
        if (agent == "codex")
            command << "--image" << reference << "--";
        task += " The visual reference at " + reference
            + " contains shuffled wallpaper texture samples. Describe their colors, texture and lighting in text for "
              "the image generation tool. Do not pass the reference to the image tool as an image to edit or recreate. "
              "Create a new composition and follow the subject and restrictions of the artwork request below.";
    }
    if (!dashboard && agent == "codex")
        task.prepend("$imagegen. Call Codex's built-in image_gen tool now. The user has requested generation. ");
    command << (task + "\nWork only in the supplied empty working directory. Do not access hardware, install tools, "
                          "or alter settings. Do not open a browser or terminal.\n\nArtwork request:\n" + prompt.trimmed());

    auto *process = m_lcdAgent = new QProcess(this);
    const auto outputText = std::make_shared<QByteArray>();
    connect(process, &QProcess::readyReadStandardOutput, this, [process, outputText, dashboard] {
        const auto bytes = process->readAllStandardOutput();
        if (dashboard && outputText->size() + bytes.size() > 64 * 1024)
            process->kill();
        else
            *outputText = (*outputText + bytes).right(64 * 1024);
    });
    process->setStandardErrorFile(QProcess::nullDevice());
    connect(process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart)
            completeLcdGeneration("aiMissingCli");
    });
    connect(process, &QProcess::finished, this, [this, scratch, agent, dashboard, process, outputText](int code, QProcess::ExitStatus exit) {
        if (m_lcdAgentCancelled || code != 0 || exit != QProcess::NormalExit) {
            completeLcdGeneration("aiFailed");
            return;
        }
        if (dashboard) {
            const auto answer = *outputText + process->readAllStandardOutput();
            const auto from = answer.indexOf('{');
            const auto to = answer.lastIndexOf('}');
            const auto design = from >= 0 && to > from && answer.size() <= 64 * 1024
                ? parseLcdDesign(answer.mid(from, to - from + 1)) : QVariantMap();
            if (design.isEmpty()) {
                completeLcdGeneration("aiNoOutput");
                return;
            }
            m_lcdDesign = design;
            emit lcdDesignChanged();
        } else {
            const QDir job(scratch->path());
            const auto output = generatedStill(job, agent == "codex");
            const auto format = usableStillFormat(output, job.canonicalPath());
            if (format.isEmpty()) {
                completeLcdGeneration(imageGenerationFailure(*outputText + process->readAllStandardOutput()));
                return;
            }
            if (!m_generatedMedia)
                m_generatedMedia = std::make_unique<QTemporaryDir>();
            const auto path = m_generatedMedia->filePath(QUuid::createUuid().toString(QUuid::Id128) + "." + QString::fromLatin1(format));
            const auto previous = m_lcdMedia.toLocalFile();
            if (!m_generatedMedia->isValid() || !QFile::copy(output.absoluteFilePath(), path)
                || !stageLcdMedia(QUrl::fromLocalFile(path))) {
                if (m_generatedMedia->isValid())
                    QFile::remove(path);
                completeLcdGeneration("aiNoOutput");
                return;
            }
            if (previous.startsWith(m_generatedMedia->path() + "/"))
                QFile::remove(previous);
        }
        completeLcdGeneration({});
    });
    QTimer::singleShot(300000, process, [process] { if (process->state() != QProcess::NotRunning) process->kill(); });
    // The agent sees a fresh home. Copy only the chosen provider's known
    // authentication and configuration files, never the user's whole home.
    const QDir hostHome = QDir::home();
    const QDir privateHome(scratch->filePath("home"));
    const auto copyConfig = [&privateHome](const QString &source, const QString &relative) {
        const QFileInfo input(source);
        if (!input.isFile() || input.isSymLink() || input.size() > 4 * 1024 * 1024)
            return;
        const auto destination = privateHome.filePath(relative);
        QDir().mkpath(QFileInfo(destination).absolutePath());
        QFile::copy(input.absoluteFilePath(), destination);
    };
    QDir().mkpath(privateHome.path());
    const auto root = accountHome.isEmpty() ? hostHome.filePath("." + name) : accountHome;
    if (agent == "codex") {
        for (const auto &file : {"auth.json", "config.toml"})
            copyConfig(QDir(root).filePath(file), QString(".codex/") + file);
        if (!dashboard) {
            const auto skill = QStringLiteral("skills/.system/imagegen/");
            for (const auto &file : {"SKILL.md", "references/prompting.md", "references/sample-prompts.md"})
                copyConfig(hostHome.filePath(".codex/" + skill + file), ".codex/" + skill + file);
        }
    } else if (agent == "claude") {
        for (const auto &file : {".credentials.json", "settings.json", "settings.local.json", ".claude.json"})
            copyConfig(QDir(root).filePath(file), QString(".claude/") + file);
        copyConfig(accountHome.isEmpty() ? hostHome.filePath(".claude.json")
                                       : QDir(root).filePath(".claude.json"), ".claude.json");
    } else if (agent == "grok") {
        for (const auto &file : {"auth.json", "config.toml", "settings.json"})
            copyConfig(QDir(root).filePath(file), QString(".grok/") + file);
    } else {
        static const QHash<QString, QStringList> configs{
            {"pi", {".pi/agent/auth.json", ".pi/agent/settings.json", ".pi/agent/models.json"}},
            {"opencode", {".local/share/opencode/auth.json", ".config/opencode/opencode.json", ".config/opencode/opencode.jsonc"}},
            {"copilot", {".copilot/config.json", ".copilot/mcp-config.json"}},
            {"cursor-agent", {".cursor/cli-config.json", ".cursor/cli-auth.json", ".cursor/mcp.json", ".config/cursor/auth.json"}},
            {"agy", {".gemini/antigravity/cli/config.json", ".gemini/antigravity/cli/auth.json"}},
            {"gemini", {".gemini/oauth_creds.json", ".gemini/settings.json", ".gemini/google_accounts.json"}}
        };
        for (const auto &file : configs.value(name))
            copyConfig(hostHome.filePath(file), file);
    }

    // Expose runtimes and public system configuration, not user documents,
    // application state, the desktop session, or hardware device nodes.
    QStringList isolated{"--die-with-parent", "--new-session", "--unshare-pid", "--unshare-ipc", "--unshare-uts",
                        "--ro-bind", "/usr", "/usr", "--symlink", "usr/bin", "/bin",
                        "--symlink", "usr/lib", "/lib", "--symlink", "usr/lib", "/lib64",
                        "--dev", "/dev", "--proc", "/proc", "--dir", "/etc", "--dir", "/run"};
    for (const auto &path : {"/etc/passwd", "/etc/group", "/etc/hosts", "/etc/nsswitch.conf",
                             "/etc/ssl", "/etc/ca-certificates", "/etc/pki", "/etc/ld.so.cache"}) {
        if (QFileInfo::exists(path))
            isolated << "--ro-bind" << path << path;
    }
    const auto resolver = QFileInfo("/etc/resolv.conf").canonicalFilePath();
    if (!resolver.isEmpty())
        isolated << "--ro-bind" << resolver << "/etc/resolv.conf";
    isolated << "--tmpfs" << "/tmp" << "--bind" << scratch->path() << "/tmp/cooler-agent"
             << "--chdir" << "/tmp/cooler-agent" << "--setenv" << "TMPDIR" << "/tmp/cooler-agent"
             << "--setenv" << "HOME" << "/tmp/cooler-agent/home"
             << "--setenv" << "PATH" << "/usr/bin:/bin";
    if (agent == "codex")
        isolated << "--setenv" << "CODEX_HOME" << "/tmp/cooler-agent/home/.codex";
    const auto executable = QFileInfo(binary).canonicalFilePath();
    if (!executable.startsWith("/usr/")) {
        isolated << "--ro-bind" << executable << "/tmp/cooler-cli";
    }
    isolated << "--" << (executable.startsWith("/usr/") ? executable : QString("/tmp/cooler-cli"));
    QProcessEnvironment environment;
    for (const auto &key : {"LANG", "LC_ALL", "TERM", "USER"}) {
        if (qEnvironmentVariableIsSet(key))
            environment.insert(key, qEnvironmentVariable(key));
    }
    static const QHash<QString, QStringList> credentials{
        {"codex", {"CODEX_API_KEY", "OPENAI_API_KEY"}}, {"claude", {"ANTHROPIC_API_KEY", "CLAUDE_CODE_OAUTH_TOKEN"}},
        {"grok", {"XAI_API_KEY"}}, {"copilot", {"COPILOT_GITHUB_TOKEN", "GH_TOKEN", "GITHUB_TOKEN"}},
        {"cursor-agent", {"CURSOR_API_KEY"}}, {"gemini", {"GEMINI_API_KEY", "GOOGLE_API_KEY"}},
        {"pi", {"ANTHROPIC_API_KEY", "OPENAI_API_KEY", "GEMINI_API_KEY", "OPENROUTER_API_KEY"}}
    };
    for (const auto &key : credentials.value(name)) {
        if (qEnvironmentVariableIsSet(key.toUtf8().constData()))
            environment.insert(key, qEnvironmentVariable(key.toUtf8().constData()));
    }
    process->setProcessEnvironment(environment);
    isolated.append(command);
    process->start(isolation, isolated);
    process->closeWriteChannel();
}

void Backend::cancelLcdGeneration() {
    if (!m_lcdAgent)
        return;
    m_lcdAgentCancelled = true;
    m_lcdAgent->kill();
}

void Backend::completeLcdGeneration(const QString &status) {
    if (m_lcdAgent)
        m_lcdAgent->deleteLater();
    m_lcdAgent = nullptr;
    const bool success = !m_lcdAgentCancelled && status.isEmpty();
    m_status = success ? QString("aiReady") : m_lcdAgentCancelled ? QString() : status;
    m_busy = false;
    m_change.reset();
    emit changed();
    emit lcdGenerationFinished(success);
}

void Backend::applyLcdDesign(int channel) {
    const auto target = m_channels.value(channel).toMap();
    if (m_busy || m_lcdDesign.isEmpty() || !target.value("lcd").toBool())
        return;

    const QJsonObject identity{{"deviceId", target.value("device").toString()}, {"channelId", target.value("id").toInt()}};
    auto profile = identity;
    profile.insert("profileId", 100);
    profile.insert("sensor", m_lcdDesign.value("sensor").toInt());
    profile.insert("margin", 20);
    profile.insert("thickness", 26);
    profile.insert("gapRadians", 0.65);
    profile.insert("backgroundColor", rgb(m_lcdDesign.value("background").toString()));
    profile.insert("borderColor", rgb(m_lcdDesign.value("track").toString()));
    profile.insert("startColor", rgb(m_lcdDesign.value("start").toString()));
    profile.insert("endColor", rgb(m_lcdDesign.value("end").toString()));
    profile.insert("textColor", rgb("#ffffff"));
    startChange();
    sendJson("/api/lcd/modes", profile, [this, identity](bool saved) {
        if (!saved) {
            finishChange(false);
            return;
        }
        auto mode = identity;
        mode.insert("mode", 100);
        sendJson("/api/lcd", mode, [this](bool applied) { finishChange(applied); });
    }, "PUT");
}

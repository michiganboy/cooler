#include "backend.h"

#include <QColor>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QImageReader>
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

void Backend::generateLcd(const QString &kind, const QString &prompt) {
    if (m_busy || prompt.trimmed().isEmpty() || prompt.size() > 2000
        || (kind != "image" && kind != "gif" && kind != "dashboard"))
        return;
    startChange("aiGenerating");
    m_lcdAgentCancelled = false;
    auto *process = m_lcdAgent = new QProcess(this);
    process->setStandardErrorFile(QProcess::nullDevice());
    connect(process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart)
            completeLcdGeneration("aiNoAgent");
    });
    connect(process, &QProcess::finished, this, [this, process, kind, prompt](int code, QProcess::ExitStatus exit) {
        const auto agent = QString::fromUtf8(process->readAllStandardOutput()).trimmed();
        if (m_lcdAgentCancelled || exit != QProcess::NormalExit || code != 0 || agent.isEmpty()) {
            completeLcdGeneration("aiNoAgent");
        } else {
            process->deleteLater();
            m_lcdAgent = nullptr;
            resolveLcdAccount(agent, kind, prompt);
        }
    });
    QTimer::singleShot(5000, process, [process] { if (process->state() != QProcess::NotRunning) process->kill(); });
    const auto launcher = QStandardPaths::findExecutable("omarchy");
    process->start(launcher.isEmpty() ? QString("/usr/share/omarchy/bin/omarchy") : launcher, {"default", "agent"});
}

void Backend::resolveLcdAccount(const QString &agent, const QString &kind, const QString &prompt) {
    if (agent != "codex" && agent != "claude" && agent != "grok") {
        runLcdAgent(agent, kind, prompt);
        return;
    }

    auto *process = m_lcdAgent = new QProcess(this);
    process->setStandardErrorFile(QProcess::nullDevice());
    connect(process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart)
            completeLcdGeneration("aiNoAgent");
    });
    connect(process, &QProcess::finished, this, [this, process, agent, kind, prompt](int code, QProcess::ExitStatus exit) {
        const auto account = QString::fromUtf8(process->readAllStandardOutput()).trimmed();
        if (m_lcdAgentCancelled || code != 0 || exit != QProcess::NormalExit
            || (!account.isEmpty() && !QDir::isAbsolutePath(account))) {
            completeLcdGeneration("aiNoAgent");
            return;
        }
        process->deleteLater();
        m_lcdAgent = nullptr;
        runLcdAgent(agent, kind, prompt, account);
    });
    QTimer::singleShot(5000, process, [process] { if (process->state() != QProcess::NotRunning) process->kill(); });
    const auto launcher = QStandardPaths::findExecutable("omarchy");
    process->start(launcher.isEmpty() ? QString("/usr/share/omarchy/bin/omarchy") : launcher,
                   {"agent", "account", "home", agent});
}

void Backend::runLcdAgent(const QString &agent, const QString &kind, const QString &prompt, const QString &accountHome) {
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
    const bool gif = kind == "gif";
    const auto filename = gif ? QString("lcd.gif") : QString("lcd.png");
    QString task;
    if (dashboard) {
        task = "Design a live temperature gauge. Return only a JSON object with exactly these "
               "keys: sensor (one of cpu, gpu, coolant), background, track, start, end. "
               "The four colors must be strings in #RRGGBB format. Ensure white text is readable against the background. "
               "Do not invent readings. The app supplies them.";
    } else if (gif) {
        task = "Use an available generative video or animation tool to create a fully animated GIF from the request. "
               "Save the looping GIF as lcd.gif, at most 480 by 480 pixels and 16 MiB. "
               "You may convert your generated clip to GIF with ffmpeg. If video generation is unavailable, stop "
               "without creating a file. Do not substitute a still image or a slideshow.";
    } else {
        task = "Use an available image generation tool to create a square image and save it as lcd.png, "
               "at most 4096 by 4096 pixels and 16 MiB. Compose it for a circular display. "
               "If the image tool is unavailable, stop without creating a file. Do not substitute a drawing made with code.";
    }
    command << (task + "\nWork only in the supplied empty working directory. Do not access hardware, install tools, "
                          "or alter settings. Do not open a browser or terminal.\n\nArtwork request:\n" + prompt.trimmed());

    auto *process = m_lcdAgent = new QProcess(this);
    const auto outputText = std::make_shared<QByteArray>();
    if (dashboard) {
        connect(process, &QProcess::readyReadStandardOutput, this, [process, outputText] {
            outputText->append(process->readAllStandardOutput());
            if (outputText->size() > 64 * 1024)
                process->kill();
        });
    } else {
        process->setStandardOutputFile(QProcess::nullDevice());
    }
    process->setStandardErrorFile(QProcess::nullDevice());
    connect(process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart)
            completeLcdGeneration("aiMissingCli");
    });
    connect(process, &QProcess::finished, this, [this, scratch, filename, dashboard, gif, process, outputText](int code, QProcess::ExitStatus exit) {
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
            const QFileInfo output(scratch->filePath(filename));
            if (!output.isFile() || output.isSymLink() || output.size() > 16 * 1024 * 1024) {
                completeLcdGeneration(gif ? "aiNoGif" : "aiNoImage");
                return;
            }
            QImageReader reader(output.absoluteFilePath());
            reader.setDecideFormatFromContent(true);
            if (gif ? reader.format() != "gif" || reader.imageCount() < 2 : reader.format() != "png") {
                completeLcdGeneration(gif ? "aiNoGif" : "aiNoImage");
                return;
            }
            if (!m_generatedMedia)
                m_generatedMedia = std::make_unique<QTemporaryDir>();
            const auto path = m_generatedMedia->filePath(QUuid::createUuid().toString(QUuid::Id128) + (gif ? ".gif" : ".png"));
            const auto previous = m_lcdMedia.toLocalFile();
            if (!m_generatedMedia->isValid() || !QFile::copy(output.absoluteFilePath(), path)
                || !stageLcdMedia(QUrl::fromLocalFile(path), gif, gif ? tr("Generated GIF") : QString())) {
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

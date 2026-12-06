#pragma once

#include "portalfilepicker.h"

#include <QEventLoopLocker>
#include <QJsonObject>
#include <functional>
#include <memory>
#include <QNetworkAccessManager>
#include <QRect>
#include <QTemporaryDir>
#include <QObject>
#include <QVariantList>

class QProcess;

class Backend : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantList giphyResults MEMBER m_giphyResults NOTIFY giphyChanged)
    Q_PROPERTY(QString giphyStatus MEMBER m_giphyStatus NOTIFY giphyChanged)
    Q_PROPERTY(bool packagedInstall READ packagedInstall CONSTANT)
    Q_PROPERTY(bool giphyReady READ giphyReady NOTIFY giphyChanged)
    Q_PROPERTY(QVariantList savedGifs READ savedGifs NOTIFY savedGifsChanged)
    Q_PROPERTY(QVariantMap lcdDesign READ lcdDesign NOTIFY lcdDesignChanged)
    Q_PROPERTY(double cpu READ cpu NOTIFY changed)
    Q_PROPERTY(double gpu READ gpu NOTIFY changed)
    Q_PROPERTY(double coolant READ coolant NOTIFY changed)
    Q_PROPERTY(QVariantList channels READ channels NOTIFY changed)
    Q_PROPERTY(QString status READ status NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(QVariantList fanCurve READ fanCurve NOTIFY fanCurveChanged)
    Q_PROPERTY(int fanCurveSensor READ fanCurveSensor NOTIFY fanCurveChanged)
    Q_PROPERTY(QVariantMap lcdFraming READ lcdFraming NOTIFY lcdMediaChanged)
    Q_PROPERTY(QUrl lcdMedia READ lcdMedia NOTIFY lcdMediaChanged)
    Q_PROPERTY(QSize lcdMediaSize READ lcdMediaSize NOTIFY lcdMediaChanged)
    Q_PROPERTY(bool lcdMediaAnimated READ lcdMediaAnimated NOTIFY lcdMediaChanged)

public:
    explicit Backend(QObject *parent = nullptr);
    explicit Backend(const QUrl &engineUrl, QObject *parent = nullptr, const QString &gifDirectory = {},
                     const QString &lcdImageDirectory = {});
    double cpu() const { return m_cpu; }
    double gpu() const { return m_gpu; }
    double coolant() const;
    QJsonObject metrics() const;
    QVariantList channels() const { return m_channels + m_gpuChannels; }
    QString status() const { return m_status; }
    bool busy() const { return m_busy; }
    QVariantList fanCurve() const { return m_fanCurve; }
    int fanCurveSensor() const { return m_fanCurveSensor; }
    QUrl lcdMedia() const { return m_lcdMedia; }
    QSize lcdMediaSize() const { return m_lcdMediaSize; }
    bool lcdMediaAnimated() const { return m_lcdMediaAnimated; }
    bool stageLcdMedia(const QUrl &url, bool gifOnly = false, const QString &saveAs = {});
    QVariantMap lcdFraming() const;
    static QRect fitLcdMedia(const QSize &size, double zoom, double x, double y);
    static QVariantList giphySearchResults(const QJsonArray &entries);
    static QUrl giphyMediaUrl(const QString &link);
    static double readCpu(const QString &root);
    static double readGpu(const QString &root);
    Q_INVOKABLE void refresh();
    Q_INVOKABLE void preset(const QString &target, int preset);
    Q_INVOKABLE void loadFanCurve(const QString &profile);
    Q_INVOKABLE QStringList lightingEffects(const QString &target) const;
    Q_INVOKABLE void lighting(const QString &target, const QString &effect, const QString &hex);
    Q_INVOKABLE void display(int channel, int mode);
    Q_INVOKABLE void fanSettings(const QString &target, bool fixed, int low, int medium, int high);
    QVariantList savedGifs() const;
    Q_INVOKABLE bool saveGif(const QString &name, double zoom, double x, double y);
    Q_INVOKABLE QVariantMap openSavedGif(const QString &id);
    Q_INVOKABLE bool removeSavedGif(const QString &id);
    QVariantMap lcdDesign() const { return m_lcdDesign; }
    static QStringList lcdAgentCommand(const QString &agent);
    static QVariantMap parseLcdDesign(const QByteArray &data);
    Q_INVOKABLE void generateLcd(const QString &kind, const QString &prompt, const QString &themePalette = {},
                                const QString &wallpaper = {});
    Q_INVOKABLE void cancelLcdGeneration();
    Q_INVOKABLE void applyLcdDesign(int channel);
    Q_INVOKABLE void chooseLcdImage();
    Q_INVOKABLE void downloadGiphy(const QString &link, const QString &title);
    bool giphyReady() const { return !m_giphyKey.isEmpty(); }
    Q_INVOKABLE void setGiphyKey(const QString &key);
    Q_INVOKABLE void searchGiphy(const QString &query);
    Q_INVOKABLE void giphyDeveloper();
    Q_INVOKABLE bool uninstall();
    bool packagedInstall() const;
    Q_INVOKABLE QRect lcdFrame(double zoom, double x, double y) const;
    Q_INVOKABLE void applyLcdImage(int channel, double zoom, double x, double y, int overlay = -1, bool appliedImage = false, int overlayMargin = 60);

signals:
    void changed();
    void lcdDesignChanged();
    void lcdGenerationFinished(bool success);
    void fanCurveChanged();
    void lcdMediaChanged();
    void giphyChanged();
    void savedGifsChanged();

private:
    void apply(int channel, const QString &path, QJsonObject values);
    QList<QVariantMap> lightingTargets(const QString &target) const;
    void applyLighting(QList<QJsonObject> pending, int completed, int failed);
    QList<QJsonObject> fanProfileRequests(const QString &target) const;
    void applyFanProfile(const QString &profile, QList<QJsonObject> pending, int completed = 0, int failed = 0);
    void finishChange(bool success, bool partial = false);
    void startChange(const QString &status = "applying");
    void sendJson(const QString &path, const QJsonObject &body,
                  std::function<void(bool)> done, const QByteArray &verb = "POST");
    void uploadLcdImage(const QVariantMap &target, const QString &path, bool gif, const QList<int> &sensors,
                        int overlayMargin, const std::shared_ptr<QTemporaryDir> &staging);
    void configureLcdOverlay(const QJsonObject &channel, const QString &imageName, const QList<int> &sensors, int margin);
    void resolveLcdAccount(const QString &agent, const QString &kind, const QString &prompt, const QString &wallpaper);
    void runLcdAgent(const QString &agent, const QString &kind, const QString &prompt,
                     const QString &wallpaper, const QString &accountHome = {});
    void completeLcdGeneration(const QString &status);
    QProcess *m_lcdAgent = nullptr;
    bool m_lcdAgentCancelled = false;
    QVariantMap m_lcdDesign;
    std::unique_ptr<QTemporaryDir> m_generatedMedia;
    QString m_savedGifPath;
    QString m_savedGifId;
    QString m_giphyKey;
    QString m_giphyStatus;
    QVariantList m_giphyResults;
    PortalFilePicker m_picker;
    std::unique_ptr<QTemporaryDir> m_downloads;
    QUrl m_lcdMedia;
    QSize m_lcdMediaSize;
    bool m_lcdMediaAnimated = false;
    QByteArray m_lcdMediaFormat;
    std::unique_ptr<QEventLoopLocker> m_change;
    void loadChannels(const QJsonObject &devices);
    const QUrl m_engineUrl;
    const QString m_lcdImageDirectory;
    QNetworkAccessManager m_network;
    QVariantList m_channels;
    QVariantList m_gpuChannels;
    bool m_detectGpu = false;
    QVariantList m_fanCurve;
    int m_fanCurveSensor = -1;
    QNetworkReply *m_curveReply = nullptr;
    double m_cpu = -1;
    double m_gpu = -1;
    QString m_status;
    bool m_busy = false;
};

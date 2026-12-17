#pragma once

#include <QByteArray>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QStringList>
#include <QNetworkAccessManager>
#include <QUrl>
#include <QUuid>

class QNetworkReply;

/**
 * Fetches grid art and icons from SteamGridDB.
 */
class SteamGrid : public QObject {
    Q_OBJECT

public:
    explicit SteamGrid(QObject *parent = nullptr);
    /** Uses an externally owned network manager that must outlive this object. */
    explicit SteamGrid(QNetworkAccessManager *nam, QObject *parent = nullptr);

    /** Only trusted SteamGridDB hosts over TLS may be contacted for artwork. */
    static bool isAllowedAssetUrl(const QUrl &url);
    /** Returns the image extension matching the payload's magic bytes, or an empty string. */
    static QString imageExtension(const QByteArray &data);

    void fetchGrid(const QString &gameName, const QUuid &gameId, const QString &apiKey);
    void fetchIcon(const QString &gameName, const QUuid &gameId, const QString &apiKey);

Q_SIGNALS:
    void gridFetched(const QUuid &gameId, const QString &path);
    void iconFetched(const QUuid &gameId, const QString &path);
    void gridError(const QUuid &gameId, const QString &error);
    void iconError(const QUuid &gameId, const QString &error);

private:
    enum class ArtworkKind { Grid, Icon };

    void searchGame(const QString &endpoint, const QString &gameName, const QUuid &gameId, const QString &apiKey,
                    const QString &suffix, ArtworkKind kind);
    void onSearchReply(QNetworkReply *reply, const QString &endpoint, const QUuid &gameId, const QString &apiKey,
                       const QString &suffix, ArtworkKind kind, const QString &gameName);
    void fetchAssetList(const QString &endpoint, int steamId, const QUuid &gameId, const QString &apiKey,
                        const QString &suffix, ArtworkKind kind, const QString &gameName, bool filterGridSize);
    void onAssetListReply(QNetworkReply *reply, const QString &endpoint, int steamId, const QUuid &gameId,
                          const QString &apiKey, const QString &suffix, ArtworkKind kind, const QString &gameName,
                          bool filterGridSize);
    void downloadAsset(const QStringList &imageUrls, int assetIndex, int retryCount, const QString &lastError,
                       const QUuid &gameId, const QString &suffix, ArtworkKind kind);
    void onImageReply(QNetworkReply *reply, const QStringList &imageUrls, int assetIndex, int retryCount,
                      const QUuid &gameId, const QString &suffix, ArtworkKind kind, const QByteArray &data);
    void tryNextAsset(QNetworkReply *reply, const QStringList &imageUrls, int assetIndex, int retryCount,
                      const QUuid &gameId, const QString &suffix, ArtworkKind kind, const QString &error,
                      bool retryable);
    void emitError(const QUuid &gameId, ArtworkKind kind, const QString &error);
    void emitFetched(const QUuid &gameId, ArtworkKind kind, const QString &path);

    static void setCommonRequestAttrs(QNetworkRequest &req, const QString &apiKey);
    static QString assetDir();

    QPointer<QNetworkAccessManager> m_nam;
};

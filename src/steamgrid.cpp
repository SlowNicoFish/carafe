#include "steamgrid.h"
#include "app_paths.h"

#include <QDir>
#include <QSaveFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QDateTime>
#include <QTimer>
#include <QUrl>
#include <QUrlQuery>
#include <QSet>
#include <memory>
using namespace Qt::Literals::StringLiterals;

static constexpr auto API_BASE = "https://www.steamgriddb.com/api/v2";
static const QSet<QString> ALLOWED_ASSET_HOSTS = {
    u"www.steamgriddb.com"_s,
    u"cdn.steamgriddb.com"_s,
    u"cdn2.steamgriddb.com"_s,
};
static constexpr int MAX_ASSET_CANDIDATES = 5;
static constexpr int MIN_ICON_DIMENSION = 256;
static constexpr int MAX_ASSET_RETRIES = 2;
static constexpr int MAX_AUTOMATIC_RETRY_DELAY_MS = 30000;

bool SteamGrid::isAllowedAssetUrl(const QUrl &url) {
    if (url.scheme() != u"https"_s)
        return false;
    const int port = url.port(-1);
    if ((port != -1 && port != 443) || !url.userInfo().isEmpty())
        return false;
    return ALLOWED_ASSET_HOSTS.contains(url.host());
}

QString SteamGrid::imageExtension(const QByteArray &data) {
    static const QByteArray pngMagic = QByteArray::fromHex("89504e470d0a1a0a");
    static const QByteArray jpegMagic = QByteArray::fromHex("ffd8ff");
    if (data.startsWith(pngMagic))
        return u"png"_s;
    if (data.startsWith(jpegMagic))
        return u"jpg"_s;
    if (data.size() >= 12 && data.startsWith("RIFF") && data.mid(8, 4) == "WEBP")
        return u"webp"_s;
    if (data.size() >= 6 && data.startsWith(QByteArray::fromHex("00000100")))
        return u"ico"_s;
    return {};
}

static QString jsonErrorDetail(const QByteArray &body) {
    const QJsonObject obj = QJsonDocument::fromJson(body).object();
    QStringList details;
    const QString message = obj.value(u"message"_s).toString().trimmed();
    if (!message.isEmpty())
        details.append(message);
    const QJsonArray errors = obj.value(u"errors"_s).toArray();
    for (const QJsonValue &value : errors) {
        const QString error = value.toString().trimmed();
        if (!error.isEmpty() && !details.contains(error))
            details.append(error);
    }
    return details.join(u"; "_s);
}

static QString describeReplyError(QNetworkReply *reply) {
    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    if (status < 400)
        return reply->errorString();

    QString detail;
    if (reply->rawHeader("Content-Type").toLower().contains("json")) {
        const QString apiError = jsonErrorDetail(reply->readAll());
        if (!apiError.isEmpty())
            detail = u" — %1"_s.arg(apiError);
    }
    return u"HTTP %1%2"_s.arg(status).arg(detail);
}

static bool isTransientAssetFailure(QNetworkReply *reply) {
    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    if (status == 429 || status >= 500)
        return true;

    switch (reply->error()) {
        case QNetworkReply::ConnectionRefusedError:
        case QNetworkReply::RemoteHostClosedError:
        case QNetworkReply::HostNotFoundError:
        case QNetworkReply::TimeoutError:
        case QNetworkReply::TemporaryNetworkFailureError:
        case QNetworkReply::NetworkSessionFailedError:
        case QNetworkReply::ProxyConnectionRefusedError:
        case QNetworkReply::ProxyConnectionClosedError:
        case QNetworkReply::ProxyTimeoutError:
            return true;
        default:
            return false;
    }
}

static int assetRetryDelayMs(QNetworkReply *reply, int retryCount) {
    const QByteArray retryAfter = reply->rawHeader("Retry-After").trimmed();
    if (!retryAfter.isEmpty()) {
        bool isSeconds = false;
        const qint64 seconds = retryAfter.toLongLong(&isSeconds);
        qint64 delayMs = -1;
        if (isSeconds && seconds >= 0) {
            if (seconds > MAX_AUTOMATIC_RETRY_DELAY_MS / 1000)
                return -1;
            delayMs = seconds * 1000;
        } else {
            const QDateTime retryDate = QDateTime::fromString(QString::fromLatin1(retryAfter), Qt::RFC2822Date);
            if (retryDate.isValid())
                delayMs = qMax<qint64>(0, QDateTime::currentDateTimeUtc().msecsTo(retryDate.toUTC()));
        }
        if (delayMs >= 0)
            return delayMs <= MAX_AUTOMATIC_RETRY_DELAY_MS ? static_cast<int>(delayMs) : -1;
    }
    return 1000 * (1 << retryCount);
}

static bool readJsonArrayReply(QNetworkReply *reply, const QString &networkErrorPrefix,
                               const QString &invalidResponseError, QJsonArray *data, QString *error) {
    if (reply->error() != QNetworkReply::NoError) {
        *error = u"%1: %2"_s.arg(networkErrorPrefix, describeReplyError(reply));
        return false;
    }

    const QByteArray body = reply->readAll();
    QJsonParseError parseError;
    const QJsonDocument doc = QJsonDocument::fromJson(body, &parseError);
    if (parseError.error != QJsonParseError::NoError || !doc.isObject() || !doc.object()[u"data"_s].isArray()) {
        *error = invalidResponseError;
        const QString apiError = jsonErrorDetail(body);
        if (!apiError.isEmpty())
            *error += u": %1"_s.arg(apiError);
        return false;
    }

    *data = doc.object()[u"data"_s].toArray();
    return true;
}

SteamGrid::SteamGrid(QObject *parent)
    : QObject(parent)
    , m_nam(new QNetworkAccessManager(this)) {}

SteamGrid::SteamGrid(QNetworkAccessManager *nam, QObject *parent)
    : QObject(parent)
    , m_nam(nam ? nam : new QNetworkAccessManager(this)) {}

void SteamGrid::emitError(const QUuid &gameId, ArtworkKind kind, const QString &error) {
    if (kind == ArtworkKind::Icon)
        Q_EMIT iconError(gameId, error);
    else
        Q_EMIT gridError(gameId, error);
}

void SteamGrid::emitFetched(const QUuid &gameId, ArtworkKind kind, const QString &path) {
    if (kind == ArtworkKind::Icon)
        Q_EMIT iconFetched(gameId, path);
    else
        Q_EMIT gridFetched(gameId, path);
}

QString SteamGrid::assetDir() {
    return AppPaths::dataDirectory() + u"/icons"_s;
}

void SteamGrid::setCommonRequestAttrs(QNetworkRequest &req, const QString &apiKey) {
    req.setRawHeader("Authorization", u"Bearer %1"_s.arg(apiKey).toUtf8());
    req.setTransferTimeout(15000);
    // Never forward the Authorization header to a different origin.
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::SameOriginRedirectPolicy);
}

void SteamGrid::fetchGrid(const QString &gameName, const QUuid &gameId, const QString &apiKey) {
    searchGame(u"grids"_s, gameName, gameId, apiKey, u"grid"_s, ArtworkKind::Grid);
}

void SteamGrid::fetchIcon(const QString &gameName, const QUuid &gameId, const QString &apiKey) {
    searchGame(u"icons"_s, gameName, gameId, apiKey, u"icon"_s, ArtworkKind::Icon);
}

void SteamGrid::searchGame(const QString &endpoint, const QString &gameName, const QUuid &gameId, const QString &apiKey,
                           const QString &suffix, ArtworkKind kind) {
    if (!m_nam) {
        emitError(gameId, kind, u"Network manager is unavailable."_s);
        return;
    }
    QUrl url(QString::fromLatin1(API_BASE) + u"/search/autocomplete/"_s +
             QString::fromUtf8(QUrl::toPercentEncoding(gameName)));

    QNetworkRequest req(url);
    setCommonRequestAttrs(req, apiKey);

    QNetworkReply *reply = m_nam->get(req);
    connect(reply, &QNetworkReply::finished, this, [this, reply, endpoint, gameId, apiKey, suffix, kind, gameName]() {
        onSearchReply(reply, endpoint, gameId, apiKey, suffix, kind, gameName);
    });
}

void SteamGrid::onSearchReply(QNetworkReply *reply, const QString &endpoint, const QUuid &gameId, const QString &apiKey,
                              const QString &suffix, ArtworkKind kind, const QString &gameName) {
    reply->deleteLater();

    QJsonArray data;
    QString err;
    if (!readJsonArrayReply(reply, u"Search failed"_s, u"Search returned an invalid response."_s, &data, &err)) {
        emitError(gameId, kind, err);
        return;
    }

    if (data.isEmpty()) {
        const QString err = u"No games found for '%1'"_s.arg(gameName);
        emitError(gameId, kind, err);
        return;
    }

    QList<int> exactMatches;
    const QString normalizedName = gameName.trimmed();
    for (const QJsonValue &v : data) {
        if (!v.isObject() || v[u"name"_s].toString().trimmed().compare(normalizedName, Qt::CaseInsensitive) != 0)
            continue;
        const int id = v[u"id"_s].toInt(-1);
        if (id > 0)
            exactMatches.append(id);
    }

    int steamId = -1;
    if (exactMatches.size() == 1) {
        steamId = exactMatches.first();
    } else if (exactMatches.size() > 1) {
        emitError(gameId, kind, u"Multiple exact SteamGridDB matches found for '%1'."_s.arg(gameName));
        return;
    } else if (data.size() == 1) {
        steamId = data.first()[u"id"_s].toInt(-1);
        if (steamId <= 0) {
            emitError(gameId, kind, u"Search returned an invalid game result for '%1'."_s.arg(gameName));
            return;
        }
    } else {
        emitError(gameId, kind, u"Could not identify an unambiguous SteamGridDB match for '%1'."_s.arg(gameName));
        return;
    }

    fetchAssetList(endpoint, steamId, gameId, apiKey, suffix, kind, gameName, kind == ArtworkKind::Grid);
}

void SteamGrid::fetchAssetList(const QString &endpoint, int steamId, const QUuid &gameId, const QString &apiKey,
                               const QString &suffix, ArtworkKind kind, const QString &gameName, bool filterGridSize) {
    if (!m_nam) {
        emitError(gameId, kind, u"Network manager is unavailable."_s);
        return;
    }
    QUrl url(QString::fromLatin1(API_BASE) + u"/%1/game/%2"_s.arg(endpoint).arg(steamId));
    if (filterGridSize) {
        QUrlQuery query;
        query.addQueryItem(u"dimensions"_s, u"600x900"_s);
        url.setQuery(query);
    }

    QNetworkRequest req(url);
    setCommonRequestAttrs(req, apiKey);

    QNetworkReply *reply = m_nam->get(req);
    connect(reply, &QNetworkReply::finished, this,
            [this, reply, endpoint, steamId, gameId, apiKey, suffix, kind, gameName, filterGridSize]() {
                onAssetListReply(reply, endpoint, steamId, gameId, apiKey, suffix, kind, gameName, filterGridSize);
            });
}

void SteamGrid::onAssetListReply(QNetworkReply *reply, const QString &endpoint, int steamId, const QUuid &gameId,
                                 const QString &apiKey, const QString &suffix, ArtworkKind kind,
                                 const QString &gameName, bool filterGridSize) {
    reply->deleteLater();

    QJsonArray data;
    QString err;
    if (!readJsonArrayReply(reply, u"Asset request failed"_s, u"Asset request returned an invalid response."_s, &data,
                            &err)) {
        emitError(gameId, kind, err);
        return;
    }

    if (data.isEmpty()) {
        if (filterGridSize) {
            fetchAssetList(endpoint, steamId, gameId, apiKey, suffix, kind, gameName, false);
            return;
        }
        const QString err = u"No %1 images found for '%2'"_s.arg(suffix, gameName);
        emitError(gameId, kind, err);
        return;
    }

    QStringList sufficientResolutionUrls;
    QStringList fallbackUrls;
    for (const QJsonValue &value : data) {
        if (!value.isObject())
            continue;
        const QJsonObject asset = value.toObject();
        const QString imageUrl = asset.value(u"url"_s).toString();
        if (imageUrl.isEmpty())
            continue;

        const int width = asset.value(u"width"_s).toInt();
        const int height = asset.value(u"height"_s).toInt();
        const bool sufficientResolution =
            kind != ArtworkKind::Icon || (width >= MIN_ICON_DIMENSION && height >= MIN_ICON_DIMENSION);
        (sufficientResolution ? sufficientResolutionUrls : fallbackUrls).append(imageUrl);
    }
    if (sufficientResolutionUrls.isEmpty() && fallbackUrls.isEmpty()) {
        const QString err = u"No usable %1 image URLs found for '%2'"_s.arg(suffix, gameName);
        emitError(gameId, kind, err);
        return;
    }

    QStringList imageUrls;
    for (const QString &imageUrl : sufficientResolutionUrls) {
        imageUrls.append(imageUrl);
        if (imageUrls.size() == MAX_ASSET_CANDIDATES)
            break;
    }
    for (const QString &imageUrl : fallbackUrls) {
        if (imageUrls.size() == MAX_ASSET_CANDIDATES)
            break;
        imageUrls.append(imageUrl);
    }
    downloadAsset(imageUrls, 0, 0, {}, gameId, suffix, kind);
}

void SteamGrid::downloadAsset(const QStringList &imageUrls, int assetIndex, int retryCount, const QString &lastError,
                              const QUuid &gameId, const QString &suffix, ArtworkKind kind) {
    if (!m_nam) {
        emitError(gameId, kind, u"Network manager is unavailable."_s);
        return;
    }
    if (assetIndex >= imageUrls.size()) {
        emitError(gameId, kind, lastError.isEmpty() ? u"No usable %1 images were available."_s.arg(suffix) : lastError);
        return;
    }

    const QUrl url(imageUrls.at(assetIndex));
    if (!isAllowedAssetUrl(url)) {
        downloadAsset(imageUrls, assetIndex + 1, 0, u"Image URL is not a trusted HTTPS SteamGridDB address."_s, gameId,
                      suffix, kind);
        return;
    }

    QNetworkRequest req{url};
    req.setTransferTimeout(30000);
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::SameOriginRedirectPolicy);

    QNetworkReply *reply = m_nam->get(req);
    constexpr qint64 maxImageBytes = 20 * 1024 * 1024;
    reply->setReadBufferSize(maxImageBytes + 1);
    auto data = std::make_shared<QByteArray>();
    auto collectData = [reply, data]() {
        constexpr qint64 maxBytes = 20 * 1024 * 1024;
        while (reply->bytesAvailable() > 0 && data->size() <= maxBytes) {
            const qint64 remaining = maxBytes + 1 - data->size();
            data->append(reply->read(remaining));
        }
        if (data->size() > maxBytes)
            reply->abort();
    };
    connect(reply, &QIODevice::readyRead, this, collectData);
    connect(reply, &QNetworkReply::finished, this,
            [this, reply, imageUrls, assetIndex, retryCount, gameId, suffix, kind, data, collectData]() {
                collectData();
                onImageReply(reply, imageUrls, assetIndex, retryCount, gameId, suffix, kind, *data);
            });
}

void SteamGrid::onImageReply(QNetworkReply *reply, const QStringList &imageUrls, int assetIndex, int retryCount,
                             const QUuid &gameId, const QString &suffix, ArtworkKind kind, const QByteArray &data) {
    reply->deleteLater();

    constexpr qint64 maxImageBytes = 20 * 1024 * 1024;
    if (data.size() > maxImageBytes) {
        const QString err = u"Image response exceeds the 20 MiB limit."_s;
        tryNextAsset(reply, imageUrls, assetIndex, retryCount, gameId, suffix, kind, err, false);
        return;
    }

    if (reply->error() != QNetworkReply::NoError) {
        const QString err = u"Image download failed: %1"_s.arg(describeReplyError(reply));
        tryNextAsset(reply, imageUrls, assetIndex, retryCount, gameId, suffix, kind, err,
                     isTransientAssetFailure(reply));
        return;
    }

    const QString contentType = reply->header(QNetworkRequest::ContentTypeHeader).toString().toLower();
    const QString extension = imageExtension(data);
    if (extension.isEmpty() && !contentType.contains(u"image/png"_s) && !contentType.contains(u"image/jpeg"_s) &&
        !contentType.contains(u"image/webp"_s) && !contentType.contains(u"image/vnd.microsoft.icon"_s)) {
        const QString err = u"Image response has an unexpected content type."_s;
        tryNextAsset(reply, imageUrls, assetIndex, retryCount, gameId, suffix, kind, err, false);
        return;
    }

    if (extension.isEmpty()) {
        const QString err = u"Image response is not a supported image."_s;
        tryNextAsset(reply, imageUrls, assetIndex, retryCount, gameId, suffix, kind, err, false);
        return;
    }

    const QString dir = assetDir();
    if (!QDir().mkpath(dir)) {
        const QString err = u"Failed to create image directory: %1"_s.arg(dir);
        emitError(gameId, kind, err);
        return;
    }

    const QString path = dir + u"/%1_%2.%3"_s.arg(gameId.toString(QUuid::WithoutBraces), suffix, extension);

    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly)) {
        const QString err = u"Failed to save image to %1"_s.arg(path);
        emitError(gameId, kind, err);
        return;
    }
    if (f.write(data) != data.size()) {
        const QString err = u"Failed to write image to disk: %1"_s.arg(path);
        emitError(gameId, kind, err);
        return;
    }
    if (!f.commit()) {
        const QString err = u"Failed to write image to disk: %1"_s.arg(path);
        emitError(gameId, kind, err);
        return;
    }

    emitFetched(gameId, kind, path);
}

void SteamGrid::tryNextAsset(QNetworkReply *reply, const QStringList &imageUrls, int assetIndex, int retryCount,
                             const QUuid &gameId, const QString &suffix, ArtworkKind kind, const QString &error,
                             bool retryable) {
    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    if (status == 429 && (!retryable || retryCount >= MAX_ASSET_RETRIES)) {
        emitError(gameId, kind, error);
        return;
    }

    if (retryable && retryCount < MAX_ASSET_RETRIES) {
        const int delayMs = assetRetryDelayMs(reply, retryCount);
        if (delayMs >= 0) {
            QTimer::singleShot(delayMs, this, [this, imageUrls, assetIndex, retryCount, error, gameId, suffix, kind]() {
                downloadAsset(imageUrls, assetIndex, retryCount + 1, error, gameId, suffix, kind);
            });
            return;
        }
        if (status == 429) {
            emitError(gameId, kind, error);
            return;
        }
    }
    downloadAsset(imageUrls, assetIndex + 1, 0, error, gameId, suffix, kind);
}

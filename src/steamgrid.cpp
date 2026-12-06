#include "steamgrid.h"
#include "app_paths.h"

#include <QDir>
#include <QSaveFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QUrl>
#include <QUrlQuery>
#include <memory>
using namespace Qt::Literals::StringLiterals;

static constexpr auto API_BASE = "https://www.steamgriddb.com/api/v2";
static const QString API_HOST = u"www.steamgriddb.com"_s;
static const QString CDN_HOST = u"cdn.steamgriddb.com"_s;
static const QString CDN2_HOST = u"cdn2.steamgriddb.com"_s;

bool SteamGrid::isAllowedAssetUrl(const QUrl &url) {
    if (url.scheme() != u"https"_s)
        return false;
    const int port = url.port(-1);
    if ((port != -1 && port != 443) || !url.userInfo().isEmpty())
        return false;
    return url.host() == API_HOST || url.host() == CDN_HOST || url.host() == CDN2_HOST;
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
    return {};
}

static QString describeReplyError(QNetworkReply *reply) {
    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    if (status < 400)
        return reply->errorString();

    // Prefer the API's own JSON error message (e.g. invalid API key) when present.
    QString detail;
    if (reply->rawHeader("Content-Type").contains("json")) {
        const QJsonObject obj = QJsonDocument::fromJson(reply->readAll()).object();
        const QString message = obj.value(u"message"_s).toString();
        if (!message.isEmpty())
            detail = u" — %1"_s.arg(message);
    }
    return u"HTTP %1%2"_s.arg(status).arg(detail);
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

    if (reply->error() != QNetworkReply::NoError) {
        const QString err = u"Search failed: %1"_s.arg(describeReplyError(reply));
        emitError(gameId, kind, err);
        return;
    }

    QJsonParseError parseError;
    const QJsonDocument doc = QJsonDocument::fromJson(reply->readAll(), &parseError);
    if (parseError.error != QJsonParseError::NoError || !doc.isObject() || !doc.object()[u"data"_s].isArray()) {
        const QString err = u"Search returned an invalid response."_s;
        emitError(gameId, kind, err);
        return;
    }
    const QJsonArray data = doc.object()[u"data"_s].toArray();

    if (data.isEmpty()) {
        const QString err = u"No games found for '%1'"_s.arg(gameName);
        emitError(gameId, kind, err);
        return;
    }

    int steamId = -1;
    const QString nameLower = gameName.trimmed().toLower();
    for (const QJsonValue &v : data) {
        if (v[u"name"_s].toString().toLower() == nameLower) {
            steamId = v[u"id"_s].toInt();
            break;
        }
    }
    if (steamId < 0)
        steamId = data.first()[u"id"_s].toInt();

    fetchAssetList(endpoint, steamId, gameId, apiKey, suffix, kind, gameName);
}

void SteamGrid::fetchAssetList(const QString &endpoint, int steamId, const QUuid &gameId, const QString &apiKey,
                               const QString &suffix, ArtworkKind kind, const QString &gameName) {
    if (!m_nam) {
        emitError(gameId, kind, u"Network manager is unavailable."_s);
        return;
    }
    QUrl url(QString::fromLatin1(API_BASE) + u"/%1/game/%2"_s.arg(endpoint).arg(steamId));

    QNetworkRequest req(url);
    setCommonRequestAttrs(req, apiKey);

    QNetworkReply *reply = m_nam->get(req);
    connect(reply, &QNetworkReply::finished, this, [this, reply, gameId, suffix, kind, gameName]() {
        onAssetListReply(reply, gameId, suffix, kind, gameName);
    });
}

void SteamGrid::onAssetListReply(QNetworkReply *reply, const QUuid &gameId, const QString &suffix, ArtworkKind kind,
                                 const QString &gameName) {
    reply->deleteLater();

    if (reply->error() != QNetworkReply::NoError) {
        const QString err = u"Asset request failed: %1"_s.arg(describeReplyError(reply));
        emitError(gameId, kind, err);
        return;
    }

    QJsonParseError parseError;
    const QJsonDocument doc = QJsonDocument::fromJson(reply->readAll(), &parseError);
    if (parseError.error != QJsonParseError::NoError || !doc.isObject() || !doc.object()[u"data"_s].isArray()) {
        const QString err = u"Asset request returned an invalid response."_s;
        emitError(gameId, kind, err);
        return;
    }
    const QJsonArray data = doc.object()[u"data"_s].toArray();

    if (data.isEmpty()) {
        const QString err = u"No %1 images found for '%2'"_s.arg(suffix, gameName);
        emitError(gameId, kind, err);
        return;
    }

    const QString imageUrl = data.first()[u"url"_s].toString();
    downloadAsset(imageUrl, gameId, suffix, kind);
}

void SteamGrid::downloadAsset(const QString &imageUrl, const QUuid &gameId, const QString &suffix, ArtworkKind kind) {
    if (!m_nam) {
        emitError(gameId, kind, u"Network manager is unavailable."_s);
        return;
    }
    const QUrl url(imageUrl);
    if (!isAllowedAssetUrl(url)) {
        const QString err = u"Image URL is not a trusted HTTPS SteamGridDB address."_s;
        emitError(gameId, kind, err);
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
    connect(reply, &QNetworkReply::finished, this, [this, reply, gameId, suffix, kind, data, collectData]() {
        collectData();
        onImageReply(reply, gameId, suffix, kind, *data);
    });
}

void SteamGrid::onImageReply(QNetworkReply *reply, const QUuid &gameId, const QString &suffix, ArtworkKind kind,
                             const QByteArray &data) {
    reply->deleteLater();

    constexpr qint64 maxImageBytes = 20 * 1024 * 1024;
    if (data.size() > maxImageBytes) {
        const QString err = u"Image response exceeds the 20 MiB limit."_s;
        emitError(gameId, kind, err);
        return;
    }

    if (reply->error() != QNetworkReply::NoError) {
        const QString err = u"Image download failed: %1"_s.arg(describeReplyError(reply));
        emitError(gameId, kind, err);
        return;
    }

    const QString contentType = reply->header(QNetworkRequest::ContentTypeHeader).toString().toLower();
    if (!contentType.contains(u"image/png"_s) && !contentType.contains(u"image/jpeg"_s) &&
        !contentType.contains(u"image/webp"_s)) {
        const QString err = u"Image response has an unexpected content type."_s;
        emitError(gameId, kind, err);
        return;
    }

    const QString extension = imageExtension(data);
    if (extension.isEmpty()) {
        const QString err = u"Image response is not a supported image."_s;
        emitError(gameId, kind, err);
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

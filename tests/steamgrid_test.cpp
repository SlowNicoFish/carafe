#include "steamgrid.h"
#include "app_paths.h"

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTest>
#include <QTimer>
#include <QUrlQuery>

#include <algorithm>
#include <cstring>

using namespace Qt::Literals::StringLiterals;

namespace {

class FakeReply : public QNetworkReply {
public:
    FakeReply(const QNetworkRequest &request, const QByteArray &payload, const QString &contentType, int statusCode,
              NetworkError error, const QByteArray &retryAfter, QObject *parent)
        : QNetworkReply(parent)
        , m_payload(payload) {
        setRequest(request);
        setUrl(request.url());
        setOperation(QNetworkAccessManager::GetOperation);
        setAttribute(QNetworkRequest::HttpStatusCodeAttribute, statusCode);
        setHeader(QNetworkRequest::ContentTypeHeader, contentType);
        if (!retryAfter.isEmpty())
            setRawHeader("Retry-After", retryAfter);
        if (error != NoError)
            setError(error, u"Test network error"_s);
        open(QIODevice::ReadOnly | QIODevice::Unbuffered);
    }

    void send() {
        setFinished(true);
        Q_EMIT readyRead();
        Q_EMIT finished();
    }

    void abort() override {}

protected:
    qint64 bytesAvailable() const override { return m_payload.size() - m_offset + QNetworkReply::bytesAvailable(); }

    qint64 readData(char *data, qint64 maxSize) override {
        const qint64 available = m_payload.size() - m_offset;
        if (available <= 0)
            return 0;
        const qint64 count = std::min(maxSize, available);
        std::memcpy(data, m_payload.constData() + m_offset, static_cast<size_t>(count));
        m_offset += count;
        return count;
    }

private:
    QByteArray m_payload;
    qint64 m_offset = 0;
};

class FakeNetworkAccessManager : public QNetworkAccessManager {
public:
    QList<QNetworkRequest> requests;
    QList<QByteArray> payloads;
    QList<QString> contentTypes;
    QList<int> statusCodes;
    QList<QNetworkReply::NetworkError> errors;
    QList<QByteArray> retryAfterHeaders;

protected:
    QNetworkReply *createRequest(Operation, const QNetworkRequest &request, QIODevice *) override {
        const int index = requests.size();
        requests.append(request);
        const QByteArray payload = index < payloads.size() ? payloads.at(index) : QByteArray{};
        const QString contentType = index < contentTypes.size() ? contentTypes.at(index) : u"application/json"_s;
        const int statusCode = index < statusCodes.size() ? statusCodes.at(index) : 200;
        const QNetworkReply::NetworkError error = index < errors.size() ? errors.at(index) : QNetworkReply::NoError;
        const QByteArray retryAfter = index < retryAfterHeaders.size() ? retryAfterHeaders.at(index) : QByteArray{};
        auto *reply = new FakeReply(request, payload, contentType, statusCode, error, retryAfter, this);
        QTimer::singleShot(0, reply, [reply] { reply->send(); });
        return reply;
    }
};

QByteArray searchResponse() {
    return R"({"data":[{"id":42,"name":"My Game"}]})";
}

QByteArray assetListResponse(const QStringList &urls) {
    QJsonArray assets;
    for (const QString &url : urls)
        assets.append(QJsonObject{{u"url"_s, url}});
    return QJsonDocument(QJsonObject{{u"data"_s, assets}}).toJson();
}

QByteArray assetListResponse(const QString &url) {
    return assetListResponse(QStringList{url});
}

QByteArray pngBytes() {
    return QByteArray::fromHex("89504e470d0a1a0a") + "png payload";
}

QString assetDirectory() {
    return AppPaths::dataDirectory() + u"/icons"_s;
}

} // namespace

class SteamGridTest : public QObject {
    Q_OBJECT

private Q_SLOTS:
    void initTestCase();
    void cleanupTestCase();
    void init();
    void validatesAssetUrls_data();
    void validatesAssetUrls();
    void detectsImageFormats();
    void fetchesArtworkWithoutLeakingTheApiKey();
    void selectsExactGameMatchInsteadOfFirstResult();
    void refusesAmbiguousGameSearch();
    void fallsBackWhenPortraitGridsAreUnavailable();
    void triesNextAssetAfterNotFound();
    void retriesTransientAssetFailure();
    void includesApiErrorsInNetworkFailure();
    void fetchesIconWithGenericContentType();
    void prefersSufficientResolutionWithoutReordering();
    void fallsBackWhenOnlySmallIconsAreAvailable();
    void fetchesIcoIcon();
    void rejectsUnsafeAssetUrlsFromApiResponse_data();
    void rejectsUnsafeAssetUrlsFromApiResponse();
    void rejectsNonImagePayloads();
    void rejectsImageContentTypeWithNonImageBytes();
    void rejectsOversizedImageResponse();
};

void SteamGridTest::initTestCase() {
    QStandardPaths::setTestModeEnabled(true);
    QDir(assetDirectory()).removeRecursively();
    QVERIFY(QDir().mkpath(assetDirectory()));
}

void SteamGridTest::cleanupTestCase() {
    QDir(assetDirectory()).removeRecursively();
}

void SteamGridTest::init() {
    QDir(assetDirectory()).removeRecursively();
    QVERIFY(QDir().mkpath(assetDirectory()));
}

void SteamGridTest::validatesAssetUrls_data() {
    QTest::addColumn<QString>("url");
    QTest::addColumn<bool>("allowed");

    QTest::newRow("cdn https") << u"https://cdn.steamgriddb.com/a.png"_s << true;
    QTest::newRow("cdn2 https") << u"https://cdn2.steamgriddb.com/a.png"_s << true;
    QTest::newRow("api https") << u"https://www.steamgriddb.com/a.png"_s << true;
    QTest::newRow("http") << u"http://cdn.steamgriddb.com/a.png"_s << false;
    QTest::newRow("local file") << u"file:///etc/passwd"_s << false;
    QTest::newRow("other host") << u"https://evil.example/a.png"_s << false;
    QTest::newRow("host suffix trick") << u"https://cdn.steamgriddb.com.evil.example/a.png"_s << false;
    QTest::newRow("nonstandard port") << u"https://cdn.steamgriddb.com:8443/a.png"_s << false;
    QTest::newRow("user info trick") << u"https://user@cdn.steamgriddb.com/a.png"_s << false;
}

void SteamGridTest::validatesAssetUrls() {
    QFETCH(QString, url);
    QFETCH(bool, allowed);
    QCOMPARE(SteamGrid::isAllowedAssetUrl(QUrl(url)), allowed);
}

void SteamGridTest::detectsImageFormats() {
    QCOMPARE(SteamGrid::imageExtension(QByteArray::fromHex("89504e470d0a1a0a")), u"png"_s);
    QCOMPARE(SteamGrid::imageExtension(QByteArray::fromHex("ffd8ffe0")), u"jpg"_s);
    QCOMPARE(SteamGrid::imageExtension(QByteArray("RIFF1234WEBPVP8 ")), u"webp"_s);
    QCOMPARE(SteamGrid::imageExtension(QByteArray::fromHex("000001000100")), u"ico"_s);
    QVERIFY(SteamGrid::imageExtension("not an image").isEmpty());
}

void SteamGridTest::fetchesArtworkWithoutLeakingTheApiKey() {
    FakeNetworkAccessManager nam;
    nam.payloads = {searchResponse(), assetListResponse(u"https://cdn2.steamgriddb.com/grid.png"_s), pngBytes()};
    nam.contentTypes = {u"application/json"_s, u"application/json"_s, u"image/png"_s};

    SteamGrid grid(&nam);
    const QUuid id = QUuid::createUuid();
    QSignalSpy fetched(&grid, &SteamGrid::gridFetched);
    const QString path = assetDirectory() + u"/%1_grid.png"_s.arg(id.toString(QUuid::WithoutBraces));
    QFile::remove(path);

    grid.fetchGrid(u"My Game"_s, id, u"secret-key"_s);
    QTRY_COMPARE_WITH_TIMEOUT(fetched.count(), 1, 3000);

    QCOMPARE(nam.requests.size(), 3);
    QCOMPARE(nam.requests.at(0).rawHeader("Authorization"), QByteArray("Bearer secret-key"));
    QCOMPARE(nam.requests.at(1).rawHeader("Authorization"), QByteArray("Bearer secret-key"));
    QCOMPARE(QUrlQuery(nam.requests.at(1).url()).queryItemValue(u"dimensions"_s), u"600x900"_s);
    QVERIFY(nam.requests.at(2).rawHeader("Authorization").isEmpty());
    for (const QNetworkRequest &request : nam.requests)
        QCOMPARE(request.attribute(QNetworkRequest::RedirectPolicyAttribute).toInt(),
                 int(QNetworkRequest::SameOriginRedirectPolicy));

    QCOMPARE(fetched.takeFirst().at(1).toString(), path);
    QFile saved(path);
    QVERIFY(saved.open(QIODevice::ReadOnly));
    QCOMPARE(saved.readAll(), pngBytes());
    saved.close();
    QVERIFY(saved.remove());
}

void SteamGridTest::selectsExactGameMatchInsteadOfFirstResult() {
    FakeNetworkAccessManager nam;
    nam.payloads = {R"({"data":[{"id":99,"name":"My Game Deluxe"},{"id":42,"name":"My Game"}]})",
                    assetListResponse(u"https://cdn.steamgriddb.com/grid.png"_s), pngBytes()};
    nam.contentTypes = {u"application/json"_s, u"application/json"_s, u"image/png"_s};
    SteamGrid grid(&nam);
    QSignalSpy fetched(&grid, &SteamGrid::gridFetched);

    grid.fetchGrid(u"My Game"_s, QUuid::createUuid(), u"secret-key"_s);
    QTRY_COMPARE_WITH_TIMEOUT(fetched.count(), 1, 3000);

    QVERIFY(nam.requests.at(1).url().path().endsWith(u"/grids/game/42"_s));
    const QString path = fetched.takeFirst().at(1).toString();
    QFile::remove(path);
}

void SteamGridTest::refusesAmbiguousGameSearch() {
    FakeNetworkAccessManager nam;
    nam.payloads = {R"({"data":[{"id":99,"name":"My Game Deluxe"},{"id":42,"name":"My Game 2"}]})"};
    SteamGrid grid(&nam);
    QSignalSpy error(&grid, &SteamGrid::gridError);

    grid.fetchGrid(u"My Game"_s, QUuid::createUuid(), u"secret-key"_s);
    QTRY_COMPARE_WITH_TIMEOUT(error.count(), 1, 3000);

    QCOMPARE(nam.requests.size(), 1);
    QVERIFY(error.takeFirst().at(1).toString().contains(u"unambiguous"_s));
}

void SteamGridTest::fallsBackWhenPortraitGridsAreUnavailable() {
    FakeNetworkAccessManager nam;
    nam.payloads = {searchResponse(), R"({"data":[]})", assetListResponse(u"https://cdn.steamgriddb.com/grid.png"_s),
                    pngBytes()};
    nam.contentTypes = {u"application/json"_s, u"application/json"_s, u"application/json"_s, u"image/png"_s};

    SteamGrid grid(&nam);
    const QUuid id = QUuid::createUuid();
    QSignalSpy fetched(&grid, &SteamGrid::gridFetched);
    const QString path = assetDirectory() + u"/%1_grid.png"_s.arg(id.toString(QUuid::WithoutBraces));

    grid.fetchGrid(u"My Game"_s, id, u"secret-key"_s);
    QTRY_COMPARE_WITH_TIMEOUT(fetched.count(), 1, 3000);

    QCOMPARE(nam.requests.size(), 4);
    QCOMPARE(QUrlQuery(nam.requests.at(1).url()).queryItemValue(u"dimensions"_s), u"600x900"_s);
    QVERIFY(QUrlQuery(nam.requests.at(2).url()).isEmpty());
    QFile::remove(path);
}

void SteamGridTest::triesNextAssetAfterNotFound() {
    FakeNetworkAccessManager nam;
    nam.payloads = {searchResponse(),
                    assetListResponse(QStringList{u"https://cdn.steamgriddb.com/missing.png"_s,
                                                  u"https://cdn2.steamgriddb.com/available.png"_s}),
                    "not found", pngBytes()};
    nam.contentTypes = {u"application/json"_s, u"application/json"_s, u"text/plain"_s, u"image/png"_s};
    nam.statusCodes = {200, 200, 404, 200};
    nam.errors = {QNetworkReply::NoError, QNetworkReply::NoError, QNetworkReply::ContentNotFoundError,
                  QNetworkReply::NoError};
    SteamGrid grid(&nam);
    const QUuid id = QUuid::createUuid();
    QSignalSpy fetched(&grid, &SteamGrid::gridFetched);

    grid.fetchGrid(u"My Game"_s, id, u"secret-key"_s);
    QTRY_COMPARE_WITH_TIMEOUT(fetched.count(), 1, 3000);

    QCOMPARE(nam.requests.size(), 4);
    QCOMPARE(nam.requests.at(2).url().host(), u"cdn.steamgriddb.com"_s);
    QCOMPARE(nam.requests.at(3).url().host(), u"cdn2.steamgriddb.com"_s);
    QFile::remove(fetched.takeFirst().at(1).toString());
}

void SteamGridTest::retriesTransientAssetFailure() {
    FakeNetworkAccessManager nam;
    nam.payloads = {searchResponse(), assetListResponse(u"https://cdn.steamgriddb.com/grid.png"_s), "temporary error",
                    pngBytes()};
    nam.contentTypes = {u"application/json"_s, u"application/json"_s, u"text/plain"_s, u"image/png"_s};
    nam.statusCodes = {200, 200, 503, 200};
    nam.errors = {QNetworkReply::NoError, QNetworkReply::NoError, QNetworkReply::ServiceUnavailableError,
                  QNetworkReply::NoError};
    nam.retryAfterHeaders = {{}, {}, "0", {}};
    SteamGrid grid(&nam);
    QSignalSpy fetched(&grid, &SteamGrid::gridFetched);

    grid.fetchGrid(u"My Game"_s, QUuid::createUuid(), u"secret-key"_s);
    QTRY_COMPARE_WITH_TIMEOUT(fetched.count(), 1, 3000);

    QCOMPARE(nam.requests.size(), 4);
    QCOMPARE(nam.requests.at(2).url(), nam.requests.at(3).url());
    QFile::remove(fetched.takeFirst().at(1).toString());
}

void SteamGridTest::includesApiErrorsInNetworkFailure() {
    FakeNetworkAccessManager nam;
    nam.payloads = {R"({"success":false,"errors":["Invalid API key"]})"};
    nam.contentTypes = {u"Application/JSON"_s};
    nam.statusCodes = {401};
    nam.errors = {QNetworkReply::AuthenticationRequiredError};
    SteamGrid grid(&nam);
    QSignalSpy error(&grid, &SteamGrid::gridError);

    grid.fetchGrid(u"My Game"_s, QUuid::createUuid(), u"secret-key"_s);
    QTRY_COMPARE_WITH_TIMEOUT(error.count(), 1, 3000);

    QVERIFY(error.takeFirst().at(1).toString().contains(u"Invalid API key"_s));
}

void SteamGridTest::fetchesIconWithGenericContentType() {
    FakeNetworkAccessManager nam;
    nam.payloads = {searchResponse(), assetListResponse(u"https://cdn2.steamgriddb.com/icon.png"_s), pngBytes()};
    nam.contentTypes = {u"application/json"_s, u"application/json"_s, u"application/octet-stream"_s};

    SteamGrid grid(&nam);
    const QUuid id = QUuid::createUuid();
    QSignalSpy fetched(&grid, &SteamGrid::iconFetched);
    const QString path = assetDirectory() + u"/%1_icon.png"_s.arg(id.toString(QUuid::WithoutBraces));
    QFile::remove(path);

    grid.fetchIcon(u"My Game"_s, id, u"secret-key"_s);
    QTRY_COMPARE_WITH_TIMEOUT(fetched.count(), 1, 3000);

    QCOMPARE(fetched.takeFirst().at(1).toString(), path);
    QFile saved(path);
    QVERIFY(saved.open(QIODevice::ReadOnly));
    QCOMPARE(saved.readAll(), pngBytes());
    saved.close();
    QVERIFY(saved.remove());
}

void SteamGridTest::prefersSufficientResolutionWithoutReordering() {
    const QByteArray assets = R"({"data":[
        {"url":"https://cdn.steamgriddb.com/small.png","width":64,"height":64},
        {"url":"https://cdn2.steamgriddb.com/usable.png","width":256,"height":256},
        {"url":"https://cdn.steamgriddb.com/largest.png","width":512,"height":512}
    ]})";
    FakeNetworkAccessManager nam;
    nam.payloads = {searchResponse(), assets, pngBytes()};
    nam.contentTypes = {u"application/json"_s, u"application/json"_s, u"image/png"_s};
    SteamGrid grid(&nam);
    QSignalSpy fetched(&grid, &SteamGrid::iconFetched);

    grid.fetchIcon(u"My Game"_s, QUuid::createUuid(), u"secret-key"_s);
    QTRY_COMPARE_WITH_TIMEOUT(fetched.count(), 1, 3000);

    QCOMPARE(nam.requests.at(2).url().path(), u"/usable.png"_s);
    QFile::remove(fetched.takeFirst().at(1).toString());
}

void SteamGridTest::fallsBackWhenOnlySmallIconsAreAvailable() {
    const QByteArray assets = R"({"data":[
        {"url":"https://cdn.steamgriddb.com/small.png","width":64,"height":64}
    ]})";
    FakeNetworkAccessManager nam;
    nam.payloads = {searchResponse(), assets, pngBytes()};
    nam.contentTypes = {u"application/json"_s, u"application/json"_s, u"image/png"_s};
    SteamGrid grid(&nam);
    QSignalSpy fetched(&grid, &SteamGrid::iconFetched);

    grid.fetchIcon(u"My Game"_s, QUuid::createUuid(), u"secret-key"_s);
    QTRY_COMPARE_WITH_TIMEOUT(fetched.count(), 1, 3000);

    QCOMPARE(nam.requests.at(2).url().path(), u"/small.png"_s);
    QFile::remove(fetched.takeFirst().at(1).toString());
}

void SteamGridTest::fetchesIcoIcon() {
    const QByteArray icoBytes = QByteArray::fromHex("000001000100") + "ico payload";
    FakeNetworkAccessManager nam;
    nam.payloads = {searchResponse(), assetListResponse(u"https://cdn2.steamgriddb.com/icon.ico"_s), icoBytes};
    nam.contentTypes = {u"application/json"_s, u"application/json"_s, u"image/vnd.microsoft.icon"_s};

    SteamGrid grid(&nam);
    const QUuid id = QUuid::createUuid();
    QSignalSpy fetched(&grid, &SteamGrid::iconFetched);
    const QString path = assetDirectory() + u"/%1_icon.ico"_s.arg(id.toString(QUuid::WithoutBraces));

    grid.fetchIcon(u"My Game"_s, id, u"secret-key"_s);
    QTRY_COMPARE_WITH_TIMEOUT(fetched.count(), 1, 3000);

    QCOMPARE(fetched.takeFirst().at(1).toString(), path);
    QFile saved(path);
    QVERIFY(saved.open(QIODevice::ReadOnly));
    QCOMPARE(saved.readAll(), icoBytes);
    saved.close();
    QVERIFY(saved.remove());
}

void SteamGridTest::rejectsUnsafeAssetUrlsFromApiResponse_data() {
    QTest::addColumn<QString>("url");
    QTest::newRow("file") << u"file:///etc/passwd"_s;
    QTest::newRow("http") << u"http://cdn.steamgriddb.com/grid.png"_s;
    QTest::newRow("other host") << u"https://evil.example/grid.png"_s;
}

void SteamGridTest::rejectsUnsafeAssetUrlsFromApiResponse() {
    QFETCH(QString, url);
    FakeNetworkAccessManager nam;
    nam.payloads = {searchResponse(), assetListResponse(url), "secret file contents"};
    SteamGrid grid(&nam);
    QSignalSpy error(&grid, &SteamGrid::gridError);

    grid.fetchGrid(u"My Game"_s, QUuid::createUuid(), u"secret-key"_s);
    QTRY_COMPARE_WITH_TIMEOUT(error.count(), 1, 3000);

    QCOMPARE(nam.requests.size(), 2);
    QVERIFY(error.takeFirst().at(1).toString().contains(u"trusted"_s));
}

void SteamGridTest::rejectsNonImagePayloads() {
    FakeNetworkAccessManager nam;
    nam.payloads = {searchResponse(), assetListResponse(u"https://cdn.steamgriddb.com/grid.png"_s), "not an image"};
    nam.contentTypes = {u"application/json"_s, u"application/json"_s, u"text/plain"_s};
    SteamGrid grid(&nam);
    QSignalSpy error(&grid, &SteamGrid::gridError);

    grid.fetchGrid(u"My Game"_s, QUuid::createUuid(), u"secret-key"_s);
    QTRY_COMPARE_WITH_TIMEOUT(error.count(), 1, 3000);
    QVERIFY(error.takeFirst().at(1).toString().contains(u"content type"_s));
}

void SteamGridTest::rejectsImageContentTypeWithNonImageBytes() {
    FakeNetworkAccessManager nam;
    nam.payloads = {searchResponse(), assetListResponse(u"https://cdn.steamgriddb.com/grid.png"_s), "not an image"};
    nam.contentTypes = {u"application/json"_s, u"application/json"_s, u"image/png"_s};
    SteamGrid grid(&nam);
    QSignalSpy error(&grid, &SteamGrid::gridError);

    grid.fetchGrid(u"My Game"_s, QUuid::createUuid(), u"secret-key"_s);
    QTRY_COMPARE_WITH_TIMEOUT(error.count(), 1, 3000);
    QVERIFY(error.takeFirst().at(1).toString().contains(u"not a supported image"_s));
}

void SteamGridTest::rejectsOversizedImageResponse() {
    FakeNetworkAccessManager nam;
    nam.payloads = {searchResponse(), assetListResponse(u"https://cdn.steamgriddb.com/grid.png"_s),
                    QByteArray(20 * 1024 * 1024 + 1, 'x')};
    nam.contentTypes = {u"application/json"_s, u"application/json"_s, u"image/png"_s};
    SteamGrid grid(&nam);
    QSignalSpy error(&grid, &SteamGrid::gridError);

    grid.fetchGrid(u"My Game"_s, QUuid::createUuid(), u"secret-key"_s);
    QTRY_COMPARE_WITH_TIMEOUT(error.count(), 1, 5000);
    QVERIFY(error.takeFirst().at(1).toString().contains(u"20 MiB"_s));
}

QTEST_MAIN(SteamGridTest)
#include "steamgrid_test.moc"

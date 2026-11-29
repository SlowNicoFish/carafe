#include "storage.h"
#include "app_paths.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSaveFile>
#include <QSet>
using namespace Qt::Literals::StringLiterals;

Storage::Storage(QObject *parent)
    : QObject(parent) {}

QString Storage::libraryPath() {
    const QString dir = AppPaths::dataDirectory();
    return dir + u"/library.json"_s;
}

// Renames a corrupt library file out of the way so the next save cannot
// silently destroy whatever data it still contained.
bool Storage::quarantineLibrary() const {
    const QString path = libraryPath();
    if (!QFile::exists(path))
        return true;

    const QString timestamp = QDateTime::currentDateTime().toString(u"yyyyMMdd-HHmmss-zzz"_s);
    QString backup = path + u".corrupt-%1"_s.arg(timestamp);
    int suffix = 2;
    const QString base = backup;
    while (QFile::exists(backup))
        backup = u"%1-%2"_s.arg(base).arg(suffix++);

    if (QFile::rename(path, backup)) {
        qWarning() << "Quarantined corrupt library file to" << backup;
        return true;
    }

    // Cross-device or locked files can still be copied out of harm's way.
    if (QFile::copy(path, backup)) {
        qWarning() << "Copied corrupt library file to" << backup;
        return true;
    }

    qWarning() << "Could not quarantine corrupt library file:" << path;
    return false;
}

void Storage::quarantineInvalidRecords(const QJsonArray &records) const {
    if (records.isEmpty())
        return;

    QString path = libraryPath() + u".invalid"_s;
    if (QFile::exists(path)) {
        QFile previous(path);
        if (previous.open(QIODevice::ReadOnly)) {
            QJsonParseError parseError;
            const QJsonDocument doc = QJsonDocument::fromJson(previous.readAll(), &parseError);
            if (parseError.error == QJsonParseError::NoError && doc.isArray() && doc.array() == records)
                return;
        }

        const QString timestamp = QDateTime::currentDateTime().toString(u"yyyyMMdd-HHmmss-zzz"_s);
        path += u"-%1"_s.arg(timestamp);
        int suffix = 2;
        const QString base = path;
        while (QFile::exists(path))
            path = u"%1-%2"_s.arg(base).arg(suffix++);
    }

    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly)) {
        qWarning() << "Could not write invalid library records to" << path;
        return;
    }
    if (!f.write(QJsonDocument(records).toJson()) || !f.commit())
        qWarning() << "Could not commit invalid library records to" << path;
    else
        qWarning() << "Preserved invalid library records in" << path;
}

QList<Game> Storage::loadLibrary() const {
    const QString path = libraryPath();
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        if (QFile::exists(path)) {
            qWarning() << "Could not open library file:" << path << f.errorString();
            m_loadFailed = true;
        }
        return {};
    }

    const QByteArray raw = f.readAll();
    if (f.error() != QFileDevice::NoError) {
        qWarning() << "Could not read library file:" << path << f.errorString();
        m_loadFailed = true;
        return {};
    }

    QJsonParseError parseError;
    const QJsonDocument doc = QJsonDocument::fromJson(raw, &parseError);
    if (parseError.error != QJsonParseError::NoError) {
        qWarning() << "Failed to parse library file:" << parseError.errorString();
        m_loadFailed = !quarantineLibrary();
        return {};
    }
    if (!doc.isArray()) {
        qWarning() << "Library file does not contain a JSON array.";
        m_loadFailed = !quarantineLibrary();
        return {};
    }
    m_loadFailed = false;

    QList<Game> games;
    QSet<QUuid> ids;
    QJsonArray invalid;
    for (const QJsonValue &val : doc.array()) {
        if (!val.isObject()) {
            invalid.append(val);
            continue;
        }
        Game g = Game::fromJson(val.toObject());
        if (!g.isValid() || ids.contains(g.id)) {
            invalid.append(val);
            continue;
        }
        ids.insert(g.id);
        games.append(g);
    }
    quarantineInvalidRecords(invalid);
    qInfo() << "Loaded" << games.size() << "games from" << path;
    return games;
}

bool Storage::saveLibrary(const QList<Game> &games) const {
    if (m_loadFailed) {
        qWarning() << "Refusing to overwrite a library that could not be quarantined.";
        return false;
    }

    const QString path = libraryPath();
    if (!QDir().mkpath(QFileInfo(path).absolutePath()))
        return false;

    QJsonArray arr;
    for (const Game &g : games)
        arr.append(g.toJson());

    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly))
        return false;

    const QByteArray data = QJsonDocument(arr).toJson();
    if (f.write(data) != data.size())
        return false;
    return f.commit();
}

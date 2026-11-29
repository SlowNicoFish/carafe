#include "settings.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QStandardPaths>

using namespace Qt::Literals::StringLiterals;

#ifdef HAVE_KWALLET
#include <KWallet>
#endif

SettingsStore::SettingsStore(QObject *parent)
    : QObject(parent) {}

QString SettingsStore::settingsPath() {
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + u"/carafe"_s;
    return dir + u"/settings.json"_s;
}

static void quarantineSettingsFile(const QString &path) {
    if (!QFile::exists(path))
        return;

    const QString timestamp = QDateTime::currentDateTime().toString(u"yyyyMMdd-HHmmss-zzz"_s);
    QString backup = path + u".corrupt-%1"_s.arg(timestamp);
    int suffix = 2;
    while (QFile::exists(backup))
        backup = path + u".corrupt-%1-%2"_s.arg(timestamp).arg(suffix++);

    if (!QFile::rename(path, backup))
        qWarning() << "Could not quarantine corrupt settings file:" << path;
    else
        qWarning() << "Quarantined corrupt settings file to" << backup;
}

#ifdef HAVE_KWALLET

static const QString walletFolder() {
    return u"Carafe"_s;
}

static KWallet::Wallet *openWallet() {
    return KWallet::Wallet::openWallet(KWallet::Wallet::LocalWallet(), 0);
}

static bool hasWallet() {
    return KWallet::Wallet::isEnabled();
}

static QString readKeyFromWallet(KWallet::Wallet *wallet) {
    if (!wallet->hasFolder(walletFolder()) || !wallet->setFolder(walletFolder()))
        return {};
    QString value;
    if (wallet->readPassword(u"steamgridApiKey"_s, value) != 0)
        return {};
    return value;
}

static bool writeKeyToWallet(KWallet::Wallet *wallet, const QString &key) {
    if (key.isEmpty()) {
        if (!wallet->hasFolder(walletFolder()))
            return true;
        if (!wallet->setFolder(walletFolder()))
            return false;
        if (!wallet->hasEntry(u"steamgridApiKey"_s))
            return true;
        return wallet->removeEntry(u"steamgridApiKey"_s) == 0;
    }

    if (!wallet->hasFolder(walletFolder()) && !wallet->createFolder(walletFolder()))
        return false;
    if (!wallet->setFolder(walletFolder()))
        return false;
    return wallet->writePassword(u"steamgridApiKey"_s, key) == 0;
}

static bool saveApiKeyToWallet(const QString &key) {
    if (!hasWallet())
        return false;
    KWallet::Wallet *wallet = openWallet();
    if (!wallet)
        return false;
    const bool saved = writeKeyToWallet(wallet, key);
    delete wallet;
    return saved;
}

#endif

bool SettingsStore::keyringAvailable() {
#ifdef HAVE_KWALLET
    return hasWallet();
#else
    return false;
#endif
}

AppSettings SettingsStore::loadBasic() {
    m_unmigratedLegacyKey.clear();

    QFile f(settingsPath());
    QJsonObject obj;
    if (f.open(QIODevice::ReadOnly)) {
        QJsonParseError parseError;
        const QJsonDocument doc = QJsonDocument::fromJson(f.readAll(), &parseError);
        if (parseError.error != QJsonParseError::NoError || !doc.isObject()) {
            if (parseError.error != QJsonParseError::NoError)
                qWarning() << "Failed to parse settings file:" << parseError.errorString();
            else
                qWarning() << "Settings file does not contain a JSON object.";
            f.close();
            quarantineSettingsFile(settingsPath());
            return AppSettings::defaults();
        }
        obj = doc.object();
    }

    const bool hasLegacyKey = obj.contains(u"steamgridApiKey"_s);
    QString legacyKey = obj.take(u"steamgridApiKey"_s).toString();
    if (hasLegacyKey) {
        bool keyMigrated = legacyKey.isEmpty();
#ifdef HAVE_KWALLET
        if (!keyMigrated && hasWallet() && !loadApiKey().isEmpty()) {
            // A key explicitly stored in the wallet wins over a stale file copy.
            keyMigrated = true;
        } else if (!keyMigrated) {
            keyMigrated = saveApiKeyToWallet(legacyKey);
        }
#endif
        if (!keyMigrated) {
            m_unmigratedLegacyKey = legacyKey;
            qWarning() << "Could not migrate the legacy SteamGridDB key; preserving it in the settings file.";
        } else if (!writeSettingsFile(obj)) {
            qWarning() << "Could not remove the migrated SteamGridDB key from the settings file.";
        }
        legacyKey.fill(QChar{});
    }

    AppSettings s;
    s.defaultProton = obj[u"defaultProton"_s].toString();
    s.defaultLaunchArgs = obj[u"defaultLaunchArgs"_s].toString();
    s.defaultWrapperCommand = obj[u"defaultWrapperCommand"_s].toString();

    return s;
}

QString SettingsStore::loadApiKey() {
#ifdef HAVE_KWALLET
    if (hasWallet()) {
        KWallet::Wallet *wallet = openWallet();
        if (wallet) {
            const QString key = readKeyFromWallet(wallet);
            delete wallet;
            if (!key.isEmpty())
                return key;
        }
    }
#endif
    return {};
}

bool SettingsStore::hasApiKey() {
#ifdef HAVE_KWALLET
    if (!hasWallet())
        return false;
    KWallet::Wallet *wallet = openWallet();
    if (!wallet)
        return false;
    const bool found = wallet->hasFolder(walletFolder()) && wallet->setFolder(walletFolder()) &&
                       wallet->hasEntry(u"steamgridApiKey"_s);
    delete wallet;
    return found;
#else
    return false;
#endif
}

bool SettingsStore::writeSettingsFile(const QJsonObject &obj) {
    const QString path = settingsPath();
    if (!QDir().mkpath(QFileInfo(path).absolutePath()))
        return false;

    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly))
        return false;

    const QByteArray data = QJsonDocument(obj).toJson();
    if (f.write(data) != data.size())
        return false;
    return f.commit();
}

bool SettingsStore::save(const AppSettings &s) {
    const bool removingKey = s.removeSteamgridApiKey;
    const bool keyChangeRequested = !s.steamgridApiKey.isEmpty() || removingKey;
#ifdef HAVE_KWALLET
    QString previousKey;
    if (keyChangeRequested) {
        if (!hasWallet())
            return false;
        KWallet::Wallet *wallet = openWallet();
        if (!wallet)
            return false;
        previousKey = readKeyFromWallet(wallet);
        delete wallet;
    }
#else
    if (keyChangeRequested)
        return false;
#endif

    QJsonObject obj;
    obj[u"defaultProton"_s] = s.defaultProton;
    obj[u"defaultLaunchArgs"_s] = s.defaultLaunchArgs;
    obj[u"defaultWrapperCommand"_s] = s.defaultWrapperCommand;
    if (!m_unmigratedLegacyKey.isEmpty() && !removingKey)
        obj[u"steamgridApiKey"_s] = m_unmigratedLegacyKey;
    if (!writeSettingsFile(obj))
        return false;

#ifdef HAVE_KWALLET
    if (keyChangeRequested) {
        KWallet::Wallet *wallet = openWallet();
        if (!wallet)
            return false;
        const bool keySaved = writeKeyToWallet(wallet, s.removeSteamgridApiKey ? QString{} : s.steamgridApiKey);
        if (!keySaved && !previousKey.isEmpty()) {
            // Best effort: restore the previous secret if the wallet is still writable.
            writeKeyToWallet(wallet, previousKey);
        }
        if (!keySaved && removingKey && !m_unmigratedLegacyKey.isEmpty()) {
            // The file copy was intentionally omitted above. Put it back if
            // the removal failed so no copy of the key is lost.
            QJsonObject restored = obj;
            restored[u"steamgridApiKey"_s] = m_unmigratedLegacyKey;
            if (!writeSettingsFile(restored))
                qWarning() << "Could not restore the legacy SteamGridDB key after a failed removal.";
        }
        delete wallet;
        previousKey.fill(QChar{});
        if (!keySaved)
            return false;

        if (!m_unmigratedLegacyKey.isEmpty() && !removingKey) {
            QJsonObject cleaned = obj;
            cleaned.remove(u"steamgridApiKey"_s);
            if (!writeSettingsFile(cleaned))
                qWarning() << "Could not remove the migrated SteamGridDB key from the settings file.";
            // A later load will strip any stale file copy without overwriting
            // the wallet key that was just written.
        }
        m_unmigratedLegacyKey.clear();
    }
#endif
    return true;
}

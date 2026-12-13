#include "settings.h"

#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QStandardPaths>
#include <QTest>

using namespace Qt::Literals::StringLiterals;

class SettingsTest : public QObject {
    Q_OBJECT

private Q_SLOTS:
    void initTestCase();
    void cleanup();
    void cleanupTestCase();
    void init();
    void malformedSettingsAreQuarantined();
    void nonObjectSettingsAreQuarantined();
    void legacyApiKeyMigration();
    void savingApiKeyWithoutKeyringFailsGracefully();
    void savingApiKeyWithoutKeyringDoesNotOverwriteSettings();
    void savingSettingsWithoutKeyChangeSucceeds();
    void unmigratedLegacyKeySurvivesSettingsSave();

private:
    QString settingsDirectory() const;
    QString settingsPath() const;
    QStringList quarantinedFiles() const;
    bool removeTestApiKey();
    bool restoreApiKey();

    bool m_hadApiKey = false;
    QString m_previousApiKey;
};

QString SettingsTest::settingsDirectory() const {
    return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + u"/carafe"_s;
}

QString SettingsTest::settingsPath() const {
    return settingsDirectory() + u"/settings.json"_s;
}

QStringList SettingsTest::quarantinedFiles() const {
    return QDir(settingsDirectory()).entryList({u"settings.json.corrupt-*"_s}, QDir::Files);
}

void SettingsTest::initTestCase() {
    QStandardPaths::setTestModeEnabled(true);
    if (SettingsStore::keyringAvailable()) {
        m_hadApiKey = SettingsStore::hasApiKey();
        m_previousApiKey = SettingsStore::loadApiKey();
    }
}

bool SettingsTest::removeTestApiKey() {
    if (!SettingsStore::keyringAvailable())
        return true;
    SettingsStore store;
    AppSettings settings;
    settings.removeSteamgridApiKey = true;
    return store.save(settings);
}

bool SettingsTest::restoreApiKey() {
    if (!SettingsStore::keyringAvailable())
        return true;

    SettingsStore store;
    AppSettings settings;
    if (m_hadApiKey && !m_previousApiKey.isEmpty())
        settings.steamgridApiKey = m_previousApiKey;
    else
        settings.removeSteamgridApiKey = true;
    return store.save(settings);
}

void SettingsTest::cleanup() {
    QVERIFY(restoreApiKey());
}

void SettingsTest::cleanupTestCase() {
    QVERIFY(restoreApiKey());
}

void SettingsTest::init() {
    QStandardPaths::setTestModeEnabled(true);
    QDir(settingsDirectory()).removeRecursively();
    QVERIFY(QDir().mkpath(settingsDirectory()));
    QVERIFY(removeTestApiKey());
}

void SettingsTest::malformedSettingsAreQuarantined() {
    const QByteArray original = "{ invalid json";
    QFile settings(settingsPath());
    QVERIFY(settings.open(QIODevice::WriteOnly));
    QCOMPARE(settings.write(original), original.size());
    settings.close();

    SettingsStore store;
    const AppSettings loaded = store.loadBasic();
    QVERIFY(loaded.defaultProton.isEmpty());

    const QStringList backups = quarantinedFiles();
    QCOMPARE(backups.size(), 1);
    QFile backup(settingsDirectory() + u"/"_s + backups.first());
    QVERIFY(backup.open(QIODevice::ReadOnly));
    QCOMPARE(backup.readAll(), original);
    backup.close();

    AppSettings updated;
    updated.defaultLaunchArgs = u"--windowed"_s;
    QVERIFY(store.save(updated));
    QVERIFY(backup.open(QIODevice::ReadOnly));
    QCOMPARE(backup.readAll(), original);
}

void SettingsTest::nonObjectSettingsAreQuarantined() {
    const QByteArray original = "[]";
    QFile settings(settingsPath());
    QVERIFY(settings.open(QIODevice::WriteOnly));
    QCOMPARE(settings.write(original), original.size());
    settings.close();

    SettingsStore store;
    store.loadBasic();

    const QStringList backups = quarantinedFiles();
    QCOMPARE(backups.size(), 1);
    QFile backup(settingsDirectory() + u"/"_s + backups.first());
    QVERIFY(backup.open(QIODevice::ReadOnly));
    QCOMPARE(backup.readAll(), original);
}

void SettingsTest::legacyApiKeyMigration() {
    QStandardPaths::setTestModeEnabled(true);
    QDir(settingsDirectory()).removeRecursively();
    QVERIFY(QDir().mkpath(settingsDirectory()));

    QJsonObject obj;
    obj[u"defaultProton"_s] = u"GE-Proton"_s;
    obj[u"steamgridApiKey"_s] = u"legacy-secret-key"_s;

    QFile settings(settingsPath());
    QVERIFY(settings.open(QIODevice::WriteOnly));
    settings.write(QJsonDocument(obj).toJson());
    settings.close();

    SettingsStore store;
    const AppSettings loaded = store.loadBasic();
    QCOMPARE(loaded.defaultProton, u"GE-Proton"_s);
    QVERIFY(loaded.steamgridApiKey.isEmpty());

    QFile reloaded(settingsPath());
    QVERIFY(reloaded.open(QIODevice::ReadOnly));
    const QJsonObject savedObj = QJsonDocument::fromJson(reloaded.readAll()).object();
    if (SettingsStore::keyringAvailable()) {
        // Key was migrated into the wallet and stripped from the file.
        QVERIFY(!savedObj.contains(u"steamgridApiKey"_s));
        QCOMPARE(SettingsStore::loadApiKey(), u"legacy-secret-key"_s);
    } else {
        // Without a keyring the legacy key is preserved for a later migration.
        QCOMPARE(savedObj.value(u"steamgridApiKey"_s).toString(), u"legacy-secret-key"_s);
    }
    QCOMPARE(savedObj.value(u"defaultProton"_s).toString(), u"GE-Proton"_s);
}

void SettingsTest::savingApiKeyWithoutKeyringFailsGracefully() {
    if (SettingsStore::keyringAvailable())
        QSKIP("A wallet is available in this environment");

    SettingsStore store;
    AppSettings s;
    s.steamgridApiKey = u"secret-key"_s;
    QVERIFY(!store.save(s));

    QVERIFY(SettingsStore::loadApiKey().isEmpty());
    QVERIFY(!SettingsStore::hasApiKey());
}

void SettingsTest::savingApiKeyWithoutKeyringDoesNotOverwriteSettings() {
    if (SettingsStore::keyringAvailable())
        QSKIP("A wallet is available in this environment");

    QJsonObject original;
    original[u"defaultLaunchArgs"_s] = u"--original"_s;
    QFile settings(settingsPath());
    QVERIFY(settings.open(QIODevice::WriteOnly));
    settings.write(QJsonDocument(original).toJson());
    settings.close();

    SettingsStore store;
    AppSettings s;
    s.defaultLaunchArgs = u"--changed"_s;
    s.steamgridApiKey = u"secret-key"_s;
    QVERIFY(!store.save(s));

    QFile reloaded(settingsPath());
    QVERIFY(reloaded.open(QIODevice::ReadOnly));
    QCOMPARE(QJsonDocument::fromJson(reloaded.readAll()).object(), original);
}

void SettingsTest::savingSettingsWithoutKeyChangeSucceeds() {
    SettingsStore store;
    AppSettings s;
    s.defaultProton = u"GE-Proton"_s;
    s.defaultLaunchArgs = u"--windowed"_s;
    QVERIFY(store.save(s));

    const AppSettings loaded = store.loadBasic();
    QCOMPARE(loaded.defaultProton, u"GE-Proton"_s);
    QCOMPARE(loaded.defaultLaunchArgs, u"--windowed"_s);
}

void SettingsTest::unmigratedLegacyKeySurvivesSettingsSave() {
    QJsonObject obj;
    obj[u"defaultProton"_s] = u"GE-Proton"_s;
    obj[u"steamgridApiKey"_s] = u"legacy-secret-key"_s;

    QFile settings(settingsPath());
    QVERIFY(settings.open(QIODevice::WriteOnly));
    settings.write(QJsonDocument(obj).toJson());
    settings.close();

    SettingsStore store;
    QVERIFY(store.loadBasic().steamgridApiKey.isEmpty());
    if (SettingsStore::keyringAvailable())
        QSKIP("A wallet is available; this path is covered by the no-keyring test target");

    AppSettings update;
    update.defaultLaunchArgs = u"--windowed"_s;
    QVERIFY(store.save(update));

    QFile reloaded(settingsPath());
    QVERIFY(reloaded.open(QIODevice::ReadOnly));
    const QJsonObject saved = QJsonDocument::fromJson(reloaded.readAll()).object();
    QCOMPARE(saved.value(u"steamgridApiKey"_s).toString(), u"legacy-secret-key"_s);
    QCOMPARE(saved.value(u"defaultLaunchArgs"_s).toString(), u"--windowed"_s);
}

QTEST_MAIN(SettingsTest)
#include "settings_test.moc"

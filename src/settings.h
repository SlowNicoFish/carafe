#pragma once

#include <QJsonObject>
#include <QObject>
#include <QString>

struct AppSettings {
    QString defaultProton;
    QString steamgridApiKey;
    bool removeSteamgridApiKey = false;
    QString defaultLaunchArgs;
    QString defaultWrapperCommand;

    static AppSettings defaults() { return {}; }
};

/**
 * Loads and saves application settings.
 *
 * Non-sensitive fields are persisted in a JSON file under the platform's
 * application configuration directory.
 *
 * Newly saved SteamGridDB API keys are stored only in KWallet. A legacy key
 * remains in the old settings file until it can be migrated successfully.
 */
class SettingsStore : public QObject {
    Q_OBJECT

public:
    explicit SettingsStore(QObject *parent = nullptr);

    AppSettings loadBasic();
    /** Reads the SteamGridDB API key from KWallet (may block briefly). */
    static QString loadApiKey();
    /** Returns whether the SteamGridDB API key exists in KWallet. */
    static bool hasApiKey();
    bool save(const AppSettings &settings);

    /** Returns true when the system keyring is usable at run time. */
    static bool keyringAvailable();

private:
    static QString settingsPath();
    static bool writeSettingsFile(const QJsonObject &obj);

    QString m_unmigratedLegacyKey;
};

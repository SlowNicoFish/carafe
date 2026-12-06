#include "launcher.h"
#include "shellargs.h"

#include <QDir>
#include <QUrl>
using namespace Qt::Literals::StringLiterals;

QString Launcher::urlToLocalFile(const QUrl &url) {
    return url.toLocalFile();
}

QUrl Launcher::localFileToUrl(const QString &path) {
    return QUrl::fromLocalFile(path);
}

bool Launcher::directoryExists(const QString &path) const {
    return QDir(path).exists();
}

Launcher::Launcher(QObject *parent)
    : QObject(parent)
    , m_games(this)
    , m_settingsStore(this)
    , m_steamGrid(this) {
    setSettings(m_settingsStore.loadBasic());
    connectSteamGrid();
    connect(&m_launch, &LaunchManager::processStopped, this,
            [this](const QUuid &uuid) { m_games.model()->setRunning(uuid, false); });
    connect(&m_games, &GameLibrary::iconExtractionFailed, this,
            [this](const QUuid &, const QString &error) { Q_EMIT toastMessage(error); });
}

Launcher::~Launcher() = default;

void Launcher::connectSteamGrid() {
    auto onAssetFetched = [this](const QUuid &gameId, const QString &path, bool isIcon) {
        if (auto it = m_previewRequests.find(gameId); it != m_previewRequests.end()) {
            const QString name = it.value();
            m_previewRequests.erase(it);
            const QString requestId = gameId.toString(QUuid::WithoutBraces);
            if (isIcon)
                Q_EMIT iconPreviewReady(requestId, name, path);
            else
                Q_EMIT gridPreviewReady(requestId, name, path);
            return;
        }
        Game game = m_games.model()->gameById(gameId);
        if (!game.isValid())
            return;
        if (isIcon)
            game.steamgridIconPath = path;
        else
            game.gridPath = path;
        if (!m_games.updateGame(game))
            Q_EMIT toastMessage(m_games.lastError());
    };
    auto onAssetError = [this](const QUuid &gameId, const QString &error, bool isIcon) {
        if (auto it = m_previewRequests.find(gameId); it != m_previewRequests.end()) {
            const QString name = it.value();
            m_previewRequests.erase(it);
            const QString requestId = gameId.toString(QUuid::WithoutBraces);
            if (isIcon)
                Q_EMIT iconPreviewFailed(requestId, name, error);
            else
                Q_EMIT gridPreviewFailed(requestId, name, error);
            return;
        }
        Q_EMIT toastMessage(u"%1: %2"_s.arg(isIcon ? u"Icon"_s : u"Grid art"_s, error));
    };

    connect(&m_steamGrid, &SteamGrid::gridFetched, this,
            [onAssetFetched](const QUuid &id, const QString &path) { onAssetFetched(id, path, false); });
    connect(&m_steamGrid, &SteamGrid::iconFetched, this,
            [onAssetFetched](const QUuid &id, const QString &path) { onAssetFetched(id, path, true); });
    connect(&m_steamGrid, &SteamGrid::gridError, this,
            [onAssetError](const QUuid &id, const QString &error) { onAssetError(id, error, false); });
    connect(&m_steamGrid, &SteamGrid::iconError, this,
            [onAssetError](const QUuid &id, const QString &error) { onAssetError(id, error, true); });
}

GameModel *Launcher::gameModel() {
    return m_games.model();
}

QStringList Launcher::protonBuilds() const {
    return m_protonBuilds;
}

QString Launcher::defaultProton() const {
    return m_defaultProton;
}

QString Launcher::defaultLaunchArgs() const {
    return m_defaultLaunchArgs;
}

QString Launcher::defaultWrapperCommand() const {
    return m_defaultWrapperCommand;
}

void Launcher::setSettings(const AppSettings &settings) {
    m_defaultProton = settings.defaultProton;
    m_defaultLaunchArgs = settings.defaultLaunchArgs;
    m_defaultWrapperCommand = settings.defaultWrapperCommand;
}

void Launcher::loadLibrary() {
    const QSet<QUuid> running = m_launch.runningGameIds();
    m_games.load(defaultProton(), [this](const QString &version) { return m_proton.resolvePath(version); });
    // setGames() resets the model. Restore the state of processes still tracked.
    for (const QUuid &id : running) {
        if (m_games.model()->gameById(id).isValid())
            m_games.model()->setRunning(id, true);
    }
}

void Launcher::reloadProtonBuilds() {
    m_proton.reload();
    m_protonBuilds = m_proton.buildNames();
}

QString Launcher::suggestPrefix(const QString &title) const {
    return m_games.suggestPrefix(title);
}

bool Launcher::addGame(const QString &title, const QString &exePath, const QString &prefixPath,
                       const QString &protonVersion, const QString &umuId, const QString &gridPath,
                       const QString &steamgridIconPath, const QString &wrapperCommand) {
    QString resolvedPrefix = prefixPath.trimmed();
    if (resolvedPrefix.isEmpty())
        resolvedPrefix = suggestPrefix(title);

    Game game = Game::create(title, exePath, resolvedPrefix);
    if (!game.isValid()) {
        Q_EMIT toastMessage(u"The game details are incomplete."_s);
        return false;
    }

    game.protonVersion = protonVersion.isEmpty() ? defaultProton() : protonVersion;
    game.protonPath = m_proton.resolvePath(game.protonVersion);
    game.umuId = umuId;
    game.launchArgs = defaultLaunchArgs();
    game.wrapperCommand = wrapperCommand.isEmpty() ? defaultWrapperCommand() : wrapperCommand;
    game.gridPath = gridPath;
    game.steamgridIconPath = steamgridIconPath;

    const bool saved = m_games.addGame(game);
    if (!saved)
        Q_EMIT toastMessage(m_games.lastError());
    return saved;
}

bool Launcher::updateGame(const QString &gameId, const QVariantMap &fields) {
    const QUuid uuid(gameId);
    if (uuid.isNull()) {
        Q_EMIT toastMessage(u"Invalid game identifier."_s);
        return false;
    }

    Game game = m_games.model()->gameById(uuid);
    if (!game.isValid()) {
        Q_EMIT toastMessage(u"Game not found."_s);
        return false;
    }

    const QString newExePath = fields.value(u"exePath"_s, game.exePath).toString();
    const QString newProtonVersion = fields.value(u"protonVersion"_s, game.protonVersion).toString();

    game.protonVersion = newProtonVersion.isEmpty() ? game.protonVersion : newProtonVersion;

    game.title = fields.value(u"title"_s, game.title).toString();
    game.exePath = newExePath;
    game.launchArgs = fields.value(u"launchArgs"_s, game.launchArgs).toString();
    game.wrapperCommand = fields.value(u"wrapperCommand"_s, game.wrapperCommand).toString();
    game.prefixPath = fields.value(u"prefixPath"_s, game.prefixPath).toString();
    game.protonPath = m_proton.resolvePath(game.protonVersion);
    game.umuId = fields.value(u"umuId"_s, game.umuId).toString();
    game.iconPath = fields.value(u"iconPath"_s, game.iconPath).toString();
    game.gridPath = fields.value(u"gridPath"_s, game.gridPath).toString();
    game.steamgridIconPath = fields.value(u"steamgridIconPath"_s, game.steamgridIconPath).toString();

    const bool saved = m_games.updateGame(game);
    if (!saved)
        Q_EMIT toastMessage(m_games.lastError());
    return saved;
}

bool Launcher::removeGame(const QString &gameId, bool removePrefix) {
    const QUuid uuid(gameId);
    if (uuid.isNull())
        return false;

    const bool removed = m_games.removeGame(uuid, removePrefix);
    if (removed)
        m_launch.stop(uuid);
    if (!m_games.lastError().isEmpty())
        Q_EMIT toastMessage(m_games.lastError());
    return removed;
}

QVariantMap Launcher::gameById(const QString &gameId) {
    return m_games.model()->getById(gameId);
}

bool Launcher::launchGame(const QString &gameId) {
    const QUuid uuid(gameId);
    if (uuid.isNull()) {
        Q_EMIT gameLaunchFailed(gameId, u"Invalid game identifier."_s);
        return false;
    }

    const Game game = m_games.model()->gameById(uuid);
    if (!game.isValid()) {
        Q_EMIT gameLaunchFailed(gameId, u"Game not found."_s);
        return false;
    }
    if (game.exePath.isEmpty()) {
        Q_EMIT gameLaunchFailed(gameId, u"No executable configured for this game."_s);
        return false;
    }
    if (game.prefixPath.isEmpty()) {
        Q_EMIT gameLaunchFailed(gameId, u"No Wine prefix configured for this game."_s);
        return false;
    }
    if (m_launch.isRunning(uuid)) {
        Q_EMIT gameLaunchFailed(gameId, u"Game is already running."_s);
        return false;
    }

    QString protonPath;
    QString protonError;
    if (!resolveLaunchProton(game.protonVersion, &protonPath, &protonError)) {
        Q_EMIT gameLaunchFailed(gameId, protonError);
        return false;
    }

    LaunchManager::Spec spec;
    spec.gameUuid = uuid;
    spec.umuId = game.umuId;
    spec.prefixPath = game.prefixPath;
    spec.protonPath = protonPath;
    spec.exePath = game.exePath;
    spec.wrapperCommand = game.wrapperCommand;
    if (!game.launchArgs.trimmed().isEmpty())
        spec.args = parseShellArgs(game.launchArgs);

    m_launch.start(
        spec, [this, uuid]() { m_games.model()->setRunning(uuid, true); },
        [this, uuid, gameId](bool, const QString &message) {
            m_games.model()->setRunning(uuid, false);
            if (!message.isEmpty())
                Q_EMIT gameLaunchFailed(gameId, message);
        });
    return true;
}

bool Launcher::stopGame(const QString &gameId) {
    const QUuid uuid(gameId);
    if (uuid.isNull() || !m_launch.isRunning(uuid))
        return false;

    m_launch.stop(uuid);
    return true;
}

Game Launcher::gameForId(const QString &gameId, QUuid *uuid) const {
    *uuid = QUuid(gameId);
    if (uuid->isNull())
        return {};
    return m_games.model()->gameById(*uuid);
}

QString Launcher::apiKeyForRequest(const QString &oneTimeApiKey) const {
    return oneTimeApiKey.trimmed().isEmpty() ? SettingsStore::loadApiKey() : oneTimeApiKey.trimmed();
}

bool Launcher::resolveLaunchProton(const QString &protonVersion, QString *resolvedPath, QString *error) {
    reloadProtonBuilds();
    *resolvedPath = m_proton.resolvePath(protonVersion);
    if (!protonVersion.isEmpty() && resolvedPath->isEmpty()) {
        *error = u"The selected Proton version is no longer available: %1"_s.arg(protonVersion);
        return false;
    }
    return true;
}

bool Launcher::keyringAvailable() const {
    return SettingsStore::keyringAvailable();
}

bool Launcher::hasSavedApiKey() const {
    return SettingsStore::hasApiKey();
}

void Launcher::fetchGameArtwork(const QString &gameId, const QString &oneTimeApiKey) {
    const QString apiKey = apiKeyForRequest(oneTimeApiKey);
    if (apiKey.isEmpty()) {
        Q_EMIT toastMessage(u"No API key was provided and no key is available in KWallet."_s);
        return;
    }

    QUuid uuid;
    const Game game = gameForId(gameId, &uuid);
    if (!game.isValid())
        return;
    m_steamGrid.fetchGrid(game.title, uuid, apiKey);
    m_steamGrid.fetchIcon(game.title, uuid, apiKey);
}

QString Launcher::fetchGridArtwork(const QString &gameName, const QString &oneTimeApiKey) {
    const QUuid id = QUuid::createUuid();
    m_previewRequests.insert(id, gameName);
    const QString apiKey = apiKeyForRequest(oneTimeApiKey);
    if (apiKey.isEmpty()) {
        Q_EMIT m_steamGrid.gridError(id, u"No API key was provided and no key is available in KWallet."_s);
        return id.toString(QUuid::WithoutBraces);
    }
    m_steamGrid.fetchGrid(gameName, id, apiKey);
    return id.toString(QUuid::WithoutBraces);
}

QString Launcher::fetchIconArtwork(const QString &gameName, const QString &oneTimeApiKey) {
    const QUuid id = QUuid::createUuid();
    m_previewRequests.insert(id, gameName);
    const QString apiKey = apiKeyForRequest(oneTimeApiKey);
    if (apiKey.isEmpty()) {
        Q_EMIT m_steamGrid.iconError(id, u"No API key was provided and no key is available in KWallet."_s);
        return id.toString(QUuid::WithoutBraces);
    }
    m_steamGrid.fetchIcon(gameName, id, apiKey);
    return id.toString(QUuid::WithoutBraces);
}

void Launcher::runInstaller(const QString &installerPath, const QString &prefixPath, const QString &protonVersion) {
    if (installerPath.isEmpty()) {
        Q_EMIT installerFinished(false, u"No installer path specified."_s);
        return;
    }

    const QString resolvedPrefix = prefixPath.trimmed();
    if (resolvedPrefix.isEmpty()) {
        Q_EMIT installerFinished(false, u"A Wine prefix path is required to run the installer."_s);
        return;
    }
    QDir prefixDir(resolvedPrefix);
    if (!prefixDir.exists() && !prefixDir.mkpath(u"."_s)) {
        Q_EMIT installerFinished(false, u"Could not create Wine prefix directory: %1"_s.arg(resolvedPrefix));
        return;
    }

    QString resolved;
    QString protonError;
    if (!resolveLaunchProton(protonVersion, &resolved, &protonError)) {
        Q_EMIT installerFinished(false, protonError);
        return;
    }

    LaunchManager::Spec spec;
    spec.prefixPath = resolvedPrefix;
    spec.protonPath = resolved;
    spec.overrideGameId = u"carafe-installer"_s;
    spec.exePath = installerPath;
    spec.wrapperCommand = defaultWrapperCommand();
    spec.successMessage = u"Installer finished successfully."_s;

    m_launch.start(
        spec, [this]() { Q_EMIT installerStarted(); },
        [this](bool ok, const QString &message) { Q_EMIT installerFinished(ok, message); });
}

void Launcher::runExeInPrefix(const QString &gameId, const QString &exePath) {
    if (exePath.isEmpty()) {
        Q_EMIT runExeInPrefixFinished(false, u"No executable path specified."_s);
        return;
    }

    const QUuid uuid(gameId);
    if (uuid.isNull()) {
        Q_EMIT runExeInPrefixFinished(false, u"Invalid game identifier."_s);
        return;
    }

    const Game game = m_games.model()->gameById(uuid);
    if (!game.isValid()) {
        Q_EMIT runExeInPrefixFinished(false, u"Game not found."_s);
        return;
    }

    QString protonPath;
    QString protonError;
    if (!resolveLaunchProton(game.protonVersion, &protonPath, &protonError)) {
        Q_EMIT runExeInPrefixFinished(false, protonError);
        return;
    }

    LaunchManager::Spec spec;
    spec.umuId = game.umuId;
    spec.prefixPath = game.prefixPath;
    spec.protonPath = protonPath;
    spec.exePath = exePath;
    spec.wrapperCommand = game.wrapperCommand;
    spec.successMessage = u"Executable finished successfully."_s;

    m_launch.start(
        spec, []() {}, [this](bool ok, const QString &message) { Q_EMIT runExeInPrefixFinished(ok, message); });
}

QString Launcher::importImage(const QString &sourcePath, const QString &gameId, const QString &suffix) {
    return m_games.importImage(sourcePath, gameId, suffix);
}

bool Launcher::saveSettings(const QVariantMap &settings) {
    AppSettings s;
    s.defaultProton = settings.value(u"defaultProton"_s).toString();
    s.steamgridApiKey = settings.value(u"steamgridApiKey"_s).toString().trimmed();
    s.removeSteamgridApiKey = settings.value(u"removeSteamgridApiKey"_s).toBool();
    s.defaultLaunchArgs = settings.value(u"defaultLaunchArgs"_s).toString();
    s.defaultWrapperCommand = settings.value(u"defaultWrapperCommand"_s).toString();

    if (!m_settingsStore.save(s)) {
        const QString message = !s.steamgridApiKey.isEmpty() && !keyringAvailable()
                                    ? u"KWallet is unavailable. Saved API keys require KWallet."_s
                                    : u"Could not save settings."_s;
        Q_EMIT toastMessage(message);
        return false;
    }

    setSettings(s);
    reloadProtonBuilds();
    const QString message = s.removeSteamgridApiKey        ? u"Saved API key removed."_s
                            : !s.steamgridApiKey.isEmpty() ? u"API key saved in KWallet."_s
                                                           : u"Settings saved."_s;
    Q_EMIT toastMessage(message);
    return true;
}

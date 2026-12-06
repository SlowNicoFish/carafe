#include "gamelibrary.h"
#include "icoextract.h"
#include "storage.h"

#include <QDir>
#include <QFile>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>

using namespace Qt::Literals::StringLiterals;

namespace {

class EnvGuard {
public:
    EnvGuard(const char *name, const QString &value)
        : m_name(name)
        , m_had(qEnvironmentVariableIsSet(name))
        , m_old(qgetenv(name)) {
        qputenv(name, value.toUtf8());
    }

    ~EnvGuard() {
        if (m_had)
            qputenv(m_name, m_old);
        else
            qunsetenv(m_name);
    }

private:
    const char *m_name;
    bool m_had;
    QByteArray m_old;
};

bool writeScript(const QString &path, const QByteArray &body) {
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(body) < 0)
        return false;
    file.close();
    return file.setPermissions(file.permissions() | QFileDevice::ExeOwner);
}

bool requiresUnixShellFixture() {
#ifdef Q_OS_UNIX
    return QFileInfo(u"/bin/sh"_s).isExecutable();
#else
    return false;
#endif
}

} // namespace

class GameLibraryTest : public QObject {
    Q_OBJECT

private Q_SLOTS:
    void init();
    void usesManagedPrefixRoot();
    void updatesAndPersistsGame();
    void rejectsRemovingGameWithUnmanagedPrefix();
    void rejectsInvalidUpdate();
    void rejectsUnsafeImportedImagePath();
    void importsImageSuccessfully();
    void rejectsIconDirectoryCreationFailure();
    void preservesIconAndCleansStaleFilesOnFailure();
    void extractsAndPromotesIconOnSuccess();
    void ignoresUnavailableProtonVersionOnLoad();

private:
    QString libraryPath() const;
};

QString GameLibraryTest::libraryPath() const {
    return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + u"/carafe/library.json"_s;
}

void GameLibraryTest::init() {
    QStandardPaths::setTestModeEnabled(true);
    const QString directory = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + u"/carafe"_s;
    QDir(directory).removeRecursively();
    QVERIFY(QDir().mkpath(directory));
}

void GameLibraryTest::usesManagedPrefixRoot() {
    QTemporaryDir home;
    QVERIFY(home.isValid());
    EnvGuard homeEnv("HOME", home.path());
    const QString root = QDir::homePath() + u"/Carafe/prefixes"_s;
    QVERIFY(QDir().mkpath(root + u"/my_game"_s));

    QCOMPARE(GameLibrary{}.suggestPrefix(u"My Game"_s), root + u"/my_game_2"_s);
    QCOMPARE(GameLibrary{}.suggestPrefix(u"!!!"_s), root + u"/game"_s);
    QCOMPARE(GameLibrary{}.suggestPrefix(u"A/B:C"_s), root + u"/a_b_c"_s);
}

void GameLibraryTest::updatesAndPersistsGame() {
    QTemporaryDir exeDir;
    QVERIFY(exeDir.isValid());
    GameLibrary library;
    const Game original = Game::create(u"Original"_s, exeDir.filePath(u"original.exe"_s), u"/tmp/prefix"_s);
    QVERIFY(library.addGame(original));

    Game updated = original;
    updated.title = u"Updated"_s;
    updated.launchArgs = u"--fullscreen"_s;
    QVERIFY(library.updateGame(updated));

    QCOMPARE(library.model()->gameById(original.id).title, u"Updated"_s);
    QCOMPARE(library.model()->gameById(original.id).launchArgs, u"--fullscreen"_s);

    Storage storage;
    const QList<Game> savedGames = storage.loadLibrary();
    QCOMPARE(savedGames.size(), 1);
    QCOMPARE(savedGames.first().id, original.id);
    QCOMPARE(savedGames.first().title, u"Updated"_s);
    QCOMPARE(savedGames.first().launchArgs, u"--fullscreen"_s);
    QVERIFY(QFileInfo::exists(libraryPath()));
}

void GameLibraryTest::rejectsInvalidUpdate() {
    QTemporaryDir exeDir;
    QVERIFY(exeDir.isValid());
    GameLibrary library;
    const Game original = Game::create(u"Original"_s, exeDir.filePath(u"original.exe"_s), u"/tmp/prefix"_s);
    QVERIFY(library.addGame(original));

    Game invalid = original;
    invalid.title.clear();

    QVERIFY(!library.updateGame(invalid));
    QCOMPARE(library.model()->gameById(original.id).title, original.title);
}

void GameLibraryTest::rejectsRemovingGameWithUnmanagedPrefix() {
    QTemporaryDir prefix;
    QTemporaryDir exeDir;
    QVERIFY(prefix.isValid());
    QVERIFY(exeDir.isValid());

    GameLibrary library;
    const Game game = Game::create(u"Unmanaged prefix"_s, exeDir.filePath(u"game.exe"_s), prefix.path());
    QVERIFY(library.addGame(game));

    QVERIFY(!library.removeGame(game.id, true));
    QVERIFY(library.model()->gameById(game.id).isValid());
    QVERIFY(library.lastError().contains(u"Only prefixes inside"_s));

    Storage storage;
    QCOMPARE(storage.loadLibrary().size(), 1);
}

void GameLibraryTest::rejectsUnsafeImportedImagePath() {
    QTemporaryDir sourceDir;
    QVERIFY(sourceDir.isValid());
    const QString sourcePath = sourceDir.filePath(u"cover.png"_s);
    QFile source(sourcePath);
    QVERIFY(source.open(QIODevice::WriteOnly));
    QVERIFY(source.write("image") > 0);
    source.close();

    GameLibrary library;
    QVERIFY(library.importImage(sourcePath, u"../outside"_s, u"grid"_s).isEmpty());
}

void GameLibraryTest::importsImageSuccessfully() {
    QTemporaryDir sourceDir;
    QVERIFY(sourceDir.isValid());
    const QString sourcePath = sourceDir.filePath(u"cover.png"_s);
    QFile source(sourcePath);
    QVERIFY(source.open(QIODevice::WriteOnly));
    QVERIFY(source.write("image") > 0);
    source.close();

    GameLibrary library;
    const QString imported = library.importImage(sourcePath, u"1234"_s, u"grid"_s);
    QVERIFY(!imported.isEmpty());

    QFile importedFile(imported);
    QVERIFY(importedFile.open(QIODevice::ReadOnly));
    QCOMPARE(importedFile.readAll(), QByteArray("image"));
}

void GameLibraryTest::rejectsIconDirectoryCreationFailure() {
    QTemporaryDir executableDirectory;
    QVERIFY(executableDirectory.isValid());
    QFile executable(executableDirectory.filePath(u"game.exe"_s));
    QVERIFY(executable.open(QIODevice::WriteOnly));
    executable.close();

    const QString iconDirectory =
        QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + u"/carafe/icons"_s;
    QFile obstruction(iconDirectory);
    QVERIFY(obstruction.open(QIODevice::WriteOnly));
    obstruction.close();

    QVERIFY(IcoExtract::extractIcon(QUuid::createUuid(), executable.fileName()).isEmpty());
}

void GameLibraryTest::preservesIconAndCleansStaleFilesOnFailure() {
    if (!requiresUnixShellFixture())
        QSKIP("Requires /bin/sh");

    QTemporaryDir executableDirectory;
    QTemporaryDir toolDirectory;
    QVERIFY(executableDirectory.isValid());
    QVERIFY(toolDirectory.isValid());
    QFile executable(executableDirectory.filePath(u"game.exe"_s));
    QVERIFY(executable.open(QIODevice::WriteOnly));
    executable.close();

    QVERIFY(writeScript(toolDirectory.filePath(u"wrestool"_s), "#!/bin/sh\nexit 1\n"));
    EnvGuard pathEnv("PATH", toolDirectory.path() + u":"_s + QString::fromLocal8Bit(qgetenv("PATH")));

    const QUuid gameId = QUuid::createUuid();
    const QString iconDirectory =
        QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + u"/carafe/icons"_s;
    QVERIFY(QDir().mkpath(iconDirectory));
    const QString id = gameId.toString(QUuid::WithoutBraces);
    const QString finalPath = u"%1/%2.png"_s.arg(iconDirectory, id);
    const QString stalePath = u"%1/%2_tmp_256.png"_s.arg(iconDirectory, id);

    QFile finalIcon(finalPath);
    QVERIFY(finalIcon.open(QIODevice::WriteOnly));
    QVERIFY(finalIcon.write("existing") > 0);
    finalIcon.close();
    QFile staleIcon(stalePath);
    QVERIFY(staleIcon.open(QIODevice::WriteOnly));
    staleIcon.close();

    QVERIFY(IcoExtract::extractIcon(gameId, executable.fileName()).isEmpty());

    QFile preserved(finalPath);
    QVERIFY(preserved.open(QIODevice::ReadOnly));
    QCOMPARE(preserved.readAll(), QByteArray("existing"));
    QVERIFY(QDir(iconDirectory).entryList({id + u"_tmp*"_s}, QDir::Files).isEmpty());
}

void GameLibraryTest::extractsAndPromotesIconOnSuccess() {
    if (!requiresUnixShellFixture())
        QSKIP("Requires /bin/sh");

    QTemporaryDir executableDirectory;
    QTemporaryDir toolDirectory;
    QVERIFY(executableDirectory.isValid());
    QVERIFY(toolDirectory.isValid());
    QFile executable(executableDirectory.filePath(u"game.exe"_s));
    QVERIFY(executable.open(QIODevice::WriteOnly));
    executable.close();

    QVERIFY(writeScript(toolDirectory.filePath(u"wrestool"_s), "#!/bin/sh\nprintf 'fake ico'\n"));
    QVERIFY(writeScript(toolDirectory.filePath(u"icotool"_s),
                        "#!/bin/sh\nbase=${2%.ico}\nprintf 'converted' > \"${base}_256.png\"\n"));
    EnvGuard pathEnv("PATH", toolDirectory.path() + u":"_s + QString::fromLocal8Bit(qgetenv("PATH")));

    const QUuid gameId = QUuid::createUuid();
    const QString iconDirectory =
        QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + u"/carafe/icons"_s;
    const QString id = gameId.toString(QUuid::WithoutBraces);
    const QString stalePath = u"%1/%2_tmp_999.png"_s.arg(iconDirectory, id);
    QVERIFY(QDir().mkpath(iconDirectory));
    QFile stale(stalePath);
    QVERIFY(stale.open(QIODevice::WriteOnly));
    stale.close();

    QCOMPARE(IcoExtract::extractIcon(gameId, executable.fileName()), iconDirectory + u"/"_s + id + u".png"_s);

    QFile promoted(iconDirectory + u"/"_s + id + u".png"_s);
    QVERIFY(promoted.open(QIODevice::ReadOnly));
    QCOMPARE(promoted.readAll(), QByteArray("converted"));
    QVERIFY(QDir(iconDirectory).entryList({id + u"_tmp*"_s}, QDir::Files).isEmpty());
}

void GameLibraryTest::ignoresUnavailableProtonVersionOnLoad() {
    Game game = Game::create(u"Game"_s, u"/tmp/game.exe"_s, u"/tmp/prefix"_s);
    game.protonVersion = u"GE-Proton"_s;
    Storage storage;
    QVERIFY(storage.saveLibrary({game}));

    GameLibrary library;
    library.load(u"Default-Proton"_s, [](const QString &) { return QString{}; });
    QCOMPARE(library.model()->games().size(), 1);

    Game updated = library.model()->games().first();
    updated.title = u"Updated"_s;
    QVERIFY(library.updateGame(updated));
    QCOMPARE(library.model()->games().first().protonVersion, u"GE-Proton"_s);
}

QTEST_MAIN(GameLibraryTest)
#include "gamelibrary_test.moc"

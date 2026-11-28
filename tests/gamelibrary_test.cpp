#include "gamelibrary.h"
#include "icoextract.h"
#include "storage.h"

#include <QDir>
#include <QFile>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>

using namespace Qt::Literals::StringLiterals;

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
    QVERIFY(GameLibrary{}.suggestPrefix(u"My Game"_s).startsWith(QDir::homePath() + u"/Carafe/prefixes/my_game"_s));
}

void GameLibraryTest::updatesAndPersistsGame() {
    GameLibrary library;
    const Game original = Game::create(u"Original"_s, u"/tmp/original.exe"_s, u"/tmp/prefix"_s);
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
    GameLibrary library;
    const Game original = Game::create(u"Original"_s, u"/tmp/original.exe"_s, u"/tmp/prefix"_s);
    QVERIFY(library.addGame(original));

    Game invalid = original;
    invalid.title.clear();

    QVERIFY(!library.updateGame(invalid));
    QCOMPARE(library.model()->gameById(original.id).title, original.title);
}

void GameLibraryTest::rejectsRemovingGameWithUnmanagedPrefix() {
    GameLibrary library;
    const Game game = Game::create(u"Unmanaged prefix"_s, u"/tmp/game.exe"_s, u"/tmp/prefix"_s);
    QVERIFY(library.addGame(game));

    QVERIFY(!library.removeGame(game.id, true));
    QVERIFY(library.model()->gameById(game.id).isValid());
    QVERIFY(!library.lastError().isEmpty());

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
    QTemporaryDir executableDirectory;
    QVERIFY(executableDirectory.isValid());
    QFile executable(executableDirectory.filePath(u"game.exe"_s));
    QVERIFY(executable.open(QIODevice::WriteOnly));
    executable.close();

    QTemporaryDir toolDirectory;
    QVERIFY(toolDirectory.isValid());
    const QString wrestoolPath = toolDirectory.filePath(u"wrestool"_s);
    QFile wrestool(wrestoolPath);
    QVERIFY(wrestool.open(QIODevice::WriteOnly));
    QVERIFY(wrestool.write("#!/bin/sh\nexit 1\n") > 0);
    wrestool.close();
    QVERIFY(wrestool.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner));

    const QByteArray previousPath = qgetenv("PATH");
    qputenv("PATH", (toolDirectory.path() + u":"_s + QString::fromLocal8Bit(previousPath)).toLocal8Bit());

    const QUuid gameId = QUuid::createUuid();
    const QString iconDirectory =
        QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + u"/carafe/icons"_s;
    QVERIFY(QDir().mkpath(iconDirectory));
    const QString finalPath = u"%1/%2.png"_s.arg(iconDirectory, gameId.toString(QUuid::WithoutBraces));
    const QString stalePath = u"%1/%2_tmp_256.png"_s.arg(iconDirectory, gameId.toString(QUuid::WithoutBraces));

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
    QVERIFY(!QFileInfo::exists(stalePath));

    qputenv("PATH", previousPath);
}

QTEST_MAIN(GameLibraryTest)
#include "gamelibrary_test.moc"

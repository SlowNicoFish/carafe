#include "launchmanager.h"
#include "shellargs.h"

#include <QFile>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#ifdef Q_OS_UNIX
#include <cerrno>
#include <csignal>
#include <unistd.h>
#endif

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

bool requiresUnixShellFixtures() {
#ifdef Q_OS_UNIX
    return QFileInfo(u"/bin/sh"_s).isExecutable() && QFileInfo(u"/bin/sleep"_s).isExecutable();
#else
    return false;
#endif
}

} // namespace

class LaunchManagerTest : public QObject {
    Q_OBJECT

private Q_SLOTS:
    void parsesEmptyQuotedArguments();
    void hostWrapperReceivesUmuCommandAndArguments();
    void failedToStartReportsErrorAndClearsTracking();
    void stopTracksProcessUntilExit();
    void terminateAllClearsTrackingForMultipleProcesses();
    void passesOnlyConfiguredGameEnvironment();
    void reportsExitStatusToCallback();
    void terminateAllSuppressesTerminalCallbacks();
    void managerCanBeReusedAfterTerminateAll();
    void stopTerminatesTheWholeProcessTree();
};

void LaunchManagerTest::parsesEmptyQuotedArguments() {
    QCOMPARE(parseShellArgs(u"--title \"\" 'two words'"_s), QStringList({u"--title"_s, u""_s, u"two words"_s}));
}

void LaunchManagerTest::hostWrapperReceivesUmuCommandAndArguments() {
    if (!requiresUnixShellFixtures())
        QSKIP("Requires /bin/sh");

    QTemporaryDir directory;
    QVERIFY(directory.isValid());

    const QString wrapperPath = directory.filePath(u"wrapper.sh"_s);
    const QString outputPath = directory.filePath(u"arguments.txt"_s);
    QVERIFY(writeScript(wrapperPath, "#!/bin/sh\nprintf '%s\\n' \"$@\" > \"$CARAFE_TEST_OUTPUT\"\n"));

    EnvGuard outputEnv("CARAFE_TEST_OUTPUT", outputPath);
    QStringList received;
    bool terminalOk = false;
    int terminalCount = 0;

    LaunchManager::Spec spec;
    spec.exePath = u"/games/My Game.exe"_s;
    spec.wrapperCommand = u"%1 --wrapper-option"_s.arg(wrapperPath);
    spec.args = {u"--name"_s, u"Player One"_s};

    LaunchManager manager;
    manager.start(
        spec, [] {},
        [&terminalOk, &terminalCount](bool ok, const QString &) {
            terminalOk = ok;
            ++terminalCount;
        });

    QTRY_COMPARE_WITH_TIMEOUT(terminalCount, 1, 3000);
    QVERIFY(terminalOk);

    QFile output(outputPath);
    QVERIFY(output.open(QIODevice::ReadOnly));
    while (!output.atEnd())
        received << QString::fromUtf8(output.readLine()).trimmed();

    QCOMPARE(received,
             QStringList({u"--wrapper-option"_s, u"umu-run"_s, u"/games/My Game.exe"_s, u"--name"_s, u"Player One"_s}));
}

void LaunchManagerTest::failedToStartReportsErrorAndClearsTracking() {
    QTemporaryDir directory;
    QVERIFY(directory.isValid());

    LaunchManager::Spec spec;
    spec.gameUuid = QUuid::createUuid();
    spec.wrapperCommand = directory.filePath(u"missing-wrapper"_s);

    bool terminalOk = true;
    QString terminalMessage;
    int terminalCount = 0;

    LaunchManager manager;
    manager.start(
        spec, [] {},
        [&terminalOk, &terminalMessage, &terminalCount](bool ok, const QString &message) {
            terminalOk = ok;
            terminalMessage = message;
            ++terminalCount;
        });

    QTRY_COMPARE_WITH_TIMEOUT(terminalCount, 1, 3000);
    QVERIFY(!terminalOk);
    QVERIFY(terminalMessage.contains(u"Failed to start"_s));
    QVERIFY(!manager.isRunning(spec.gameUuid));
}

void LaunchManagerTest::stopTracksProcessUntilExit() {
    if (!requiresUnixShellFixtures())
        QSKIP("Requires /bin/sh");

    LaunchManager manager;
    LaunchManager::Spec spec;
    spec.gameUuid = QUuid::createUuid();
    spec.wrapperCommand = u"/bin/sh -c 'exec /bin/sleep 30'"_s;

    bool started = false;
    int terminalCount = 0;
    QSignalSpy stoppedSpy(&manager, &LaunchManager::processStopped);
    manager.start(spec, [&started] { started = true; }, [&terminalCount](bool, const QString &) { ++terminalCount; });

    QTRY_VERIFY_WITH_TIMEOUT(started, 3000);
    manager.stop(spec.gameUuid);
    QVERIFY(manager.isRunning(spec.gameUuid));

    QTRY_VERIFY_WITH_TIMEOUT(!manager.isRunning(spec.gameUuid), 3000);
    QCOMPARE(terminalCount, 0);
    QCOMPARE(stoppedSpy.count(), 1);
}

void LaunchManagerTest::terminateAllClearsTrackingForMultipleProcesses() {
    if (!requiresUnixShellFixtures())
        QSKIP("Requires /bin/sh");

    LaunchManager manager;
    QList<QUuid> gameIds;
    int startedCount = 0;

    for (int i = 0; i < 2; ++i) {
        LaunchManager::Spec spec;
        spec.gameUuid = QUuid::createUuid();
        spec.wrapperCommand = u"/bin/sh -c 'exec /bin/sleep 30'"_s;
        gameIds.append(spec.gameUuid);
        manager.start(spec, [&startedCount] { ++startedCount; }, [](bool, const QString &) {});
    }

    QTRY_COMPARE_WITH_TIMEOUT(startedCount, 2, 3000);
    manager.terminateAll();

    for (const QUuid &gameId : gameIds)
        QVERIFY(!manager.isRunning(gameId));
}

void LaunchManagerTest::passesOnlyConfiguredGameEnvironment() {
    if (!requiresUnixShellFixtures())
        QSKIP("Requires /bin/sh");

    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString wrapperPath = directory.filePath(u"wrapper.sh"_s);
    const QString outputPath = directory.filePath(u"environment.txt"_s);
    QVERIFY(writeScript(wrapperPath, "#!/bin/sh\nprintf '%s|%s|%s\\n' \"${GAMEID-unset}\" \"${WINEPREFIX-unset}\" "
                                     "\"${PROTONPATH-unset}\" > \"$CARAFE_TEST_OUTPUT\"\n"));

    EnvGuard outputEnv("CARAFE_TEST_OUTPUT", outputPath);
    EnvGuard staleGameId("GAMEID", u"stale-umu"_s);
    EnvGuard stalePrefix("WINEPREFIX", u"/stale/prefix"_s);
    EnvGuard staleProton("PROTONPATH", u"/stale/proton"_s);

    LaunchManager::Spec spec;
    spec.wrapperCommand = wrapperPath;
    spec.umuId = u"configured-umu"_s;
    spec.prefixPath = u"/configured/prefix"_s;
    spec.protonPath = u"/configured/proton"_s;

    LaunchManager manager;
    int terminalCount = 0;
    manager.start(spec, [] {}, [&terminalCount](bool, const QString &) { ++terminalCount; });
    QTRY_VERIFY_WITH_TIMEOUT(QFileInfo::exists(outputPath) && QFileInfo(outputPath).size() > 0, 3000);
    QTRY_COMPARE_WITH_TIMEOUT(terminalCount, 1, 3000);

    QFile output(outputPath);
    QVERIFY(output.open(QIODevice::ReadOnly));
    QCOMPARE(QString::fromUtf8(output.readLine()).trimmed(), u"configured-umu|/configured/prefix|/configured/proton"_s);

    output.close();
    QFile::remove(outputPath);
    spec.umuId.clear();
    spec.prefixPath.clear();
    spec.protonPath.clear();
    manager.start(spec, [] {}, [&terminalCount](bool, const QString &) { ++terminalCount; });
    QTRY_VERIFY_WITH_TIMEOUT(QFileInfo::exists(outputPath) && QFileInfo(outputPath).size() > 0, 3000);
    QTRY_COMPARE_WITH_TIMEOUT(terminalCount, 2, 3000);
    QVERIFY(output.open(QIODevice::ReadOnly));
    QCOMPARE(QString::fromUtf8(output.readLine()).trimmed(), u"unset|unset|unset"_s);
}

void LaunchManagerTest::reportsExitStatusToCallback() {
    if (!requiresUnixShellFixtures())
        QSKIP("Requires /bin/sh");

    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString wrapperPath = directory.filePath(u"wrapper.sh"_s);
    QVERIFY(writeScript(wrapperPath, "#!/bin/sh\nexit 3\n"));

    LaunchManager manager;
    QString message;
    bool terminalOk = true;
    LaunchManager::Spec spec;
    spec.wrapperCommand = wrapperPath;
    spec.successMessage = u"All good"_s;
    manager.start(
        spec, [] {},
        [&](bool ok, const QString &text) {
            terminalOk = ok;
            message = text;
        });
    QTRY_VERIFY_WITH_TIMEOUT(!message.isEmpty(), 3000);
    QVERIFY(!terminalOk);
    QVERIFY(message.contains(u"code 3"_s));

    QVERIFY(writeScript(wrapperPath, "#!/bin/sh\nexit 0\n"));
    message.clear();
    manager.start(
        spec, [] {},
        [&](bool ok, const QString &text) {
            terminalOk = ok;
            message = text;
        });
    QTRY_COMPARE_WITH_TIMEOUT(message, u"All good"_s, 3000);
    QVERIFY(terminalOk);
}

void LaunchManagerTest::terminateAllSuppressesTerminalCallbacks() {
    if (!requiresUnixShellFixtures())
        QSKIP("Requires /bin/sh");

    LaunchManager manager;
    LaunchManager::Spec spec;
    spec.gameUuid = QUuid::createUuid();
    spec.wrapperCommand = u"/bin/sh -c 'exec /bin/sleep 30'"_s;

    int startedCount = 0;
    int terminalCount = 0;
    QSignalSpy stoppedSpy(&manager, &LaunchManager::processStopped);
    manager.start(
        spec, [&startedCount] { ++startedCount; }, [&terminalCount](bool, const QString &) { ++terminalCount; });
    QTRY_COMPARE_WITH_TIMEOUT(startedCount, 1, 3000);

    manager.terminateAll();
    QCOMPARE(terminalCount, 0);
    QCOMPARE(stoppedSpy.count(), 0);
}

void LaunchManagerTest::managerCanBeReusedAfterTerminateAll() {
    if (!requiresUnixShellFixtures())
        QSKIP("Requires /bin/sh");

    LaunchManager manager;
    LaunchManager::Spec first;
    first.gameUuid = QUuid::createUuid();
    first.wrapperCommand = u"/bin/sh -c 'exec /bin/sleep 30'"_s;

    int startedCount = 0;
    int terminalCount = 0;
    manager.start(
        first, [&startedCount] { ++startedCount; }, [&terminalCount](bool, const QString &) { ++terminalCount; });
    QTRY_COMPARE_WITH_TIMEOUT(startedCount, 1, 3000);

    manager.terminateAll();
    QCOMPARE(terminalCount, 0);

    LaunchManager::Spec second;
    second.gameUuid = QUuid::createUuid();
    second.wrapperCommand = u"/bin/sh -c 'exit 0'"_s;
    second.successMessage = u"done"_s;

    QString message;
    int secondTerminalCount = 0;
    manager.start(
        second, [] {},
        [&message, &secondTerminalCount](bool ok, const QString &text) {
            message = ok ? text : u"failed"_s;
            ++secondTerminalCount;
        });
    QTRY_COMPARE_WITH_TIMEOUT(secondTerminalCount, 1, 3000);
    QCOMPARE(message, u"done"_s);
    QVERIFY(!manager.isRunning(second.gameUuid));
}

void LaunchManagerTest::stopTerminatesTheWholeProcessTree() {
    if (!requiresUnixShellFixtures())
        QSKIP("Requires /bin/sh and /bin/sleep");

#ifdef Q_OS_UNIX
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString wrapperPath = directory.filePath(u"wrapper.sh"_s);
    const QString childPidPath = directory.filePath(u"child.pid"_s);
    QVERIFY(writeScript(wrapperPath, "#!/bin/sh\n/bin/sleep 30 &\necho $! > \"$CARAFE_TEST_PID\"\nwait\n"));

    EnvGuard pidEnv("CARAFE_TEST_PID", childPidPath);
    LaunchManager manager;
    LaunchManager::Spec spec;
    spec.gameUuid = QUuid::createUuid();
    spec.wrapperCommand = wrapperPath;
    bool started = false;
    manager.start(spec, [&started] { started = true; }, [](bool, const QString &) {});
    QTRY_VERIFY_WITH_TIMEOUT(started && QFileInfo::exists(childPidPath), 3000);

    QFile pidFile(childPidPath);
    QVERIFY(pidFile.open(QIODevice::ReadOnly));
    const pid_t childPid = static_cast<pid_t>(QString::fromUtf8(pidFile.readLine()).trimmed().toLongLong());
    QVERIFY(childPid > 0);
    QVERIFY(::kill(childPid, 0) == 0);

    manager.stop(spec.gameUuid);
    QTRY_VERIFY_WITH_TIMEOUT(::kill(childPid, 0) != 0 && errno == ESRCH, 4000);
#else
    QSKIP("Process groups are only supported on Unix");
#endif
}

QTEST_MAIN(LaunchManagerTest)
#include "launchmanager_test.moc"

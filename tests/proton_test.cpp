#include "proton.h"

#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QTest>

using namespace Qt::Literals::StringLiterals;

class ProtonTest : public QObject {
    Q_OBJECT

private Q_SLOTS:
    void discoversBuildsAndDeduplicatesSymlinks();
    void ignoresDirectoriesWithoutProtonBinary();
};

static void makeBuild(const QString &root, const QString &name) {
    const QString path = root + u"/"_s + name;
    QVERIFY(QDir().mkpath(path));
    QFile proton(path + u"/proton"_s);
    QVERIFY(proton.open(QIODevice::WriteOnly));
    proton.close();
}

void ProtonTest::discoversBuildsAndDeduplicatesSymlinks() {
    QTemporaryDir first;
    QTemporaryDir second;
    QVERIFY(first.isValid());
    QVERIFY(second.isValid());

    makeBuild(first.path(), u"GE-Proton9"_s);
    makeBuild(first.path(), u"Proton-Experimental"_s);
    makeBuild(second.path(), u"Alpha-Proton"_s);
    QFile::link(first.path() + u"/GE-Proton9"_s, second.path() + u"/GE-Proton9-link"_s);

    const QList<ProtonBuild> builds = ProtonDetector::discoverBuilds({first.path(), second.path()});
    QCOMPARE(ProtonDetector::buildNames(builds),
             QStringList({u"Alpha-Proton"_s, u"GE-Proton9"_s, u"Proton-Experimental"_s}));
}

void ProtonTest::ignoresDirectoriesWithoutProtonBinary() {
    QTemporaryDir root;
    QVERIFY(root.isValid());
    QVERIFY(QDir().mkpath(root.path() + u"/NotProton"_s));

    QVERIFY(ProtonDetector::discoverBuilds({root.path()}).isEmpty());
}

QTEST_MAIN(ProtonTest)
#include "proton_test.moc"

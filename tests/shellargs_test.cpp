#include "shellargs.h"

#include <QTest>

using namespace Qt::Literals::StringLiterals;

class ShellArgsTest : public QObject {
    Q_OBJECT

private Q_SLOTS:
    void parsesArguments_data();
    void parsesArguments();
};

void ShellArgsTest::parsesArguments_data() {
    QTest::addColumn<QString>("input");
    QTest::addColumn<QStringList>("expected");

    QTest::newRow("empty") << u""_s << QStringList{};
    QTest::newRow("whitespace") << u"   \t "_s << QStringList{};
    QTest::newRow("plain") << u"a b c"_s << QStringList({u"a"_s, u"b"_s, u"c"_s});
    QTest::newRow("empty quotes") << u"--title \"\" 'two words'"_s
                                  << QStringList({u"--title"_s, u""_s, u"two words"_s});
    QTest::newRow("escaped space") << u"a\\ b"_s << QStringList({u"a b"_s});
    QTest::newRow("escaped quote in double quotes")
        << u"\"quoted \\\"inner\\\"\""_s << QStringList({u"quoted \"inner\""_s});
    QTest::newRow("escaped backslash in double quotes") << u"\"C:\\\\path\""_s << QStringList({u"C:\\path"_s});
    QTest::newRow("escaped dollar") << u"\"a\\$b\""_s << QStringList({u"a$b"_s});
    QTest::newRow("escaped backtick") << u"\"a\\`b\""_s << QStringList({u"a`b"_s});
    QTest::newRow("literal backslash in double quotes") << u"\"C:\\new\""_s << QStringList({u"C:\\new"_s});
    QTest::newRow("unterminated single quote") << u"'two words"_s << QStringList({u"two words"_s});
    QTest::newRow("trailing backslash") << u"abc\\"_s << QStringList({u"abc\\"_s});
    QTest::newRow("adjacent fragments") << u"a\"b\"c"_s << QStringList({u"abc"_s});
}

void ShellArgsTest::parsesArguments() {
    QFETCH(QString, input);
    QFETCH(QStringList, expected);
    QCOMPARE(parseShellArgs(input), expected);
}

QTEST_MAIN(ShellArgsTest)
#include "shellargs_test.moc"

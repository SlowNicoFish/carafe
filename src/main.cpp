#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QIcon>
#include <QQuickStyle>
#include <KAboutData>
#include <QQmlEngine>
#include <QJSEngine>

#include "launcher.h"
using namespace Qt::Literals::StringLiterals;

int main(int argc, char *argv[]) {
    if (qEnvironmentVariableIsEmpty("QT_QPA_PLATFORMTHEME"))
        qputenv("QT_QPA_PLATFORMTHEME", "xdgdesktopportal");

    QQuickStyle::setStyle(QStringLiteral("org.kde.desktop"));
    QCoreApplication::setOrganizationName(QStringLiteral("carafe"));
    QCoreApplication::setOrganizationDomain(QStringLiteral("https://github.com/SlowNicoFish"));
    QCoreApplication::setApplicationName(QStringLiteral("carafe"));
    QGuiApplication app(argc, argv);

    app.setDesktopFileName(QStringLiteral(APP_ID));
    app.setWindowIcon(QIcon::fromTheme(QStringLiteral(APP_ID)));

    KAboutData aboutData(QStringLiteral("carafe"), QStringLiteral("Carafe"), QStringLiteral(APP_VERSION),
                         QStringLiteral("A game launcher for Windows games via Proton and UMU."), KAboutLicense::MIT,
                         QStringLiteral("(c) 2026 SlowNicoFish"));
    aboutData.setDesktopFileName(QStringLiteral(APP_ID));
    aboutData.setOrganizationDomain(QByteArrayLiteral("https://github.com/SlowNicoFish"));
    aboutData.setHomepage(QStringLiteral("https://github.com/SlowNicoFish/carafe"));
    aboutData.setBugAddress(QByteArrayLiteral("https://github.com/SlowNicoFish/carafe/issues"));
    aboutData.addAuthor(QStringLiteral("SlowNicoFish"));
    KAboutData::setApplicationData(aboutData);

    // Declared after app so it is torn down while QGuiApplication is still alive.
    Launcher launcher;
    launcher.reloadProtonBuilds();

    QQmlApplicationEngine engine;
    qmlRegisterSingletonInstance("io.marlonn.carafe", 1, 0, "Backend", &launcher);
    qmlRegisterSingletonType("io.marlonn.carafe", 1, 0, "About", [](QQmlEngine *qmlEngine, QJSEngine *) -> QJSValue {
        return qmlEngine->toScriptValue(KAboutData::applicationData());
    });
    engine.loadFromModule(u"io.marlonn.carafe"_s, u"Main"_s);
    if (engine.rootObjects().isEmpty())
        return -1;

    return app.exec();
}

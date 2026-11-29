#pragma once

#include <QString>
#include <QList>
#include <QStringList>

struct ProtonBuild {
    QString name;
    QString path;
};

class ProtonDetector {
public:
    /** Discovers Proton builds. Pass explicit roots to override the defaults. */
    static QList<ProtonBuild> discoverBuilds(const QStringList &searchDirs = {});
    static QStringList buildNames(const QList<ProtonBuild> &builds);
};

#pragma once

#include "game.h"

#include <QList>
#include <QObject>
#include <QJsonArray>

/**
 * Persists the game library to
 * ~/.local/share/carafe/library.json.
 */
class Storage : public QObject {
    Q_OBJECT

public:
    explicit Storage(QObject *parent = nullptr);

    QList<Game> loadLibrary() const;
    bool saveLibrary(const QList<Game> &games) const;

private:
    static QString libraryPath();
    bool quarantineLibrary() const;
    void quarantineInvalidRecords(const QJsonArray &records) const;

    mutable bool m_loadFailed = false;
};

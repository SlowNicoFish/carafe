#include "icoextract.h"
#include "app_paths.h"

#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QProcess>

#include <algorithm>
using namespace Qt::Literals::StringLiterals;

namespace IcoExtract {

namespace {

QString iconDirectory() {
    return AppPaths::dataDirectory() + u"/icons"_s;
}

bool runProcess(QProcess &process, const QString &program, const QStringList &arguments) {
    process.start(program, arguments);
    if (!process.waitForFinished(30000)) {
        if (process.state() != QProcess::NotRunning) {
            process.terminate();
            if (!process.waitForFinished(3000))
                process.kill();
        }
        return false;
    }

    return process.exitStatus() == QProcess::NormalExit && process.exitCode() == 0;
}

/** Runs a process, collecting stdout incrementally with a hard size limit. */
bool runProcessWithBoundedOutput(QProcess &process, const QString &program, const QStringList &arguments,
                                 QByteArray *output, qint64 maxBytes) {
    constexpr int timeoutMs = 30000;
    process.start(program, arguments);
    if (!process.waitForStarted(timeoutMs))
        return false;

    QElapsedTimer timer;
    timer.start();

    while (process.state() != QProcess::NotRunning || process.bytesAvailable() > 0) {
        const int remaining = timeoutMs - static_cast<int>(timer.elapsed());
        if (remaining <= 0) {
            process.kill();
            process.waitForFinished();
            return false;
        }

        // Drain the buffer as we go so the internal QProcess buffer cannot
        // grow without bound while we wait for the child to exit.
        while (process.bytesAvailable() > 0) {
            const qint64 allowed = maxBytes + 1 - output->size();
            if (allowed <= 0) {
                process.kill();
                process.waitForFinished();
                return false;
            }
            output->append(process.read(allowed));
            if (output->size() > maxBytes) {
                process.kill();
                process.waitForFinished();
                return false;
            }
        }

        if (process.state() != QProcess::NotRunning)
            process.waitForReadyRead(std::min(remaining, 100));
    }

    return process.exitStatus() == QProcess::NormalExit && process.exitCode() == 0;
}

} // namespace

QString extractIcon(const QUuid &gameId, const QString &exePath) {
    if (gameId.isNull() || exePath.isEmpty() || !QFileInfo(exePath).isFile())
        return {};

    const QString dirPath = iconDirectory();
    QDir dir(dirPath);
    if (!QDir().mkpath(dirPath))
        return {};

    const QString gameIdStr = gameId.toString(QUuid::WithoutBraces);
    const QString finalPngPath = dirPath + u"/%1.png"_s.arg(gameIdStr);
    const QString tmpIcoPath = dirPath + u"/%1_tmp.ico"_s.arg(gameIdStr);
    const QString backupPngPath = dirPath + u"/%1_previous.png"_s.arg(gameIdStr);
    const QString tmpPngPattern = u"%1_tmp*.png"_s.arg(gameIdStr);
    for (const QFileInfo &entry : dir.entryInfoList({tmpPngPattern}, QDir::Files))
        QFile::remove(entry.filePath());
    QFile::remove(tmpIcoPath);
    QFile::remove(backupPngPath);

    QProcess wrestool;
    constexpr qint64 maxIconBytes = 10 * 1024 * 1024;
    QByteArray icoData;
    if (!runProcessWithBoundedOutput(wrestool, u"wrestool"_s, {u"-t"_s, u"14"_s, u"-x"_s, exePath}, &icoData,
                                     maxIconBytes) ||
        icoData.isEmpty()) {
        return {};
    }

    QFile tmpIcoFile(tmpIcoPath);
    if (!tmpIcoFile.open(QIODevice::WriteOnly)) {
        return {};
    }
    if (tmpIcoFile.write(icoData) != icoData.size()) {
        tmpIcoFile.close();
        QFile::remove(tmpIcoPath);
        return {};
    }
    tmpIcoFile.close();

    QProcess icotool;
    icotool.setWorkingDirectory(dirPath);
    if (!runProcess(icotool, u"icotool"_s, {u"-x"_s, tmpIcoPath})) {
        QFile::remove(tmpIcoPath);
        return {};
    }

    QFile::remove(tmpIcoPath);

    const QString stem = u"%1_tmp"_s.arg(gameIdStr);
    const auto entries = dir.entryInfoList({stem + u"*.png"_s}, QDir::Files);

    QString bestPngPath;
    qint64 maxSize = -1;

    for (const QFileInfo &entry : entries) {
        const qint64 size = entry.size();
        if (size > maxSize) {
            maxSize = size;
            bestPngPath = entry.filePath();
        }
    }

    if (bestPngPath.isEmpty()) {
        return {};
    }

    const bool hadPrevious = QFileInfo::exists(finalPngPath);
    if (hadPrevious && !QFile::rename(finalPngPath, backupPngPath)) {
        for (const QFileInfo &entry : entries)
            if (entry.filePath() != bestPngPath)
                QFile::remove(entry.filePath());
        QFile::remove(bestPngPath);
        return {};
    }

    const bool renamed = QFile::rename(bestPngPath, finalPngPath);
    if (!renamed && hadPrevious)
        QFile::rename(backupPngPath, finalPngPath);
    else if (renamed)
        QFile::remove(backupPngPath);

    // Clean up all other extracted files (and the best one if rename failed)
    for (const QFileInfo &entry : entries) {
        if (entry.filePath() != bestPngPath) {
            QFile::remove(entry.filePath());
        }
    }
    if (!renamed) {
        QFile::remove(bestPngPath);
    }

    return renamed ? finalPngPath : QString{};
}

} // namespace IcoExtract

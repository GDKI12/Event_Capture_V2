#include "filesensorsource.h"
#include "sensordata.h"

#include <QDir>
#include <QFileInfo>
#include <QRegularExpression>
#include <algorithm>
#include <limits>

namespace {
const QString lidar = QStringLiteral("lidar");
constexpr int framesPerFolder = 3000;
constexpr int frameIntervalMs = 100;
constexpr int pollIntervalMs = 25;
constexpr int fullRescanMs = 1000;

bool validTimestamp(qint64 timestamp)
{
    return timestamp > 0 && timestamp <= 9000000000000000LL;
}
}

FileSensorSource::FileSensorSource(const FileSensorOptions& options, const QStringList& cameras,
                                   QObject* parent)
    : QObject(parent), options(options), cameras(cameras),
      cameraBytes(qint64(options.rawSize.width()) * options.rawSize.height()
                  * SensorData::cameraChannels(options.rawFormat))
{
    for (const auto& camera : cameras)
        streams.insert(camera, {});
    streams.insert(lidar, {});
    timer.setTimerType(Qt::PreciseTimer);
    timer.setInterval(pollIntervalMs);
    connect(&timer, &QTimer::timeout, this, &FileSensorSource::poll);
}

void FileSensorSource::start()
{
    refreshSessions(true);
    if (!sessions.isEmpty()) {
        openSession(sessions.last());
        refreshStreams(true);
        // Skip the incomplete tail too, so its remaining sensor files cannot
        // be processed as a set that started after this application.
        for (const auto& stream : streams)
            position = qMax(position, stream.timestamps.size());
        position = qMin(position, framesPerFolder);
    }
    rescanTimer.start();
    poll();
    timer.start();
}

void FileSensorSource::refreshSessions(bool force)
{
    const auto modified = QFileInfo(options.root).lastModified();
    if (!force && modified == rootModified)
        return;
    rootModified = modified;
    const QDir root(options.root);
    static const QRegularExpression pattern(QStringLiteral("^Sensor_Data_[0-9]{14}$"));
    sessions.clear();
    for (const auto& name : root.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name)) {
        if (pattern.match(name).hasMatch())
            sessions.append(name);
    }
}

void FileSensorSource::openSession(const QString& name)
{
    session = name;
    position = 0;
    lidarStableTimer.invalidate();
    for (auto& stream : streams)
        stream = {};
    emit sessionChanged(session);
}

void FileSensorSource::refreshStreams(bool force)
{
    const QDir folder(QDir(options.root).filePath(session));
    for (auto it = streams.begin(); it != streams.end(); ++it) {
        const QDir directory(folder.filePath(it.key()));
        const auto modified = QFileInfo(directory.absolutePath()).lastModified();
        if (!force && modified == it->modified)
            continue;
        it->modified = modified;
        QVector<qint64> timestamps;
        const auto suffix = it.key() == lidar ? "*.bin" : "*.raw";
        for (const auto& filename : directory.entryList({suffix}, QDir::Files, QDir::Unsorted)) {
            bool ok = false;
            const auto timestamp = filename.section('.', 0, -2).toLongLong(&ok);
            if (ok && validTimestamp(timestamp)
                && filename == QString::number(timestamp) + (it.key() == lidar ? ".bin" : ".raw"))
                timestamps.append(timestamp);
        }
        std::sort(timestamps.begin(), timestamps.end());
        it->timestamps.swap(timestamps);
    }
}

void FileSensorSource::report(const QString& message)
{
    if (status == message)
        return;
    status = message;
    emit statusChanged(status);
}

void FileSensorSource::poll()
{
    const bool force = rescanTimer.elapsed() >= fullRescanMs;
    if (force)
        rescanTimer.restart();
    refreshSessions(force);
    if (session.isEmpty()) {
        if (sessions.isEmpty()) {
            report(tr("센서 데이터 폴더 대기 중"));
            return;
        }
        openSession(sessions.first());
    }
    if (position >= framesPerFolder) {
        const auto next = std::upper_bound(sessions.cbegin(), sessions.cend(), session);
        if (next == sessions.cend()) {
            report(tr("다음 센서 데이터 폴더 대기 중"));
            return;
        }
        openSession(*next);
    }
    refreshStreams(force);
    for (auto it = streams.cbegin(); it != streams.cend(); ++it) {
        if (it->timestamps.size() <= position) {
            report(tr("%1 · %2번째 센서 세트 대기 중").arg(session).arg(position + 1));
            return;
        }
    }

    const QDir folder(QDir(options.root).filePath(session));
    QVector<qint64> cameraTimes;
    QStringList cameraPaths;
    qint64 earliest = std::numeric_limits<qint64>::max();
    qint64 latest = 0;
    for (const auto& camera : cameras) {
        const auto timestamp = streams[camera].timestamps.at(position);
        const auto path = folder.filePath(camera + '/' + QString::number(timestamp) + ".raw");
        if (QFileInfo(path).size() != cameraBytes) {
            report(tr("%1 · RAW 저장 완료 대기 중 (%2번째)").arg(camera).arg(position + 1));
            return;
        }
        cameraTimes.append(timestamp);
        cameraPaths.append(path);
        earliest = qMin(earliest, timestamp);
        latest = qMax(latest, timestamp);
    }

    const auto timestamp = streams[lidar].timestamps.at(position);
    if (qMax(latest, timestamp) - qMin(earliest, timestamp) >= frameIntervalMs) {
        report(tr("%1 · %2번째 세트의 센서 타임스탬프 차이가 100ms 이상입니다.")
               .arg(session).arg(position + 1));
        return;
    }
    const auto path = folder.filePath(lidar + '/' + QString::number(timestamp) + ".bin");
    const QFileInfo file(path);
    const auto bytes = file.size();
    const auto modified = file.lastModified();
    if (!file.isFile() || bytes <= 0 || bytes % 16 != 0 || bytes > std::numeric_limits<int>::max()) {
        lidarStableTimer.invalidate();
        report(tr("lidar · BIN 저장 완료 대기 중 (%1번째)").arg(position + 1));
        return;
    }
    if (!lidarStableTimer.isValid() || lidarTimestamp != timestamp
        || lidarBytes != bytes || lidarModified != modified) {
        lidarTimestamp = timestamp;
        lidarBytes = bytes;
        lidarModified = modified;
        lidarStableTimer.start();
        return;
    }
    if (lidarStableTimer.elapsed() < frameIntervalMs && modified.msecsTo(QDateTime::currentDateTime()) < frameIntervalMs)
        return;

    emit frameReady(session, cameraTimes, cameraPaths, timestamp, path, bytes, modified);
}

void FileSensorSource::acceptFrame()
{
    ++position;
    lidarStableTimer.invalidate();
    report(tr("%1 · %2 / %3 세트").arg(session).arg(position).arg(framesPerFolder));
}

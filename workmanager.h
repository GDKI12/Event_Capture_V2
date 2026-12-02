#ifndef WORKMANAGER_H
#define WORKMANAGER_H

#include "filesensorsource.h"

#include <QImage>
#include <QJsonObject>

class MissionProcessor;

class WorkManager : public QObject
{
    Q_OBJECT

public:
    explicit WorkManager(QObject* parent = nullptr);

public slots:
    void start();
    void stop();
    void selectCamera(const QString& cameraName);
    void acknowledgeFrame();
    void acceptMission(const QJsonObject& mission);
    void setPrompts(const QJsonObject& prompts);

signals:
    void configurationLoaded(const QString& configPath);
    void cameraNamesChanged(const QStringList& cameraNames);
    void frameReady(const QString& cameraName, const QImage& image);
    void sensorStatusChanged(const QString& status);
    void logMessage(const QString& message);
    void processingStatusChanged(const QString& status);
    void missionProgressChanged(int saved, int target);
    void missionCompletionRequested(const QString& dispatchId);

private:
    QString findConfig() const;
    void consumeFrame(const QString& folder, const QVector<qint64>& cameraTimes,
                      const QStringList& cameraPaths, qint64 lidarTime, const QString& lidarPath,
                      qint64 lidarSize, const QDateTime& lidarModified);
    void reportReadError(const QString& path, const QString& error);

    FileSensorOptions options;
    QStringList cameras;
    QString selectedCamera;
    QString failedPath;
    bool previewPending = false;
    FileSensorSource* source = nullptr;
    MissionProcessor* processor = nullptr;
};

#endif

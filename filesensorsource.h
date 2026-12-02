#ifndef FILESENSORSOURCE_H
#define FILESENSORSOURCE_H

#include <QDateTime>
#include <QElapsedTimer>
#include <QMap>
#include <QObject>
#include <QSize>
#include <QStringList>
#include <QTimer>
#include <QVector>

struct FileSensorOptions
{
    QString root;
    QSize rawSize{2048, 1536};
    QString rawFormat = QStringLiteral("bayer_bggr8");
};

class FileSensorSource : public QObject
{
    Q_OBJECT

public:
    explicit FileSensorSource(const FileSensorOptions& options, const QStringList& cameras,
                              QObject* parent = nullptr);
    void start();
    void acceptFrame();

signals:
    void frameReady(const QString& folder, const QVector<qint64>& cameraTimes,
                    const QStringList& cameraPaths, qint64 lidarTime, const QString& lidarPath,
                    qint64 lidarSize, const QDateTime& lidarModified);
    void statusChanged(const QString& status);
    void sessionChanged(const QString& folder);

private:
    struct Stream {
        QDateTime modified;
        QVector<qint64> timestamps;
    };

    void poll();
    void refreshSessions(bool force);
    void refreshStreams(bool force);
    void openSession(const QString& name);
    void report(const QString& message);

    const FileSensorOptions options;
    const QStringList cameras;
    const qint64 cameraBytes;
    QTimer timer;
    QElapsedTimer rescanTimer;
    QElapsedTimer lidarStableTimer;
    QDateTime rootModified;
    QStringList sessions;
    QString session;
    QMap<QString, Stream> streams;
    QString status;
    int position = 0;
    qint64 lidarTimestamp = 0;
    qint64 lidarBytes = 0;
    QDateTime lidarModified;
};

#endif

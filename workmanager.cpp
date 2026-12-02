#include "workmanager.h"
#include "missionprocessor.h"
#include "sensordata.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSettings>
#include <limits>

namespace {
constexpr char CONFIG_PATH[] = "../config/config.ini";

QByteArray readFile(const QString& path, qint64 size, const QDateTime& modified = {})
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly) || file.size() != size)
        return {};
    auto bytes = file.read(size);
    const QFileInfo after(path);
    if (bytes.size() != size || after.size() != size || (modified.isValid() && after.lastModified() != modified))
        return {};
    return bytes;
}
}

WorkManager::WorkManager(QObject* parent)
    : QObject(parent)
{
}

QString WorkManager::findConfig() const
{
    const QDir appDir(QCoreApplication::applicationDirPath());
    const QStringList candidates = {
        appDir.filePath(QString::fromUtf8(EVENT_CAPTURE_PROJECT_CONFIG)),
        appDir.filePath(QString::fromUtf8(CONFIG_PATH))
    };
    for (const auto& path : candidates) {
        if (QFileInfo(path).isFile())
            return QFileInfo(path).absoluteFilePath();
    }
    return {};
}

void WorkManager::start()
{
    if (source)
        return;
    const auto configPath = findConfig();
    const QStringList defaults{"cam1", "cam2", "cam3"};
    auto configuredCameras = defaults;
    QString configRoot = QStringLiteral("/home/cscho/data");
    if (!configPath.isEmpty()) {
        QSettings settings(configPath, QSettings::IniFormat);
        settings.setIniCodec("UTF-8");
        configuredCameras = settings.value("setting/cam_list",
                                          settings.value("setting/cams", defaults)).toStringList();
        const auto configuredRoot = settings.value("setting/root_path").toString().trimmed();
        if (!configuredRoot.isEmpty())
            configRoot = QDir(QFileInfo(configPath).absolutePath()).absoluteFilePath(configuredRoot);
        options.rawFormat = settings.value("files/raw_format", options.rawFormat).toString().trimmed().toLower();
        const auto size = settings.value("files/raw_size", "2048x1536").toString().trimmed();
        static const QRegularExpression dimensions(QStringLiteral("^([0-9]{1,5})x([0-9]{1,5})$"));
        const auto match = dimensions.match(size);
        options.rawSize = QSize(match.captured(1).toInt(), match.captured(2).toInt());
        if (settings.status() != QSettings::NoError) {
            emit logMessage(tr("[ERROR] 설정 파일을 읽을 수 없습니다: %1").arg(configPath));
            emit configurationLoaded({});
            return;
        }
    }
    options.root = QDir(configRoot).absolutePath();
    const auto channels = SensorData::cameraChannels(options.rawFormat);
    if (!options.rawSize.isValid() || options.rawSize.isEmpty() || !channels
        || qint64(options.rawSize.width()) * options.rawSize.height() * 3 > std::numeric_limits<int>::max()) {
        emit logMessage(tr("[ERROR] files/raw_size 또는 files/raw_format 설정을 확인하세요."));
        return;
    }

    cameras.clear();
    static const QRegularExpression cameraPattern(QStringLiteral("^cam[1-9][0-9]*$"));
    for (const auto& entry : configuredCameras) {
        for (const auto& value : entry.split(',')) {
            const auto camera = value.trimmed();
            if (camera.isEmpty())
                continue;
            if (!cameraPattern.match(camera).hasMatch()) {
                emit logMessage(tr("[ERROR] setting/cam_list에 잘못된 센서 폴더 이름이 있습니다: %1").arg(camera));
                return;
            }
            if (!cameras.contains(camera))
                cameras.append(camera);
        }
    }
    if (cameras.isEmpty()) {
        emit logMessage(tr("[ERROR] setting/cam_list에 카메라 폴더를 지정하세요."));
        return;
    }

    processor = new MissionProcessor(this);
    connect(processor, &MissionProcessor::logMessage, this, &WorkManager::logMessage);
    connect(processor, &MissionProcessor::statusChanged, this, &WorkManager::processingStatusChanged);
    connect(processor, &MissionProcessor::progressChanged, this, &WorkManager::missionProgressChanged);
    connect(processor, &MissionProcessor::completionRequested, this, &WorkManager::missionCompletionRequested);
    if (!configPath.isEmpty())
        processor->configure(configPath);

    source = new FileSensorSource(options, cameras, this);
    connect(source, &FileSensorSource::frameReady, this, &WorkManager::consumeFrame);
    connect(source, &FileSensorSource::statusChanged, this, &WorkManager::sensorStatusChanged);
    connect(source, &FileSensorSource::sessionChanged, this, [this](const QString& folder) {
        emit logMessage(tr("[INFO] 센서 폴더 열기: %1").arg(folder));
    });
    emit logMessage(tr("[INFO] 센서 입력 %1 · 카메라 %2대 · %3×%4 %5")
                    .arg(options.root).arg(cameras.size()).arg(options.rawSize.width())
                    .arg(options.rawSize.height()).arg(options.rawFormat));
    source->start();
    emit cameraNamesChanged(cameras);
    emit configurationLoaded(configPath);
}

void WorkManager::stop()
{
    delete source;
    source = nullptr;
    if (processor)
        processor->stop();
}

void WorkManager::selectCamera(const QString& cameraName)
{
    if (!cameraName.isEmpty() && !cameras.contains(cameraName))
        return;
    selectedCamera = cameraName;
    if (processor)
        processor->selectCamera(cameraName);
}

void WorkManager::acknowledgeFrame()
{
    previewPending = false;
}

void WorkManager::acceptMission(const QJsonObject& mission)
{
    if (processor)
        processor->acceptMission(mission);
}

void WorkManager::setPrompts(const QJsonObject& prompts)
{
    if (processor)
        processor->setPrompts(prompts);
}

void WorkManager::reportReadError(const QString& path, const QString& error)
{
    if (failedPath != path) {
        failedPath = path;
        emit logMessage(tr("[WARN] 센서 파일 재시도: %1 (%2)").arg(path, error));
    }
}

void WorkManager::consumeFrame(const QString&, const QVector<qint64>& cameraTimes,
                               const QStringList& cameraPaths, qint64 lidarTime, const QString& lidarPath,
                               qint64 lidarSize, const QDateTime& lidarModified)
{
    const int index = cameras.indexOf(selectedCamera);
    const bool collect = processor->wantsFrames();
    if (index < 0 || (!collect && previewPending)) {
        source->acceptFrame();
        return;
    }

    const auto& path = cameraPaths.at(index);
    const auto expected = qint64(options.rawSize.width()) * options.rawSize.height()
                          * SensorData::cameraChannels(options.rawFormat);
    const auto raw = readFile(path, expected);
    if (raw.isEmpty()) {
        reportReadError(path, tr("RAW 파일 읽기 실패"));
        return;
    }
    QString error;
    const auto image = SensorData::cameraImage(reinterpret_cast<const uchar*>(raw.constData()),
                                               options.rawSize.width(), options.rawSize.height(),
                                               options.rawFormat, error);
    if (image.isNull()) {
        reportReadError(path, error);
        return;
    }
    if (collect) {
        const auto lidar = readFile(lidarPath, lidarSize, lidarModified);
        if (lidar.isEmpty()) {
            reportReadError(lidarPath, tr("BIN 파일을 읽는 동안 내용이 변경되었거나 읽기에 실패했습니다."));
            return;
        }
        processor->receiveFrame(selectedCamera, image, cameraTimes.at(index), SensorData::bgrBytes(image),
                                lidar, lidarTime);
    }
    failedPath.clear();
    source->acceptFrame();
    if (!previewPending) {
        previewPending = true;
        emit frameReady(selectedCamera, image);
    }
}

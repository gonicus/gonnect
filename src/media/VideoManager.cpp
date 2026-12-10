#include "VideoManager.h"

#include <QLoggingCategory>
#include <QRegularExpression>

#ifdef Q_OS_FLATPAK
#  include "CameraPortal.h"
#endif

Q_LOGGING_CATEGORY(lcVideoManager, "gonnect.sip.video")

VideoManager::VideoManager(QObject *parent) : QObject{ parent }
{

    m_settings = std::make_unique<AppSettings>();

    m_debounceUpdateTimer.setSingleShot(true);
    m_debounceUpdateTimer.setInterval(500);
    m_debounceUpdateTimer.callOnTimeout(this, &VideoManager::updateDevices);

    connect(&m_mediaDevices, &QMediaDevices::videoInputsChanged, this,
            [this]() { m_debounceUpdateTimer.start(); });

#ifdef Q_OS_FLATPAK
    connect(&m_pipewireCameras, &PipeWireCameraDevices::devicesChanged, this,
            [this]() { m_debounceUpdateTimer.start(); });

    removeLegacyProfiles();
#endif

    connect(this, &VideoManager::selectedDeviceIdChanged, this, [this]() {
        qCInfo(lcVideoManager) << "Video device selected:" << m_selectedDeviceId
                               << "saving as profile" << m_currentProfile;

        // Save selected device to settings
        auto device = deviceById(m_selectedDeviceId);
        if (device.isNull() || device.isDefault) {
            m_settings->remove(QString("video%1/camera").arg(m_currentProfile));
        } else {
            m_settings->setValue(QString("video%1/camera").arg(m_currentProfile),
                                 m_selectedDeviceId);
        }
    });

    connect(this, &VideoManager::devicesChanged, this, &VideoManager::updateProfile);

    updateDevices();
}

void VideoManager::acquireCameras()
{
#ifdef Q_OS_FLATPAK
    auto &portal = CameraPortal::instance();

    if (m_pipewireCameras.isRunning() || m_portalPending) {
        return;
    }

    if (!portal.isValid()) {
        qCInfo(lcVideoManager) << "camera portal unavailable - falling back to QMediaDevices";
        setCameraAccessState(CameraAccessState::Granted);
        return;
    }

    setCameraAccessState(CameraAccessState::Pending);
    m_portalPending = true;

    portal.AccessCamera([this, &portal](uint code, const QVariantMap &response) {
        if (code != AbstractPortal::ResponseCode::SUCCESS) {
            m_portalPending = false;
            setCameraAccessState(CameraAccessState::Denied);
            qCWarning(lcVideoManager)
                    << "camera access not granted:" << response.value("error").toString();
            return;
        }

        setCameraAccessState(CameraAccessState::Granted);

        portal.OpenPipeWireRemote([this](int fd, const QString &error) {
            m_portalPending = false;

            if (fd < 0) {
                qCWarning(lcVideoManager) << "could not open PipeWire remote:" << error;
                return;
            }

            if (!m_pipewireCameras.start(fd)) {
                qCWarning(lcVideoManager) << "could not start PipeWire camera enumeration - "
                                             "falling back to QMediaDevices";
                return;
            }

            m_debounceUpdateTimer.start();
        });
    });
#else
    setCameraAccessState(CameraAccessState::Granted);
#endif
}

bool VideoManager::isDeviceAvailable(const QString &deviceId) const
{
    if (deviceId.isEmpty()) {
        return true; // Default device
    }

    for (const auto &dev : std::as_const(m_devices)) {
        if (!dev.isNull() && dev.id == deviceId) {
            return true;
        }
    }

    return false;
}

VideoDevice VideoManager::deviceById(const QString &deviceId) const
{
    for (const auto &dev : std::as_const(m_devices)) {
        if (dev.id == deviceId) {
            return dev;
        }
    }

    return VideoDevice();
}

VideoDevice VideoManager::selectedDevice() const
{
    if (m_selectedDeviceId.isEmpty()) {
        return VideoDevice();
    }

    return deviceById(m_selectedDeviceId);
}

bool VideoManager::isCameraAccessDenied() const
{
    return m_cameraAccessState == CameraAccessState::Denied;
}

QList<VideoDevice> VideoManager::devicesFromMediaDevices() const
{
    QList<VideoDevice> devices;

    const auto videoInputs = m_mediaDevices.videoInputs();

    for (const auto &device : videoInputs) {
        if (!device.isNull()) {
            devices.append(VideoDevice{ device.id(), device.description(), device.isDefault() });
        }
    }

    return devices;
}

void VideoManager::setCameraAccessState(CameraAccessState value)
{
    if (m_cameraAccessState != value) {
        m_cameraAccessState = value;
        Q_EMIT cameraAccessStateChanged();
    }
}

#ifdef Q_OS_FLATPAK
void VideoManager::removeLegacyProfiles()
{
    static const QRegularExpression isVideoProfile = QRegularExpression("^video([0-9]+)$");
    const QStringList groups = m_settings->childGroups();
    QList<std::pair<int, QString>> profiles;

    QStringList profileGroups;
    bool hasLegacyProfiles = false;

    for (const auto &group : groups) {
        const auto match = isVideoProfile.match(group);
        if (match.hasMatch()) {
            profileGroups.append(group);

            const auto camera = m_settings->value(QString("%1/camera").arg(group)).toString();
            if (camera.startsWith("/dev/video")) {
                hasLegacyProfiles = true;
            } else {
                profiles.append({ match.captured(1).toInt(), camera });
            }
        }
    }

    if (!hasLegacyProfiles) {
        return;
    }

    std::sort(profiles.begin(), profiles.end(),
              [](const auto &a, const auto &b) { return a.first < b.first; });

    for (const auto &group : std::as_const(profileGroups)) {
        qCInfo(lcVideoManager) << "removing legacy video profile" << group;
        m_settings->remove(group);
    }
}
#endif

void VideoManager::updateDevices()
{
    m_devices.clear();

#ifdef Q_OS_FLATPAK
    if (m_pipewireCameras.isRunning()) {
        const auto cameras = m_pipewireCameras.devices();

        for (const auto &camera : std::as_const(cameras)) {
            m_devices.append(VideoDevice{ camera.name, camera.description, false });
        }

        if (!m_devices.isEmpty()) {
            m_devices.first().isDefault = true;
        }
    } else {
        m_devices = devicesFromMediaDevices();
    }
#else
    m_devices = devicesFromMediaDevices();
#endif

    qCInfo(lcVideoManager) << "Found" << m_devices.size() << "video input devices";

    for (const auto &device : std::as_const(m_devices)) {
        qCInfo(lcVideoManager) << "  " << device.id << device.description
                               << "default:" << (device.isDefault ? "yes" : "no");
    }

    Q_EMIT devicesChanged();
}

void VideoManager::updateProfile()
{
    m_currentProfile = 0;

    static const QRegularExpression isVideoProfile = QRegularExpression("^video([0-9]+)$");
    const QStringList groups = m_settings->childGroups();
    QList<unsigned> profileNumbers;

    for (const auto &group : groups) {
        const auto match = isVideoProfile.match(group);
        if (match.hasMatch()) {
            profileNumbers.append(match.captured(1).toUInt());
        }
    }

    std::sort(profileNumbers.begin(), profileNumbers.end());

    for (const auto number : std::as_const(profileNumbers)) {
        const auto videoId = m_settings->value(QString("video%1/camera").arg(number)).toString();

        if (isDeviceAvailable(videoId)) {
            m_currentProfile = number;
            setProperty("selectedDeviceId", videoId);
            return;
        }
    }

    // No profile found - next number
    m_currentProfile = profileNumbers.isEmpty() ? 0 : profileNumbers.last() + 1;

    // Select default device as fallback
    for (const auto &device : std::as_const(m_devices)) {
        if (device.isDefault) {
            setProperty("selectedDeviceId", device.id);
            return;
        }
    }
}

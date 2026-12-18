#include <QDebug>
#include <QThread>
#include <QMutexLocker>
#include <QLoggingCategory>
#include <cmath>
#include "IBusylightDevice.h"
#include "ReportDescriptorParser.h"
#include "ReportDescriptorEnums.h"
#include "ReportDescriptorStructs.h"
#include "USBDevices.h"
#include "HeadsetDevice.h"
#include "HeadsetDeviceProxy.h"
#include "BusylightDeviceManager.h"

Q_LOGGING_CATEGORY(lcHeadsets, "gonnect.usb.headsets")

using namespace std::chrono_literals;

static QMutex s_enumerateMutex; // clazy:exclude=non-pod-global-static
static libusb_hotplug_callback_handle s_hotplugHandle;

static int LIBUSB_CALL hotplugCallback(libusb_context *ctx, libusb_device *device,
                                       libusb_hotplug_event event, void *user_data)
{
    return USBDevices::instance().hotplugHandler(ctx, device, event, user_data);
}

USBDevices::USBDevices(QObject *parent) : QObject(parent)
{
    QThread *t = new QThread(this);

    m_refreshDebouncer.setSingleShot(true);
    m_refreshDebouncer.setInterval(2s);
    connect(&m_refreshDebouncer, &QTimer::timeout, this, &USBDevices::refresh);

#ifdef WIN32
    registerWindowsHotplug();
#endif

    m_refreshTicker.setInterval(250ms);
    m_refreshTicker.moveToThread(t);
    m_refreshTicker.connect(t, SIGNAL(started()), SLOT(start()));
    m_refreshTicker.connect(t, SIGNAL(finished()), SLOT(stop()));
    connect(&m_refreshTicker, &QTimer::timeout, this, &USBDevices::processUsbEvents);

    int res = libusb_init(&m_ctx);
    if (res < 0) {
        libusb_exit(m_ctx);
        qCWarning(lcHeadsets) << "failed to initialize libusb:" << res;
        return;
    }

    m_hotplugSupported = libusb_has_capability(LIBUSB_CAP_HAS_HOTPLUG) != 0;

    if (m_hotplugSupported) {
        res = libusb_hotplug_register_callback(
                m_ctx,
                static_cast<libusb_hotplug_event>(
                        (LIBUSB_HOTPLUG_EVENT_DEVICE_ARRIVED | LIBUSB_HOTPLUG_EVENT_DEVICE_LEFT)),
                LIBUSB_HOTPLUG_NO_FLAGS, LIBUSB_HOTPLUG_MATCH_ANY, LIBUSB_HOTPLUG_MATCH_ANY,
                LIBUSB_HOTPLUG_MATCH_ANY,
                reinterpret_cast<libusb_hotplug_callback_fn>(hotplugCallback), nullptr,
                &s_hotplugHandle);
        if (LIBUSB_SUCCESS != res) {
            libusb_exit(m_ctx);
            qCWarning(lcHeadsets) << "failed to register hotplug callback:" << res;
            return;
        }

        t->start();
    } else {
#ifndef WIN32
        qCWarning(lcHeadsets) << "USB hotplug not supported - refresh not available";
#endif
    }
}

void USBDevices::processUsbEvents()
{
    if (m_hotplugSupported) {
        timeval t = { 0, 0 };
        libusb_handle_events_timeout_completed(m_ctx, &t, Q_NULLPTR);
    }
}

void USBDevices::initialize()
{
    if (!m_initialized) {
        refresh();
        m_initialized = true;
    }
}

void USBDevices::shutdown()
{
    BusylightDeviceManager::instance().shutdown();

#ifdef WIN32
    unregisterWindowsHotplug();
#endif

    if (!m_ctx) {
        return;
    }

    m_refreshTicker.thread()->exit();
    m_refreshTicker.thread()->wait();
    m_refreshTicker.thread()->deleteLater();

    if (m_hotplugSupported) {
        timeval t = { 0, 0 };
        libusb_handle_events_timeout_completed(m_ctx, &t, nullptr);
        libusb_hotplug_deregister_callback(m_ctx, s_hotplugHandle);
    }

    libusb_exit(m_ctx);
    m_ctx = nullptr;

    if (m_proxy) {
        m_proxy->setPresenceIcon(ReportDescriptorEnums::TeamsPresenceIcon::Offline);
        m_proxy->close();
        m_proxy = nullptr;
    }

    clearDevices();
}

int USBDevices::hotplugHandler(libusb_context *, libusb_device *device, libusb_hotplug_event event,
                               void *)
{
    quint8 bus = libusb_get_bus_number(device);

    QStringList portStrings;
    quint8 ports[7];
    quint8 num = libusb_get_port_numbers(device, ports, sizeof(ports));
    for (auto i = 0; i < num; i++) {
        portStrings.append(QString::number(ports[i]));
    }

    QString path = QString::number(bus) + "-" + portStrings.join('.') + ":";

    if (event == LIBUSB_HOTPLUG_EVENT_DEVICE_ARRIVED) {
        qCDebug(lcHeadsets) << "device" << path << "added";
        m_refreshDebouncer.start();

    } else if (event == LIBUSB_HOTPLUG_EVENT_DEVICE_LEFT) {
        qCDebug(lcHeadsets) << "device" << path << "removed";
        m_refreshDebouncer.start();

    } else {
        return -1;
    }

    return 0;
};

void USBDevices::refresh()
{
    QMutexLocker lock(&s_enumerateMutex);
    QSet<QString> handledPaths;
    auto &busylightDeviceManager = BusylightDeviceManager::instance();

    // Collect devices previously in use
    QHash<QString, USBDeviceType> previousPaths;
    for (auto hd : std::as_const(m_headsetDevices)) {
        previousPaths.insert(hd->path(), USBDeviceType::Headset);
    }

    auto bdevs = busylightDeviceManager.devices();
    for (auto bd : std::as_const(bdevs)) {
        previousPaths.insert(bd->path(), USBDeviceType::Busylight);
    }

    struct hid_device_info *devs, *deviceInfo;
    deviceInfo = devs = hid_enumerate(0, 0);

    // Collect current paths
    QSet<QString> currentPaths;
    for (auto di = devs; di; di = di->next) {
        currentPaths.insert(di->path);
    }

    // Remove headset devices that are gone
    QMutableListIterator it(m_headsetDevices);
    while (it.hasNext()) {
        auto hd = it.next();
        if (!currentPaths.contains(hd->path())) {
            delete hd;
            it.remove();
        }
    }

    // Remove busylights that are gone
    for (auto bd : std::as_const(bdevs)) {
        if (!currentPaths.contains(bd->path())) {
            busylightDeviceManager.removeDevice(bd);
        }
    }

    // Initialize new devices
    for (; deviceInfo; deviceInfo = deviceInfo->next) {

        QString path = deviceInfo->path;
        if (previousPaths.contains(path) || handledPaths.contains(path)) {
            continue;
        }

        bool created = busylightDeviceManager.createBusylightDevice(*deviceInfo);
        if (!created) {
            HeadsetDevice *hd = parseReportDescriptor(deviceInfo);
            if (hd) {
                m_headsetDevices.push_back(hd);
                created = true;
            }
        }

        if (created) {
            handledPaths.insert(path);
        }
    }

    hid_free_enumeration(devs);

    Q_EMIT devicesChanged();
}

void USBDevices::clearDevices()
{
    qDeleteAll(m_headsetDevices);
    m_headsetDevices.clear();

    BusylightDeviceManager::instance().clearDevices();
}

HeadsetDevice *USBDevices::parseReportDescriptor(const hid_device_info *deviceInfo)
{
    // Only look for telephony devices
    if (deviceInfo->usage_page != 0x0B) {
        return nullptr;
    }

    unsigned char descriptor[HID_API_MAX_REPORT_DESCRIPTOR_SIZE];
    hid_device *device = hid_open_path(deviceInfo->path);

    if (!device) {
        return nullptr;
    }

    int len = hid_get_report_descriptor(device, descriptor, sizeof(descriptor));
    HeadsetDevice *hd = parseReportDescriptor(deviceInfo, descriptor, len);

    hid_close(device);
    return hd;
}

HeadsetDevice *USBDevices::parseReportDescriptor(const hid_device_info *deviceInfo,
                                                 unsigned char *descriptor, int len)
{
    const auto byteArr = QByteArray::fromRawData(reinterpret_cast<const char *>(descriptor), len);

    ReportDescriptorParser parser;

    std::shared_ptr<ApplicationCollection> appCollection;
    QHash<UsageId, quint16> teamsUsageMapping;

    try {
        appCollection = parser.parse(byteArr);
    } catch (...) {
        QString ps = QString::fromWCharArray(deviceInfo->product_string);
        qCWarning(lcHeadsets, "failed to parse report descriptor for %s [%s]", deviceInfo->path,
                  qUtf8Printable(ps));
        return nullptr;
    }

    if (!appCollection) {
        return nullptr;
    }

    try {
        teamsUsageMapping = parser.parseTeamsReportIDs(byteArr);
    } catch (...) {
        QString ps = QString::fromWCharArray(deviceInfo->product_string);
        qCWarning(lcHeadsets, "no Microsoft Teams related usage found for %s [%s]",
                  deviceInfo->path, qUtf8Printable(ps));
    }

    static const QList<UsageId> usageIdsOfInterest = {
        UsageId::Telephony_HookSwitch,
        UsageId::Telephony_PhoneMute,
        UsageId::Telephony_LineBusyTone,
        UsageId::Telephony_Flash,
        UsageId::Telephony_ProgrammableButton,
        UsageId::Telephony_Ringer,
        UsageId::Telephony_TelephonyKeyPad,
        UsageId::LED_OffHook,
        UsageId::LED_Mute,
        UsageId::LED_Ring,
        UsageId::LED_Hold,
        UsageId::Vendor_LEDCommand,
    };

    QHash<UsageId, UsageInfo> usageInfos;

    QString ps = QString::fromWCharArray(deviceInfo->product_string);
    qCDebug(lcHeadsets, "HID headset %s [%s] found:", deviceInfo->path, qUtf8Printable(ps));
    if (!teamsUsageMapping.isEmpty()) {
        qCDebug(lcHeadsets, "  Teams support enabled");
    }

    for (const auto usageId : usageIdsOfInterest) {
        const auto res = appCollection->findUsage(usageId);
        if (res.isValid()) {
            qCDebug(lcHeadsets).noquote()
                    << QString("  %1 (bit position %2, report id 0x%3, %4)")
                               .arg(ReportDescriptorEnums::toString(res.usage->id))
                               .arg(res.bitPositionInReport)
                               .arg(res.report->id, 2, 16, QChar('0'))
                               .arg(ReportDescriptorEnums::toString(res.usage->type));
            usageInfos.insert(usageId,
                              { res.bitPositionInReport, res.usage->size,
                                static_cast<quint8>(res.report->id) });
        }
    }

    HeadsetDevice *hd = new HeadsetDevice(deviceInfo, this);
    hd->setUsageInfos(usageInfos);
    hd->setTeamsUsageMapping(teamsUsageMapping);

    return hd;
}

HeadsetDeviceProxy *USBDevices::getHeadsetDeviceProxy()
{
    if (!m_proxy) {
        m_proxy = new HeadsetDeviceProxy(this);
    }

    return m_proxy;
}

#ifdef WIN32
// GUID_DEVINTERFACE_HID from hidclass.h
static const GUID s_guidDevinterfaceHid = {
    0x4D1E55B2, 0xF16F, 0x11CF, { 0x88, 0xCB, 0x00, 0x11, 0x11, 0x00, 0x00, 0x30 }
};

void USBDevices::registerWindowsHotplug()
{
    CM_NOTIFY_FILTER filter = {};
    filter.cbSize = sizeof(filter);
    filter.FilterType = CM_NOTIFY_FILTER_TYPE_DEVICEINTERFACE;
    filter.u.DeviceInterface.ClassGuid = s_guidDevinterfaceHid;

    const CONFIGRET res = CM_Register_Notification(
            &filter, this, &USBDevices::windowsHotplugCallback, &m_cmNotification);
    if (res != CR_SUCCESS) {
        m_cmNotification = nullptr;
        qCWarning(lcHeadsets) << "USB hotplug not supported -" << res;
    }
}

void USBDevices::unregisterWindowsHotplug()
{
    if (m_cmNotification) {
        CM_Unregister_Notification(m_cmNotification);
        m_cmNotification = nullptr;
    }
}

DWORD CALLBACK USBDevices::windowsHotplugCallback(HCMNOTIFICATION, PVOID context,
                                                  CM_NOTIFY_ACTION action,
                                                  PCM_NOTIFY_EVENT_DATA eventData, DWORD)
{
    if (action != CM_NOTIFY_ACTION_DEVICEINTERFACEARRIVAL
        && action != CM_NOTIFY_ACTION_DEVICEINTERFACEREMOVAL) {
        return ERROR_SUCCESS;
    }

    auto self = static_cast<USBDevices *>(context);

    if (eventData && lcHeadsets().isDebugEnabled()) {
        const auto path = QString::fromWCharArray(eventData->u.DeviceInterface.SymbolicLink);
        qCDebug(lcHeadsets) << "device" << path
                            << (action == CM_NOTIFY_ACTION_DEVICEINTERFACEARRIVAL ? "added"
                                                                                  : "removed");
    }

    // Go on by switching to the original thread
    QMetaObject::invokeMethod(
            self, [self]() { self->m_refreshDebouncer.start(); }, Qt::QueuedConnection);

    return ERROR_SUCCESS;
}
#endif

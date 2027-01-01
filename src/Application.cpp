#include "Application.h"
#include "StateManager.h"
#include "SearchProvider.h"
#include "UISettings.h"
#include "NotificationManager.h"
#include "appversion.h"
#include "SIPManager.h"
#include "SystemTrayMenu.h"
#include "AddressBookManager.h"
#include "USBDevices.h"
#include "Credentials.h"
#include "AppSettings.h"
#include "DateEventFeederManager.h"
#include "BackgroundManager.h"
#include "AiPlugin.h"
#include "SentryController.h"
#include <QLoggingCategory>
#include <QTranslator>
#include <QLibraryInfo>
#include <QQmlEngine>
#include <QQmlContext>
#include <QDesktopServices>
#include <QTimer>

#ifdef Q_OS_MACOS
#  define LOGFAULT_WITH_OS_LOG
#endif
#include "logfault/logfault.h"

#ifdef Q_OS_WINDOWS
#  include "windows/WindowsEventLogHandler.h"
#  include "windows/WindowsInhibitHelper.h"
#  include <QSessionManager>
#endif

#ifdef Q_OS_LINUX
#  include <sys/socket.h>
#  include <unistd.h>
#endif

using namespace std::chrono_literals;

using namespace Qt::Literals::StringLiterals;

Q_LOGGING_CATEGORY(lcApplication, "gonnect.app")

#ifdef Q_OS_LINUX
int Application::s_sighupFd[2];
int Application::s_sigtermFd[2];
#endif

Application::Application(int &argc, char **argv) : QApplication(argc, argv)
{
    for (int i = 1; i < argc; ++i) {
        if (qstrcmp(argv[i], "--strict") == 0) {
            m_strictConfig = true;
        }
    }

    QString commitId = QString::fromStdString(getCommitHash());
    if (commitId.isEmpty()) {
        qCCritical(lcApplication) << "Constructing debug app, version" << getVersion();
    } else {
        qCCritical(lcApplication).nospace()
                << "Constructing app, version " << getVersion() << " [" << commitId << "]";
    }

    connect(this, &Application::aboutToQuit, this, &Application::shutdown);

    setApplicationName("GOnnect");
    setOrganizationName("gonnect");
    setOrganizationDomain("gonicus.de");
#ifdef Q_OS_LINUX
    setDesktopFileName(FLATPAK_APP_ID);
#endif
    setApplicationVersion(QString::fromStdString(getVersion()));

    installTranslations();
    initLogging();
    setQuitOnLastWindowClosed(false);

#ifdef Q_OS_LINUX
    if (::socketpair(AF_UNIX, SOCK_STREAM, 0, s_sighupFd)) {
        qFatal("Couldn't create HUP socketpair");
    }

    if (::socketpair(AF_UNIX, SOCK_STREAM, 0, s_sigtermFd)) {
        qFatal("Couldn't create TERM socketpair");
    }

    m_hupNotifier = new QSocketNotifier(s_sighupFd[1], QSocketNotifier::Read, this);
    connect(m_hupNotifier, SIGNAL(activated(QSocketDescriptor)), this, SLOT(handleSigHup()));
    m_termNotifier = new QSocketNotifier(s_sigtermFd[1], QSocketNotifier::Read, this);
    connect(m_termNotifier, SIGNAL(activated(QSocketDescriptor)), this, SLOT(handleSigTerm()));
#endif

#ifdef Q_OS_WINDOWS
    QObject::connect(this, &QGuiApplication::commitDataRequest,
                     [](QSessionManager &manager) { manager.cancel(); });
#endif

    StateManager::instance().initialize();
}

void Application::installTranslations()
{
    if (m_baseTranslator.load(QLocale::system(), u"qtbase"_s, u"_"_s,
                              QLibraryInfo::path(QLibraryInfo::TranslationsPath))) {
        installTranslator(&m_baseTranslator);
    }

    if (m_declarativeTranslator.load(QLocale::system(), u"qtdeclarative"_s, u"_"_s,
                                     QLibraryInfo::path(QLibraryInfo::TranslationsPath))) {
        installTranslator(&m_declarativeTranslator);
    }

    if (m_appTranslator.load(QLocale(), "gonnect"_L1, "_"_L1, ":/i18n"_L1)) {
        installTranslator(&m_appTranslator);
    }
}

void Application::setRootWindow(QQuickWindow *win)
{
    if (!m_rootWindow) {
#ifdef Q_OS_WINDOWS
        auto wFilter = new WindowsEventFilter();
        installNativeEventFilter(wFilter);
#endif
        m_rootWindow = win;
    }
}

void Application::initialize()
{
    StateManager::instance().initializeSip();

    AddressBookManager::instance().initAddressBookConfigs();
    DateEventFeederManager::instance().initFeederConfigs();
    USBDevices::instance().initialize();
    StateManager::instance().setParent(this);
    SearchProvider::instance().setParent(this);
    UISettings::instance().setParent(this);

    AddressBookManager::instance().reloadAddressBook();
    DateEventFeederManager::instance().reloadCalendar();
    SystemTrayMenu::instance(); // Ensure singleton is created

    ReadOnlyConfdSettings settings;
    bool autostart = settings.value("generic/autostart", false).toBool();

    BackgroundManager::instance().request(autostart);

    auto &cds = Credentials::instance();
    connect(&cds, &Credentials::initializedChanged, this, [this]() { initializeSIP(); });
    cds.initialize();
}

void Application::initializeSIP()
{
    auto &sm = SIPManager::instance();
    sm.initialize();

    m_initialized = true;
    StateManager::instance().handlePendingInvoke();
}

bool Application::isFirstInstance() const
{
    return StateManager::instance().isFirstInstance();
}

void Application::sendArguments() const
{
    StateManager::instance().sendArguments(arguments().sliced(1));
}

#ifdef Q_OS_LINUX
void Application::hupSignalHandler(int)
{
    SentryController::markSessionEnding();

    char a = 1;
    (void)!::write(s_sighupFd[0], &a, sizeof(a));
}

void Application::termSignalHandler(int)
{
    SentryController::markSessionEnding();

    char a = 1;
    (void)!::write(s_sigtermFd[0], &a, sizeof(a));
}

void Application::handleSigTerm()
{
    m_termNotifier->setEnabled(false);
    char tmp;
    (void)!::read(s_sigtermFd[1], &tmp, sizeof(tmp));

    quit();
}

void Application::handleSigHup()
{
    m_hupNotifier->setEnabled(false);
    char tmp;
    (void)!::read(s_sighupFd[1], &tmp, sizeof(tmp));

    quit();
}
#endif // Q_OS_LINUX

uint Application::logLevel() const
{
    static bool isInitialized = false;
    static uint logLevel = 0;

    if (!isInitialized) {
        isInitialized = true;

        if (m_isDebugRun) {
            logLevel = 6;
        } else {
            ReadOnlyConfdSettings settings;
            logLevel = settings.value("logging/level", 1).toUInt();
        }
    }

    return logLevel;
}

Application::~Application()
{
    qCDebug(lcApplication) << "Destructing app";
}

void Application::shutdown()
{
    SentryController::markSessionEnding();

    NotificationManager::instance().shutdown();
    USBDevices::instance().shutdown();

    if (m_initialized) {
        SIPManager::instance().shutdown();
    }

    StateManager::instance().shutdown();
}

QString Application::logFilePath()
{
    static QString path =
            QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + "/" + logFileName();
    return path;
}

QString Application::logFileName()
{
    static QString fileName =
            QDateTime::currentDateTime().toString("yyyy-MM-dd---hh-mm-ss") + "---gonnect-log.txt";
    return fileName;
}

QtMessageHandler s_originalMessageHandler = nullptr;

void Application::initLogging()
{
    bool replaceMessageHandler = false;

    AppSettings settings;
    m_isDebugRun = isFirstInstance() && settings.value("generic/nextDebugRun", false).toBool();
#ifndef Q_OS_LINUX
    replaceMessageHandler = true;
#else
    replaceMessageHandler = m_isDebugRun;
#endif

    if (replaceMessageHandler) {
        s_originalMessageHandler = qInstallMessageHandler(Application::logQtMessages);
    }

    if (m_isDebugRun) {
        settings.setValue("generic/nextDebugRun", false);

        QTimer::singleShot(5 * 60 * 1000, this, []() {
            qCInfo(lcApplication) << "5 minutes are up; debug run will end automatically.";
            StateManager::instance().restart();
        });
    }

    if (m_isDebugRun || settings.value("logging/writeToFile", false).toBool()) {
        auto filePath = Application::logFilePath().toStdString();
        logfault::LogManager::Instance().AddHandler(std::make_unique<logfault::StreamHandler>(
                filePath, logfault::LogLevel::TRACE, true));
    }

#ifdef Q_OS_WINDOWS
    std::unique_ptr<logfault::Handler> eventhandler{ new WindowsEventLogHandler(
            "GOnnect", logfault::LogLevel::WARN) };
    logfault::LogManager::Instance().AddHandler(std::move(eventhandler));

    s_originalMessageHandler = nullptr;
#endif // Q_OS_WINDOWS

#ifdef Q_OS_MACOS
    logfault::LogManager::Instance().AddHandler(std::make_unique<logfault::OsLogHandler>(
            "oslog", logfault::LogLevel::WARN,
            logfault::OsLogHandler::Options{ "de.gonicus.gonnect" }));
#endif // Q_OS_MACOS
}

void Application::logQtMessages(QtMsgType type, const QMessageLogContext &context,
                                const QString &rawMsg)
{
    switch (type) {
    case QtDebugMsg:
        LFLOG_DEBUG << rawMsg;
        break;
    case QtInfoMsg:
        LFLOG_INFO << rawMsg;
        break;
    case QtWarningMsg: {
        // remove spam messages
        static const QRegularExpression filter{
            "is neither a default constructible QObject"
            "|Cannot anchor to an item that isn't a parent or sibling"
            "|Detected anchors on an item that is managed by a layout"
        };
        if (filter.match(rawMsg).hasMatch()) {
            LFLOG_TRACE << rawMsg;
            break;
        }
        LFLOG_WARN << rawMsg;
        break;
    }
    case QtCriticalMsg:
        LFLOG_ERROR << rawMsg;
        break;
    case QtFatalMsg:
        LFLOG_ERROR << "[**FATAL**] " << rawMsg;
        exit(-1);
        break;
    }

    if (s_originalMessageHandler) {
        s_originalMessageHandler(type, context, rawMsg);
    }
}

#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QtWebEngineQuick>
#include <QtProtobuf>
#include "Application.h"
#include "AppSettings.h"
#include "GlobalInfo.h"
#include "PersonCoinProvider.h"
#include "WebEngineKeyEventFilter.h"

#ifdef Q_OS_LINUX
#  include <QDBusConnection>
#  include <QDBusMetaType>
#  include <signal.h>
#  include <unistd.h>
#  include <linux/close_range.h>
#  include <cerrno>
#  include <cstring>
#endif

#include <string>
#include <vector>

using namespace Qt::Literals::StringLiterals;

static int setup_unix_signal_handlers()
{
#ifdef Q_OS_LINUX
    struct sigaction hup, term;

    hup.sa_handler = Application::hupSignalHandler;
    sigemptyset(&hup.sa_mask);
    hup.sa_flags = 0;
    hup.sa_flags |= SA_RESTART;

    if (sigaction(SIGHUP, &hup, 0)) {
        return 1;
    }

    term.sa_handler = Application::termSignalHandler;
    sigemptyset(&term.sa_mask);
    term.sa_flags = 0;
    term.sa_flags |= SA_RESTART;

    if (sigaction(SIGTERM, &term, 0)) {
        return 2;
    }
#endif

    return 0;
}

static int runApplication(int &argc, char *argv[])
{
    Application app(argc, argv);
    if (!app.isFirstInstance()) {
        qInfo() << "another instance is running - sending args and exit";
        app.sendArguments();
        return 2;
    }

    qRegisterProtobufTypes();

    app.setWindowIcon(QIcon(":/icons/gonnect.svg"));

    app.installEventFilter(&WebEngineKeyEventFilter::instance());

    // Fonts
    const QStringList fontPaths = { ":/font/NotoColorEmoji-Regular.ttf" };

    for (const QString &fontPath : fontPaths) {
        QFileInfo fontFileInfo(fontPath);
        fontFileInfo.makeAbsolute();
        qInfo().noquote().nospace()
                << "Trying to load font from file " << fontFileInfo.absoluteFilePath()
                << " (exists: " << fontFileInfo.exists()
                << ", readable: " << fontFileInfo.isReadable() << ")";

        const int fontId = QFontDatabase::addApplicationFont(fontPath);
        if (fontId >= 0) {
            const auto fontFamily = QFontDatabase::applicationFontFamilies(fontId).at(0);
            QFontDatabase::addApplicationEmojiFontFamily(fontFamily);
            qInfo() << "Loaded font" << fontFamily;
        } else {
            qWarning() << "Custom font could not be loaded";
        }
    }

    QQmlApplicationEngine engine;
    QObject::connect(
            &engine, &QQmlApplicationEngine::objectCreationFailed, &app,
            []() { QCoreApplication::exit(-1); }, Qt::QueuedConnection);

    engine.addImageProvider(QLatin1String("personcoin"), new PersonCoinProvider);
    engine.loadFromModule("base", "Main");

    const auto &objs = engine.rootObjects();
    if (objs.isEmpty()) {
        qFatal() << "no QML windows registered";
    }

    const auto &itemObjs = objs.first();

    QQuickWindow *mainWindow = itemObjs->findChild<QQuickWindow *>("gonnectWindow");
    if (mainWindow) {
        app.setRootWindow(mainWindow);
    }

    // Take care for running "initialize" after exec() is called
    QTimer::singleShot(0, &app, &Application::initialize);

    return app.exec();
}

static bool restartApplication(std::vector<std::string> arguments)
{
#ifdef Q_OS_LINUX
    // Replace the process image instead of spawning a child process. This keeps the PID that
    // bwrap watches alive, so the Flatpak sandbox is not torn down together with the old process.
    std::vector<char *> execArguments;
    execArguments.reserve(arguments.size() + 1);

    for (auto &argument : arguments) {
        execArguments.push_back(argument.data());
    }
    execArguments.push_back(nullptr);

    // File descriptors opened without O_CLOEXEC must not leak into the new process image
    ::close_range(3, ~0U, CLOSE_RANGE_CLOEXEC);

    ::execv("/proc/self/exe", execArguments.data());
    qCritical() << "Restart failed:" << std::strerror(errno);
    return false;
#else
    QProcess process;
    process.setProgram(QCoreApplication::applicationFilePath());

    QStringList args;
    for (size_t i = 1; i < arguments.size(); ++i) {
        args << QString::fromLocal8Bit(arguments[i].data());
    }
    process.setArguments(args);

    qint64 pid = 0;
    bool ok = process.startDetached(&pid);
    if (!ok) {
        qWarning() << "Restart failed:" << process.error() << process.errorString();
    }

    return ok;
#endif
}

int main(int argc, char *argv[])
{
    const std::vector<std::string> originalArguments(argv, argv + argc);

#ifdef Q_OS_LINUX
    // Enforce desktopportal whatever the auto detection says
    if (QFile::exists("/.flatpak-info")) {
        qputenv("QT_QPA_PLATFORMTHEME", "xdgdesktopportal");
    }

    // QDate & friends internally use localtime/mktime. Init glibc timezone
    // state while we're single threaded. Later calls only use the cached
    // answer and avoids race conditions.
    tzset();
#endif

    qSetMessagePattern("\033[32m%{time h:mm:ss.zzz}%{if-category}\033[32m %{category}:%{endif} "
                       "%{if-debug}\033[34m%{function}%{endif}%{if-warning}\033[31m%{endif}"
                       "%{if-critical}\033[31m%{endif}"
                       "%{if-fatal}\033[31m%{backtrace depth=3}%{endif}\033[0m %{message}");
    setup_unix_signal_handlers();

    QtWebEngineQuick::initialize();

#ifdef Q_OS_LINUX
    qDBusRegisterMetaType<QList<QVariantMap>>();
    qDBusRegisterMetaType<QPair<QString, QVariantMap>>();
    qDBusRegisterMetaType<QList<QPair<QString, QVariantMap>>>();
    qDBusRegisterMetaType<QMap<QString, QVariantMap>>();
#endif

    qputenv("QT_QUICK_FLICKABLE_WHEEL_DECELERATION", "7000"); // Workaround bad scrolling

    // Assemble the Qt web engine flags
    QStringList chromiumFlags;
    auto webenginePresetEnv = qgetenv("GONNECT_QTWEBENGINE_CHROMIUM_FLAGS");
    if (webenginePresetEnv.isEmpty()) {
#if QT_VERSION < QT_VERSION_CHECK(6, 10, 0)
        chromiumFlags.push_back("--use-fake-ui-for-media-stream");
#endif
        if (GlobalInfo::instance().isWorkaroundActive(GlobalInfo::WorkaroundId::GOW_002)) {
            chromiumFlags.push_back("--disable-gpu");
        }
        if (GlobalInfo::instance().isWorkaroundActive(GlobalInfo::WorkaroundId::GOW_003)) {
            chromiumFlags.push_back("--disable-renderer-accessibility");
        }

#ifdef Q_OS_LINUX

        // Workaround: when PipeWire camera access is not permitted, WebEngine hangs forever because
        // enumerateDevices() never receives a response or timeout. Disabling WebRtcPipeWireCamera
        // is the only known way to work around that. That information is persisted in settings
        // because it must be known here - before the portal can be asked.

        const bool isCameraAccessDenied =
                AppSettings().value("video/cameraAccessDenied", false).toBool();

        if (!isCameraAccessDenied
            && !GlobalInfo::instance().isWorkaroundActive(GlobalInfo::WorkaroundId::GOW_004)) {
            chromiumFlags.push_back("--enable-features=WebRtcPipeWireCamera");
        }
#endif

        if (chromiumFlags.size() > 0) {
            qputenv("QTWEBENGINE_CHROMIUM_FLAGS", chromiumFlags.join(" ").toStdString().c_str());
        }
    } else {
        qputenv("QTWEBENGINE_CHROMIUM_FLAGS", webenginePresetEnv);
    }

    int exitCode = runApplication(argc, argv);
    if (exitCode == RESTART_CODE && !restartApplication(originalArguments)) {
        return -1;
    }

    return exitCode;
}

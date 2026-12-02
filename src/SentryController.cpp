#include "SentryController.h"
#include "appversion.h"

#include <QDir>
#include <QLoggingCategory>
#include <QStandardPaths>

#include <sentry.h>

using namespace Qt::StringLiterals;

Q_LOGGING_CATEGORY(lcSentry, "gonnect.sentry")

namespace {

static QtMessageHandler s_previousMessageHandler = nullptr;

static const char *sentryBreadCrumbLevel(QtMsgType type)
{
    switch (type) {

    case QtDebugMsg:
        return "debug";

    case QtWarningMsg:
        return "warning";

    case QtCriticalMsg:
        return "error";

    case QtFatalMsg:
        return "fatal";

    case QtInfoMsg:
        return "info";
    }
}

static void sentryMessageHandler(QtMsgType type, const QMessageLogContext &context,
                                 const QString &message)
{
    const bool isSentryMessage =
            context.category && qstrcmp(context.category, "gonnect.sentry") == 0;

    if (!isSentryMessage && type != QtDebugMsg) {
        sentry_value_t crumb = sentry_value_new_breadcrumb("default", message.toUtf8().constData());
        sentry_value_set_by_key(
                crumb, "category",
                sentry_value_new_string(context.category ? context.category : "default"));
        sentry_value_set_by_key(crumb, "level",
                                sentry_value_new_string(sentryBreadCrumbLevel(type)));
        sentry_add_breadcrumb(crumb);
    }

    if (s_previousMessageHandler) {
        s_previousMessageHandler(type, context, message);
    }
}

static void sentryLogger(sentry_level_t level, const char *message, va_list args, void *)
{
    char buffer[1024];
    vsnprintf(buffer, sizeof(buffer), message, args);

    switch (level) {
    case SENTRY_LEVEL_TRACE:
    case SENTRY_LEVEL_DEBUG:
        qCDebug(lcSentry) << buffer;
        break;

    case SENTRY_LEVEL_INFO:
        qCInfo(lcSentry) << buffer;
        break;

    case SENTRY_LEVEL_WARNING:
        qCWarning(lcSentry) << buffer;
        break;

    case SENTRY_LEVEL_ERROR:
        qCCritical(lcSentry) << buffer;
        break;

    case SENTRY_LEVEL_FATAL:
        qCFatal(lcSentry) << buffer;
        break;
    }
}

static sentry_level_t sentryLogLevel(const uint logLevel)
{
    if (logLevel > 6) {
        return SENTRY_LEVEL_TRACE;
    }
    if (logLevel >= 4) {
        return SENTRY_LEVEL_DEBUG;
    }
    if (logLevel >= 2) {
        return SENTRY_LEVEL_INFO;
    }
    if (logLevel >= 1) {
        return SENTRY_LEVEL_WARNING;
    }
    return SENTRY_LEVEL_FATAL;
}
} // namespace

void SentryController::initSentry(const Application &app)
{

#ifdef QT_NO_DEBUG
    static constexpr bool isDebugBuild = false;
#else
    static constexpr bool isDebugBuild = true;
#endif

#if defined(Q_OS_FLATPAK)
    static constexpr const char *platform = "flatpak";
#elif defined(Q_OS_WINDOWS)
    static constexpr const char *platform = "windows";
#else
    static constexpr const char *platform = "linux";
#endif

    const auto dbPath = QDir(QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation))
                                .filePath(u"sentry"_s);
    const uint appLogLevel = app.logLevel();
    const auto version = getVersion();

    sentry_options_t *options = sentry_options_new();

    sentry_options_set_debug(options, isDebugBuild || appLogLevel >= 4);
    sentry_options_set_logger(options, sentryLogger, nullptr);
    sentry_options_set_logger_level(options, sentryLogLevel(appLogLevel));
    sentry_options_set_release(options, version.c_str());
    sentry_options_set_environment(options, isDebugBuild ? "debug" : "production");
    sentry_options_set_database_path(options, dbPath.toUtf8().constData());
    sentry_options_set_require_user_consent(options, true);

    const auto initResult = sentry_init(options);
    if (initResult != 0) {
        qCCritical(lcSentry) << "Sentry initialiation failed:" << initResult;
        return;
    }

    s_previousMessageHandler = qInstallMessageHandler(sentryMessageHandler);

    sentry_set_tag("gonnect.platform", platform);

    const auto commit = getCommitHash();
    if (!commit.empty()) {
        sentry_set_tag("gonnect.commit", commit.c_str());
    }
}

void SentryController::closeSentry()
{
    sentry_close();
}

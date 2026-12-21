#include "SentryController.h"
#include "Application.h"
#include "AppSettings.h"
#include "ReadOnlyConfdSettings.h"
#include "appversion.h"

#include <QDir>
#include <QFile>
#include <QLoggingCategory>
#include <QRegularExpression>
#include <QStandardPaths>

#include <atomic>
#include <sentry.h>

// Set from the SIGTERM/SIGHUP handlers, so this needs to be always lock free
static std::atomic<bool> s_sessionEnding = false;
static_assert(std::atomic<bool>::is_always_lock_free);

using namespace Qt::StringLiterals;

#define CrashReportEnabledSettingsKey "crashReporting/enabled"_L1
#define CrashReportDSNKey "crashReporting/dsn"_L1
#define AutoSendSettingsKey "crashReporting/autoSend"_L1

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

    return "info";
}

static QString redactSensitiveData(QString message)
{
    static const QRegularExpression sipUri(u"(sips?:)[^\\s;>\"']+"_s);
    static const QRegularExpression emailAddress(u"[\\w.+-]+@[\\w-]+\\.[\\w.-]+"_s);
    static const QRegularExpression phoneNumber(u"\\+?\\d[\\d\\s/()-]{5,}\\d"_s);

    message.replace(sipUri, u"\\1[redacted]"_s);
    message.replace(emailAddress, u"[redacted]"_s);
    message.replace(phoneNumber, u"[redacted]"_s);

    return message;
}

static void sentryMessageHandler(QtMsgType type, const QMessageLogContext &context,
                                 const QString &message)
{
    const bool isSentryMessage =
            context.category && qstrcmp(context.category, "gonnect.sentry") == 0;

    if (!isSentryMessage && type != QtDebugMsg) {
        const QString redactedMessage = redactSensitiveData(message);
        sentry_value_t crumb =
                sentry_value_new_breadcrumb("default", redactedMessage.toUtf8().constData());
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
    case SENTRY_LEVEL_FATAL:
        qCCritical(lcSentry) << buffer;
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

static sentry_value_t onCrash(const sentry_ucontext_t *uctx, sentry_value_t event, void *)
{
#ifdef Q_OS_LINUX
    if (s_sessionEnding.load(std::memory_order_relaxed) && uctx && uctx->signum == SIGTRAP) {
        sentry_value_decref(event);
        return sentry_value_new_null();
    }
#else
    Q_UNUSED(uctx)
#endif
    return event;
}

} // namespace

SentryController::SentryController(QObject *parent) : QObject{ parent } { }

QString SentryController::databasePath()
{
    return QDir(QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation))
            .filePath(u"sentry"_s);
}

QString SentryController::cachePath()
{
    return QDir(databasePath()).filePath(u"cache"_s);
}

bool SentryController::isCrashReportingEnabled()
{
    const ReadOnlyConfdSettings settings;
    return settings.value(CrashReportEnabledSettingsKey, true).toBool();
}

bool SentryController::isAutoSendEnabled()
{
    const ReadOnlyConfdSettings settings;
    return settings.value(AutoSendSettingsKey, true).toBool();
}

void SentryController::loadPendingCrashReport()
{
    const int crashedLastRun = sentry_get_crashed_last_run();
    qCInfo(lcSentry) << "Crashed on last run:" << crashedLastRun;

    if (crashedLastRun != 1) {
        return;
    }

    const QDir cacheDir(cachePath());
    const auto files = cacheDir.entryInfoList({ u"*.envelope"_s }, QDir::Files, QDir::Time);

    for (const auto &fileInfo : files) {
        QFile file(fileInfo.absoluteFilePath());
        if (!file.open(QIODevice::ReadOnly)) {
            continue;
        }

        auto envelope = SentryEnvelope::fromData(file.readAll());
        if (envelope && envelope->isCrashReport()) {
            m_pendingCrashReport = std::move(envelope);

            const QJsonObject event = m_pendingCrashReport->event();
            m_pendingCrashBreadcrumbs =
                    new CrashReportBreadcrumbsModel(event.value("breadcrumbs"_L1).toArray(), this);
            m_pendingCrashContext = new CrashReportContextModel(event, this);

            if (isAutoSendEnabled()) {
                qCInfo(lcSentry) << "Sending crash report automatically";
                sendCrashReport();
                m_pendingCrashReport.reset();
            }

            return;
        }
    }

    qCWarning(lcSentry) << "Crash detected but no cached crash report found";
    sentry_clear_crashed_last_run();
}

QJsonObject SentryController::reviewedCrashEvent() const
{
    if (!m_pendingCrashReport) {
        return {};
    }
    QJsonObject event = m_pendingCrashReport->event();
    event.insert("breadcrumbs"_L1, m_pendingCrashBreadcrumbs->toJson());
    m_pendingCrashContext->removeExcludedFrom(event);
    return event;
}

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

    const auto dbPath = databasePath();
    if (!isCrashReportingEnabled()) {
        qCInfo(lcSentry) << "Crash reporting is disabled";
        QDir(dbPath).removeRecursively();
        return;
    }

    const uint appLogLevel = app.logLevel();
    const auto version = getVersion();

    // A consent stored by an earlier run would let sentry_init() send old reports unreviewed
    QFile::remove(QDir(dbPath).filePath(u"user-consent"_s));

    sentry_options_t *options = sentry_options_new();

    sentry_options_set_debug(options, isDebugBuild || appLogLevel >= 4);
    sentry_options_set_logger(options, sentryLogger, nullptr);
    sentry_options_set_logger_level(options, sentryLogLevel(appLogLevel));
    sentry_options_set_release(options, version.c_str());
    sentry_options_set_environment(options, isDebugBuild ? "debug" : "production");
    sentry_options_set_database_path(options, dbPath.toUtf8().constData());
    sentry_options_set_require_user_consent(options, true);
    sentry_options_set_http_retry(options, 1);
    sentry_options_set_logger_enabled_when_crashed(options, false);
    sentry_options_set_on_crash(options, onCrash, nullptr);

    const ReadOnlyConfdSettings settings;
    const QString dsn = settings.value(CrashReportDSNKey, "").toString();
    if (!dsn.isEmpty()) {
        sentry_options_set_dsn(options, qUtf8Printable(dsn));
    }

    const auto initResult = sentry_init(options);
    if (initResult != 0) {
        qCCritical(lcSentry) << "Sentry initialiation failed:" << initResult;
        return;
    }

    m_isInitialized = true;
    s_previousMessageHandler = qInstallMessageHandler(sentryMessageHandler);

    sentry_set_tag("gonnect.platform", platform);

    const auto commit = getCommitHash();
    if (!commit.empty()) {
        sentry_set_tag("gonnect.commit", commit.c_str());
    }

    loadPendingCrashReport();
}

void SentryController::closeSentry()
{
    if (!m_isInitialized) {
        return;
    }

    qInstallMessageHandler(s_previousMessageHandler);
    sentry_close();
    m_isInitialized = false;
}

void SentryController::markSessionEnding() noexcept
{
    s_sessionEnding.store(true, std::memory_order_relaxed);
}

bool SentryController::hasPendingCrashReport() const
{
    return m_pendingCrashReport.has_value();
}

qsizetype SentryController::pendingCrashModuleCount() const
{
    if (!m_pendingCrashReport) {
        return 0;
    }

    const QJsonObject debugMeta = m_pendingCrashReport->event().value("debug_meta"_L1).toObject();
    return debugMeta.value("images"_L1).toArray().size();
}

void SentryController::sendCrashReport()
{
    if (!m_pendingCrashReport) {
        return;
    }

    qCInfo(lcSentry) << "User aggreed to send the crash report";

    SentryEnvelope report = *m_pendingCrashReport;
    report.setEvent(reviewedCrashEvent());

    // Ensure no unreviewed information is in envelope
    QDir(cachePath()).removeRecursively();

    const QByteArray data = report.toData();
    sentry_user_consent_give();
    sentry_capture_envelope(sentry_envelope_deserialize(data.constData(), data.size()));
    sentry_user_consent_revoke();

    sentry_clear_crashed_last_run();
}

void SentryController::discardCrashReport()
{
    qCInfo(lcSentry) << "User declined to send the crash report";

    sentry_user_consent_revoke();
    sentry_clear_crashed_last_run();

    QDir(cachePath()).removeRecursively();
}

void SentryController::disableCrashReporting()
{
    qCInfo(lcSentry) << "User disabled crash reporting";

    discardCrashReport();
    closeSentry();

    AppSettings settings;
    settings.setValue(CrashReportEnabledSettingsKey, false);
}

void SentryController::enableAutoSend()
{
    AppSettings settings;
    settings.setValue(AutoSendSettingsKey, true);
}

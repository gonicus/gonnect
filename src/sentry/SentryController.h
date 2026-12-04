#pragma once

#include <QObject>
#include <QQmlEngine>

#include <optional>

#include "CrashReportBreadcrumbsModel.h"
#include "CrashReportContextModel.h"
#include "SentryEnvelope.h"

class Application;

class SentryController : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool hasPendingCrashReport READ hasPendingCrashReport CONSTANT FINAL)
    Q_PROPERTY(CrashReportBreadcrumbsModel *pendingCrashBreadcrumbs MEMBER m_pendingCrashBreadcrumbs
                       CONSTANT FINAL)
    Q_PROPERTY(CrashReportContextModel *pendingCrashContext MEMBER m_pendingCrashContext CONSTANT
                       FINAL)
    Q_PROPERTY(qsizetype pendingCrashModuleCount READ pendingCrashModuleCount CONSTANT FINAL)
    Q_PROPERTY(qint64 pendingCrashMinidumpSize READ pendingCrashMinidumpSize CONSTANT FINAL)

public:
    static SentryController &instance()
    {
        static SentryController controller;
        return controller;
    }

    void initSentry(const Application &app);
    void closeSentry();

    bool hasPendingCrashReport() const;
    qsizetype pendingCrashModuleCount() const;
    qint64 pendingCrashMinidumpSize() const;

    Q_INVOKABLE QJsonObject reviewedCrashEvent() const;
    Q_INVOKABLE void sendCrashReport(bool isMinidumpIncluded);
    Q_INVOKABLE void discardCrashReport();

private:
    explicit SentryController(QObject *parent = nullptr);

    static QString databasePath();
    static QString cachePath();

    void loadPendingCrashReport();

    std::optional<SentryEnvelope> m_pendingCrashReport;
    CrashReportBreadcrumbsModel *m_pendingCrashBreadcrumbs = nullptr;
    CrashReportContextModel *m_pendingCrashContext = nullptr;
};

class SentryControllerWrapper
{
    Q_GADGET
    QML_FOREIGN(SentryController)
    QML_NAMED_ELEMENT(SentryController)
    QML_SINGLETON

public:
    static SentryController *create(QQmlEngine *, QJSEngine *)
    {
        QQmlEngine::setObjectOwnership(&SentryController::instance(), QQmlEngine::CppOwnership);
        return &SentryController::instance();
    }

private:
    SentryControllerWrapper() = default;
};

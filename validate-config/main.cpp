#include <QCommandLineParser>
#include <QCoreApplication>
#include <QDir>
#include <QLoggingCategory>
#include <QTextStream>
#include <cstdio>

#include "ConfdReader.h"
#include "ConfigValidator.h"

namespace {

void printToStderr(QtMsgType type, const QMessageLogContext &, const QString &message)
{
    if (type == QtDebugMsg || type == QtInfoMsg) {
        return;
    }
    std::fprintf(stderr, "%s\n", qPrintable(message));
}

// Scope groups in the order of their first appearance
QStringList scopeGroups(const QStringList &files)
{
    QStringList groups;
    for (const QString &file : files) {
        const QString group = ConfdReader::scopeGroup(file);
        if (!group.isEmpty() && !groups.contains(group)) {
            groups.append(group);
        }
    }
    return groups;
}

} // namespace

int main(int argc, char *argv[])
{
    qInstallMessageHandler(printToStderr);

    QCoreApplication app(argc, argv);
    QCoreApplication::setApplicationName("gonnect-validate-config");

    QCommandLineParser parser;
    parser.setApplicationDescription(
            "Validates GOnnect configuration directories against the configuration schema.\n"
            "All directories are merged in the given order like GOnnect does on startup, "
            "including placeholder replacement. The configuration is validated once without any "
            "scope group and once for every scope group found in the files.");
    parser.addHelpOption();
    parser.addPositionalArgument("directories", "Configuration directories to validate.",
                                 "<directory>...");
    parser.process(app);

    const QStringList dirs = parser.positionalArguments();
    if (dirs.isEmpty()) {
        parser.showHelp(2);
    }

    QTextStream out(stdout);
    QTextStream err(stderr);

    for (const QString &dir : dirs) {
        if (!QDir(dir).exists()) {
            err << "Directory does not exist: " << dir << Qt::endl;
            return 2;
        }
    }

    const QStringList files = ConfdReader::configFiles(dirs);
    if (files.isEmpty()) {
        err << "No configuration files (<number>-<name>.conf) found" << Qt::endl;
        return 2;
    }

    for (const QString &file : files) {
        out << "Reading " << file << Qt::endl;
    }

    // The errors are printed below without duplicates instead of being logged per scope
    QLoggingCategory::setFilterRules(QStringLiteral("gonnect.app.config.critical=false"));

    QList<ValidationError> reportedErrors;
    const auto validate = [&](const QString &description, const QStringList &groups) {
        out << "Validating " << description << Qt::endl;

        QMap<QString, QString> sourceMap;
        const QVariantMap entries = ConfdReader::mergeFiles(files, groups, sourceMap);
        const auto errors = ConfigValidator::instance().validateConfig(entries, sourceMap);

        for (const ValidationError &error : errors) {
            if (!reportedErrors.contains(error)) {
                reportedErrors.append(error);
                err << error.toString() << Qt::endl;
            }
        }
    };

    validate(QStringLiteral("configuration without scope group"), {});
    for (const QString &group : scopeGroups(files)) {
        validate(QStringLiteral("configuration for scope group '%1'").arg(group), { group });
    }

    if (!reportedErrors.isEmpty()) {
        err << reportedErrors.size() << " validation error(s) found" << Qt::endl;
        return 1;
    }

    out << "Configuration is valid" << Qt::endl;
    return 0;
}

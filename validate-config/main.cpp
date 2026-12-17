#include <QCommandLineParser>
#include <QCoreApplication>
#include <QDir>
#include <QTextStream>
#include <cstdio>

#include "ConfigValidator.h"
#include "ReadOnlyConfdSettings.h"

namespace {

// The validator reports its findings via logging, which shall always end up on stderr
void printToStderr(QtMsgType type, const QMessageLogContext &, const QString &message)
{
    if (type == QtDebugMsg || type == QtInfoMsg) {
        return;
    }
    std::fprintf(stderr, "%s\n", qPrintable(message));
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
            "including placeholder replacement and the scope/group handling for the current "
            "user.");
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

    const QStringList files = ReadOnlyConfdSettings::configFiles(dirs);
    if (files.isEmpty()) {
        err << "No configuration files (<number>-<name>.conf) found" << Qt::endl;
        return 2;
    }

    for (const QString &file : files) {
        out << "Reading " << file << Qt::endl;
    }

    const QList<ValidationError> errors = ReadOnlyConfdSettings::validateFiles(files);
    if (!errors.isEmpty()) {
        err << errors.size() << " validation error(s) found" << Qt::endl;
        return 1;
    }

    out << "Configuration is valid" << Qt::endl;
    return 0;
}

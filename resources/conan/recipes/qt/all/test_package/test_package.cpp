#include <QCoreApplication>
#include <QLibraryInfo>
#include <QTextStream>

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    QTextStream(stdout) << "Qt " << qVersion() << " from "
                        << QLibraryInfo::path(QLibraryInfo::PrefixPath) << Qt::endl;
    return 0;
}

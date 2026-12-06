#include "shell_actions.h"

#include <QDesktopServices>
#include <QProcess>

ShellActions ShellActions::system() {
    ShellActions actions;
    actions.startDetached = [](const QString &program, const QStringList &arguments) {
        QProcess process;
        process.setProgram(program);
#ifdef Q_OS_WIN
        process.setNativeArguments(arguments.join(u' '));
#else
        process.setArguments(arguments);
#endif
        return process.startDetached();
    };
    actions.openUrl = [](const QUrl &url) { return QDesktopServices::openUrl(url); };
    return actions;
}

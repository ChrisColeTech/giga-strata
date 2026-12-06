#include "launch/hidden_process.h"

#include <QProcess>

#ifdef Q_OS_WIN
#include <windows.h>
#endif

void HiddenProcess::configure(QProcess &process) {
#ifdef Q_OS_WIN
    process.setCreateProcessArgumentsModifier([](QProcess::CreateProcessArguments *arguments) {
        arguments->flags |= CREATE_NO_WINDOW;
    });
#else
    // No console window to suppress off Windows (mac plan section 4/8.4).
    Q_UNUSED(process);
#endif
}

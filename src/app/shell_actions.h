#pragma once

#include <QString>
#include <QStringList>
#include <QUrl>

#include <functional>

// The two things the app hands to the OS: start a detached program (explorer /select on Windows,
// `open -R` on macOS) and open a file with its default program. Injected so controller tests
// record the calls instead of opening windows.
struct ShellActions {
    // On Windows the arguments are joined into one raw command line (list2cmdline is bypassed so
    // a pre-quoted /select,"path" survives); on POSIX they are passed as argv.
    std::function<bool(const QString &program, const QStringList &arguments)> startDetached;
    std::function<bool(const QUrl &url)> openUrl;

    static ShellActions system();
};

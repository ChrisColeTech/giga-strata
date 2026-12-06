#pragma once

#include <QString>

// Every on-disk location the engine uses, derived once from the project root at startup and
// read-only afterwards (R24). Layout matches llama_launcher.py so existing data keeps working.
class Paths {
public:
    explicit Paths(const QString &projectRoot);

    // Walks up from startDirectory to the first folder holding src/main.cpp (a checkout);
    // falls back to startDirectory when none is found.
    static QString findProjectRoot(const QString &startDirectory);

    // A data-root layout for a shipped .app, whose bundle is read-only and has no project root
    // (mac plan section 6). dataRoot holds settings/models/usage; logRoot (default dataRoot/logs)
    // is where serve run logs go.
    static Paths forDataRoot(const QString &dataRoot, const QString &logRoot = QString());

    const QString &projectRoot() const { return m_projectRoot; }
    QString settingsFile() const;
    QString usageDirectory() const;
    QString hotDirectory() const;
    QString modelsDirectory() const;
    QString thirdPartyDirectory() const;
    // Serve run logs (RunLogFile), beside the build scripts' logs in a checkout.
    QString runLogDirectory() const;

private:
    QString m_projectRoot;
    QString m_logRoot;
};

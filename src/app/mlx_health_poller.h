#pragma once

#include <QElapsedTimer>
#include <QNetworkAccessManager>
#include <QObject>
#include <QPointer>
#include <QTimer>
#include <QUrl>

class QNetworkReply;

// Readiness of an MLX run (docs/08 section 4): mlx-vlm answers /health while it loads in the
// background, so the app polls it every 500 ms until model_ready. Load progress comes from
// model_load_progress; a preload failure or 10 minutes without readiness ends the run. Refused
// connections while Python starts are expected and ignored.
class MlxHealthPoller : public QObject {
    Q_OBJECT

public:
    static constexpr int INTERVAL_MS = 500;
    static constexpr int TIMEOUT_MS = 10 * 60 * 1000;

    explicit MlxHealthPoller(QObject *parent = nullptr);

    void start(const QUrl &healthUrl, int timeoutMs = TIMEOUT_MS);
    void stop();
    bool isPolling() const { return m_timer.isActive(); }

signals:
    void progressed(int percent);  // -1 while the engine starts, then 0..99
    void ready();
    void failed(const QString &reason);  // one sentence: a failed preload, or no readiness in time

private:
    void poll();
    void onReply(QNetworkReply *reply);
    void finish();

    QNetworkAccessManager m_network;
    QTimer m_timer;
    QElapsedTimer m_clock;
    QUrl m_url;
    int m_timeoutMs = TIMEOUT_MS;
    int m_lastPercent = -2;
    QPointer<QNetworkReply> m_pending;
};

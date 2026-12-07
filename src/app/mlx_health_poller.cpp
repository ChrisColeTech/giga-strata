#include "mlx_health_poller.h"

#include "mlx/mlx_health.h"

#include <QCoreApplication>
#include <QNetworkProxy>
#include <QNetworkReply>
#include <QNetworkRequest>

MlxHealthPoller::MlxHealthPoller(QObject *parent) : QObject(parent) {
    // The engine is on this Mac; a system proxy must not see the polls.
    m_network.setProxy(QNetworkProxy::NoProxy);
    m_timer.setInterval(INTERVAL_MS);
    connect(&m_timer, &QTimer::timeout, this, &MlxHealthPoller::poll);
}

void MlxHealthPoller::start(const QUrl &healthUrl, int timeoutMs) {
    stop();
    m_url = healthUrl;
    m_timeoutMs = timeoutMs;
    m_lastPercent = -2;
    m_clock.start();
    m_timer.start();
}

void MlxHealthPoller::stop() {
    m_timer.stop();
    if (m_pending) {
        m_pending->disconnect(this);
        m_pending->abort();
        m_pending->deleteLater();
    }
}

void MlxHealthPoller::poll() {
    if (m_clock.elapsed() > m_timeoutMs) {
        finish();
        emit failed(
            QCoreApplication::translate("MlxHealthPoller", "The MLX engine was not ready after %1 minutes.")
                .arg(m_timeoutMs / 60000.0, 0, 'g', 3));
        return;
    }
    if (m_pending) {
        return;  // a slow answer is still on its way
    }
    QNetworkRequest request(m_url);
    request.setTransferTimeout(INTERVAL_MS * 4);
    m_pending = m_network.get(request);
    connect(m_pending, &QNetworkReply::finished, this, [this, reply = m_pending.data()] { onReply(reply); });
}

void MlxHealthPoller::onReply(QNetworkReply *reply) {
    reply->deleteLater();
    if (m_pending == reply) {
        m_pending = nullptr;
    }
    if (!m_timer.isActive() || reply->error() != QNetworkReply::NoError) {
        return;  // stopped meanwhile, or the engine is not listening yet
    }
    const auto health = MlxHealth::parse(reply->readAll());
    if (!health) {
        return;
    }
    if (!health->failure.isEmpty()) {
        finish();
        emit failed(
            QCoreApplication::translate("MlxHealthPoller", "The MLX engine could not load the model: %1")
                .arg(health->failure));
        return;
    }
    if (health->isReady) {
        finish();
        emit ready();
        return;
    }
    if (health->progressPercent() != m_lastPercent) {
        m_lastPercent = health->progressPercent();
        emit progressed(m_lastPercent);
    }
}

void MlxHealthPoller::finish() {
    m_timer.stop();
}

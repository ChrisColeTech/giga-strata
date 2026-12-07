#include <QByteArray>
#include <QCoreApplication>
#include <QFile>
#include <QStringList>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTimer>

#include <cstdio>

// Stands in for `python3 -I -u giga_mlx_serve.py --model <folder> --port N ...` in LaunchController
// tests (docs/08 section 8), so no test needs MLX or a model. It records its argv to
// GIGA_STRATA_FAKE_ARGS (if set), prints mlx-vlm's startup lines, and answers GET /health on
// --port: loading for GIGA_STRATA_FAKE_MLX_POLLS polls (default 2, counting layers), then ready
// (printing a Prefill and a Decode completed line), or with GIGA_STRATA_FAKE_MLX_MODE=fail a
// failed preload. It runs until it is terminated.
namespace {

void print(const char *line) {
    std::fputs(line, stderr);
    std::fputc('\n', stderr);
    std::fflush(stderr);
}

void recordArguments(const QStringList &arguments) {
    QFile out(QString::fromLocal8Bit(qgetenv("GIGA_STRATA_FAKE_ARGS")));
    if (!out.fileName().isEmpty() && out.open(QIODevice::WriteOnly)) {
        out.write(arguments.join(u' ').toUtf8());
    }
}

QByteArray healthBody(int poll, int loadingPolls, bool isFailing) {
    if (isFailing) {
        return R"({"model_ready":false,"preload_failures":{"text_generation":{"error":"Failed to load model: )"
               R"(Model type nosuch not supported."}},"model_load_progress":{"stage":"failed"}})";
    }
    if (poll < loadingPolls) {
        return QByteArray(R"({"model_ready":false,"preload_failures":{},"model_load_progress":)") +
               R"({"stage":"evaluating_layers","completed_layers":)" + QByteArray::number(poll + 1) +
               R"(,"total_layers":)" + QByteArray::number(loadingPolls + 1) + "}}";
    }
    return R"({"model_ready":true,"preload_failures":{},"model_load_progress":{"stage":"ready"}})";
}

}  // namespace

int main(int argc, char *argv[]) {
    QCoreApplication application(argc, argv);
    const QStringList arguments = QCoreApplication::arguments();
    recordArguments(arguments);
    const int portAt = int(arguments.indexOf(QStringLiteral("--port")));
    const quint16 port = portAt > 0 ? quint16(arguments.value(portAt + 1).toUInt()) : 0;
    const bool isFailing = qgetenv("GIGA_STRATA_FAKE_MLX_MODE") == "fail";
    const QByteArray polls = qgetenv("GIGA_STRATA_FAKE_MLX_POLLS");
    const int loadingPolls = polls.isEmpty() ? 2 : polls.toInt();
    print("INFO:     Started server process [1]");
    print("2026-12-07 04:06:33,089 - INFO - Pre-loading language model: /models/fake");
    QTcpServer server;
    if (!server.listen(QHostAddress::LocalHost, port)) {
        print("ERROR:    [Errno 48] error while attempting to bind on address: address already in use");
        return 1;
    }
    print(QByteArray("INFO:     Uvicorn running on http://127.0.0.1:" + QByteArray::number(port)).constData());
    int poll = 0;
    QObject::connect(&server, &QTcpServer::newConnection, &server, [&] {
        QTcpSocket *socket = server.nextPendingConnection();
        QObject::connect(socket, &QTcpSocket::readyRead, socket, [&, socket] {
            socket->readAll();
            const QByteArray body = healthBody(poll++, loadingPolls, isFailing);
            if (!isFailing && poll == loadingPolls + 1) {
                print("2026-12-07 04:06:33,583 - INFO - Language model ready.");
                print("2026-12-07 04:07:03,202 - INFO - Prefill completed: request=1 prompt_tokens=36 "
                      "cached_tokens=0 "
                      "elapsed=0.786s rate=45.8 tok/s");
                print("2026-12-07 04:07:03,309 - INFO - Decode completed: request=1 generated_tokens=4 "
                      "elapsed=0.062s rate=48.4 tok/s finish_reason=stop");
            }
            socket->write(
                "HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nConnection: close\r\nContent-Length: " +
                QByteArray::number(body.size()) + "\r\n\r\n" + body);
            socket->disconnectFromHost();
        });
        QObject::connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
    });
    return QCoreApplication::exec();
}

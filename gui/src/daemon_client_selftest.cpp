#include "daemon_client.h"

#include <QCoreApplication>
#include <QEventLoop>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalServer>
#include <QLocalSocket>
#include <QTemporaryDir>
#include <QTimer>
#include <cassert>
#include <iostream>

using face_unlock_gui::DaemonClient;

QString exchange(const std::function<void(QLocalSocket*)>& respond,
                 int timeout, int& ticks, const QString& operation = "ping") {
  QTemporaryDir directory;
  assert(directory.isValid());
  const auto path = directory.path() + "/daemon.sock";
  QLocalServer server;
  assert(server.listen(path));
  QObject::connect(&server, &QLocalServer::newConnection, &server, [&]() {
    auto* socket = server.nextPendingConnection();
    QObject::connect(socket, &QLocalSocket::readyRead, socket, [=]() {
      if (socket->readAll().contains('\n')) respond(socket);
    });
  });
  QEventLoop loop;
  QTimer heartbeat;
  heartbeat.setInterval(5);
  QObject::connect(&heartbeat, &QTimer::timeout, &loop, [&]() { ++ticks; });
  heartbeat.start();
  QTimer::singleShot(2000, &loop, &QEventLoop::quit);
  DaemonClient client(nullptr, path, timeout);
  QString result;
  assert(client.request(operation, [&](const QString& response) {
    result = response;
    loop.quit();
  }));
  assert(!client.request(operation, [](const QString&) { assert(false); }));
  loop.exec();
  assert(!result.isEmpty());
  return QJsonDocument::fromJson(result.toUtf8()).object().value("reason").toString();
}

int main(int argc, char** argv) {
  QCoreApplication app(argc, argv);
  int ticks = 0;
  assert(exchange([](QLocalSocket* socket) {
    socket->write("{\"op\":\"ping\",");
    QTimer::singleShot(80, socket, [socket]() {
      socket->write("\"status\":\"ok\",\"reason\":\"pong\"}\n");
    });
  }, 500, ticks) == "pong");
  assert(ticks >= 3); // The UI event loop keeps running during a delayed reply.
  assert(exchange([](QLocalSocket*) {}, 60, ticks) == "daemon_response_timeout");
  assert(exchange([](QLocalSocket* socket) {
    socket->write("{\"op\":\"auth\",\"status\":\"ok\"}\n");
  }, 500, ticks) == "invalid_daemon_response");
  assert(exchange([](QLocalSocket* socket) {
    socket->write(QByteArray(65537, 'x'));
  }, 500, ticks) == "daemon_response_too_large");
  assert(exchange([](QLocalSocket* socket) {
    socket->write(QJsonDocument(QJsonObject{{"op", "enrollment_capture_preview"}, {"reason", "preview"},
      {"preview_rgb_base64", QString(76800, 'A')}}).toJson(QJsonDocument::Compact) + '\n');
  }, 500, ticks, "enrollment_capture_preview") == "preview");
  assert(exchange([](QLocalSocket* socket) {
    socket->write(QByteArray(131073, 'x'));
  }, 500, ticks, "enrollment_capture_preview") == "daemon_response_too_large");
  assert(exchange([](QLocalSocket* socket) {
    socket->write("{\"op\":\"ping\"");
    socket->disconnectFromServer();
  }, 500, ticks) != "pong");
  std::cout << "gui_async_client_status: ok\n";
}

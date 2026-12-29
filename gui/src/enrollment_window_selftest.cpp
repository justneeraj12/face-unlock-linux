#include "enrollment_window.h"
#include "scanner_widget.h"
#include <QApplication>
#include <QCheckBox>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QImage>
#include <QPixmap>
#include <QLocalServer>
#include <QLocalSocket>
#include <QProgressBar>
#include <QPushButton>
#include <QTemporaryDir>
#include <QTimer>
#include <cassert>
#include <functional>
#include <iostream>

namespace {
void waitUntil(const std::function<bool()>& condition, int timeout = 3000) {
  QElapsedTimer elapsed;
  elapsed.start();
  while (!condition() && elapsed.elapsed() < timeout) {
    QEventLoop loop;
    QTimer::singleShot(5, &loop, &QEventLoop::quit);
    loop.exec();
  }
  assert(condition());
}
void drain(int milliseconds) {
  QEventLoop loop;
  QTimer::singleShot(milliseconds, &loop, &QEventLoop::quit);
  loop.exec();
}
QByteArray response(const QString& op, const QString& state, const QString& reason = "started", bool ok = true) {
  QJsonObject object{{"op", op}, {"status", ok ? "ok" : "fail"},
    {"enrollment_state", state}, {"reason", reason}, {"progress_percent", 40},
    {"camera_released", state == "ready" || state == "committed" || state == "cancelled"},
    {"validation_progress_percent", 20}, {"missing_poses", QJsonArray{"up", "down"}}};
  if (op == "enrollment_capture_preview" && (state == "collecting" || state == "validating")) {
    QByteArray pixels(160 * 120 * 3, '\0');
    for (int y = 0; y < 120; ++y) for (int x = 0; x < 160; ++x) {
      const int offset = (y * 160 + x) * 3;
      pixels[offset] = static_cast<char>(50 + x);
      pixels[offset + 1] = static_cast<char>(60 + y);
      pixels[offset + 2] = static_cast<char>(90);
    }
    object.insert("preview_format", "rgb888");
    object.insert("preview_width", 160);
    object.insert("preview_height", 120);
    object.insert("preview_rgb_base64", QString::fromLatin1(pixels.toBase64()));
  }
  return QJsonDocument(object).toJson(QJsonDocument::Compact) + '\n';
}
struct Server {
  QTemporaryDir directory;
  QLocalServer server;
  QStringList operations;
  std::function<void(QLocalSocket*, const QString&)> reply;
  QString path() const { return directory.path() + "/face.sock"; }
  Server() {
    assert(directory.isValid() && server.listen(path()));
    QObject::connect(&server, &QLocalServer::newConnection, &server, [this]() {
      auto* socket = server.nextPendingConnection();
      QObject::connect(socket, &QLocalSocket::disconnected, socket, &QObject::deleteLater);
      QObject::connect(socket, &QLocalSocket::readyRead, socket, [this, socket]() {
        if (!socket->canReadLine()) return;
        const auto op = QJsonDocument::fromJson(socket->readLine()).object().value("op").toString();
        operations.append(op);
        reply(socket, op);
      });
    });
  }
};
struct Ui {
  face_unlock_gui::EnrollmentWindow window;
  QPushButton* primary;
  QPushButton* secondary;
  QCheckBox* consent;
  QLabel* title;
  QLabel* feedback;
  QLabel* preview;
  QProgressBar* progress;
  explicit Ui(const QString& socket) : window(socket) {
    window.show();
    primary = window.findChild<QPushButton*>("primary");
    secondary = window.findChild<QPushButton*>("secondary");
    consent = window.findChild<QCheckBox*>("consent");
    title = window.findChild<QLabel*>("title");
    feedback = window.findChild<QLabel*>("feedback");
    preview = window.findChild<QLabel*>("preview");
    progress = window.findChild<QProgressBar*>("progress");
    assert(primary && secondary && consent && title && feedback && progress && preview);
    // No animated scanner is instantiated by the normal application.
    for (auto* child : window.findChildren<QWidget*>())
      assert(dynamic_cast<face_unlock_gui::ScannerWidget*>(child) == nullptr);
  }
  void start() {
    primary->click();
    assert(!primary->isEnabled());
    consent->setChecked(true);
    assert(primary->isEnabled());
    primary->click();
  }
};
}  // namespace

int main(int argc, char** argv) {
  QApplication app(argc, argv);
  app.setQuitOnLastWindowClosed(false);
  const auto previewObject = QJsonDocument::fromJson(response("enrollment_capture_preview", "collecting")).object();
  const auto image = face_unlock_gui::decodeEnrollmentPreview(previewObject);
  assert(image.width() == 160 && image.height() == 120 && image.pixelColor(0, 0) == QColor(50, 60, 90));
  for (const auto& change : {QPair<QString, QJsonValue>{"preview_width", 161},
       {"preview_width", -1}, {"preview_height", 12.5}, {"preview_height", 1000000},
       {"preview_format", "png"}, {"preview_rgb_base64", "invalid"},
       {"camera_released", true}, {"op", "auth"}, {"enrollment_state", "ready"}}) {
    auto invalid = previewObject;
    invalid.insert(change.first, change.second);
    assert(face_unlock_gui::decodeEnrollmentPreview(invalid).isNull());
  }
  const QString screenshotDirectory = argc == 2 ? QString::fromLocal8Bit(argv[1]) : QString();
  auto screenshot = [&](Ui& ui, const QString& name) {
    if (screenshotDirectory.isEmpty()) return;
    assert(QDir().mkpath(screenshotDirectory));
    app.processEvents();
    assert(ui.window.grab().save(screenshotDirectory + '/' + name + ".png"));
  };
  {
    Server server;
    QString state = "collecting";
    bool saveFails = true;
    server.reply = [&](QLocalSocket* socket, const QString& op) {
      if (op == "enrollment_start" || op == "enrollment_capture_preview") socket->write(response(op, state,
        op == "enrollment_start" ? "started" : "sample_accepted"));
      else if (op == "enrollment_commit") socket->write(saveFails ? response(op, "ready", "storage_failed", false) : response(op, "committed", "committed"));
      else { assert(false); }
    };
    Ui ui(server.path());
    drain(30);
    assert(server.operations.isEmpty()); // Opening the window never starts a camera or auth.
    assert(!ui.preview->isVisible() && ui.preview->pixmap().isNull());
    screenshot(ui, "welcome");
    ui.primary->click();
    assert(!ui.primary->isEnabled());
    screenshot(ui, "prepare");
    ui.window.resize(420, 480);
    screenshot(ui, "prepare-small");
    ui.window.resize(620, 660);
    ui.consent->setChecked(true);
    ui.primary->click();
    waitUntil([&]() { return ui.title->text().contains("chin"); });
    waitUntil([&]() { return !ui.preview->pixmap().isNull(); });
    assert(!ui.primary->isVisible() && ui.progress->value() == 30);
    screenshot(ui, "scan");
    state = "validating";
    waitUntil([&]() { return ui.progress->value() == 80; });
    screenshot(ui, "check");
    state = "ready";
    waitUntil([&]() { return ui.primary->text() == "Save face profile"; });
    assert(!ui.preview->isVisible() && ui.preview->pixmap().isNull());
    const int requests = server.operations.size();
    drain(350);
    assert(server.operations.size() == requests); // No polling after camera closes.
    screenshot(ui, "save");
    ui.primary->click();
    waitUntil([&]() { return ui.feedback->text().startsWith("Couldn’t save"); });
    assert(ui.primary->isEnabled());
    saveFails = false;
    ui.primary->click();
    waitUntil([&]() { return ui.primary->text() == "Done"; });
    screenshot(ui, "done");
    ui.primary->click();
    assert(!ui.window.isVisible());
    assert(!server.operations.contains("auth"));
  }
  {
    Server server;
    server.reply = [](QLocalSocket* socket, const QString& op) {
      if (op == "enrollment_start") QTimer::singleShot(80, socket, [socket, op]() { socket->write(response(op, "collecting")); });
      else { assert(op == "enrollment_cancel"); socket->write(response(op, "cancelled", "cancelled")); }
    };
    Ui ui(server.path());
    ui.start();
    ui.secondary->click(); // Cancel while camera-start response is still pending.
    waitUntil([&]() { return ui.primary->isVisible() && ui.primary->text() == "Start face scan"; });
    assert(!ui.consent->isChecked());
    drain(400);
    assert(server.operations == QStringList({"enrollment_start", "enrollment_cancel"}));
    ui.window.close();
  }
  {
    Server server;
    server.reply = [](QLocalSocket* socket, const QString& op) {
      socket->write(response(op, op == "enrollment_cancel" ? "cancelled" : "collecting"));
    };
    Ui ui(server.path());
    ui.start();
    ui.window.close(); // Close must wait for cancellation without blocking the event loop.
    waitUntil([&]() { return !ui.window.isVisible(); });
    assert(server.operations == QStringList({"enrollment_start", "enrollment_cancel"}));
  }
  {
    Server server;
    server.reply = [](QLocalSocket* socket, const QString& op) {
      if (op == "enrollment_start") socket->write(response(op, "collecting"));
      else if (op == "enrollment_cancel") socket->write(response(op, "cancelled", "cancelled"));
      else socket->write("{\"op\":\"auth\",\"status\":\"ok\"}\n");
    };
    Ui ui(server.path());
    ui.start();
    waitUntil([&]() { return ui.primary->text() == "Try again"; });
    assert(server.operations.contains("enrollment_cancel"));
    screenshot(ui, "error");
    ui.window.close();
  }
  {
    Server server;
    bool release = false;
    server.reply = [&](QLocalSocket* socket, const QString& op) {
      if (op == "enrollment_start") socket->write(response(op, "collecting"));
      else if (op == "enrollment_cancel") {
        auto json = QJsonDocument::fromJson(response(op, "cancelled", "cancelled", release)).object();
        json.insert("camera_released", release);
        socket->write(QJsonDocument(json).toJson(QJsonDocument::Compact) + '\n');
      } else socket->write(response(op, "collecting"));
    };
    Ui ui(server.path());
    ui.start();
    ui.secondary->click();
    waitUntil([&]() { return ui.secondary->text() == "Retry camera stop"; });
    assert(!ui.primary->isEnabled());
    release = true;
    ui.secondary->click();
    waitUntil([&]() { return ui.primary->text() == "Start face scan" && ui.primary->isVisible(); });
    assert(!ui.consent->isChecked());
    ui.window.close();
  }
  {
    Server server;
    server.reply = [](QLocalSocket* socket, const QString& op) {
      assert(op == "enrollment_start");
      socket->write(response(op, "collecting", "enrollment_already_active", false));
    };
    Ui ui(server.path());
    ui.start();
    waitUntil([&]() { return ui.primary->text() == "Try again"; });
    drain(350);
    ui.window.close();
    assert(server.operations == QStringList{"enrollment_start"});
  }
  std::cout << "gui_guided_setup_status: ok\n";
}

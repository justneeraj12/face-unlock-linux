#include "daemon_client.h"

#include <QByteArray>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QJsonValue>
#include <QLocalSocket>
#include <QTimer>

#include <iostream>
#include <unistd.h>

namespace face_unlock_gui {

DaemonClient::DaemonClient(QObject* parent, QString socketPath, int timeoutMs)
    : QObject(parent),
      socketPath_(socketPath.isEmpty() ? runtimeSocketPath() : socketPath),
      timeoutMs_(timeoutMs) {}

bool DaemonClient::request(const QString& operation, Callback callback) {
  // Timer-driven sampling must never accumulate stale work behind a slow camera.
  if (active_.operation == operation) return false;
  for (const auto& pending : pending_) {
    if (pending.operation == operation) return false;
  }
  if (pending_.size() >= 8 && operation != QStringLiteral("enrollment_cancel")) return false;
  Request request{operation, std::move(callback)};
  if (operation == QStringLiteral("enrollment_cancel")) {
    QQueue<Request> retained;
    while (!pending_.isEmpty()) {
      auto pending = pending_.dequeue();
      if (!pending.operation.startsWith(QStringLiteral("enrollment_")))
        retained.enqueue(std::move(pending));
    }
    pending_ = std::move(retained);
    pending_.prepend(std::move(request));
  } else pending_.enqueue(std::move(request));
  if (!socket_) startNext();
  return true;
}

void DaemonClient::startNext() {
  if (socket_ || pending_.isEmpty()) return;
  active_ = pending_.dequeue();
  response_.clear();
  socket_ = new QLocalSocket(this);
  socket_->setReadBufferSize(active_.operation == QStringLiteral("enrollment_capture_preview") ? 131073 : 65537);
  deadline_ = new QTimer(socket_);
  deadline_->setSingleShot(true);
  connect(deadline_, &QTimer::timeout, this, [this]() {
    fail(QStringLiteral("daemon_response_timeout"));
  });
  connect(socket_, &QLocalSocket::connected, this, [this]() {
    // Keep op first for the daemon's wire protocol.
    const QByteArray op = QJsonDocument(QJsonArray{active_.operation})
      .toJson(QJsonDocument::Compact);
    const QByteArray request = "{\"op\":" + op.mid(1, op.size() - 2) +
      ",\"client\":\"qt_gui\"}\n";
    if (socket_->write(request) != request.size())
      fail(QStringLiteral("daemon_write_failed"));
  });
  connect(socket_, &QLocalSocket::readyRead, this, &DaemonClient::readResponse);
  connect(socket_, &QLocalSocket::errorOccurred, this,
    [this](QLocalSocket::LocalSocketError) {
      readResponse();
      if (socket_) fail(QStringLiteral("daemon_socket_unavailable"));
    });
  connect(socket_, &QLocalSocket::disconnected, this, [this]() {
    readResponse();
    if (socket_) fail(QStringLiteral("daemon_response_incomplete"));
  });
  deadline_->start(timeoutMs_);
  socket_->connectToServer(socketPath_);
}

void DaemonClient::readResponse() {
  if (!socket_) return;
  response_ += socket_->readAll();
  const auto limit = active_.operation == QStringLiteral("enrollment_capture_preview") ? 131072 : 65536;
  if (response_.size() > limit) {
    fail(QStringLiteral("daemon_response_too_large"));
    return;
  }
  const auto newline = response_.indexOf('\n');
  if (newline < 0) return;
  QJsonParseError error;
  const auto document = QJsonDocument::fromJson(response_.left(newline), &error);
  if (error.error != QJsonParseError::NoError || !document.isObject() ||
      document.object().value(QStringLiteral("op")).toString() != active_.operation) {
    fail(QStringLiteral("invalid_daemon_response"));
    return;
  }
  finish(QString::fromUtf8(response_.left(newline)));
}

void DaemonClient::fail(const QString& reason) {
  finish(QString::fromUtf8(QJsonDocument(QJsonObject{
    {QStringLiteral("status"), QStringLiteral("fail")},
    {QStringLiteral("op"), active_.operation},
    {QStringLiteral("reason"), reason},
  }).toJson(QJsonDocument::Compact)));
}

void DaemonClient::finish(const QString& response) {
  if (!socket_) return;
  deadline_->stop();
  socket_->disconnect(this);
  socket_->abort();
  socket_->deleteLater();
  socket_ = nullptr;
  deadline_ = nullptr;
  auto callback = std::move(active_.callback);
  active_ = {};
  // Finish on a later event turn so callbacks can enqueue work without reentry.
  QTimer::singleShot(0, this, [this, callback = std::move(callback), response]() {
    if (callback) callback(response);
    startNext();
  });
}

QString runtimeSocketPath() {
  const QByteArray runtime = qgetenv("XDG_RUNTIME_DIR");
  if (!runtime.isEmpty()) {
    return QString::fromLocal8Bit(runtime) +
      QStringLiteral("/face-unlock.sock");
  }
  return QStringLiteral("/run/user/") +
    QString::number(getuid()) +
    QStringLiteral("/face-unlock.sock");
}

QString queryDaemonOperation(const QString& operation) {
  QLocalSocket socket;
  const QString path = runtimeSocketPath();
  socket.connectToServer(path);
  if (!socket.waitForConnected(700)) {
    return QStringLiteral(
      "{\"status\":\"fail\",\"reason\":\"daemon_socket_unavailable\","
      "\"socket\":\"%1\"}"
    ).arg(path);
  }

  const QByteArray request = QByteArray("{\"op\":\"") +
    operation.toUtf8() + QByteArray("\",\"client\":\"qt_gui\"}\n");
  socket.write(request);
  if (!socket.waitForBytesWritten(700)) {
    return QStringLiteral(
      "{\"status\":\"fail\",\"reason\":\"daemon_write_timeout\"}"
    );
  }
  if (!socket.waitForReadyRead(1500)) {
    return QStringLiteral(
      "{\"status\":\"fail\",\"reason\":\"daemon_response_timeout\"}"
    );
  }

  QByteArray response = socket.readAll();
  while (socket.waitForReadyRead(20)) {
    response += socket.readAll();
  }
  socket.disconnectFromServer();
  return QString::fromUtf8(response).trimmed();
}

bool parseObject(
  const QString& response,
  QJsonObject& object,
  QString& parseError
) {
  QJsonParseError error {};
  const QJsonDocument document =
    QJsonDocument::fromJson(response.toUtf8(), &error);
  if (error.error != QJsonParseError::NoError || !document.isObject()) {
    parseError = error.errorString();
    return false;
  }
  object = document.object();
  return true;
}

QString jsonStringValue(const QJsonObject& object, const QString& key) {
  const QJsonValue value = object.value(key);
  if (value.isString()) return value.toString();
  if (value.isDouble()) return QString::number(value.toDouble());
  if (value.isBool()) {
    return value.toBool() ? QStringLiteral("true") : QStringLiteral("false");
  }
  return QStringLiteral("unknown");
}

QString detectorStatusSummary(const QString& response) {
  QJsonObject object;
  QString error;
  if (!parseObject(response, object, error)) {
    return QStringLiteral("Daemon available: no\nParse error: %1\n").arg(error);
  }

  const QString status = jsonStringValue(object, QStringLiteral("status"));
  const QString operation = jsonStringValue(object, QStringLiteral("op"));
  const bool available = status == QStringLiteral("ok") &&
    operation == QStringLiteral("detector_status");

  QString summary;
  summary += QStringLiteral("Daemon available: %1\n")
    .arg(available ? "yes" : "no");
  summary += QStringLiteral("Status: %1\n").arg(status);
  summary += QStringLiteral("Reason: %1\n")
    .arg(jsonStringValue(object, QStringLiteral("reason")));
  summary += QStringLiteral("Detector: %1\n")
    .arg(jsonStringValue(object, QStringLiteral("detector")));
  summary += QStringLiteral("Faces detected: %1\n")
    .arg(jsonStringValue(object, QStringLiteral("faces_detected")));
  summary += QStringLiteral("Detector ms: %1\n")
    .arg(jsonStringValue(object, QStringLiteral("detector_ms")));
  return summary;
}

QString templateStatusSummary(const QString& response) {
  QJsonObject object;
  QString error;
  if (!parseObject(response, object, error)) {
    return QStringLiteral("Daemon available: no\nParse error: %1\n").arg(error);
  }

  const QString status = jsonStringValue(object, QStringLiteral("status"));
  const QString operation = jsonStringValue(object, QStringLiteral("op"));
  const bool available = status == QStringLiteral("ok") &&
    operation == QStringLiteral("template_status");

  QString summary;
  summary += QStringLiteral("Daemon available: %1\n")
    .arg(available ? "yes" : "no");
  summary += QStringLiteral("Status: %1\n").arg(status);
  summary += QStringLiteral("Reason: %1\n")
    .arg(jsonStringValue(object, QStringLiteral("reason")));
  summary += QStringLiteral("Template: %1\n")
    .arg(jsonStringValue(object, QStringLiteral("template")));
  summary += QStringLiteral("Enrollment: %1\n")
    .arg(jsonStringValue(object, QStringLiteral("enrollment")));
  summary += QStringLiteral("Key: %1\n")
    .arg(jsonStringValue(object, QStringLiteral("key")));
  summary += QStringLiteral("Key storage: %1\n")
    .arg(jsonStringValue(object, QStringLiteral("key_storage")));
  summary += QStringLiteral("Decryptability: %1\n")
    .arg(jsonStringValue(object, QStringLiteral("decryptability")));
  summary += QStringLiteral("Template decrypt: %1\n")
    .arg(jsonStringValue(object, QStringLiteral("template_decrypt")));
  return summary;
}

EnrollmentSnapshot parseEnrollmentResponse(const QString& response) {
  EnrollmentSnapshot snapshot;
  snapshot.raw = response;

  QJsonObject object;
  QString error;
  if (!parseObject(response, object, error)) {
    snapshot.reason = QStringLiteral("invalid_daemon_json: ") + error;
    return snapshot;
  }

  snapshot.parsed = true;
  snapshot.operation = object.value(QStringLiteral("op")).toString();
  snapshot.operationValid =
    snapshot.operation.startsWith(QStringLiteral("enrollment_"));
  snapshot.ok = object.value(QStringLiteral("status")).toString() ==
    QStringLiteral("ok");
  snapshot.reason = object.value(QStringLiteral("reason")).toString(
    QStringLiteral("reason_missing")
  );
  snapshot.state = object.value(QStringLiteral("enrollment_state")).toString(
    QStringLiteral("idle")
  );
  snapshot.pose = object.value(QStringLiteral("pose")).toString(
    QStringLiteral("unknown")
  );
  snapshot.qualityReason =
    object.value(QStringLiteral("quality_reason")).toString(
      QStringLiteral("not_evaluated")
    );
  snapshot.progress =
    object.value(QStringLiteral("progress_percent")).toInt();
  snapshot.acceptedSamples =
    object.value(QStringLiteral("accepted_samples")).toInt();
  snapshot.validationProgress =
    object.value(QStringLiteral("validation_progress_percent")).toInt();
  snapshot.validationSamples =
    object.value(QStringLiteral("validation_samples")).toInt();
  snapshot.lastValidationSimilarity =
    object.value(QStringLiteral("last_validation_similarity")).toDouble(-1.0);
  snapshot.lowestValidationSimilarity =
    object.value(QStringLiteral("lowest_validation_similarity")).toDouble(-1.0);
  snapshot.minimumValidationSimilarity =
    object.value(QStringLiteral("minimum_validation_similarity")).toDouble(0.45);
  snapshot.facesDetected =
    object.value(QStringLiteral("faces_detected")).toInt();
  snapshot.detectorMs =
    object.value(QStringLiteral("detector_ms")).toDouble();
  snapshot.embeddingMs =
    object.value(QStringLiteral("embedding_ms")).toDouble();
  snapshot.poseYaw =
    object.value(QStringLiteral("pose_yaw")).toDouble();
  snapshot.posePitch =
    object.value(QStringLiteral("pose_pitch")).toDouble();
  snapshot.posePitchBaseline =
    object.value(QStringLiteral("pose_pitch_baseline")).toDouble();
  snapshot.posePitchDelta =
    object.value(QStringLiteral("pose_pitch_delta")).toDouble();
  snapshot.meanLuma =
    object.value(QStringLiteral("mean_luma")).toDouble();
  snapshot.sharpness =
    object.value(QStringLiteral("sharpness")).toDouble();
  snapshot.faceAreaRatio =
    object.value(QStringLiteral("face_area_ratio")).toDouble();
  snapshot.sampleAccepted =
    object.value(QStringLiteral("sample_accepted")).toBool();
  snapshot.keyCreated =
    object.value(QStringLiteral("key_created")).toBool();
  snapshot.cameraReleased = object.value(QStringLiteral("camera_released")).toBool();

  const QJsonArray missing =
    object.value(QStringLiteral("missing_poses")).toArray();
  for (const QJsonValue& value : missing) {
    if (value.isString()) snapshot.missingPoses.append(value.toString());
  }
  return snapshot;
}

QString friendlyReason(const QString& reason) {
  if (reason == QStringLiteral("started")) {
    return QStringLiteral("Camera requested. Hold still while it warms up.");
  }
  if (reason == QStringLiteral("sample_accepted") ||
      reason == QStringLiteral("accepted")) {
    return QStringLiteral("Qualified training sample added.");
  }
  if (reason == QStringLiteral("training_complete_validation_required")) {
    return QStringLiteral("Training samples complete. Checking held-out frames.");
  }
  if (reason == QStringLiteral("heldout_sample_accepted")) {
    return QStringLiteral("Independent validation sample passed.");
  }
  if (reason == QStringLiteral("heldout_similarity_low")) {
    return QStringLiteral("Validation consistency is low. Adjust pose and retry.");
  }
  if (reason == QStringLiteral("heldout_validation_passed")) {
    return QStringLiteral("Independent enrollment validation passed.");
  }
  if (reason == QStringLiteral("camera_not_ready")) {
    return QStringLiteral("Camera is warming up.");
  }
  if (reason == QStringLiteral("camera_frame_unchanged")) {
    return QStringLiteral("Waiting for a fresh camera frame.");
  }
  if (reason == QStringLiteral("face_missing")) {
    return QStringLiteral("No face found. Face the camera.");
  }
  if (reason == QStringLiteral("multiple_faces")) {
    return QStringLiteral("Only one person can be in frame.");
  }
  if (reason == QStringLiteral("low_light") || reason == QStringLiteral("clipped_shadows")) {
    return QStringLiteral("The face is too dark. Add light.");
  }
  if (reason == QStringLiteral("overexposed") || reason == QStringLiteral("clipped_highlights")) {
    return QStringLiteral("The face is overexposed. Reduce direct light.");
  }
  if (reason == QStringLiteral("presentation_rejected") ||
      reason == QStringLiteral("presentation_uncertain")) {
    return QStringLiteral("The experimental live-face check did not pass. Use your password.");
  }
  if (reason == QStringLiteral("presentation_check_unavailable") ||
      reason == QStringLiteral("presentation_check_error")) {
    return QStringLiteral("Face authentication is unavailable. Use your password.");
  }
  if (reason == QStringLiteral("attempt_limit_reached") ||
      reason == QStringLiteral("password_required")) {
    return QStringLiteral("Face scanning has finished. Enter your password to unlock.");
  }
  if (reason == QStringLiteral("blurred")) {
    return QStringLiteral("Image is blurred. Hold still.");
  }
  if (reason == QStringLiteral("face_too_small")) {
    return QStringLiteral("Move closer to the camera.");
  }
  if (reason == QStringLiteral("face_too_large")) {
    return QStringLiteral("Move slightly away from the camera.");
  }
  if (reason == QStringLiteral("detection_confidence_low")) {
    return QStringLiteral("Face confidence is low. Look toward the camera.");
  }
  if (reason == QStringLiteral("duplicate_sample")) {
    return QStringLiteral("Turn a little farther and hold still.");
  }
  if (reason == QStringLiteral("camera_busy")) {
    return QStringLiteral("Camera is busy with another operation.");
  }
  if (reason == QStringLiteral("landmark_detector_required")) {
    return QStringLiteral("Start the daemon with the YuNet detector.");
  }
  if (reason == QStringLiteral("recognizer_unavailable")) {
    return QStringLiteral("Start the daemon with an SFace model.");
  }
  if (reason == QStringLiteral("enrollment_camera_failed")) {
    return QStringLiteral("Camera failed. Enrollment was erased.");
  }
  if (reason == QStringLiteral("enrollment_camera_lease_ended")) {
    return QStringLiteral("Enrollment timed out and was erased.");
  }
  if (reason == QStringLiteral("ready_to_commit")) {
    return QStringLiteral("Profile is ready. Save it when satisfied.");
  }
  if (reason == QStringLiteral("committed")) {
    return QStringLiteral("Encrypted face profile saved.");
  }
  if (reason == QStringLiteral("cancelled")) {
    return QStringLiteral("Enrollment cancelled and samples erased.");
  }
  if (reason == QStringLiteral("daemon_socket_unavailable")) {
    return QStringLiteral("Daemon is not running or its socket is unavailable.");
  }
  return reason;
}

QString poseInstruction(const QString& pose) {
  if (pose == QStringLiteral("center")) {
    return QStringLiteral("Look straight at the camera.");
  }
  if (pose == QStringLiteral("left")) {
    return QStringLiteral("Slowly turn your face left.");
  }
  if (pose == QStringLiteral("right")) {
    return QStringLiteral("Slowly turn your face right.");
  }
  if (pose == QStringLiteral("up")) {
    return QStringLiteral("Lift your chin slightly.");
  }
  if (pose == QStringLiteral("down")) {
    return QStringLiteral("Lower your chin slightly.");
  }
  return QStringLiteral("Hold still while the profile is checked.");
}


int enrollmentParserSelfTest() {
  const QString collecting = QStringLiteral(
    "{\"status\":\"ok\",\"op\":\"enrollment_capture\","
    "\"reason\":\"sample_accepted\",\"enrollment_state\":\"collecting\","
    "\"progress_percent\":40,\"accepted_samples\":6,"
    "\"validation_progress_percent\":0,\"validation_samples\":0,"
    "\"last_validation_similarity\":-1,"
    "\"lowest_validation_similarity\":-1,"
    "\"minimum_validation_similarity\":0.45,"
    "\"missing_poses\":[\"right\",\"up\",\"down\"],"
    "\"sample_accepted\":true,\"pose\":\"left\","
    "\"pose_yaw\":-0.20,\"pose_pitch\":0.51,"
    "\"pose_pitch_baseline\":0.50,\"pose_pitch_delta\":0.01,"
    "\"faces_detected\":1,\"detector_ms\":4.5,\"embedding_ms\":9.5,"
    "\"quality_reason\":\"approved\",\"mean_luma\":110.0,"
    "\"sharpness\":45.0,\"face_area_ratio\":0.20,"
    "\"key_created\":false}"
  );
  const EnrollmentSnapshot first = parseEnrollmentResponse(collecting);
  if (!first.parsed || !first.operationValid || !first.ok ||
      !first.sampleAccepted || first.progress != 40 ||
      first.acceptedSamples != 6 ||
      first.missingPoses != QStringList({"right", "up", "down"}) ||
      first.pose != QStringLiteral("left")) {
    std::cerr << "enrollment_gui_parser_status: failed\n";
    return 1;
  }

  const QString committed = QStringLiteral(
    "{\"status\":\"ok\",\"op\":\"enrollment_commit\","
    "\"reason\":\"committed\",\"enrollment_state\":\"committed\","
    "\"progress_percent\":100,\"accepted_samples\":20,"
    "\"validation_progress_percent\":100,\"validation_samples\":5,"
    "\"last_validation_similarity\":0.91,"
    "\"lowest_validation_similarity\":0.88,"
    "\"minimum_validation_similarity\":0.45,"
    "\"missing_poses\":[],\"sample_accepted\":false,"
    "\"pose\":\"unknown\",\"pose_yaw\":0,\"pose_pitch\":0,"
    "\"pose_pitch_baseline\":0,\"pose_pitch_delta\":0,"
    "\"faces_detected\":0,"
    "\"detector_ms\":0,\"embedding_ms\":0,"
    "\"quality_reason\":\"not_evaluated\",\"mean_luma\":0,"
    "\"sharpness\":0,\"face_area_ratio\":0,\"key_created\":true}"
  );
  const EnrollmentSnapshot second = parseEnrollmentResponse(committed);
  if (!second.parsed || !second.operationValid || !second.ok ||
      second.state != QStringLiteral("committed") ||
      second.progress != 100 || second.validationProgress != 100 ||
      second.validationSamples != 5 ||
      second.lowestValidationSimilarity < 0.88 || !second.keyCreated ||
      !second.missingPoses.isEmpty()) {
    std::cerr << "enrollment_gui_parser_status: failed\n";
    return 1;
  }

  std::cout << "enrollment_gui_parser_status: ok\n";
  return 0;
}

}  // namespace face_unlock_gui

#pragma once

#include <QString>
#include <QStringList>
#include <QObject>
#include <QQueue>
#include <functional>

class QLocalSocket;
class QTimer;

namespace face_unlock_gui {

class DaemonClient final : public QObject {
public:
  using Callback = std::function<void(const QString&)>;
  explicit DaemonClient(QObject* parent = nullptr, QString socketPath = {},
                        int timeoutMs = 5000);
  bool request(const QString& operation, Callback callback);

private:
  struct Request { QString operation; Callback callback; };
  void startNext();
  void readResponse();
  void finish(const QString& response);
  void fail(const QString& reason);
  QString socketPath_;
  int timeoutMs_;
  QQueue<Request> pending_;
  Request active_;
  QLocalSocket* socket_ = nullptr;
  QTimer* deadline_ = nullptr;
  QByteArray response_;
};

struct EnrollmentSnapshot {
  bool parsed = false;
  bool operationValid = false;
  bool ok = false;
  bool sampleAccepted = false;
  bool keyCreated = false;
  bool cameraReleased = false;
  QString operation;
  QString reason = QStringLiteral("unavailable");
  QString state = QStringLiteral("idle");
  QString pose = QStringLiteral("unknown");
  QString qualityReason = QStringLiteral("not_evaluated");
  QStringList missingPoses;
  int progress = 0;
  int acceptedSamples = 0;
  int validationProgress = 0;
  int validationSamples = 0;
  int facesDetected = 0;
  double lastValidationSimilarity = -1.0;
  double lowestValidationSimilarity = -1.0;
  double minimumValidationSimilarity = 0.45;
  double detectorMs = 0.0;
  double embeddingMs = 0.0;
  double poseYaw = 0.0;
  double posePitch = 0.0;
  double posePitchBaseline = 0.0;
  double posePitchDelta = 0.0;
  double meanLuma = 0.0;
  double sharpness = 0.0;
  double faceAreaRatio = 0.0;
  QString raw;
};

QString runtimeSocketPath();
QString queryDaemonOperation(const QString& operation);
QString detectorStatusSummary(const QString& response);
QString templateStatusSummary(const QString& response);
EnrollmentSnapshot parseEnrollmentResponse(const QString& response);
QString friendlyReason(const QString& reason);
QString poseInstruction(const QString& pose);
int enrollmentParserSelfTest();

}  // namespace face_unlock_gui

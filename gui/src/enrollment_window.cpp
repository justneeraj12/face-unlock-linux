#include "enrollment_window.h"

#include <QCheckBox>
#include <QCloseEvent>
#include <QDialog>
#include <QDir>
#include <QFile>
#include <QHBoxLayout>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QImage>
#include <QPixmap>
#include <QTransform>
#include <QMessageBox>
#include <QPointer>
#include <QProgressBar>
#include <QPushButton>
#include <QScrollArea>
#include <QTextEdit>
#include <QTimer>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>

namespace face_unlock_gui {
QImage decodeEnrollmentPreview(const QJsonObject& response) {
  const auto state = response.value("enrollment_state").toString();
  if (response.value("op").toString() != "enrollment_capture_preview" ||
      (state != "collecting" && state != "validating") ||
      response.value("camera_released").toBool(true) ||
      response.value("preview_format").toString() != "rgb888") return {};
  const double width = response.value("preview_width").toDouble(-1);
  const double height = response.value("preview_height").toDouble(-1);
  if (!std::isfinite(width) || !std::isfinite(height) || width < 1 || width > 160 ||
      height < 1 || height > 120 || std::floor(width) != width || std::floor(height) != height) return {};
  const int bytes = static_cast<int>(width * height * 3);
  const auto encoded = response.value("preview_rgb_base64").toString().toLatin1();
  if (encoded.size() != ((bytes + 2) / 3) * 4) return {};
  const auto rgb = QByteArray::fromBase64(encoded, QByteArray::AbortOnBase64DecodingErrors);
  if (rgb.size() != bytes || rgb.toBase64() != encoded) return {};
  return QImage(reinterpret_cast<const uchar*>(rgb.constData()), static_cast<int>(width),
    static_cast<int>(height), static_cast<int>(width) * 3, QImage::Format_RGB888).copy();
}
namespace {
QLabel* label(const QString& name) {
  auto* value = new QLabel;
  value->setObjectName(name);
  value->setWordWrap(true);
  value->setTextFormat(Qt::PlainText);
  return value;
}
QString recoveryText(const QString& reason) {
  if (reason.startsWith(QStringLiteral("daemon_")) || reason.startsWith(QStringLiteral("invalid_daemon")))
    return QStringLiteral("We couldn’t reach the face service. Run face-unlock-setup, then try again.");
  if (reason == QStringLiteral("landmark_detector_required") || reason == QStringLiteral("recognizer_unavailable"))
    return QStringLiteral("The face models aren’t ready. Run face-unlock-setup to finish installing them.");
  if (reason == QStringLiteral("camera_release_not_confirmed"))
    return QStringLiteral("The camera did not confirm it stopped. Check the camera and try again.");
  return friendlyReason(reason);
}
QString captureFeedback(const EnrollmentSnapshot& snapshot) {
  if (snapshot.sampleAccepted) return QStringLiteral("Got it. Keep following the directions.");
  if (snapshot.reason == QStringLiteral("started") || snapshot.reason == QStringLiteral("camera_not_ready"))
    return QStringLiteral("Opening the camera…");
  if (snapshot.reason == QStringLiteral("pose_unknown") || snapshot.reason == QStringLiteral("duplicate_sample"))
    return QStringLiteral("A small movement is enough. Pause briefly in each position.");
  if (snapshot.reason == QStringLiteral("training_complete_validation_required"))
    return QStringLiteral("One more short pass to check your profile.");
  if (snapshot.reason == QStringLiteral("camera_frame_unchanged"))
    return QStringLiteral("Hold comfortably while we take the next sample.");
  return friendlyReason(snapshot.reason);
}
bool cancelledSuccessfully(const QString& response) {
  const auto snapshot = parseEnrollmentResponse(response);
  return snapshot.parsed && snapshot.operationValid && snapshot.ok &&
    snapshot.operation == QStringLiteral("enrollment_cancel") && snapshot.state == QStringLiteral("cancelled") && snapshot.cameraReleased;
}
}  // namespace

EnrollmentWindow::EnrollmentWindow(QString socketPath, QWidget* parent)
    : QWidget(parent), client_(new DaemonClient(this, std::move(socketPath))), captureTimer_(new QTimer(this)) {
  setWindowTitle(QStringLiteral("Face Unlock"));
  resize(620, 760);
  setMinimumSize(420, 480);
  setStyleSheet(QStringLiteral(
    "QWidget { background: #0f1513; color: #e1e8e3; font-size: 15px; }"
    "QLabel { background: transparent; }"
    "QLabel#brand { color: #a9beb1; font-size: 14px; font-weight: 600; }"
    "QLabel#step { color: #9aafa2; font-size: 13px; }"
    "QLabel#title { font-size: 30px; font-weight: 600; }"
    "QLabel#detail { color: #b7c4bb; font-size: 16px; }"
    "QLabel#feedback { color: #c1d7c8; }"
    "QLabel#camera { color: #9aafa2; font-size: 13px; }"
    "QPushButton { min-height: 28px; padding: 10px 18px; border-radius: 8px; border: 1px solid #36473d; }"
    "QPushButton:hover { background: #26382e; }"
    "QPushButton:focus { border: 2px solid #c2daca; }"
    "QPushButton#primary { background: #a7c9b2; color: #102319; font-weight: 600; }"
    "QPushButton#primary:hover { background: #bddcc6; }"
    "QPushButton:disabled { color: #7e8b83; background: #243028; border-color: #243028; }"
    "QPushButton#primary:disabled { color: #7e8b83; background: #243028; border-color: #243028; }"
    "QPushButton#link { border: none; color: #a9beb1; padding: 4px; font-size: 13px; }"
    "QCheckBox { spacing: 10px; }"
    "QCheckBox::indicator { width: 20px; height: 20px; border: 1px solid #829e8d; border-radius: 4px; }"
    "QCheckBox::indicator:checked { background: #a7c9b2; border: 3px solid #4c6e58; }"
    "QProgressBar { border: none; border-radius: 3px; background: #29372e; max-height: 6px; }"
    "QProgressBar::chunk { background: #a7c9b2; border-radius: 3px; }"
    "QTextEdit { border: 1px solid #36473d; padding: 10px; }"
    "QScrollArea { border: none; }"
    "QScrollBar:vertical { width: 6px; background: transparent; }"
    "QScrollBar::handle:vertical { background: #465b4d; min-height: 28px; border-radius: 3px; }"
    "QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height: 0px; }"
    "QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical { background: transparent; }"));
  auto* root = new QVBoxLayout(this);
  root->setContentsMargins(24, 18, 24, 18);
  auto* header = new QHBoxLayout;
  auto* brand = label(QStringLiteral("brand"));
  brand->setText(QStringLiteral("FACE UNLOCK"));
  header->addWidget(brand);
  header->addStretch();
  tools_ = new QPushButton(QStringLiteral("Help && settings"));
  tools_->setObjectName(QStringLiteral("link"));
  header->addWidget(tools_);
  root->addLayout(header);
  auto* scroll = new QScrollArea;
  scroll->setWidgetResizable(true);
  auto* body = new QWidget;
  auto* content = new QVBoxLayout(body);
  content->setContentsMargins(12, 24, 12, 24);
  content->setSpacing(20);
  content->addStretch();
  step_ = label(QStringLiteral("step"));
  title_ = label(QStringLiteral("title"));
  detail_ = label(QStringLiteral("detail"));
  feedback_ = label(QStringLiteral("feedback"));
  preview_ = label(QStringLiteral("preview"));
  preview_->setAlignment(Qt::AlignCenter);
  preview_->setMinimumHeight(180);
  preview_->setMaximumHeight(220);
  preview_->setAccessibleName(QStringLiteral("Live mirrored camera preview"));
  preview_->setStyleSheet(QStringLiteral("background: #17231c; border-radius: 12px; color: #a9beb1;"));
  consent_ = new QCheckBox(QStringLiteral("I agree to local face processing."));
  consent_->setObjectName(QStringLiteral("consent"));
  consent_->setAccessibleDescription(QStringLiteral("Required before the camera can open. See Privacy details for storage and limitations."));
  progress_ = new QProgressBar;
  progress_->setObjectName(QStringLiteral("progress"));
  progress_->setRange(0, 100);
  progress_->setTextVisible(false);
  progress_->setAccessibleName(QStringLiteral("Enrollment progress"));
  content->addWidget(step_);
  content->addWidget(title_);
  content->addWidget(detail_);
  content->addWidget(preview_);
  content->addWidget(progress_);
  content->addWidget(feedback_);
  content->addWidget(consent_);
  content->addStretch();
  scroll->setWidget(body);
  root->addWidget(scroll, 1);
  primary_ = new QPushButton;
  primary_->setObjectName(QStringLiteral("primary"));
  secondary_ = new QPushButton;
  secondary_->setObjectName(QStringLiteral("secondary"));
  camera_ = label(QStringLiteral("camera"));
  camera_->setAlignment(Qt::AlignCenter);
  root->addWidget(primary_);
  root->addWidget(secondary_);
  root->addSpacing(8);
  root->addWidget(camera_);

  captureTimer_->setInterval(300);
  connect(captureTimer_, &QTimer::timeout, this, [this]() {
    const unsigned generation = generation_;
    client_->request(QStringLiteral("enrollment_capture_preview"), [this, generation](const QString& response) {
      if (generation == generation_ && !cancelling_) receiveEnrollment(response);
    });
  });
  connect(consent_, &QCheckBox::toggled, this, [this](bool checked) {
    if (page_ == Page::Prepare) primary_->setEnabled(checked && !requestPending_);
  });
  connect(primary_, &QPushButton::clicked, this, [this]() {
    if (page_ == Page::Welcome || page_ == Page::Error) {
      closeAfterCancel_ = false;
      showPage(Page::Prepare);
    }
    else if (page_ == Page::Prepare) startEnrollment();
    else if (page_ == Page::Review) {
      requestPending_ = true;
      primary_->setEnabled(false);
      secondary_->setEnabled(false);
      primary_->setText(QStringLiteral("Saving…"));
      const unsigned generation = generation_;
      client_->request(QStringLiteral("enrollment_commit"), [this, generation](const QString& response) {
        if (generation != generation_ || cancelling_) return;
        requestPending_ = false;
        receiveEnrollment(response);
      });
    } else if (page_ == Page::Done) close();
  });
  connect(secondary_, &QPushButton::clicked, this, [this]() {
    if (ownsSession_) cancelEnrollment();
    else if (page_ == Page::Prepare) showPage(Page::Welcome);
    else if (page_ == Page::Welcome) showPrivacy();
    else close();
  });
  connect(tools_, &QPushButton::clicked, this, &EnrollmentWindow::showTools);
  showPage(Page::Welcome);
}

void EnrollmentWindow::setHeading(const QString& title, const QString& detail) {
  title_->setText(title);
  detail_->setText(detail);
}

void EnrollmentWindow::showPage(Page page) {
  page_ = page;
  preview_->clear();
  preview_->setVisible(page == Page::Capture);
  if (page == Page::Capture) preview_->setText(QStringLiteral("Opening camera preview…"));
  progress_->setVisible(page == Page::Capture || page == Page::Review);
  consent_->setVisible(page == Page::Prepare);
  primary_->setVisible(page != Page::Capture);
  primary_->setEnabled(true);
  secondary_->setEnabled(true);
  secondary_->setVisible(page != Page::Done);
  tools_->setEnabled(!ownsSession_ && !requestPending_);
  feedback_->clear();
  camera_->setText(QStringLiteral("Camera off · Nothing is uploaded"));
  switch (page) {
    case Page::Welcome:
      step_->setText(QStringLiteral("LOCAL · CPU ONLY"));
      setHeading(QStringLiteral("Set up face unlock."), QStringLiteral("Follow a few simple directions to create your face profile. Everything stays on this laptop."));
      feedback_->setText(QStringLiteral("Developer beta. Photos or videos may fool an RGB camera. Keep your password available."));
      primary_->setText(QStringLiteral("Get started"));
      secondary_->setText(QStringLiteral("Privacy details"));
      break;
    case Page::Prepare:
      step_->setText(QStringLiteral("STEP 1 OF 3 · GET READY"));
      setHeading(QStringLiteral("Find a little light."), QStringLiteral("Sit comfortably facing your camera. Keep your whole face visible, with no one else in view. Small head turns are enough."));
      feedback_->setText(QStringLiteral("Frames stay in memory. Only an encrypted face profile is saved, after you confirm. It uses a local development key, not production key storage."));
      primary_->setText(QStringLiteral("Start face scan"));
      primary_->setEnabled(consent_->isChecked());
      secondary_->setText(QStringLiteral("Back"));
      break;
    case Page::Capture:
      step_->setText(QStringLiteral("STEP 2 OF 3 · SCAN"));
      setHeading(QStringLiteral("Look straight at the camera."), QStringLiteral("Follow one direction at a time. We’ll capture automatically."));
      secondary_->setText(QStringLiteral("Cancel setup"));
      camera_->setText(QStringLiteral("Camera in use · No photos or video saved"));
      break;
    case Page::Review:
      step_->setText(QStringLiteral("STEP 3 OF 3 · SAVE"));
      setHeading(QStringLiteral("Your profile is ready."), QStringLiteral("The extra check passed and the camera is closed. Save this face profile on your laptop?"));
      feedback_->setText(QStringLiteral("This replaces any existing face profile. It does not enable lock-screen authentication or change your password."));
      progress_->setValue(100);
      primary_->setText(QStringLiteral("Save face profile"));
      secondary_->setText(QStringLiteral("Discard && start over"));
      break;
    case Page::Done:
      step_->setText(QStringLiteral("PROFILE SAVED"));
      setHeading(QStringLiteral("Your profile is saved."), QStringLiteral("Enrollment is complete. Authentication stays disabled until the separate security evaluation and activation step."));
      feedback_->setText(QStringLiteral("Opening this app alone does not enable face unlock. Your password remains the fallback."));
      primary_->setText(QStringLiteral("Done"));
      break;
    case Page::Error:
      step_->setText(QStringLiteral("LET’S TRY THAT AGAIN"));
      setHeading(QStringLiteral("Setup couldn’t finish."), QStringLiteral("Check the message below before trying again. Your password settings are unchanged."));
      primary_->setText(QStringLiteral("Try again"));
      secondary_->setText(QStringLiteral("Close"));
      break;
  }
  if (primary_->isVisible() && primary_->isEnabled()) primary_->setFocus(Qt::OtherFocusReason);
}

void EnrollmentWindow::startEnrollment() {
  if (!consent_->isChecked() || requestPending_) return;
  const unsigned generation = ++generation_;
  ownsSession_ = true; // Also cancel an in-flight start if the window closes.
  requestPending_ = true;
  showPage(Page::Capture);
  progress_->setValue(0);
  feedback_->setText(QStringLiteral("Opening the camera…"));
  client_->request(QStringLiteral("enrollment_start"), [this, generation](const QString& response) {
    if (generation != generation_ || cancelling_) return;
    requestPending_ = false;
    receiveEnrollment(response);
  });
}

void EnrollmentWindow::receiveEnrollment(const QString& response) {
  auto object = QJsonDocument::fromJson(response.toUtf8()).object();
  const QImage preview = decodeEnrollmentPreview(object);
  object.remove(QStringLiteral("preview_rgb_base64"));
  // Never retain image data in the diagnostic text or raw snapshot history.
  lastResponse_ = QString::fromUtf8(QJsonDocument(object).toJson(QJsonDocument::Compact));
  const auto snapshot = parseEnrollmentResponse(lastResponse_);
  if (snapshot.operation == QStringLiteral("enrollment_start") && !snapshot.ok &&
      (snapshot.reason == QStringLiteral("enrollment_already_active") || snapshot.reason == QStringLiteral("camera_busy"))) {
    // Do not take over or cancel another enrollment/camera owner.
    ownsSession_ = false;
    showPage(Page::Error);
    feedback_->setText(QStringLiteral("The camera is already in use. Finish the other operation, then try again."));
    camera_->setText(QStringLiteral("Camera in use by another operation"));
    return;
  }
  const bool active = snapshot.state == QStringLiteral("collecting") || snapshot.state == QStringLiteral("validating");
  if (snapshot.parsed && snapshot.operationValid && active && !snapshot.reason.startsWith(QStringLiteral("daemon_"))) {
    if (page_ != Page::Capture) showPage(Page::Capture);
    if (!preview.isNull()) {
      preview_->setPixmap(QPixmap::fromImage(preview.transformed(QTransform().scale(-1, 1))).scaled(
        QSize(320, 200), Qt::KeepAspectRatio, Qt::SmoothTransformation));
    } else {
      preview_->clear();
      preview_->setText(QStringLiteral("Waiting for a fresh camera frame…"));
    }
    const bool checking = snapshot.state == QStringLiteral("validating");
    step_->setText(checking ? QStringLiteral("STEP 2 OF 3 · QUICK CHECK") : QStringLiteral("STEP 2 OF 3 · SCAN"));
    setHeading(poseInstruction(snapshot.missingPoses.value(0)), checking ?
      QStringLiteral("One more short pass to make sure your profile is consistent.") :
      QStringLiteral("Move gently, then hold for a moment. We’ll capture automatically."));
    progress_->setValue(std::clamp(checking ? 75 + snapshot.validationProgress / 4 : snapshot.progress * 3 / 4, 0, 100));
    feedback_->setText(captureFeedback(snapshot));
    captureTimer_->start();
    return;
  }
  captureTimer_->stop();
  preview_->clear();
  if (snapshot.parsed && snapshot.operationValid && snapshot.ok && snapshot.cameraReleased && snapshot.state == QStringLiteral("ready")) {
    showPage(Page::Review);
  } else if (snapshot.parsed && snapshot.operationValid && snapshot.ok && snapshot.cameraReleased && snapshot.state == QStringLiteral("committed") && snapshot.operation == QStringLiteral("enrollment_commit")) {
    ownsSession_ = false;
    showPage(Page::Done);
  } else if (snapshot.parsed && snapshot.operationValid && !snapshot.ok && snapshot.cameraReleased && snapshot.state == QStringLiteral("ready")) {
    showPage(Page::Review);
    feedback_->setText(QStringLiteral("Couldn’t save. %1").arg(recoveryText(snapshot.reason)));
  } else {
    // A disconnected client must not silently leave a camera session running.
    const QString error = (snapshot.state == QStringLiteral("ready") || snapshot.state == QStringLiteral("committed")) && !snapshot.cameraReleased
      ? QStringLiteral("Camera stop was not confirmed. Make sure the app and face service are both up to date.")
      : recoveryText(snapshot.reason);
    ++generation_;
    cancelling_ = true;
    primary_->setEnabled(false);
    secondary_->setEnabled(false);
    feedback_->setText(QStringLiteral("Stopping the camera…"));
    client_->request(QStringLiteral("enrollment_cancel"), [this, error](const QString& cancelled) {
      cancelling_ = false;
      ownsSession_ = !cancelledSuccessfully(cancelled);
      showPage(Page::Error);
      feedback_->setText(error);
      if (ownsSession_) {
        camera_->setText(QStringLiteral("Camera stop not confirmed. Check the face service."));
        primary_->setEnabled(false);
        secondary_->setText(QStringLiteral("Retry camera stop"));
      }
      if (closeAfterCancel_ && !ownsSession_) close();
    });
  }
}

void EnrollmentWindow::cancelEnrollment(bool closeAfter) {
  preview_->clear();
  preview_->hide();
  closeAfterCancel_ = closeAfterCancel_ || closeAfter;
  if (cancelling_) return;
  cancelling_ = true;
  requestPending_ = false;
  ++generation_; // Late capture/start replies cannot restart the timer.
  captureTimer_->stop();
  primary_->setEnabled(false);
  secondary_->setEnabled(false);
  feedback_->setText(QStringLiteral("Stopping the camera and clearing unsaved samples…"));
  client_->request(QStringLiteral("enrollment_cancel"), [this](const QString& response) {
    cancelling_ = false;
    ownsSession_ = !cancelledSuccessfully(response);
    if (!ownsSession_) {
      consent_->setChecked(false);
      showPage(Page::Prepare);
      if (closeAfterCancel_) close();
    } else {
      showPage(Page::Error);
      feedback_->setText(QStringLiteral("Couldn’t confirm that the camera stopped. Check the face service, then retry."));
      camera_->setText(QStringLiteral("Camera state unknown"));
      primary_->setEnabled(false);
      secondary_->setText(QStringLiteral("Retry camera stop"));
      if (closeAfterCancel_) {
        // The bounded daemon lease is the final safeguard when IPC is unavailable.
        if (QMessageBox::warning(this, QStringLiteral("Camera stop not confirmed"),
              QStringLiteral("The service did not confirm cancellation. Its camera lease will expire automatically. Close anyway?"),
              QMessageBox::Close | QMessageBox::Cancel, QMessageBox::Cancel) == QMessageBox::Close) {
          ownsSession_ = false;
          close();
        } else closeAfterCancel_ = false;
      }
    }
  });
}

void EnrollmentWindow::closeEvent(QCloseEvent* event) {
  if (ownsSession_) {
    event->ignore();
    cancelEnrollment(true);
  } else QWidget::closeEvent(event);
}

void EnrollmentWindow::showPrivacy() {
  QMessageBox::information(this, QStringLiteral("Your face data"), QStringLiteral(
    "Camera frames stay in daemon memory. This flow saves no photos or video and uploads nothing.\n\n"
    "The saved profile contains biometric embeddings, encrypted using a local development key. "
    "That key storage is not production-ready. Photo-spoof resistance is not validated.\n\n"
    "Enrollment does not enable authentication or change PAM. Keep your password. "
    "Help & settings → Forget face profile removes the profile, manifest, and local key."));
}

void EnrollmentWindow::showTools() {
  auto* dialog = new QDialog(this);
  dialog->setAttribute(Qt::WA_DeleteOnClose);
  dialog->setWindowTitle(QStringLiteral("Help & settings"));
  dialog->setModal(true);
  auto* layout = new QVBoxLayout(dialog);
  auto* text = new QTextEdit;
  text->setReadOnly(true);
  text->setPlainText(QStringLiteral("Run face-unlock-setup to install models and review lock-screen integration.\n\n") + lastResponse_);
  layout->addWidget(text);
  auto* refresh = new QPushButton(QStringLiteral("Refresh diagnostics"));
  auto* test = new QPushButton(QStringLiteral("Test face unlock"));
  auto* privacy = new QPushButton(QStringLiteral("Privacy details"));
  auto* forget = new QPushButton(QStringLiteral("Forget face profile…"));
  auto* closeButton = new QPushButton(QStringLiteral("Close"));
  layout->addWidget(refresh);
  layout->addWidget(test);
  layout->addWidget(privacy);
  layout->addWidget(forget);
  layout->addWidget(closeButton);
  QPointer<QTextEdit> output(text);
  QPointer<QPushButton> refreshButton(refresh);
  QPointer<QPushButton> testButton(test);
  QPointer<QPushButton> forgetButton(forget);
  connect(refresh, &QPushButton::clicked, dialog, [this, output, refreshButton]() {
    refreshButton->setEnabled(false);
    if (!client_->request(QStringLiteral("template_status"), [output, refreshButton](const QString& response) {
      if (output) output->setPlainText(templateStatusSummary(response));
      if (refreshButton) refreshButton->setEnabled(true);
    })) {
      refreshButton->setEnabled(true);
      output->setPlainText(QStringLiteral("A diagnostic request is still finishing. Try again in a moment."));
    }
  });
  connect(test, &QPushButton::clicked, dialog, [this, output, testButton, refreshButton, forgetButton]() {
    if (QMessageBox::question(this, QStringLiteral("Test face unlock"),
          QStringLiteral("Look at the camera. This opens it for one bounded attempt. A qualified mismatch counts toward the three-attempt limit. This test does not unlock your session."),
          QMessageBox::Ok | QMessageBox::Cancel, QMessageBox::Cancel) != QMessageBox::Ok) return;
    testButton->setEnabled(false);
    refreshButton->setEnabled(false);
    forgetButton->setEnabled(false);
    output->setPlainText(QStringLiteral("Scanning for a face…"));
    if (!client_->request(QStringLiteral("auth"), [output, testButton, refreshButton, forgetButton](const QString& response) {
      const auto result = QJsonDocument::fromJson(response.toUtf8()).object();
      const bool matched = result.value("op").toString() == "auth" && result.value("status").toString() == "ok" &&
        result.value("reason").toString() == "matched" && result.value("camera_released").toBool();
      const int remaining = result.value("auth_attempts_remaining").toInt(0);
      QString message = matched ? QStringLiteral("Face recognized\n\nThe camera is closed. This was a test; no session was unlocked.") :
        remaining > 0 ? QStringLiteral("Failed\n\nYou can use your password at any time.") : QStringLiteral("Enter password to unlock\n\nFace verification is unavailable or the attempt limit was reached.");
      if (result.value("reason").toString() == "authentication_disabled")
        message = QStringLiteral("Face unlock isn’t enabled yet.\n\nContinue with face-unlock-setup for live validation and a separate lock-screen review.");
      if (output) output->setPlainText(message);
      if (testButton) testButton->setEnabled(matched || remaining > 0);
      if (refreshButton) refreshButton->setEnabled(true);
      if (forgetButton) forgetButton->setEnabled(true);
    })) {
      output->setPlainText(QStringLiteral("A face test is still finishing. Try again in a moment."));
      testButton->setEnabled(true);
      refreshButton->setEnabled(true);
      forgetButton->setEnabled(true);
    }
  });
  connect(privacy, &QPushButton::clicked, this, &EnrollmentWindow::showPrivacy);
  connect(forget, &QPushButton::clicked, this, &EnrollmentWindow::forgetProfile);
  connect(closeButton, &QPushButton::clicked, dialog, &QDialog::close);
  dialog->resize(500, 440);
  dialog->show();
}

void EnrollmentWindow::forgetProfile() {
  const QString directory = QDir::homePath() + QStringLiteral("/.local/share/face-unlock/");
  const QStringList names{QStringLiteral("template.enc"), QStringLiteral("enrollment.json"), QStringLiteral("template.key")};
  if (QMessageBox::warning(this, QStringLiteral("Forget face profile?"),
        QStringLiteral("Permanently delete these files from %1:\n\n%2\n\nThe key cannot be recovered. Password and PAM settings are unchanged.")
          .arg(directory, names.join(QStringLiteral("\n"))), QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) return;
  client_->request(QStringLiteral("enrollment_cancel"), [this, directory, names](const QString& response) {
    if (!cancelledSuccessfully(response)) {
      QMessageBox::warning(this, QStringLiteral("Nothing deleted"), QStringLiteral("Couldn’t confirm enrollment stopped. Check the face service and try again."));
      return;
    }
    QStringList failed;
    for (const auto& name : names) {
      QFile file(directory + name);
      if (file.exists() && !file.remove()) failed << file.fileName();
    }
    QMessageBox::information(this, QStringLiteral("Forget face profile"), failed.isEmpty() ?
      QStringLiteral("The face profile, manifest, and local key are removed. They cannot be recovered.") :
      QStringLiteral("Some files could not be removed:\n%1").arg(failed.join(QStringLiteral("\n"))));
  });
}
}  // namespace face_unlock_gui

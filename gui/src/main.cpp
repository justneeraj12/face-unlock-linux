#include "daemon_client.h"
#include "scanner_widget.h"

#include <QApplication>
#include <QCheckBox>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFont>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QMessageBox>
#include <QProgressBar>
#include <QPushButton>
#include <QScrollArea>
#include <QStringList>
#include <QTabWidget>
#include <QTextEdit>
#include <QTimer>
#include <QVBoxLayout>
#include <QWidget>

#include <string>

namespace {

using face_unlock_gui::EnrollmentSnapshot;
using face_unlock_gui::DaemonClient;
using face_unlock_gui::detectorStatusSummary;
using face_unlock_gui::friendlyReason;
using face_unlock_gui::parseEnrollmentResponse;
using face_unlock_gui::poseInstruction;
using face_unlock_gui::queryDaemonOperation;
using face_unlock_gui::runtimeSocketPath;
using face_unlock_gui::ScannerWidget;
using face_unlock_gui::templateStatusSummary;

QString templatePath() {
  return QDir::homePath() +
    QStringLiteral("/.local/share/face-unlock/template.enc");
}

QString keyPath() {
  return QDir::homePath() +
    QStringLiteral("/.local/share/face-unlock/template.key");
}

QString enrollmentPath() {
  return QDir::homePath() +
    QStringLiteral("/.local/share/face-unlock/enrollment.json");
}

QString fileStatusLine(const QString& label, const QString& path) {
  const QFileInfo info(path);
  if (!info.exists()) {
    return label + QStringLiteral(": missing\n  ") + path +
      QStringLiteral("\n");
  }
  return label + QStringLiteral(": present\n  ") + path +
    QStringLiteral("\n  size: ") + QString::number(info.size()) +
    QStringLiteral(" bytes\n");
}

QString statusText() {
  QString text;
  text += QStringLiteral("Current GUI status:\n\n");
  text += QStringLiteral("- Native daemon enrollment controls enabled\n");
  text += QStringLiteral("- Automatic qualified-sample collection enabled\n");
  text += QStringLiteral("- Five-pose progress and quality feedback enabled\n");
  text += QStringLiteral("- Encrypted profile commit requires explicit action\n");
  text += QStringLiteral("- Camera frames remain inside the daemon\n");
  text += QStringLiteral("- Live preview is not connected yet\n");
  text += QStringLiteral("- Authentication is controlled by the fail-closed daemon config\n");
  text += QStringLiteral("- No PAM changes are made by this GUI\n\n");
  text += QStringLiteral("User data status:\n\n");
  text += fileStatusLine(QStringLiteral("Encrypted template"), templatePath());
  text += fileStatusLine(QStringLiteral("Template key"), keyPath());
  text += fileStatusLine(
    QStringLiteral("Enrollment manifest"),
    enrollmentPath()
  );
  return text;
}

QString consentText() {
  return QStringLiteral(
    "face-unlock-linux is experimental biometric software.\n"
    "\n"
    "Before enrollment, understand that:\n"
    "\n"
    "1. Face embeddings are biometric data.\n"
    "2. Camera frames stay in daemon memory and are not saved by this flow.\n"
    "3. The generated profile is encrypted at rest.\n"
    "4. The current key is a local development key file.\n"
    "5. Password fallback must remain available.\n"
    "6. RGB camera enrollment is not liveness protection.\n"
    "7. Authentication is disabled by default and setup enables it only "
    "after a live validation.\n"
    "8. Forget Me deletes the profile, manifest, and local key.\n"
    "\n"
    "Starting enrollment explicitly consents to local camera processing and "
    "in-memory face embedding generation. Saving the encrypted profile requires "
    "a separate confirmation."
  );
}

struct EnrollmentUi {
  QCheckBox* consent = nullptr;
  QProgressBar* progress = nullptr;
  QLabel* state = nullptr;
  QLabel* guidance = nullptr;
  QLabel* metrics = nullptr;
  QLabel* previewText = nullptr;
  ScannerWidget* scanner = nullptr;
  QTextEdit* response = nullptr;
  QCheckBox* center = nullptr;
  QCheckBox* left = nullptr;
  QCheckBox* right = nullptr;
  QCheckBox* up = nullptr;
  QCheckBox* down = nullptr;
  QCheckBox* lighting = nullptr;
  QCheckBox* sharp = nullptr;
  QCheckBox* face = nullptr;
  QCheckBox* coverage = nullptr;
  QCheckBox* saved = nullptr;
  QPushButton* start = nullptr;
  QPushButton* capture = nullptr;
  QPushButton* refresh = nullptr;
  QPushButton* cancel = nullptr;
  QPushButton* commit = nullptr;
};

bool poseComplete(
  const EnrollmentSnapshot& snapshot,
  const QString& pose
) {
  const bool sessionHasCoverage =
    snapshot.state == QStringLiteral("collecting") ||
    snapshot.state == QStringLiteral("validating") ||
    snapshot.state == QStringLiteral("ready") ||
    snapshot.state == QStringLiteral("committed");
  return sessionHasCoverage && !snapshot.missingPoses.contains(pose);
}

void applyEnrollmentSnapshot(
  const EnrollmentSnapshot& snapshot,
  const EnrollmentUi& ui
) {
  ui.response->setPlainText(
    QStringLiteral("Socket: %1\n\n%2")
      .arg(runtimeSocketPath(), snapshot.raw)
  );
  ui.progress->setValue(snapshot.progress);
  ui.scanner->setProgress(snapshot.progress);
  ui.state->setText(
    QStringLiteral("State: %1 - Samples: %2 - %3")
      .arg(
        snapshot.state,
        QString::number(snapshot.acceptedSamples),
        friendlyReason(snapshot.reason)
      )
  );

  QString guidance = friendlyReason(snapshot.reason);
  if ((snapshot.state == QStringLiteral("collecting") ||
       snapshot.state == QStringLiteral("validating")) &&
      !snapshot.missingPoses.isEmpty()) {
    const QString phase = snapshot.state == QStringLiteral("validating")
      ? QStringLiteral("Independent validation: ")
      : QString();
    guidance = phase + poseInstruction(snapshot.missingPoses.front()) +
      QStringLiteral("\n") + guidance;
  } else if (snapshot.state == QStringLiteral("ready")) {
    guidance = QStringLiteral(
      "All five poses are covered. The camera is closed. "
      "Save the encrypted profile to finish."
    );
  } else if (snapshot.state == QStringLiteral("committed")) {
    guidance = QStringLiteral(
      "Profile saved. Close this window to continue setup and test a live match."
    );
  }
  ui.guidance->setText(guidance);
  ui.scanner->setGuidance(
    !snapshot.missingPoses.isEmpty()
      ? poseInstruction(snapshot.missingPoses.front())
      : friendlyReason(snapshot.reason)
  );
  ui.scanner->setPoseSignal(snapshot.poseYaw, snapshot.posePitchDelta);

  ui.center->setChecked(
    poseComplete(snapshot, QStringLiteral("center"))
  );
  ui.left->setChecked(
    poseComplete(snapshot, QStringLiteral("left"))
  );
  ui.right->setChecked(
    poseComplete(snapshot, QStringLiteral("right"))
  );
  ui.up->setChecked(
    poseComplete(snapshot, QStringLiteral("up"))
  );
  ui.down->setChecked(
    poseComplete(snapshot, QStringLiteral("down"))
  );

  const bool qualityApproved =
    snapshot.qualityReason == QStringLiteral("approved");
  ui.lighting->setChecked(qualityApproved);
  ui.sharp->setChecked(qualityApproved);
  ui.face->setChecked(qualityApproved);
  ui.coverage->setChecked(
    snapshot.state == QStringLiteral("ready") ||
    snapshot.state == QStringLiteral("committed")
  );
  ui.saved->setChecked(
    snapshot.state == QStringLiteral("committed")
  );

  const QString lowestValidation = snapshot.validationSamples > 0
    ? QString::number(snapshot.lowestValidationSimilarity, 'f', 3)
    : QStringLiteral("pending");
  ui.metrics->setText(
    QStringLiteral(
      "Last frame: faces %1 - pose %2 (yaw %3, pitch %4, delta %5) - "
      "quality %6 - luma %7 - sharpness %8 - detector %9 ms - embedding %10 ms\n"
      "Held-out validation: %11% - lowest similarity %12 - required %13"
    ).arg(
      QString::number(snapshot.facesDetected),
      snapshot.pose,
      QString::number(snapshot.poseYaw, 'f', 2),
      QString::number(snapshot.posePitch, 'f', 2),
      QString::number(snapshot.posePitchDelta, 'f', 2),
      snapshot.qualityReason,
      QString::number(snapshot.meanLuma, 'f', 1),
      QString::number(snapshot.sharpness, 'f', 1),
      QString::number(snapshot.detectorMs, 'f', 1),
      QString::number(snapshot.embeddingMs, 'f', 1),
      QString::number(snapshot.validationProgress),
      lowestValidation,
      QString::number(snapshot.minimumValidationSimilarity, 'f', 3)
    )
  );

  const bool active = snapshot.state == QStringLiteral("collecting") ||
    snapshot.state == QStringLiteral("validating");
  const bool ready = snapshot.state == QStringLiteral("ready");
  if (snapshot.state == QStringLiteral("collecting")) {
    ui.scanner->setScannerState(ScannerWidget::State::Scanning);
  } else if (snapshot.state == QStringLiteral("validating")) {
    ui.scanner->setScannerState(ScannerWidget::State::Validating);
  } else if (snapshot.state == QStringLiteral("ready") ||
             snapshot.state == QStringLiteral("committed")) {
    ui.scanner->setScannerState(ScannerWidget::State::Complete);
  } else if (!snapshot.ok && snapshot.parsed) {
    ui.scanner->setScannerState(ScannerWidget::State::Error);
  } else {
    ui.scanner->setScannerState(ScannerWidget::State::Idle);
  }
  ui.start->setEnabled(
    ui.consent->isChecked() && !active && !ready
  );
  ui.capture->setEnabled(active);
  ui.cancel->setEnabled(active || ready);
  ui.commit->setEnabled(ready);

  if (active) {
    ui.previewText->setText(QStringLiteral(
      "Camera active. Follow the pose guide below. No photos or video are saved."
    ));
  } else {
    ui.previewText->setText(QStringLiteral(
      "The camera opens during enrollment. No photos or video are saved."
    ));
  }
}

void refreshStatus(QTextEdit* status) {
  status->setPlainText(statusText());
}

void refreshDaemonPanels(
  DaemonClient* client,
  QTextEdit* daemonSummary,
  QTextEdit* templateSummary,
  QTextEdit* authSummary,
  QTextEdit* daemonResponse
) {
  authSummary->setPlainText(QStringLiteral(
    "Authentication is tested only on request.\n"
    "A test opens the camera and a qualified mismatch consumes an attempt."
  ));
  daemonResponse->clear();
  client->request(QStringLiteral("detector_status"),
    [daemonSummary, daemonResponse](const QString& response) {
      daemonSummary->setPlainText(detectorStatusSummary(response));
      daemonResponse->append(response);
    });
  client->request(QStringLiteral("template_status"),
    [templateSummary, daemonResponse](const QString& response) {
      templateSummary->setPlainText(templateStatusSummary(response));
      daemonResponse->append(response);
    });
}

bool removeIfExists(
  const QString& path,
  QStringList& removed,
  QStringList& failed
) {
  QFile file(path);
  if (!file.exists()) return true;
  if (file.remove()) {
    removed << path;
    return true;
  }
  failed << path;
  return false;
}

void forgetMe(QWidget* parent, QTextEdit* status) {
  const QString message = QStringLiteral(
    "This deletes the encrypted face profile, enrollment manifest, and "
    "local development key:\n\n%1\n%2\n%3\n\n"
    "A deleted local key cannot be recovered. This does not modify PAM, "
    "sudo, login, or lock-screen settings.\n\nContinue?"
  ).arg(templatePath(), enrollmentPath(), keyPath());

  const QMessageBox::StandardButton answer = QMessageBox::warning(
    parent,
    QStringLiteral("Confirm Forget Me"),
    message,
    QMessageBox::Yes | QMessageBox::No,
    QMessageBox::No
  );
  if (answer != QMessageBox::Yes) return;

  QStringList removed;
  QStringList failed;
  removeIfExists(templatePath(), removed, failed);
  removeIfExists(enrollmentPath(), removed, failed);
  removeIfExists(keyPath(), removed, failed);
  refreshStatus(status);

  if (!failed.isEmpty()) {
    QMessageBox::critical(
      parent,
      QStringLiteral("Forget Me failed"),
      QStringLiteral("Failed to remove:\n\n") +
        failed.join(QStringLiteral("\n"))
    );
    return;
  }

  const QString result = removed.isEmpty()
    ? QStringLiteral("No enrollment files were present.")
    : QStringLiteral("Removed:\n\n") + removed.join(QStringLiteral("\n"));
  QMessageBox::information(
    parent,
    QStringLiteral("Forget Me complete"),
    result
  );
}

QTextEdit* readOnlyTextEdit(
  const QString& text,
  int minimumHeight = 120
) {
  auto* edit = new QTextEdit();
  edit->setReadOnly(true);
  edit->setPlainText(text);
  edit->setMinimumHeight(minimumHeight);
  return edit;
}

QWidget* scrollable(QWidget* content) {
  auto* area = new QScrollArea();
  area->setWidgetResizable(true);
  area->setWidget(content);
  return area;
}



}  // namespace

int main(int argc, char* argv[]) {
  if (argc == 2 &&
      std::string(argv[1]) == "--self-test-enrollment-json") {
    QCoreApplication application(argc, argv);
    return face_unlock_gui::enrollmentParserSelfTest();
  }

  QApplication app(argc, argv);
  if (argc == 2 &&
      std::string(argv[1]) == "--self-test-scanner") {
    return face_unlock_gui::scannerWidgetSelfTest();
  }
  if (argc == 3 &&
      std::string(argv[1]) == "--render-scanner") {
    return face_unlock_gui::renderScannerPreview(
      QString::fromLocal8Bit(argv[2])
    ) ? 0 : 1;
  }
  if ((argc == 2 || argc == 3) &&
      std::string(argv[1]) == "--benchmark-scanner") {
    bool ok = true;
    const int frames = argc == 3
      ? QString::fromLocal8Bit(argv[2]).toInt(&ok)
      : 300;
    return ok ? face_unlock_gui::scannerWidgetBenchmark(frames) : 2;
  }
  QWidget window;
  auto* client = new DaemonClient(&window);
  window.setWindowTitle(QStringLiteral("Face Unlock — Enrollment"));
  app.setStyleSheet(QStringLiteral(
    "QWidget { background: #0b0f10; color: #d5e0da; }"
    "QLabel { background: transparent; }"
    "QTabWidget::pane { border: 1px solid #263a31; }"
    "QTabBar::tab { padding: 10px 22px; color: #8da398; }"
    "QTabBar::tab:selected { color: #e3ece6; border-bottom: 2px solid #5f8f76; }"
    "QPushButton { padding: 8px 12px; border: 1px solid #3b5949; border-radius: 5px; }"
    "QPushButton:hover { background: #20372a; }"
    "QPushButton:focus { border: 1px solid #b96e47; }"
    "QPushButton:disabled { color: #607067; border-color: #253029; }"
    "QCheckBox::indicator { width: 14px; height: 14px; border: 1px solid #607c69; border-radius: 2px; background: #101a14; }"
    "QCheckBox::indicator:checked { background: #5f8f76; border-color: #b2c9ba; }"
    "QCheckBox:disabled { color: #95a99e; }"
    "QTextEdit { background: #07090a; border: 1px solid #263a31; padding: 8px; }"
    "QProgressBar { border: 1px solid #263a31; border-radius: 4px; text-align: center; min-height: 22px; }"
    "QProgressBar::chunk { background: #41634f; }"
  ));
  auto* root = new QVBoxLayout(&window);

  auto* title = new QLabel(QStringLiteral("Face Unlock"));
  QFont titleFont = title->font();
  titleFont.setPointSize(20);
  titleFont.setBold(true);
  title->setFont(titleFont);

  auto* subtitle = new QLabel(QStringLiteral("Set up a private face profile on this device."));
  auto* warning = new QLabel(QStringLiteral(
    "Native matching is experimental and disabled by default. RGB liveness "
    "protection is not implemented; keep password fallback enabled."
  ));
  warning->setWordWrap(true);
  warning->setStyleSheet(
    QStringLiteral("color: #d79a70;")
  );

  root->addWidget(title);
  root->addWidget(subtitle);
  root->addWidget(warning);

  auto* tabs = new QTabWidget();
  root->addWidget(tabs);

  auto* statusTab = new QWidget();
  auto* statusLayout = new QVBoxLayout(statusTab);
  auto* status = readOnlyTextEdit(statusText(), 190);
  auto* daemonSummary = readOnlyTextEdit(
    QStringLiteral("No detector_status query yet."), 125
  );
  auto* templateSummary = readOnlyTextEdit(
    QStringLiteral("No template_status query yet."), 165
  );
  auto* authSummary = readOnlyTextEdit(
    QStringLiteral(
      "Auth is not queried automatically because it consumes retries."
    ), 85
  );
  auto* daemonResponse = readOnlyTextEdit(
    QStringLiteral("Socket: %1\n\nNo daemon query yet.")
      .arg(runtimeSocketPath()), 140
  );

  auto* statusButtons = new QHBoxLayout();
  auto* refreshButton = new QPushButton(QStringLiteral("Refresh local status"));
  auto* refreshDaemonButton =
    new QPushButton(QStringLiteral("Refresh daemon panels"));
  auto* detectorButton =
    new QPushButton(QStringLiteral("Query detector_status"));
  auto* templateButton =
    new QPushButton(QStringLiteral("Query template_status"));
  auto* testAuthButton = new QPushButton(QStringLiteral("Test face unlock"));
  statusButtons->addWidget(refreshButton);
  statusButtons->addWidget(refreshDaemonButton);
  statusButtons->addWidget(detectorButton);
  statusButtons->addWidget(templateButton);
  statusButtons->addWidget(testAuthButton);
  statusButtons->addStretch();

  auto addSection = [statusLayout](const QString& name, QWidget* widget) {
    auto* label = new QLabel(name);
    QFont font = label->font();
    font.setBold(true);
    label->setFont(font);
    statusLayout->addWidget(label);
    statusLayout->addWidget(widget);
  };

  statusLayout->addWidget(status);
  statusLayout->addLayout(statusButtons);
  addSection(QStringLiteral("Daemon detector summary"), daemonSummary);
  addSection(QStringLiteral("Template status summary"), templateSummary);
  addSection(QStringLiteral("Auth safety status"), authSummary);
  addSection(QStringLiteral("Raw daemon response"), daemonResponse);
  statusLayout->addStretch();
  tabs->addTab(scrollable(statusTab), QStringLiteral("Status"));

  auto* enrollmentTab = new QWidget();
  auto* enrollmentLayout = new QVBoxLayout(enrollmentTab);
  auto* enrollmentConsent = new QCheckBox(QStringLiteral(
    "I consent to local camera processing and in-memory face embeddings."
  ));
  enrollmentConsent->setToolTip(QStringLiteral(
    "Saving the encrypted profile requires a second confirmation."
  ));

  auto* previewFrame = new QFrame();
  previewFrame->setObjectName(QStringLiteral("scannerContainer"));
  previewFrame->setFrameShape(QFrame::StyledPanel);
  previewFrame->setMinimumHeight(330);
  previewFrame->setStyleSheet(QStringLiteral(
    "QFrame#scannerContainer { background-color: #0b0f10; border: 1px solid #263a31; "
    "border-radius: 6px; } QLabel { color: #eeeeee; }"
  ));
  auto* previewLayout = new QVBoxLayout(previewFrame);
  auto* scanner = new ScannerWidget();
  auto* previewText = new QLabel(QStringLiteral(
    "The camera opens during enrollment. No photos or video are saved."
  ));
  previewText->setAlignment(Qt::AlignCenter);
  previewText->setWordWrap(true);
  previewLayout->addWidget(scanner, 1);
  previewLayout->addWidget(previewText);

  auto* enrollmentProgress = new QProgressBar();
  enrollmentProgress->setRange(0, 100);
  enrollmentProgress->setValue(0);
  enrollmentProgress->setFormat(QStringLiteral("Enrollment profile: %p%"));
  auto* enrollmentState = new QLabel(QStringLiteral("State: idle"));
  auto* guidance = new QLabel(QStringLiteral(
    "Confirm consent, then look at the camera and start enrollment."
  ));
  guidance->setWordWrap(true);
  QFont guidanceFont = guidance->font();
  guidanceFont.setPointSize(12);
  guidanceFont.setBold(true);
  guidance->setFont(guidanceFont);

  auto* enrollmentButtons = new QHBoxLayout();
  auto* startEnrollment = new QPushButton(QStringLiteral("Start enrollment"));
  auto* captureSample = new QPushButton(QStringLiteral("Capture now"));
  auto* refreshEnrollment = new QPushButton(QStringLiteral("Refresh progress"));
  auto* cancelEnrollment =
    new QPushButton(QStringLiteral("Cancel and erase samples"));
  auto* commitEnrollment =
    new QPushButton(QStringLiteral("Save encrypted profile"));
  startEnrollment->setEnabled(false);
  captureSample->setEnabled(false);
  cancelEnrollment->setEnabled(false);
  commitEnrollment->setEnabled(false);
  enrollmentButtons->addWidget(startEnrollment);
  enrollmentButtons->addWidget(captureSample);
  enrollmentButtons->addWidget(refreshEnrollment);
  enrollmentButtons->addWidget(cancelEnrollment);
  enrollmentButtons->addWidget(commitEnrollment);
  enrollmentButtons->addStretch();

  auto* poseLabel = new QLabel(QStringLiteral("Pose coverage"));
  QFont sectionFont = poseLabel->font();
  sectionFont.setBold(true);
  poseLabel->setFont(sectionFont);
  auto* poseRow = new QHBoxLayout();
  auto* centerPose = new QCheckBox(QStringLiteral("Center"));
  auto* leftPose = new QCheckBox(QStringLiteral("Left"));
  auto* rightPose = new QCheckBox(QStringLiteral("Right"));
  auto* upPose = new QCheckBox(QStringLiteral("Up"));
  auto* downPose = new QCheckBox(QStringLiteral("Down"));
  for (QCheckBox* box : {centerPose, leftPose, rightPose, upPose, downPose}) {
    box->setEnabled(false);
    poseRow->addWidget(box);
  }
  poseRow->addStretch();

  auto* qualityLabel = new QLabel(QStringLiteral("Last-frame quality"));
  qualityLabel->setFont(sectionFont);
  auto* qualityRow = new QHBoxLayout();
  auto* lightingQuality = new QCheckBox(QStringLiteral("Exposure OK"));
  auto* sharpnessQuality = new QCheckBox(QStringLiteral("Sharpness OK"));
  auto* faceQuality = new QCheckBox(QStringLiteral("Single face + size OK"));
  auto* poseQuality = new QCheckBox(QStringLiteral("All poses ready"));
  auto* templateQuality =
    new QCheckBox(QStringLiteral("Encrypted profile saved"));
  for (QCheckBox* box :
       {lightingQuality, sharpnessQuality, faceQuality,
        poseQuality, templateQuality}) {
    box->setEnabled(false);
    qualityRow->addWidget(box);
  }
  qualityRow->addStretch();

  auto* metrics = new QLabel(QStringLiteral(
    "No enrollment frame evaluated yet."
  ));
  metrics->setWordWrap(true);
  auto* enrollmentResponse = readOnlyTextEdit(
    QStringLiteral("No enrollment operation yet."), 130
  );
  auto* diagnosticsToggle = new QPushButton(QStringLiteral("Show enrollment diagnostics"));
  diagnosticsToggle->setCheckable(true);
  metrics->hide();
  enrollmentResponse->hide();
  QObject::connect(diagnosticsToggle, &QPushButton::toggled,
    [metrics, enrollmentResponse](bool visible) {
      metrics->setVisible(visible);
      enrollmentResponse->setVisible(visible);
    });

  enrollmentLayout->addWidget(enrollmentConsent);
  enrollmentLayout->addWidget(previewFrame);
  enrollmentLayout->addWidget(enrollmentProgress);
  enrollmentLayout->addWidget(enrollmentState);
  enrollmentLayout->addWidget(guidance);
  enrollmentLayout->addLayout(enrollmentButtons);
  enrollmentLayout->addWidget(poseLabel);
  enrollmentLayout->addLayout(poseRow);
  enrollmentLayout->addWidget(qualityLabel);
  enrollmentLayout->addLayout(qualityRow);
  enrollmentLayout->addWidget(diagnosticsToggle);
  enrollmentLayout->addWidget(metrics);
  enrollmentLayout->addWidget(enrollmentResponse);
  enrollmentLayout->addStretch();
  tabs->addTab(scrollable(enrollmentTab), QStringLiteral("Enrollment"));

  auto* privacyTab = new QWidget();
  auto* privacyLayout = new QVBoxLayout(privacyTab);
  auto* consent = readOnlyTextEdit(consentText(), 300);
  auto* privacyButtons = new QHBoxLayout();
  auto* understandButton = new QPushButton(QStringLiteral("I understand"));
  auto* brightnessButton =
    new QPushButton(QStringLiteral("Brightness assist information"));
  auto* forgetButton = new QPushButton(QStringLiteral("Forget me"));
  auto* closeButton = new QPushButton(QStringLiteral("Close"));
  privacyButtons->addWidget(understandButton);
  privacyButtons->addWidget(brightnessButton);
  privacyButtons->addWidget(forgetButton);
  privacyButtons->addStretch();
  privacyButtons->addWidget(closeButton);
  privacyLayout->addWidget(consent);
  privacyLayout->addLayout(privacyButtons);
  privacyLayout->addStretch();
  tabs->addTab(scrollable(privacyTab), QStringLiteral("Privacy"));

  const EnrollmentUi enrollmentUi{
    enrollmentConsent,
    enrollmentProgress,
    enrollmentState,
    guidance,
    metrics,
    previewText,
    scanner,
    enrollmentResponse,
    centerPose,
    leftPose,
    rightPose,
    upPose,
    downPose,
    lightingQuality,
    sharpnessQuality,
    faceQuality,
    poseQuality,
    templateQuality,
    startEnrollment,
    captureSample,
    refreshEnrollment,
    cancelEnrollment,
    commitEnrollment,
  };

  auto* captureTimer = new QTimer(&window);
  captureTimer->setInterval(300);

  auto processEnrollment = [
    client,
    enrollmentUi,
    captureTimer,
    status,
    templateSummary
  ](const QString& response) {
    const EnrollmentSnapshot snapshot = parseEnrollmentResponse(response);
    applyEnrollmentSnapshot(snapshot, enrollmentUi);

    const bool keepCapturing = snapshot.operationValid &&
      (snapshot.state == QStringLiteral("collecting") ||
       snapshot.state == QStringLiteral("validating")) &&
      snapshot.reason != QStringLiteral("enrollment_camera_failed") &&
      snapshot.reason != QStringLiteral("enrollment_camera_lease_ended");
    if (!keepCapturing) captureTimer->stop();

    if (snapshot.state == QStringLiteral("committed")) {
      refreshStatus(status);
      client->request(QStringLiteral("template_status"),
        [templateSummary](const QString& response) {
          templateSummary->setPlainText(templateStatusSummary(response));
        });
    }
  };

  QObject::connect(captureTimer, &QTimer::timeout, [client, processEnrollment]() {
    client->request(QStringLiteral("enrollment_capture"), processEnrollment);
  });

  QObject::connect(startEnrollment, &QPushButton::clicked, [
    client,
    startEnrollment,
    enrollmentConsent,
    captureTimer,
    processEnrollment,
    &window
  ]() {
    if (!enrollmentConsent->isChecked()) {
      QMessageBox::warning(
        &window,
        QStringLiteral("Consent required"),
        QStringLiteral(
          "Read the Privacy tab and confirm local biometric processing first."
        )
      );
      return;
    }
    startEnrollment->setEnabled(false);
    if (!client->request(QStringLiteral("enrollment_start"),
      [processEnrollment, captureTimer, enrollmentConsent](const QString& response) {
        const auto snapshot = parseEnrollmentResponse(response);
        processEnrollment(response);
        if (snapshot.ok && enrollmentConsent->isChecked() &&
            snapshot.state == QStringLiteral("collecting"))
          captureTimer->start();
      })) startEnrollment->setEnabled(enrollmentConsent->isChecked());
  });

  QObject::connect(captureSample, &QPushButton::clicked, [client, processEnrollment]() {
    client->request(QStringLiteral("enrollment_capture"), processEnrollment);
  });

  QObject::connect(refreshEnrollment, &QPushButton::clicked, [
    client,
    enrollmentConsent,
    captureTimer,
    processEnrollment
  ]() {
    client->request(QStringLiteral("enrollment_status"),
      [processEnrollment, captureTimer, enrollmentConsent](const QString& response) {
        const auto snapshot = parseEnrollmentResponse(response);
        processEnrollment(response);
        if (snapshot.ok && enrollmentConsent->isChecked() &&
            (snapshot.state == QStringLiteral("collecting") ||
                            snapshot.state == QStringLiteral("validating")))
          captureTimer->start();
      });
  });

  QObject::connect(cancelEnrollment, &QPushButton::clicked, [
    client,
    captureTimer,
    processEnrollment
  ]() {
    captureTimer->stop();
    client->request(QStringLiteral("enrollment_cancel"), processEnrollment);
  });

  QObject::connect(commitEnrollment, &QPushButton::clicked, [
    client,
    processEnrollment,
    &window
  ]() {
    const QMessageBox::StandardButton answer = QMessageBox::question(
      &window,
      QStringLiteral("Save encrypted face profile"),
      QStringLiteral(
        "Save the completed biometric profile using the current local "
        "development key?\n\nThe setup flow validates authentication before PAM opt-in."
      ),
      QMessageBox::Save | QMessageBox::Cancel,
      QMessageBox::Cancel
    );
    if (answer != QMessageBox::Save) return;
    client->request(QStringLiteral("enrollment_commit"), processEnrollment);
  });

  QObject::connect(enrollmentConsent, &QCheckBox::toggled, [
    client,
    captureTimer,
    processEnrollment,
    startEnrollment,
    captureSample,
    commitEnrollment
  ](bool checked) {
    if (!checked) {
      captureTimer->stop();
      client->request(QStringLiteral("enrollment_cancel"), processEnrollment);
    }
    const bool workflowInactive =
      !captureSample->isEnabled() && !commitEnrollment->isEnabled();
    startEnrollment->setEnabled(checked && workflowInactive);
  });

  QObject::connect(refreshButton, &QPushButton::clicked, [status]() {
    refreshStatus(status);
  });

  QObject::connect(refreshDaemonButton, &QPushButton::clicked, [
    client,
    daemonSummary,
    templateSummary,
    authSummary,
    daemonResponse
  ]() {
    refreshDaemonPanels(
      client,
      daemonSummary,
      templateSummary,
      authSummary,
      daemonResponse
    );
  });

  QObject::connect(detectorButton, &QPushButton::clicked, [
    client,
    daemonSummary,
    daemonResponse
  ]() {
    client->request(QStringLiteral("detector_status"),
      [daemonSummary, daemonResponse](const QString& response) {
        daemonSummary->setPlainText(detectorStatusSummary(response));
        daemonResponse->setPlainText(response);
      });
  });

  QObject::connect(templateButton, &QPushButton::clicked, [
    client,
    templateSummary,
    daemonResponse
  ]() {
    client->request(QStringLiteral("template_status"),
      [templateSummary, daemonResponse](const QString& response) {
        templateSummary->setPlainText(templateStatusSummary(response));
        daemonResponse->setPlainText(response);
      });
  });

  QObject::connect(testAuthButton, &QPushButton::clicked, [=, &window]() {
    if (captureTimer->isActive()) {
      authSummary->setPlainText(QStringLiteral("Finish or cancel enrollment before testing."));
      return;
    }
    if (QMessageBox::question(&window, QStringLiteral("Test face unlock"),
          QStringLiteral("Look at the camera. This opens it for a bounded verification attempt."))
        != QMessageBox::Yes) return;
    testAuthButton->setEnabled(false);
    authSummary->setPlainText(QStringLiteral("Looking for you…"));
    if (!client->request(QStringLiteral("auth"), [=](const QString& response) {
      testAuthButton->setEnabled(true);
      authSummary->setPlainText(response);
    })) testAuthButton->setEnabled(true);
  });

  QObject::connect(understandButton, &QPushButton::clicked, [
    enrollmentConsent,
    tabs
  ]() {
    enrollmentConsent->setChecked(true);
    tabs->setCurrentIndex(1);
  });

  QObject::connect(brightnessButton, &QPushButton::clicked, [&window]() {
    QMessageBox::information(
      &window,
      QStringLiteral("Brightness assistance"),
      QStringLiteral(
        "Brightness assistance is not implemented.\n\n"
        "A future lock-screen integration may request temporary screen "
        "illumination only with explicit ownership, bounded duration, and "
        "guaranteed restoration."
      )
    );
  });

  QObject::connect(forgetButton, &QPushButton::clicked, [
    client,
    &window,
    status,
    templateSummary,
    captureTimer,
    processEnrollment
  ]() {
    captureTimer->stop();
    client->request(QStringLiteral("enrollment_cancel"),
      [=, &window](const QString& response) {
        processEnrollment(response);
        forgetMe(&window, status);
        client->request(QStringLiteral("template_status"),
          [templateSummary](const QString& response) {
            templateSummary->setPlainText(templateStatusSummary(response));
          });
      });
  });

  QObject::connect(closeButton, &QPushButton::clicked, &window, &QWidget::close);

  QObject::connect(&app, &QCoreApplication::aboutToQuit, [captureTimer, enrollmentConsent]() {
    if (captureTimer->isActive() || enrollmentConsent->isChecked()) {
      captureTimer->stop();
      (void)queryDaemonOperation(QStringLiteral("enrollment_cancel"));
    }
  });

  window.resize(1040, 760);
  window.setMinimumSize(820, 600);
  tabs->setCurrentIndex(1);
  window.show();
  if (argc == 3 && std::string(argv[1]) == "--render-window") {
    QTimer::singleShot(50, &window, [&]() {
      app.exit(window.grab().save(QString::fromLocal8Bit(argv[2])) ? 0 : 1);
    });
  }
  return app.exec();
}

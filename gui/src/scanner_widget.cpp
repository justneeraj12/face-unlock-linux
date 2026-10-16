#include "scanner_widget.h"

#include <QApplication>
#include <QColor>
#include <QFileInfo>
#include <QElapsedTimer>
#include <QImage>
#include <QPainter>
#include <QPaintEvent>
#include <QPen>
#include <QShowEvent>

#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>

namespace face_unlock_gui {
namespace {

constexpr int kAnimationIntervalMs = 50;
constexpr double kPi = 3.14159265358979323846;

double clamp01(double value) {
  return std::clamp(value, 0.0, 1.0);
}

double smoothstep(double value) {
  const double x = clamp01(value);
  return x * x * (3.0 - 2.0 * x);
}

double gaussian(double x, double y, double cx, double cy, double spread) {
  const double dx = x - cx;
  const double dy = y - cy;
  return std::exp(-(dx * dx + dy * dy) / spread);
}

QColor mixed(const QColor& first, const QColor& second, double amount) {
  const double t = clamp01(amount);
  return QColor(
    static_cast<int>(first.red() + (second.red() - first.red()) * t),
    static_cast<int>(first.green() + (second.green() - first.green()) * t),
    static_cast<int>(first.blue() + (second.blue() - first.blue()) * t),
    static_cast<int>(first.alpha() + (second.alpha() - first.alpha()) * t)
  );
}

}  // namespace

ScannerWidget::ScannerWidget(QWidget* parent) : QWidget(parent) {
  setAccessibleName(QStringLiteral("Face profile scanner visualization"));
  setMinimumHeight(270);
  setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
  buildPointCloud();
  timer_.setInterval(kAnimationIntervalMs);
  timer_.setTimerType(Qt::CoarseTimer);
  connect(&timer_, &QTimer::timeout, this, [this]() {
    if (!fixedPhase_) phase_ = std::fmod(phase_ + 0.025, 1.0);
    update();
  });
}

void ScannerWidget::setScannerState(State state) {
  if (state_ == state) return;
  state_ = state;
  fixedPhase_ = false;
  updateTimer();
  update();
}

void ScannerWidget::setProgress(int progress) {
  const int bounded = std::clamp(progress, 0, 100);
  if (progress_ == bounded) return;
  progress_ = bounded;
  update();
}

void ScannerWidget::setGuidance(const QString& guidance) {
  const QString normalized = guidance.trimmed().toUpper();
  if (guidance_ == normalized) return;
  guidance_ = normalized.isEmpty() ? QStringLiteral("READY") : normalized;
  setAccessibleDescription(stateLabel() + QStringLiteral(". ") + guidance_);
  update();
}

void ScannerWidget::setPoseSignal(double yaw, double pitchDelta) {
  const double boundedYaw = std::isfinite(yaw)
    ? std::clamp(yaw, -0.32, 0.32)
    : 0.0;
  const double boundedPitch = std::isfinite(pitchDelta)
    ? std::clamp(pitchDelta, -0.09, 0.09)
    : 0.0;
  if (std::abs(poseYaw_ - boundedYaw) < 0.001 &&
      std::abs(posePitchDelta_ - boundedPitch) < 0.001) {
    return;
  }
  poseYaw_ = boundedYaw;
  posePitchDelta_ = boundedPitch;
  update();
}

void ScannerWidget::setAnimationPhaseForTest(double phase) {
  phase_ = clamp01(phase);
  fixedPhase_ = true;
  timer_.stop();
  update();
}

QSize ScannerWidget::sizeHint() const {
  return QSize(760, 330);
}

QSize ScannerWidget::minimumSizeHint() const {
  return QSize(420, 250);
}

void ScannerWidget::showEvent(QShowEvent* event) {
  QWidget::showEvent(event);
  updateTimer();
}

void ScannerWidget::hideEvent(QHideEvent* event) {
  timer_.stop();
  QWidget::hideEvent(event);
}

bool ScannerWidget::shouldAnimate() const {
  return state_ == State::Scanning || state_ == State::Validating;
}

void ScannerWidget::updateTimer() {
  const bool reduceMotion = qEnvironmentVariableIntValue(
    "FACE_UNLOCK_REDUCE_MOTION"
  ) == 1;
  if (isVisible() && shouldAnimate() && !fixedPhase_ && !reduceMotion) {
    if (!timer_.isActive()) timer_.start();
  } else {
    timer_.stop();
  }
}

QString ScannerWidget::stateLabel() const {
  switch (state_) {
    case State::Idle: return QStringLiteral("FACE FIELD / STANDBY");
    case State::Scanning: return QStringLiteral("PROFILE ACQUISITION");
    case State::Validating: return QStringLiteral("IDENTITY CONSISTENCY");
    case State::Complete: return QStringLiteral("LOCAL PROFILE SEALED");
    case State::Error: return QStringLiteral("SIGNAL LOST / PASSWORD READY");
  }
  return QStringLiteral("FACE FIELD / LOCAL");
}

void ScannerWidget::buildPointCloud() {
  points_.clear();
  points_.reserve(1025);

  constexpr int columns = 41;
  constexpr int rows = 25;
  for (int row = 0; row < rows; ++row) {
    const double y = -0.82 + 1.64 * row / static_cast<double>(rows - 1);
    for (int column = 0; column < columns; ++column) {
      const double x = -1.35 + 2.70 * column /
        static_cast<double>(columns - 1);

      const double faceY = y * 1.18;
      const double jawWidth = 0.69 - 0.13 * std::max(0.0, faceY - 0.22);
      const double ellipse = (x * x) / (jawWidth * jawWidth) +
        (faceY * faceY) / (0.88 * 0.88);
      const double dome = std::sqrt(std::max(0.0, 1.0 - ellipse));
      const double nose = 0.38 * gaussian(x, faceY, 0.0, 0.00, 0.050);
      const double brow = 0.07 * gaussian(x, faceY, 0.0, -0.30, 0.22);
      const double eyeLeft = 0.15 * gaussian(x, faceY, -0.25, -0.18, 0.024);
      const double eyeRight = 0.15 * gaussian(x, faceY, 0.25, -0.18, 0.024);
      const double mouth = 0.09 * gaussian(x, faceY, 0.0, 0.43, 0.042);
      const double cheekLeft = 0.10 * gaussian(x, faceY, -0.34, 0.12, 0.10);
      const double cheekRight = 0.10 * gaussian(x, faceY, 0.34, 0.12, 0.10);
      const double pressure = ellipse <= 1.0
        ? 0.68 * dome + nose + brow + cheekLeft + cheekRight -
          eyeLeft - eyeRight - mouth
        : 0.0;
      points_.push_back(FacePoint{
        x,
        y,
        std::max(0.0, pressure),
      });
    }
  }
}

void ScannerWidget::paintEvent(QPaintEvent* event) {
  Q_UNUSED(event)

  QPainter painter(this);
  painter.setRenderHint(QPainter::Antialiasing, false);

  const QRectF bounds = rect();
  // Shared with Nocturne's default NOC palette. Keep these local so the
  // enrollment client has no runtime dependency on the desktop shell.
  const QColor background(7, 9, 10);
  const QColor panel(11, 15, 16);
  const QColor line(27, 41, 37);
  const QColor text(167, 184, 177);
  const QColor muted(77, 93, 88);
  const QColor accent(95, 143, 118);
  const QColor accent2(71, 116, 99);
  const QColor copper(185, 110, 71);
  const QColor danger(199, 92, 102);
  const QColor cream(255, 240, 212);

  painter.fillRect(bounds, background);
  painter.fillRect(bounds.adjusted(1, 1, -1, -1), panel);

  QColor grid = line;
  grid.setAlpha(82);
  painter.setPen(QPen(grid, 1));
  const int gridStep = 32;
  for (int x = 0; x < width(); x += gridStep) painter.drawLine(x, 0, x, height());
  for (int y = 0; y < height(); y += gridStep) painter.drawLine(0, y, width(), y);

  const double activeProgress = progress_ / 100.0;
  double morph = 0.04;
  if (state_ == State::Scanning) morph = 0.16 + 0.72 * activeProgress;
  if (state_ == State::Validating) morph = 0.92;
  if (state_ == State::Complete) morph = 1.0;
  if (state_ == State::Error) morph = 0.12;
  morph = smoothstep(morph);

  const double pulse = 0.5 + 0.5 * std::sin(phase_ * 2.0 * kPi);
  const double idleDrift = shouldAnimate()
    ? 0.018 * std::sin(phase_ * 2.0 * kPi)
    : 0.0;
  const double yaw = poseYaw_ * 1.45 + idleDrift;
  const double cosine = std::cos(yaw);
  const double sine = std::sin(yaw);
  const QPointF center(
    width() * 0.5,
    height() * 0.53 - posePitchDelta_ * height() * 0.70
  );
  const double scale = std::min(width() * 0.24, height() * 0.35);

  std::array<QVector<QPointF>, 5> buckets;
  for (auto& bucket : buckets) bucket.reserve(points_.size() / 5 + 16);

  for (const FacePoint& point : points_) {
    const double z = point.depth * morph;
    const double rx = point.x * cosine + z * sine;
    const double rz = -point.x * sine + z * cosine;
    const double perspective = 1.0 / (1.24 - 0.27 * rz);
    const double px = center.x() + rx * scale * perspective;
    const double py = center.y() + point.y * scale * perspective;
    const int bucket = std::clamp(
      static_cast<int>(z * 5.0), 0, 4
    );
    buckets[static_cast<std::size_t>(bucket)].append(QPointF(px, py));
  }

  const QColor activeColor = state_ == State::Complete
    ? cream
    : (state_ == State::Error ? danger : accent);
  for (std::size_t index = 0; index < buckets.size(); ++index) {
    const double depth = index / 4.0;
    QColor color = mixed(muted, activeColor, 0.08 + 0.92 * depth);
    color.setAlpha(120 + static_cast<int>(125 * depth));
    painter.setPen(QPen(color, 1.0 + depth * 1.7, Qt::SolidLine, Qt::RoundCap));
    painter.drawPoints(buckets[index]);
  }

  if (shouldAnimate()) {
    const double scanY = center.y() - scale * 0.82 +
      (1.64 * scale * phase_);
    QColor scan = mixed(accent, copper, pulse);
    scan.setAlpha(185);
    painter.setPen(QPen(scan, 1));
    painter.drawLine(
      QPointF(center.x() - scale * 1.36, scanY),
      QPointF(center.x() + scale * 1.36, scanY)
    );
  }

  const QRectF fieldFrame(
    center.x() - scale * 1.40,
    center.y() - scale * 0.86,
    scale * 2.80,
    scale * 1.72
  );
  QColor fieldLine = state_ == State::Error ? danger : accent2;
  fieldLine.setAlpha(110);
  painter.setPen(QPen(fieldLine, 1));
  painter.drawRect(fieldFrame);

  painter.setRenderHint(QPainter::Antialiasing, true);
  const QRectF frame = bounds.adjusted(18, 18, -18, -18);
  const double corner = 24.0;
  painter.setPen(QPen(state_ == State::Error ? danger : accent2, 1.25));
  painter.drawLine(frame.topLeft(), frame.topLeft() + QPointF(corner, 0));
  painter.drawLine(frame.topLeft(), frame.topLeft() + QPointF(0, corner));
  painter.drawLine(frame.topRight(), frame.topRight() - QPointF(corner, 0));
  painter.drawLine(frame.topRight(), frame.topRight() + QPointF(0, corner));
  painter.drawLine(frame.bottomLeft(), frame.bottomLeft() + QPointF(corner, 0));
  painter.drawLine(frame.bottomLeft(), frame.bottomLeft() - QPointF(0, corner));
  painter.drawLine(frame.bottomRight(), frame.bottomRight() - QPointF(corner, 0));
  painter.drawLine(frame.bottomRight(), frame.bottomRight() - QPointF(0, corner));

  QFont labelFont = font();
  labelFont.setFamilies({
    QStringLiteral("MesloLGS Nerd Font Mono"),
    QStringLiteral("Monospace")
  });
  labelFont.setStyleHint(QFont::Monospace);
  labelFont.setLetterSpacing(QFont::AbsoluteSpacing, 1.2);
  labelFont.setPointSizeF(std::max(8.0, labelFont.pointSizeF() - 1.0));
  painter.setFont(labelFont);
  painter.setPen(text);
  painter.drawText(
    QRectF(28, 22, width() - 56, 24),
    Qt::AlignLeft | Qt::AlignVCenter,
    QStringLiteral("NOC://LOCAL_BIOMETRIC  /  CPU  /  PRIVATE")
  );
  painter.setPen(accent2);
  painter.drawText(
    QRectF(28, 22, width() - 56, 24),
    Qt::AlignRight | Qt::AlignVCenter,
    QStringLiteral("YAW %1  /  PITCH %2")
      .arg(poseYaw_, 0, 'f', 2)
      .arg(posePitchDelta_, 0, 'f', 2)
  );
  painter.setPen(muted);
  painter.drawText(
    QRectF(28, height() - 48, width() - 56, 24),
    Qt::AlignLeft | Qt::AlignVCenter,
    stateLabel()
  );
  painter.setPen(activeColor);
  painter.drawText(
    QRectF(28, height() - 48, width() - 56, 24),
    Qt::AlignRight | Qt::AlignVCenter,
    QStringLiteral("%1%").arg(progress_, 3, 10, QLatin1Char('0'))
  );

  QFont guidanceFont = labelFont;
  guidanceFont.setPointSizeF(labelFont.pointSizeF() + 1.5);
  guidanceFont.setBold(true);
  painter.setFont(guidanceFont);
  painter.setPen(activeColor);
  painter.drawText(
    QRectF(28, 50, width() - 56, 30),
    Qt::AlignHCenter | Qt::AlignVCenter,
    guidance_
  );
}

bool renderScannerPreview(const QString& path) {
  if (path.isEmpty()) return false;
  ScannerWidget scanner;
  scanner.resize(960, 540);
  scanner.setScannerState(ScannerWidget::State::Scanning);
  scanner.setProgress(68);
  scanner.setGuidance(QStringLiteral("TURN SLIGHTLY LEFT"));
  scanner.setPoseSignal(-0.18, 0.01);
  scanner.setAnimationPhaseForTest(0.125);

  QImage image(scanner.size(), QImage::Format_ARGB32_Premultiplied);
  image.fill(Qt::transparent);
  QPainter painter(&image);
  scanner.render(&painter);
  painter.end();
  return image.save(path, "PNG");
}

int scannerWidgetSelfTest() {
  ScannerWidget scanner;
  if (scanner.minimumSizeHint().width() < 320) return 1;
  scanner.setScannerState(ScannerWidget::State::Validating);
  scanner.setProgress(140);
  scanner.setGuidance(QStringLiteral("validation"));
  scanner.setAnimationPhaseForTest(0.5);

  QImage image(640, 360, QImage::Format_ARGB32_Premultiplied);
  image.fill(Qt::transparent);
  scanner.resize(image.size());
  QPainter painter(&image);
  scanner.render(&painter);
  painter.end();

  if (image.isNull()) return 2;
  if (image.pixelColor(image.width() / 2, image.height() / 2).alpha() == 0) {
    return 3;
  }
  return 0;
}

int scannerWidgetBenchmark(int frames) {
  if (frames < 1 || frames > 10000) return 2;
  ScannerWidget scanner;
  scanner.resize(960, 540);
  scanner.setScannerState(ScannerWidget::State::Scanning);
  scanner.setProgress(68);
  scanner.setGuidance(QStringLiteral("TURN SLIGHTLY LEFT"));

  QImage image(scanner.size(), QImage::Format_ARGB32_Premultiplied);
  QElapsedTimer elapsed;
  elapsed.start();
  for (int frame = 0; frame < frames; ++frame) {
    scanner.setAnimationPhaseForTest(
      frame / static_cast<double>(std::max(1, frames - 1))
    );
    image.fill(Qt::transparent);
    QPainter painter(&image);
    scanner.render(&painter);
  }
  const double totalMs = elapsed.nsecsElapsed() / 1000000.0;
  std::cout << "scanner_benchmark_status: ok\n"
            << "frames: " << frames << '\n'
            << "width: " << image.width() << '\n'
            << "height: " << image.height() << '\n'
            << "total_ms: " << totalMs << '\n'
            << "mean_ms_per_frame: " << totalMs / frames << '\n'
            << "active_fps_cap: " << 1000 / kAnimationIntervalMs << '\n';
  return 0;
}

}  // namespace face_unlock_gui

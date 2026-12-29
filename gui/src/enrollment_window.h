#pragma once
#include "daemon_client.h"
#include <QWidget>

class QCheckBox;
class QCloseEvent;
class QLabel;
class QProgressBar;
class QPushButton;
class QTimer;
class QImage;
class QJsonObject;

namespace face_unlock_gui {
QImage decodeEnrollmentPreview(const QJsonObject& response);
class EnrollmentWindow final : public QWidget {
public:
  explicit EnrollmentWindow(QString socketPath = {}, QWidget* parent = nullptr);
protected:
  void closeEvent(QCloseEvent* event) override;
private:
  enum class Page { Welcome, Prepare, Capture, Review, Done, Error };
  void showPage(Page page);
  void startEnrollment();
  void receiveEnrollment(const QString& response);
  void cancelEnrollment(bool closeAfter = false);
  void showTools();
  void showPrivacy();
  void forgetProfile();
  void setHeading(const QString& title, const QString& detail);
  DaemonClient* client_;
  QTimer* captureTimer_;
  Page page_ = Page::Welcome;
  bool ownsSession_ = false;
  bool cancelling_ = false;
  bool requestPending_ = false;
  bool closeAfterCancel_ = false;
  unsigned generation_ = 0;
  QString lastResponse_;
  QLabel* step_;
  QLabel* title_;
  QLabel* detail_;
  QLabel* feedback_;
  QLabel* camera_;
  QLabel* preview_;
  QCheckBox* consent_;
  QProgressBar* progress_;
  QPushButton* primary_;
  QPushButton* secondary_;
  QPushButton* tools_;
};
}  // namespace face_unlock_gui

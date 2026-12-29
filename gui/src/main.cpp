#include "daemon_client.h"
#include "enrollment_window.h"
#include "scanner_widget.h"
#include <QApplication>
#include <QTimer>
#include <sys/resource.h>
#include <sys/prctl.h>
#include <cstdio>

int main(int argc, char* argv[]) {
  const rlimit no_core{0, 0};
  // RLIMIT_CORE alone is ignored by piped crash collectors on Linux.
  if (::setrlimit(RLIMIT_CORE, &no_core) != 0 ||
      ::prctl(PR_SET_DUMPABLE, 0L, 0L, 0L, 0L) != 0 ||
      ::prctl(PR_GET_DUMPABLE, 0L, 0L, 0L, 0L) != 0) {
    std::fputs("Cannot disable core dumps; refusing to process biometric previews.\n", stderr);
    return 1;
  }
  if (argc == 2 && QString::fromLocal8Bit(argv[1]) == QStringLiteral("--self-test-enrollment-json")) {
    QCoreApplication app(argc, argv);
    return face_unlock_gui::enrollmentParserSelfTest();
  }
  QApplication app(argc, argv);
  app.setApplicationName(QStringLiteral("Face Unlock"));
  const QStringList args = app.arguments();
  // The experimental animation remains a development tool, not part of setup.
  if (args.contains(QStringLiteral("--self-test-scanner")))
    return face_unlock_gui::scannerWidgetSelfTest();
  if (args.size() == 3 && args[1] == QStringLiteral("--render-scanner"))
    return face_unlock_gui::renderScannerPreview(args[2]) ? 0 : 1;
  if (args.size() >= 2 && args[1] == QStringLiteral("--benchmark-scanner")) {
    bool ok = true;
    const int frames = args.size() == 3 ? args[2].toInt(&ok) : 300;
    return ok ? face_unlock_gui::scannerWidgetBenchmark(frames) : 2;
  }
  face_unlock_gui::EnrollmentWindow window;
  window.show();
  if (args.size() == 3 && args[1] == QStringLiteral("--render-window")) {
    QTimer::singleShot(50, &window, [&]() {
      app.exit(window.grab().save(args[2]) ? 0 : 1);
    });
  }
  return app.exec();
}

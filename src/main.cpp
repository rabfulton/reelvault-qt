#include "config.h"
#include "database.h"
#include "main_window.h"
#include "models.h"
#include "theme.h"
#include "utils.h"

#include <QApplication>
#include <QIcon>
#include <QMessageBox>

int main(int argc, char *argv[]) {
  QApplication app(argc, argv);
  QApplication::setApplicationName(QString::fromLatin1(reelvault::kAppName));
  QApplication::setDesktopFileName(QStringLiteral("reelvault-qt"));
  QApplication::setWindowIcon(QIcon(QStringLiteral(":/icons/reelvault.svg")));

  reelvault::theme::initialize();

  reelvault::AppPaths paths;
  if (!reelvault::utils::resolveAppPaths(paths)) {
    QMessageBox::critical(
        nullptr, QStringLiteral("ReelVault"),
        QStringLiteral("Failed to initialize application config/cache directories."));
    return 1;
  }

  reelvault::Config config;
  config.load(paths.configPath);
  reelvault::theme::apply(config);

  reelvault::Database db;
  if (!db.open(paths.dbPath, false)) {
    QMessageBox::critical(
        nullptr, QStringLiteral("ReelVault"),
        QStringLiteral("Failed to initialize database at:\n%1\n\n%2")
            .arg(paths.dbPath, db.lastError()));
    return 1;
  }

  reelvault::MainWindow window(config, db, paths);
  if (config.windowMaximized) {
    window.showMaximized();
  } else {
    window.show();
  }

  const int status = app.exec();
  db.close();
  config.save(paths.configPath);
  return status;
}

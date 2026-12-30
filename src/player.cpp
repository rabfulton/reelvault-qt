#include "player.h"

#include <QMessageBox>
#include <QProcess>

namespace reelvault::player {

bool launch(const QString &playerCommand, const QString &filePath,
            QWidget *parentWidget) {
  if (filePath.isEmpty()) {
    return false;
  }

  const QString cmd =
      playerCommand.trimmed().isEmpty() ? QStringLiteral("xdg-open")
                                        : playerCommand.trimmed();
  QStringList parts = QProcess::splitCommand(cmd);
  if (parts.isEmpty()) {
    parts.append(QStringLiteral("xdg-open"));
  }

  const QString program = parts.takeFirst();
  parts.append(filePath);

  if (!QProcess::startDetached(program, parts)) {
    QMessageBox::critical(
        parentWidget, QStringLiteral("ReelVault"),
        QStringLiteral("Failed to launch video player '%1'.\n\n"
                       "Check your settings to ensure the player command is "
                       "correct.")
            .arg(cmd));
    return false;
  }

  return true;
}

} // namespace reelvault::player

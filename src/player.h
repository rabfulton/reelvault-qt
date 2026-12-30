#pragma once

#include <QString>
#include <QWidget>

namespace reelvault::player {

/* Launch filePath using the configured external player command. */
bool launch(const QString &playerCommand, const QString &filePath,
            QWidget *parentWidget = nullptr);

} // namespace reelvault::player

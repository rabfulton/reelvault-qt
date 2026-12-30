#pragma once

#include "models.h"
#include <QMap>
#include <QString>
#include <QStringList>

namespace reelvault {

/* INI-style configuration compatible with GLib GKeyFile (~/.config/reelvault/config.ini). */
class Config {
public:
  Config();

  bool load(const QString &filePath);
  bool save(const QString &filePath) const;

  QString tmdbApiKey;
  QString tmdbLanguage;
  QString playerCommand;
  QStringList libraryPaths;

  ThemePreference themePreference = ThemePreference::System;
  QString colorScheme;  /* Named scheme id: system, dark, light, cappuccino, forest, tokyo-night, nord, gruvbox-dark, dracula, solarized-light, latte-cream */
  QString gtkThemeName; /* Preserved for backward compatibility with GTK3 config.ini */
  QString qtStyleName;  /* Optional Qt widget style override */

  bool windowGeometryValid = false;
  int windowWidth = 1200;
  int windowHeight = 800;
  int windowX = 0;
  int windowY = 0;
  bool windowMaximized = false;

  void setTmdbLanguage(const QString &language);
  void addLibraryPath(const QString &path);
  void removeLibraryPath(const QString &path);
  bool hasLibraryPath(const QString &path) const;

private:
  /* Preserve any unknown sections/keys when round-tripping an existing INI file. */
  QMap<QString, QMap<QString, QString>> m_extraEntries;
};

} // namespace reelvault

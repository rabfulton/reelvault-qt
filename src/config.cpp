#include "config.h"
#include "utils.h"

#include <QFile>
#include <QSaveFile>
#include <QTextStream>

namespace reelvault {

namespace {

bool parseBool(const QString &val, bool defaultValue = false) {
  const QString lower = val.trimmed().toLower();
  if (lower == QStringLiteral("true") || lower == QStringLiteral("1")) {
    return true;
  }
  if (lower == QStringLiteral("false") || lower == QStringLiteral("0")) {
    return false;
  }
  return defaultValue;
}

/* Decode minimal GKeyFile escape sequences if present in string values. */
QString unescapeKeyFileValue(const QString &raw) {
  QString out;
  out.reserve(raw.size());
  for (int i = 0; i < raw.size(); ++i) {
    if (raw.at(i) == QLatin1Char('\\') && i + 1 < raw.size()) {
      const QChar next = raw.at(i + 1);
      switch (next.unicode()) {
      case 's':
        out.append(QLatin1Char(' '));
        ++i;
        continue;
      case 'n':
        out.append(QLatin1Char('\n'));
        ++i;
        continue;
      case 't':
        out.append(QLatin1Char('\t'));
        ++i;
        continue;
      case 'r':
        out.append(QLatin1Char('\r'));
        ++i;
        continue;
      case '\\':
        out.append(QLatin1Char('\\'));
        ++i;
        continue;
      default:
        break;
      }
    }
    out.append(raw.at(i));
  }
  return out;
}

QString escapeKeyFileValue(const QString &val) {
  QString out;
  out.reserve(val.size());
  for (int i = 0; i < val.size(); ++i) {
    const QChar c = val.at(i);
    if (c == QLatin1Char('\\')) {
      out.append(QStringLiteral("\\\\"));
    } else if (c == QLatin1Char('\n')) {
      out.append(QStringLiteral("\\n"));
    } else if (c == QLatin1Char('\r')) {
      out.append(QStringLiteral("\\r"));
    } else if (c == QLatin1Char('\t')) {
      out.append(QStringLiteral("\\t"));
    } else if (i == 0 && c == QLatin1Char(' ')) {
      out.append(QStringLiteral("\\s"));
    } else {
      out.append(c);
    }
  }
  return out;
}

} // namespace

Config::Config()
    : tmdbLanguage(QString::fromLatin1(kTmdbDefaultLanguage)),
      playerCommand(QStringLiteral("xdg-open")),
      colorScheme(QStringLiteral("system")) {}

bool Config::load(const QString &filePath) {
  QFile file(filePath);
  if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
    return false;
  }

  m_extraEntries.clear();
  QMap<QString, QMap<QString, QString>> sections;
  QString currentSection;

  QTextStream in(&file);
  while (!in.atEnd()) {
    const QString line = in.readLine();
    const QString trimmed = line.trimmed();
    if (trimmed.isEmpty() || trimmed.startsWith(QLatin1Char('#')) ||
        trimmed.startsWith(QLatin1Char(';'))) {
      continue;
    }

    if (trimmed.startsWith(QLatin1Char('[')) &&
        trimmed.endsWith(QLatin1Char(']'))) {
      currentSection = trimmed.mid(1, trimmed.size() - 2).trimmed();
      continue;
    }

    const qsizetype eq = line.indexOf(QLatin1Char('='));
    if (eq <= 0 || currentSection.isEmpty()) {
      continue;
    }

    const QString key = line.left(eq).trimmed();
    /* Preserve trailing spaces if any, strip leading space right after '=' */
    QString rawVal = line.mid(eq + 1);
    while (rawVal.startsWith(QLatin1Char(' ')) ||
           rawVal.startsWith(QLatin1Char('\t'))) {
      rawVal.remove(0, 1);
    }
    sections[currentSection][key] = unescapeKeyFileValue(rawVal);
  }

  auto takeValue = [&](const QString &section, const QString &key,
                       QString &outVal) -> bool {
    auto secIt = sections.find(section);
    if (secIt == sections.end()) {
      return false;
    }
    auto keyIt = secIt->find(key);
    if (keyIt == secIt->end()) {
      return false;
    }
    outVal = keyIt.value();
    secIt->erase(keyIt);
    return true;
  };

  QString val;

  if (takeValue(QStringLiteral("tmdb"), QStringLiteral("api_key"), val)) {
    tmdbApiKey = val;
  }
  if (takeValue(QStringLiteral("tmdb"), QStringLiteral("language"), val)) {
    setTmdbLanguage(val);
  }

  if (takeValue(QStringLiteral("player"), QStringLiteral("command"), val)) {
    playerCommand = val;
  }

  if (takeValue(QStringLiteral("library"), QStringLiteral("paths"), val)) {
    libraryPaths.clear();
    if (!val.isEmpty()) {
      const QStringList parts = val.split(QLatin1Char(';'), Qt::SkipEmptyParts);
      for (const QString &p : parts) {
        addLibraryPath(p);
      }
    }
  }

  if (takeValue(QStringLiteral("ui"), QStringLiteral("theme"), val)) {
    bool ok = false;
    const int themeInt = val.trimmed().toInt(&ok);
    if (ok && themeInt >= static_cast<int>(ThemePreference::System) &&
        themeInt <= static_cast<int>(ThemePreference::Dark)) {
      themePreference = static_cast<ThemePreference>(themeInt);
    }
  }

  if (takeValue(QStringLiteral("ui"), QStringLiteral("color_scheme"), val)) {
    const QString s = val.trimmed().toLower();
    if (!s.isEmpty()) {
      colorScheme = s;
    }
  } else {
    if (themePreference == ThemePreference::Light) {
      colorScheme = QStringLiteral("light");
    } else if (themePreference == ThemePreference::Dark) {
      colorScheme = QStringLiteral("dark");
    } else {
      colorScheme = QStringLiteral("system");
    }
  }

  if (takeValue(QStringLiteral("ui"), QStringLiteral("gtk_theme"), val)) {
    gtkThemeName = val;
  }

  if (takeValue(QStringLiteral("ui"), QStringLiteral("qt_style"), val)) {
    qtStyleName = val;
  }

  QString wStr;
  QString hStr;
  const bool hasW =
      takeValue(QStringLiteral("ui"), QStringLiteral("window_width"), wStr);
  const bool hasH =
      takeValue(QStringLiteral("ui"), QStringLiteral("window_height"), hStr);
  if (hasW && hasH) {
    bool okW = false;
    bool okH = false;
    const int w = wStr.trimmed().toInt(&okW);
    const int h = hStr.trimmed().toInt(&okH);
    if (okW && okH && w > 0 && h > 0) {
      windowWidth = w;
      windowHeight = h;
      windowGeometryValid = true;
    }
  }

  QString xStr;
  QString yStr;
  const bool hasX =
      takeValue(QStringLiteral("ui"), QStringLiteral("window_x"), xStr);
  const bool hasY =
      takeValue(QStringLiteral("ui"), QStringLiteral("window_y"), yStr);
  if (hasX && hasY) {
    bool okX = false;
    bool okY = false;
    const int x = xStr.trimmed().toInt(&okX);
    const int y = yStr.trimmed().toInt(&okY);
    if (okX && okY) {
      windowX = x;
      windowY = y;
    }
  }

  if (takeValue(QStringLiteral("ui"), QStringLiteral("window_maximized"),
                val)) {
    windowMaximized = parseBool(val, false);
  }

  /* Preserve remaining unknown keys/sections */
  for (auto it = sections.cbegin(); it != sections.cend(); ++it) {
    if (!it.value().isEmpty()) {
      m_extraEntries[it.key()] = it.value();
    }
  }

  return true;
}

bool Config::save(const QString &filePath) const {
  QSaveFile file(filePath);
  if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
    return false;
  }

  QTextStream out(&file);

  auto writeExtraForSection = [&](const QString &section) {
    const auto it = m_extraEntries.constFind(section);
    if (it == m_extraEntries.constEnd()) {
      return;
    }
    for (auto kit = it->cbegin(); kit != it->cend(); ++kit) {
      out << kit.key() << "=" << escapeKeyFileValue(kit.value()) << "\n";
    }
  };

  /* [tmdb] */
  out << "[tmdb]\n";
  if (!tmdbApiKey.isEmpty()) {
    out << "api_key=" << escapeKeyFileValue(tmdbApiKey) << "\n";
  }
  out << "language="
      << escapeKeyFileValue(tmdbLanguage.isEmpty()
                                ? QString::fromLatin1(kTmdbDefaultLanguage)
                                : tmdbLanguage)
      << "\n";
  writeExtraForSection(QStringLiteral("tmdb"));
  out << "\n";

  /* [player] */
  out << "[player]\n";
  if (!playerCommand.isEmpty()) {
    out << "command=" << escapeKeyFileValue(playerCommand) << "\n";
  }
  writeExtraForSection(QStringLiteral("player"));
  out << "\n";

  /* [library] */
  if (!libraryPaths.isEmpty() ||
      m_extraEntries.contains(QStringLiteral("library"))) {
    out << "[library]\n";
    if (!libraryPaths.isEmpty()) {
      out << "paths=" << escapeKeyFileValue(libraryPaths.join(QLatin1Char(';')))
          << "\n";
    }
    writeExtraForSection(QStringLiteral("library"));
    out << "\n";
  }

  /* [ui] */
  out << "[ui]\n";
  out << "theme=" << static_cast<int>(themePreference) << "\n";
  out << "color_scheme="
      << escapeKeyFileValue(colorScheme.isEmpty() ? QStringLiteral("system")
                                                  : colorScheme)
      << "\n";
  out << "gtk_theme=" << escapeKeyFileValue(gtkThemeName) << "\n";
  if (!qtStyleName.isEmpty()) {
    out << "qt_style=" << escapeKeyFileValue(qtStyleName) << "\n";
  }
  if (windowGeometryValid && windowWidth > 0 && windowHeight > 0) {
    out << "window_width=" << windowWidth << "\n";
    out << "window_height=" << windowHeight << "\n";
    out << "window_x=" << windowX << "\n";
    out << "window_y=" << windowY << "\n";
  }
  out << "window_maximized=" << (windowMaximized ? "true" : "false") << "\n";
  writeExtraForSection(QStringLiteral("ui"));

  /* Any additional unknown sections */
  for (auto it = m_extraEntries.cbegin(); it != m_extraEntries.cend(); ++it) {
    const QString &sec = it.key();
    if (sec == QStringLiteral("tmdb") || sec == QStringLiteral("player") ||
        sec == QStringLiteral("library") || sec == QStringLiteral("ui")) {
      continue;
    }
    out << "\n[" << sec << "]\n";
    for (auto kit = it->cbegin(); kit != it->cend(); ++kit) {
      out << kit.key() << "=" << escapeKeyFileValue(kit.value()) << "\n";
    }
  }

  out.flush();
  return file.commit();
}

void Config::setTmdbLanguage(const QString &language) {
  tmdbLanguage = utils::normalizeTmdbLanguage(language);
}

void Config::addLibraryPath(const QString &path) {
  if (path.isEmpty() || libraryPaths.contains(path)) {
    return;
  }
  libraryPaths.append(path);
}

void Config::removeLibraryPath(const QString &path) {
  libraryPaths.removeAll(path);
}

bool Config::hasLibraryPath(const QString &path) const {
  return libraryPaths.contains(path);
}

} // namespace reelvault

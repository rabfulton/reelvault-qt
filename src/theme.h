#pragma once

#include "config.h"
#include <QColor>
#include <QIcon>
#include <QString>
#include <QVector>

namespace reelvault::theme {

struct SchemeInfo {
  QString id;
  QString name;
};

struct ColorTokens {
  QString id;
  bool isDark = true;
  QColor windowBg;
  QColor baseBg;
  QColor sidebarBg;
  QColor surfaceBg;
  QColor surfaceHoverBg;
  QColor surfacePressedBg;
  QColor text;
  QColor boldText;
  QColor secondaryText;
  QColor disabledText;
  QColor border;
  QColor hoverBg;
  QColor accent;
  QColor accentText;
  QColor selectionBg;
  QColor urgent;
  QVector<QColor> previewAccents;
};

/* Capture initial platform style and palette once right after QApplication creation. */
void initialize();

/* List all available color schemes (matching DeskMD). */
const QVector<SchemeInfo> &availableSchemes();

/* Normalize a scheme id (including legacy aliases); defaults to "system". */
QString normalizeSchemeId(const QString &schemeId);

/* Map a color scheme id back to the legacy GTK3 ThemePreference (0/1/2). */
ThemePreference legacyThemePreferenceForScheme(const QString &schemeId);

/* Compute resolved color tokens for a given scheme id. */
ColorTokens colorsForScheme(const QString &schemeId);

/* Active color tokens currently applied to the application. */
const ColorTokens &activeColors();

/* Apply color scheme and optional Qt widget style to QApplication. */
void apply(const Config &config);

/* Render a crisp, high-contrast vector icon tinted to the active theme's text color. */
QIcon icon(const QString &themeName, const QString &kind);

} // namespace reelvault::theme

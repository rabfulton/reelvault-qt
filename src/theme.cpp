#include "theme.h"

#include <QApplication>
#include <QDir>
#include <QFile>
#include <QPainter>
#include <QPainterPath>
#include <QPalette>
#include <QPixmap>
#include <QStyle>
#include <QStyleFactory>
#include <QStyleHints>
#include <algorithm>
#include <cmath>

namespace reelvault::theme {

namespace {

struct PresetDef {
  const char *id;
  const char *name;
  bool dark;
  const char *windowBg;
  const char *baseBg;
  const char *sidebarBg;
  const char *surfaceBg;
  const char *text;
  const char *boldText;
  const char *accent;
  const char *urgent;
  const char *accent2;
  const char *accent3;
};

const PresetDef kPresets[] = {
    {"dark", "Midnight Dark", true, "#17191d", "#121417", "#0d0f12", "#252a34",
     "#dce2ec", "#f2c572", "#62a0ea", "#f66151", "#c49bf7", "#e8b96c"},
    {"light", "Clean Light", false, "#f2f4f7", "#ffffff", "#f6f7f9", "#e5eaf2",
     "#24292f", "#0b0e14", "#1c71d8", "#c01c28", "#6b3896", "#a65d00"},
    {"cappuccino", "Cappuccino", true, "#1c1511", "#241b16", "#18110d",
     "#362921", "#efe0cf", "#f09b75", "#e39d5c", "#e06c58", "#d9825b",
     "#c9ba82"},
    {"forest", "Deep Forest", true, "#111a14", "#16221b", "#0e1611", "#23362b",
     "#dbece0", "#e2d275", "#58c982", "#e06c75", "#a2de86", "#ded073"},
    {"tokyo-night", "Tokyo Night", true, "#121422", "#171a2d", "#0f111d",
     "#252b48", "#cdd6fb", "#ff9e64", "#7aa2f7", "#f7768e", "#c084fc",
     "#f0b35e"},
    {"nord", "Nord", true, "#242b36", "#2b3340", "#212832", "#3b4659",
     "#e2e8f2", "#ebcb8b", "#88c0d0", "#e5858c", "#9db4d6", "#ebcb8b"},
    {"gruvbox-dark", "Gruvbox Dark", true, "#1e1c1a", "#282623", "#1a1816",
     "#3f3a34", "#ebdbb2", "#fe8019", "#fe8019", "#fb4934", "#fabd2f",
     "#8ec07c"},
    {"dracula", "Dracula", true, "#1d1828", "#262034", "#191423", "#3a314f",
     "#f2effa", "#ffb86c", "#bd93f9", "#ff5555", "#ff79c6", "#50fa7b"},
    {"solarized-light", "Solarized Light", false, "#eee8d5", "#fdf6e3",
     "#f3ecd8", "#e1d9c2", "#2f434a", "#073642", "#1e74b5", "#cb2e2b",
     "#5c61b5", "#8c6600"},
    {"latte-cream", "Latte Cream", false, "#ece2d4", "#f8f2e8", "#efe5d8",
     "#dfd0bc", "#3b2a20", "#1e130c", "#b55d2c", "#c23b2b", "#7c5a2b",
     "#3d734b"},
};

QString g_initialStyleName;
QPalette g_initialPalette;
bool g_initialized = false;
ColorTokens g_activeColors;

double colorLuma(const QColor &c) {
  return 0.299 * c.redF() + 0.587 * c.greenF() + 0.114 * c.blueF();
}

double relativeLuminance(const QColor &c) {
  auto lin = [](double v) {
    return (v <= 0.03928) ? (v / 12.92) : std::pow((v + 0.055) / 1.055, 2.4);
  };
  return 0.2126 * lin(c.redF()) + 0.7152 * lin(c.greenF()) +
         0.0722 * lin(c.blueF());
}

double contrastRatio(const QColor &a, const QColor &b) {
  const double l1 = relativeLuminance(a);
  const double l2 = relativeLuminance(b);
  return (std::max(l1, l2) + 0.05) / (std::min(l1, l2) + 0.05);
}

QColor pickContrastingInk(const QColor &bg, const QColor &darkCandidate) {
  const QColor white(Qt::white);
  const QColor dark =
      (relativeLuminance(darkCandidate) < 0.03) ? darkCandidate : QColor(0x0d, 0x0f, 0x12);
  return (contrastRatio(white, bg) >= contrastRatio(dark, bg)) ? white : dark;
}

QColor mixColors(const QColor &a, const QColor &b, qreal t) {
  t = std::clamp(t, qreal(0.0), qreal(1.0));
  return QColor::fromRgbF(a.redF() + (b.redF() - a.redF()) * t,
                          a.greenF() + (b.greenF() - a.greenF()) * t,
                          a.blueF() + (b.blueF() - a.blueF()) * t, 1.0);
}

QColor withAlpha(const QColor &c, qreal alpha) {
  QColor out = c;
  out.setAlphaF(std::clamp(alpha, qreal(0.0), qreal(1.0)));
  return out;
}

ColorTokens buildTokensFromPreset(const PresetDef &p) {
  ColorTokens t;
  t.id = QString::fromLatin1(p.id);
  t.isDark = p.dark;
  t.windowBg = QColor(QLatin1String(p.windowBg));
  t.baseBg = QColor(QLatin1String(p.baseBg));
  t.sidebarBg = QColor(QLatin1String(p.sidebarBg));
  t.surfaceBg = QColor(QLatin1String(p.surfaceBg));
  t.surfaceHoverBg = p.dark ? mixColors(t.surfaceBg, t.text, 0.10)
                            : mixColors(t.surfaceBg, t.text, 0.07);
  t.surfacePressedBg = p.dark ? mixColors(t.surfaceBg, t.sidebarBg, 0.28)
                              : mixColors(t.surfaceBg, t.text, 0.14);
  t.text = QColor(QLatin1String(p.text));
  t.boldText = QColor(QLatin1String(p.boldText));
  t.secondaryText = mixColors(t.text, t.windowBg, 0.34);
  t.disabledText = mixColors(t.text, t.windowBg, 0.56);
  t.border = p.dark ? mixColors(t.surfaceBg, t.text, 0.18)
                    : mixColors(t.surfaceBg, t.text, 0.20);
  t.hoverBg = withAlpha(t.text, p.dark ? 0.10 : 0.07);
  t.accent = QColor(QLatin1String(p.accent));
  t.accentText = pickContrastingInk(t.accent, t.sidebarBg);
  t.selectionBg = withAlpha(t.accent, p.dark ? 0.34 : 0.24);
  t.urgent = QColor(QLatin1String(p.urgent));
  t.previewAccents = {t.accent, QColor(QLatin1String(p.accent2)),
                      QColor(QLatin1String(p.accent3))};
  return t;
}

ColorTokens buildSystemTokens() {
  const QPalette sys = g_initialized ? g_initialPalette : QPalette();
  ColorTokens t;
  t.id = QStringLiteral("system");
  t.windowBg = sys.color(QPalette::Window);
  t.baseBg = sys.color(QPalette::Base);
  t.isDark = colorLuma(t.windowBg) < 0.5;
  t.sidebarBg = t.isDark ? mixColors(t.windowBg, Qt::black, 0.14)
                         : mixColors(t.windowBg, Qt::black, 0.04);

  /* Ensure button surface has clear separation from text even on quirky system palettes */
  QColor btnBg = sys.color(QPalette::Button);
  QColor txt = sys.color(QPalette::WindowText);
  if (std::abs(colorLuma(btnBg) - colorLuma(txt)) < 0.35) {
    btnBg = t.isDark ? mixColors(t.windowBg, Qt::white, 0.10)
                     : mixColors(t.windowBg, Qt::black, 0.07);
    txt = t.isDark ? QColor(0xe6, 0xe8, 0xec) : QColor(0x1f, 0x24, 0x2b);
  }

  t.surfaceBg = btnBg;
  t.surfaceHoverBg = t.isDark ? mixColors(t.surfaceBg, txt, 0.10)
                              : mixColors(t.surfaceBg, txt, 0.07);
  t.surfacePressedBg = t.isDark ? mixColors(t.surfaceBg, Qt::black, 0.22)
                                : mixColors(t.surfaceBg, txt, 0.14);
  t.text = txt;
  t.boldText = t.isDark ? QColor(0xe8, 0xc0, 0x7a) : QColor(0x0b, 0x0e, 0x14);
  t.secondaryText = mixColors(t.text, t.windowBg, 0.35);
  t.disabledText = mixColors(t.text, t.windowBg, 0.56);
  t.border = t.isDark ? mixColors(t.surfaceBg, t.text, 0.18)
                      : mixColors(t.surfaceBg, t.text, 0.20);
  t.hoverBg = withAlpha(t.text, t.isDark ? 0.10 : 0.07);

  const QColor h = sys.color(QPalette::Highlight);
  const double sat =
      std::max({h.redF(), h.greenF(), h.blueF()}) -
      std::min({h.redF(), h.greenF(), h.blueF()});
  t.accent = (sat > 0.12)
                 ? h
                 : (t.isDark ? QColor(0x62, 0xa0, 0xea)
                             : QColor(0x2b, 0x73, 0xd9));
  t.accentText = pickContrastingInk(t.accent, t.sidebarBg);
  t.selectionBg = withAlpha(t.accent, t.isDark ? 0.34 : 0.24);
  t.urgent = t.isDark ? QColor(0xf6, 0x61, 0x51) : QColor(0xc0, 0x1c, 0x28);
  t.previewAccents = {t.accent,
                      t.isDark ? QColor(0xbb, 0x9a, 0xf7)
                               : QColor(0x61, 0x35, 0x83),
                      t.isDark ? QColor(0xe0, 0xaf, 0x68)
                               : QColor(0xa5, 0x5c, 0x00)};
  return t;
}

QPalette buildPalette(const ColorTokens &t) {
  QPalette p;
  p.setColor(QPalette::Window, t.windowBg);
  p.setColor(QPalette::WindowText, t.text);
  p.setColor(QPalette::Base, t.baseBg);
  p.setColor(QPalette::AlternateBase, t.surfaceBg);
  p.setColor(QPalette::ToolTipBase, t.surfaceBg);
  p.setColor(QPalette::ToolTipText, t.text);
  p.setColor(QPalette::Text, t.text);
  p.setColor(QPalette::PlaceholderText, t.secondaryText);
  p.setColor(QPalette::Button, t.surfaceBg);
  p.setColor(QPalette::ButtonText, t.text);
  p.setColor(QPalette::BrightText, t.accentText);
  p.setColor(QPalette::Highlight, t.accent);
  p.setColor(QPalette::HighlightedText, t.accentText);
  p.setColor(QPalette::Link, t.accent);
  p.setColor(QPalette::Mid, t.border);
  p.setColor(QPalette::Dark, t.sidebarBg);
  p.setColor(QPalette::Shadow, QColor(0, 0, 0, 120));

  p.setColor(QPalette::Disabled, QPalette::Text, t.disabledText);
  p.setColor(QPalette::Disabled, QPalette::ButtonText, t.disabledText);
  p.setColor(QPalette::Disabled, QPalette::WindowText, t.disabledText);
  return p;
}

QString ensureChevronSvg(const QColor &color) {
  const QString dirPath =
      QDir::temp().filePath(QStringLiteral("reelvault-ui-icons"));
  QDir().mkpath(dirPath);

  const QString hex = color.name().mid(1);
  const QString svgPath =
      QDir(dirPath).filePath(QStringLiteral("chevron-down-%1.svg").arg(hex));
  if (!QFile::exists(svgPath)) {
    QFile f(svgPath);
    if (f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
      const QByteArray svg =
          QStringLiteral(
              "<svg xmlns='http://www.w3.org/2000/svg' width='12' height='12' viewBox='0 0 12 12'>"
              "<path d='M2.5 4.25 L6 7.75 L9.5 4.25' fill='none' stroke='%1' "
              "stroke-width='1.65' stroke-linecap='round' stroke-linejoin='round'/>"
              "</svg>")
              .arg(color.name())
              .toUtf8();
      f.write(svg);
    }
  }
  return QDir::fromNativeSeparators(svgPath);
}

QString buildStyleSheet(const ColorTokens &t) {
  const QString accentHover =
      (t.isDark ? mixColors(t.accent, Qt::white, 0.12)
                : mixColors(t.accent, Qt::black, 0.10))
          .name();
  const QString accentPressed =
      (t.isDark ? mixColors(t.accent, Qt::black, 0.14)
                : mixColors(t.accent, Qt::black, 0.20))
          .name();
  const QString hoverBorder =
      (t.isDark ? mixColors(t.border, t.text, 0.24)
                : mixColors(t.border, t.text, 0.22))
          .name();
  const QString toolbarBg =
      (t.isDark ? mixColors(t.windowBg, t.surfaceBg, 0.30)
                : mixColors(t.windowBg, t.baseBg, 0.45))
          .name();
  const QString chevronNormal = ensureChevronSvg(t.text);
  const QString chevronDisabled = ensureChevronSvg(t.disabledText);

  return QStringLiteral(
      "QMainWindow, QDialog {"
      "  background-color: %1;"
      "  color: %2;"
      "}"
      "QWidget {"
      "  color: %2;"
      "}"
      "#FilterBar {"
      "  background-color: %14;"
      "  border-bottom: 1px solid %3;"
      "}"
      "#FilterBar QLabel {"
      "  color: %13;"
      "  background: transparent;"
      "}"
      "QPushButton, QToolButton {"
      "  background-color: %4;"
      "  color: %2;"
      "  border: 1px solid %3;"
      "  border-radius: 6px;"
      "  padding: 5px 12px;"
      "}"
      "QToolButton {"
      "  padding: 0px;"
      "}"
      "QPushButton:hover, QToolButton:hover {"
      "  background-color: %5;"
      "  border-color: %15;"
      "}"
      "QPushButton:pressed, QToolButton:pressed {"
      "  background-color: %7;"
      "  border-color: %6;"
      "}"
      "QPushButton:disabled, QToolButton:disabled {"
      "  color: %8;"
      "  background-color: %1;"
      "  border-color: %3;"
      "}"
      "QPushButton:default, QPushButton[primary=\"true\"] {"
      "  background-color: %6;"
      "  color: %9;"
      "  border: 1px solid %6;"
      "  font-weight: 600;"
      "}"
      "QPushButton:default:hover, QPushButton[primary=\"true\"]:hover {"
      "  background-color: %10;"
      "  border-color: %10;"
      "}"
      "QPushButton:default:pressed, QPushButton[primary=\"true\"]:pressed {"
      "  background-color: %11;"
      "  border-color: %11;"
      "}"
      "QComboBox {"
      "  background-color: %4;"
      "  color: %2;"
      "  border: 1px solid %3;"
      "  border-radius: 6px;"
      "  padding: 4px 8px 4px 10px;"
      "  min-height: 22px;"
      "}"
      "QComboBox:hover {"
      "  background-color: %5;"
      "  border-color: %15;"
      "}"
      "QComboBox:focus, QComboBox:on {"
      "  border-color: %6;"
      "}"
      "QComboBox:disabled {"
      "  color: %8;"
      "  background-color: %1;"
      "}"
      "QComboBox::drop-down {"
      "  subcontrol-origin: border;"
      "  subcontrol-position: top right;"
      "  width: 26px;"
      "  border: none;"
      "  background: transparent;"
      "  border-top-right-radius: 6px;"
      "  border-bottom-right-radius: 6px;"
      "}"
      "QComboBox::down-arrow {"
      "  image: url(\"%16\");"
      "  width: 12px;"
      "  height: 12px;"
      "}"
      "QComboBox::down-arrow:disabled {"
      "  image: url(\"%17\");"
      "}"
      "QComboBox QAbstractItemView {"
      "  background-color: %12;"
      "  color: %2;"
      "  border: 1px solid %3;"
      "  border-radius: 6px;"
      "  padding: 3px;"
      "  selection-background-color: %6;"
      "  selection-color: %9;"
      "  outline: none;"
      "}"
      "QComboBox QAbstractItemView::item {"
      "  padding: 5px 10px;"
      "  border-radius: 4px;"
      "}"
      "QLineEdit {"
      "  background-color: %12;"
      "  color: %2;"
      "  border: 1px solid %3;"
      "  border-radius: 6px;"
      "  padding: 4px 10px;"
      "  min-height: 22px;"
      "  selection-background-color: %6;"
      "  selection-color: %9;"
      "}"
      "QLineEdit:hover {"
      "  border-color: %15;"
      "}"
      "QLineEdit:focus {"
      "  border-color: %6;"
      "}"
      "#SearchEdit {"
      "  border-radius: 16px;"
      "  padding: 4px 12px;"
      "}"
      "QListView#PosterGrid {"
      "  background-color: %1;"
      "  border: none;"
      "  outline: none;"
      "}"
      "QListWidget {"
      "  background-color: %12;"
      "  color: %2;"
      "  border: 1px solid %3;"
      "  border-radius: 6px;"
      "  outline: none;"
      "}"
      "QListWidget::item {"
      "  padding: 5px 8px;"
      "}"
      "QListWidget::item:selected {"
      "  background-color: %6;"
      "  color: %9;"
      "}"
      "QGroupBox {"
      "  border: 1px solid %3;"
      "  border-radius: 8px;"
      "  margin-top: 12px;"
      "  padding-top: 8px;"
      "  font-weight: 600;"
      "}"
      "QGroupBox::title {"
      "  subcontrol-origin: margin;"
      "  subcontrol-position: top left;"
      "  left: 10px;"
      "  padding: 0 5px;"
      "  color: %2;"
      "}"
      "QMenu {"
      "  background-color: %12;"
      "  color: %2;"
      "  border: 1px solid %3;"
      "  padding: 4px;"
      "}"
      "QMenu::item {"
      "  padding: 6px 20px 6px 12px;"
      "  border-radius: 4px;"
      "}"
      "QMenu::item:selected {"
      "  background-color: %6;"
      "  color: %9;"
      "}"
      "QProgressBar {"
      "  background-color: %12;"
      "  border: 1px solid %3;"
      "  border-radius: 5px;"
      "  text-align: center;"
      "  color: %2;"
      "}"
      "QProgressBar::chunk {"
      "  background-color: %6;"
      "  border-radius: 4px;"
      "}"
      "QScrollArea {"
      "  background: transparent;"
      "}"
      "QScrollBar:vertical {"
      "  background: transparent;"
      "  width: 10px;"
      "  margin: 2px;"
      "}"
      "QScrollBar::handle:vertical {"
      "  background: %3;"
      "  border-radius: 4px;"
      "  min-height: 28px;"
      "}"
      "QScrollBar::handle:vertical:hover {"
      "  background: %13;"
      "}"
      "QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical {"
      "  height: 0px;"
      "}"
      "QToolTip {"
      "  background-color: %4;"
      "  color: %2;"
      "  border: 1px solid %3;"
      "  padding: 6px 8px;"
      "  max-width: 380px;"
      "}")
      .arg(t.windowBg.name(),          /* %1 */
           t.text.name(),              /* %2 */
           t.border.name(),            /* %3 */
           t.surfaceBg.name(),         /* %4 */
           t.surfaceHoverBg.name(),    /* %5 */
           t.accent.name(),            /* %6 */
           t.surfacePressedBg.name(),  /* %7 */
           t.disabledText.name(),      /* %8 */
           t.accentText.name(),        /* %9 */
           accentHover,                /* %10 */
           accentPressed,              /* %11 */
           t.baseBg.name(),            /* %12 */
           t.secondaryText.name(),     /* %13 */
           toolbarBg,                  /* %14 */
           hoverBorder,                /* %15 */
           chevronNormal,              /* %16 */
           chevronDisabled);           /* %17 */
}

QPixmap renderVectorIcon(const QString &kind, const QColor &fg, int logicalSize,
                         qreal dpr) {
  const int px = qMax(16, static_cast<int>(std::lround(logicalSize * dpr)));
  QPixmap pm(px, px);
  pm.setDevicePixelRatio(dpr);
  pm.fill(Qt::transparent);

  QPainter p(&pm);
  p.setRenderHint(QPainter::Antialiasing, true);
  p.scale(logicalSize / 24.0, logicalSize / 24.0);

  QPen pen(fg, 1.9, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
  p.setPen(pen);
  p.setBrush(Qt::NoBrush);

  if (kind == QStringLiteral("search")) {
    p.drawEllipse(QPointF(10.5, 10.5), 5.8, 5.8);
    p.drawLine(QPointF(15.0, 15.0), QPointF(20.0, 20.0));
  } else if (kind == QStringLiteral("sort-asc")) {
    p.drawLine(QPointF(7.0, 5.0), QPointF(7.0, 19.0));
    p.drawLine(QPointF(4.0, 8.2), QPointF(7.0, 5.0));
    p.drawLine(QPointF(10.0, 8.2), QPointF(7.0, 5.0));
    p.drawLine(QPointF(13.0, 7.5), QPointF(20.0, 7.5));
    p.drawLine(QPointF(13.0, 12.0), QPointF(18.0, 12.0));
    p.drawLine(QPointF(13.0, 16.5), QPointF(15.8, 16.5));
  } else if (kind == QStringLiteral("sort-desc")) {
    p.drawLine(QPointF(7.0, 5.0), QPointF(7.0, 19.0));
    p.drawLine(QPointF(4.0, 15.8), QPointF(7.0, 19.0));
    p.drawLine(QPointF(10.0, 15.8), QPointF(7.0, 19.0));
    p.drawLine(QPointF(13.0, 7.5), QPointF(20.0, 7.5));
    p.drawLine(QPointF(13.0, 12.0), QPointF(18.0, 12.0));
    p.drawLine(QPointF(13.0, 16.5), QPointF(15.8, 16.5));
  } else if (kind == QStringLiteral("refresh")) {
    p.drawArc(QRectF(4.8, 4.8, 14.4, 14.4), 35 * 16, 285 * 16);
    p.drawLine(QPointF(19.2, 4.8), QPointF(19.2, 9.6));
    p.drawLine(QPointF(14.4, 9.6), QPointF(19.2, 9.6));
  } else if (kind == QStringLiteral("settings")) {
    p.drawEllipse(QPointF(12.0, 12.0), 3.0, 3.0);
    p.drawEllipse(QPointF(12.0, 12.0), 6.2, 6.2);
    for (int i = 0; i < 8; ++i) {
      const double ang = i * (3.14159265358979323846 / 4.0);
      const double c = std::cos(ang);
      const double s = std::sin(ang);
      p.drawLine(QPointF(12.0 + 6.4 * c, 12.0 + 6.4 * s),
                 QPointF(12.0 + 8.8 * c, 12.0 + 8.8 * s));
    }
  } else if (kind == QStringLiteral("play")) {
    p.setPen(Qt::NoPen);
    p.setBrush(fg);
    QPainterPath tri;
    tri.moveTo(7.5, 5.5);
    tri.lineTo(18.8, 12.0);
    tri.lineTo(7.5, 18.5);
    tri.closeSubpath();
    p.drawPath(tri);
  }

  return pm;
}

} // namespace

void initialize() {
  if (g_initialized || !qApp) {
    return;
  }
  if (qApp->style()) {
    g_initialStyleName = qApp->style()->objectName();
  }
  g_initialPalette = qApp->palette();
  g_initialized = true;
  g_activeColors = buildSystemTokens();
}

const QVector<SchemeInfo> &availableSchemes() {
  static const QVector<SchemeInfo> list = []() {
    QVector<SchemeInfo> out;
    out.append({QStringLiteral("system"), QStringLiteral("Follow System")});
    for (const PresetDef &p : kPresets) {
      out.append({QString::fromLatin1(p.id), QString::fromLatin1(p.name)});
    }
    return out;
  }();
  return list;
}

QString normalizeSchemeId(const QString &schemeId) {
  const QString s = schemeId.trimmed().toLower();
  if (s == QLatin1String("catppuccin-mocha")) {
    return QStringLiteral("cappuccino");
  }
  if (s == QLatin1String("catppuccin-latte")) {
    return QStringLiteral("latte-cream");
  }
  if (s == QLatin1String("system") || s.isEmpty()) {
    return QStringLiteral("system");
  }
  for (const PresetDef &p : kPresets) {
    if (s == QLatin1String(p.id)) {
      return QString::fromLatin1(p.id);
    }
  }
  return QStringLiteral("system");
}

ThemePreference legacyThemePreferenceForScheme(const QString &schemeId) {
  const QString norm = normalizeSchemeId(schemeId);
  if (norm == QLatin1String("system")) {
    return ThemePreference::System;
  }
  for (const PresetDef &p : kPresets) {
    if (norm == QLatin1String(p.id)) {
      return p.dark ? ThemePreference::Dark : ThemePreference::Light;
    }
  }
  return ThemePreference::System;
}

ColorTokens colorsForScheme(const QString &schemeId) {
  const QString norm = normalizeSchemeId(schemeId);
  if (norm != QLatin1String("system")) {
    for (const PresetDef &p : kPresets) {
      if (norm == QLatin1String(p.id)) {
        return buildTokensFromPreset(p);
      }
    }
  }
  return buildSystemTokens();
}

const ColorTokens &activeColors() {
  if (g_activeColors.id.isEmpty()) {
    g_activeColors = buildSystemTokens();
  }
  return g_activeColors;
}

void apply(const Config &config) {
  if (!qApp) {
    return;
  }
  if (!g_initialized) {
    initialize();
  }

  const QString schemeId = normalizeSchemeId(config.colorScheme);
  const ColorTokens tokens = colorsForScheme(schemeId);
  g_activeColors = tokens;

  /* Choose Qt style: Fusion renders custom color palettes consistently across all DEs */
  QString desiredStyle;
  if (!config.qtStyleName.isEmpty() &&
      QStyleFactory::keys().contains(config.qtStyleName, Qt::CaseInsensitive)) {
    desiredStyle = config.qtStyleName;
  } else if (schemeId != QLatin1String("system")) {
    desiredStyle = QStringLiteral("Fusion");
  } else {
    desiredStyle = g_initialStyleName;
  }

  if (!desiredStyle.isEmpty()) {
    if (QStyle *style = QStyleFactory::create(desiredStyle)) {
      qApp->setStyle(style);
    }
  }

#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
  if (auto *hints = qApp->styleHints()) {
    if (schemeId == QLatin1String("system")) {
      hints->unsetColorScheme();
    } else if (tokens.isDark) {
      hints->setColorScheme(Qt::ColorScheme::Dark);
    } else {
      hints->setColorScheme(Qt::ColorScheme::Light);
    }
  }
#endif

  qApp->setPalette(buildPalette(tokens));
  qApp->setStyleSheet(buildStyleSheet(tokens));
}

QIcon icon(const QString &themeName, const QString &kind) {
  Q_UNUSED(themeName);
  const ColorTokens &t = activeColors();
  QIcon out;
  for (qreal dpr : {1.0, 2.0}) {
    out.addPixmap(renderVectorIcon(kind, t.text, 16, dpr), QIcon::Normal,
                  QIcon::Off);
    out.addPixmap(renderVectorIcon(kind, t.disabledText, 16, dpr),
                  QIcon::Disabled, QIcon::Off);
  }
  return out;
}

} // namespace reelvault::theme

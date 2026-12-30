#include "poster_delegate.h"
#include "film_model.h"
#include "models.h"
#include "poster_loader.h"
#include "theme.h"

#include <QFontMetrics>
#include <QPainter>
#include <QPainterPath>

namespace reelvault {

namespace {
constexpr int kCardPadX = 12;
constexpr int kCardPadTop = 8;
constexpr int kTitleGap = 6;
constexpr int kTitleHeight = 20;
constexpr int kYearHeight = 18;
constexpr int kCardPadBottom = 6;
} // namespace

PosterDelegate::PosterDelegate(PosterLoader *loader, QObject *parent)
    : QStyledItemDelegate(parent), m_loader(loader) {}

QSize PosterDelegate::cardSize() {
  return QSize(kPosterBaseWidth + 2 * kCardPadX,
               kCardPadTop + kPosterBaseHeight + kTitleGap + kTitleHeight +
                   kYearHeight + kCardPadBottom);
}

QSize PosterDelegate::sizeHint(const QStyleOptionViewItem &option,
                               const QModelIndex &index) const {
  Q_UNUSED(option);
  Q_UNUSED(index);
  return cardSize();
}

void PosterDelegate::paint(QPainter *painter,
                           const QStyleOptionViewItem &option,
                           const QModelIndex &index) const {
  painter->save();
  painter->setRenderHint(QPainter::Antialiasing, true);
  painter->setRenderHint(QPainter::SmoothPixmapTransform, true);

  const QRect cardRect = option.rect.adjusted(2, 2, -2, -2);
  const theme::ColorTokens &colors = theme::activeColors();
  const bool selected = (option.state & QStyle::State_Selected);
  const bool hovered = (option.state & QStyle::State_MouseOver);

  /* Hover / selection card background */
  if (selected || hovered) {
    QColor bg = selected ? colors.selectionBg : colors.hoverBg;
    painter->setPen(Qt::NoPen);
    painter->setBrush(bg);
    painter->drawRoundedRect(cardRect, 8, 8);
  }

  /* Poster rectangle */
  const int posterX =
      option.rect.x() + (option.rect.width() - kPosterBaseWidth) / 2;
  const int posterY = option.rect.y() + kCardPadTop;
  const QRect posterRect(posterX, posterY, kPosterBaseWidth, kPosterBaseHeight);

  const int64_t filmId = index.data(FilmModel::IdRole).toLongLong();
  const QString posterPath = index.data(FilmModel::PosterPathRole).toString();
  const qreal dpr =
      painter->device() ? painter->device()->devicePixelRatioF() : 1.0;

  QPixmap pixmap;
  if (m_loader && !posterPath.isEmpty()) {
    pixmap = m_loader->requestPoster(filmId, posterPath, dpr);
  }

  QPainterPath clipPath;
  clipPath.addRoundedRect(posterRect, 4, 4);

  painter->save();
  painter->setClipPath(clipPath);
  if (!pixmap.isNull()) {
    painter->drawPixmap(posterRect, pixmap);
  } else {
    painter->fillRect(posterRect, colors.surfaceBg);
    /* Subtle film icon placeholder */
    QColor iconColor = colors.secondaryText;
    painter->setPen(QPen(iconColor, 2.0));
    painter->setBrush(Qt::NoBrush);
    const QRect frameRect(posterRect.center().x() - 22,
                          posterRect.center().y() - 16, 44, 32);
    painter->drawRoundedRect(frameRect, 4, 4);
    QPainterPath playTri;
    playTri.moveTo(frameRect.center().x() - 5, frameRect.center().y() - 7);
    playTri.lineTo(frameRect.center().x() + 8, frameRect.center().y());
    playTri.lineTo(frameRect.center().x() - 5, frameRect.center().y() + 7);
    playTri.closeSubpath();
    painter->setBrush(iconColor);
    painter->setPen(Qt::NoPen);
    painter->drawPath(playTri);
  }
  painter->restore();

  /* Unmatched badge */
  const auto matchStatus =
      static_cast<MatchStatus>(index.data(FilmModel::MatchStatusRole).toInt());
  if (matchStatus == MatchStatus::Unmatched) {
    const QRect badgeRect(posterRect.right() - 28, posterRect.top() + 6, 22,
                          22);
    painter->setPen(Qt::NoPen);
    painter->setBrush(QColor(0xe6, 0x7e, 0x22));
    painter->drawEllipse(badgeRect);

    QFont badgeFont = option.font;
    badgeFont.setPointSizeF(9.5);
    badgeFont.setBold(true);
    painter->setFont(badgeFont);
    painter->setPen(Qt::white);
    painter->drawText(badgeRect, Qt::AlignCenter, QStringLiteral("?"));
  }

  /* Title label */
  const QString title = index.data(FilmModel::TitleRole).toString();
  QFont titleFont = option.font;
  titleFont.setPointSizeF(10.5);
  titleFont.setWeight(QFont::DemiBold);
  painter->setFont(titleFont);
  painter->setPen(colors.text);

  const QRect titleRect(option.rect.x() + 6, posterRect.bottom() + kTitleGap,
                        option.rect.width() - 12, kTitleHeight);
  const QFontMetrics titleFm(titleFont);
  const QString elidedTitle =
      titleFm.elidedText(title, Qt::ElideRight, titleRect.width());
  painter->drawText(titleRect, Qt::AlignHCenter | Qt::AlignVCenter, elidedTitle);

  /* Year label */
  const int year = index.data(FilmModel::YearRole).toInt();
  if (year > 0) {
    QFont yearFont = option.font;
    yearFont.setPointSizeF(9.5);
    painter->setFont(yearFont);
    painter->setPen(colors.secondaryText);

    const QRect yearRect(option.rect.x() + 6, titleRect.bottom(),
                         option.rect.width() - 12, kYearHeight);
    painter->drawText(yearRect, Qt::AlignHCenter | Qt::AlignVCenter,
                      QStringLiteral("(%1)").arg(year));
  }

  painter->restore();
}

} // namespace reelvault

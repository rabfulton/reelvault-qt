#pragma once

#include <QStyledItemDelegate>

namespace reelvault {

class PosterLoader;

class PosterDelegate : public QStyledItemDelegate {
  Q_OBJECT

public:
  explicit PosterDelegate(PosterLoader *loader, QObject *parent = nullptr);

  void paint(QPainter *painter, const QStyleOptionViewItem &option,
             const QModelIndex &index) const override;
  QSize sizeHint(const QStyleOptionViewItem &option,
                 const QModelIndex &index) const override;

  static QSize cardSize();

private:
  PosterLoader *m_loader;
};

} // namespace reelvault

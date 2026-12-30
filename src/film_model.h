#pragma once

#include "models.h"
#include <QAbstractListModel>
#include <QHash>
#include <QVector>

namespace reelvault {

class FilmModel : public QAbstractListModel {
  Q_OBJECT

public:
  enum Roles {
    IdRole = Qt::UserRole + 1,
    TitleRole,
    YearRole,
    PosterPathRole,
    MatchStatusRole,
    MediaTypeRole,
    RatingRole,
    FilePathRole,
  };

  explicit FilmModel(QObject *parent = nullptr);

  int rowCount(const QModelIndex &parent = QModelIndex()) const override;
  QVariant data(const QModelIndex &index,
                int role = Qt::DisplayRole) const override;

  void setFilms(QVector<Film> films);
  void appendFilms(const QVector<Film> &films);
  void clear();

  bool updateFilm(const Film &film);
  bool removeFilm(int64_t filmId);

  const Film *filmAt(int row) const;
  int rowForFilmId(int64_t filmId) const;

public slots:
  void notifyPosterLoaded(int64_t filmId);

private:
  void rebuildIndex();

  QVector<Film> m_films;
  QHash<int64_t, int> m_idToRow;
};

} // namespace reelvault

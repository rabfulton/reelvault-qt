#include "film_model.h"

#include <QFileInfo>

namespace reelvault {

FilmModel::FilmModel(QObject *parent) : QAbstractListModel(parent) {}

int FilmModel::rowCount(const QModelIndex &parent) const {
  if (parent.isValid()) {
    return 0;
  }
  return static_cast<int>(m_films.size());
}

QVariant FilmModel::data(const QModelIndex &index, int role) const {
  if (!index.isValid() || index.row() < 0 || index.row() >= m_films.size()) {
    return {};
  }

  const Film &film = m_films.at(index.row());
  switch (role) {
  case Qt::DisplayRole:
  case TitleRole:
    return film.title.isEmpty() ? QFileInfo(film.filePath).fileName()
                                : film.title;
  case IdRole:
    return QVariant::fromValue<qint64>(film.id);
  case YearRole:
    return film.year;
  case PosterPathRole:
    return film.posterPath;
  case MatchStatusRole:
    return static_cast<int>(film.matchStatus);
  case MediaTypeRole:
    return static_cast<int>(film.mediaType);
  case RatingRole:
    return film.rating;
  case FilePathRole:
    return film.filePath;
  default:
    return {};
  }
}

void FilmModel::setFilms(QVector<Film> films) {
  beginResetModel();
  m_films = std::move(films);
  rebuildIndex();
  endResetModel();
}

void FilmModel::appendFilms(const QVector<Film> &films) {
  if (films.isEmpty()) {
    return;
  }
  const int startRow = static_cast<int>(m_films.size());
  const int endRow = startRow + static_cast<int>(films.size()) - 1;
  beginInsertRows(QModelIndex(), startRow, endRow);
  m_films.reserve(m_films.size() + films.size());
  for (const Film &f : films) {
    const int row = static_cast<int>(m_films.size());
    m_films.append(f);
    m_idToRow.insert(f.id, row);
  }
  endInsertRows();
}

void FilmModel::clear() {
  if (m_films.isEmpty()) {
    return;
  }
  beginResetModel();
  m_films.clear();
  m_idToRow.clear();
  endResetModel();
}

bool FilmModel::updateFilm(const Film &film) {
  const int row = rowForFilmId(film.id);
  if (row < 0) {
    return false;
  }
  m_films[row] = film;
  const QModelIndex idx = index(row);
  emit dataChanged(idx, idx);
  return true;
}

bool FilmModel::removeFilm(int64_t filmId) {
  const int row = rowForFilmId(filmId);
  if (row < 0) {
    return false;
  }
  beginRemoveRows(QModelIndex(), row, row);
  m_films.removeAt(row);
  rebuildIndex();
  endRemoveRows();
  return true;
}

const Film *FilmModel::filmAt(int row) const {
  if (row < 0 || row >= m_films.size()) {
    return nullptr;
  }
  return &m_films.at(row);
}

int FilmModel::rowForFilmId(int64_t filmId) const {
  return m_idToRow.value(filmId, -1);
}

void FilmModel::notifyPosterLoaded(int64_t filmId) {
  const int row = rowForFilmId(filmId);
  if (row < 0) {
    return;
  }
  const QModelIndex idx = index(row);
  emit dataChanged(idx, idx, {PosterPathRole});
}

void FilmModel::rebuildIndex() {
  m_idToRow.clear();
  m_idToRow.reserve(m_films.size());
  for (int i = 0; i < m_films.size(); ++i) {
    m_idToRow.insert(m_films.at(i).id, i);
  }
}

} // namespace reelvault

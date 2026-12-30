#pragma once

#include "models.h"
#include <QString>
#include <QStringList>
#include <QVector>
#include <optional>
#include <sqlite3.h>

namespace reelvault {

/* Thread-safe per-connection SQLite wrapper keeping 100% schema compatibility
 * with existing ReelVault (GTK3) library.db databases. */
class Database {
public:
  Database() = default;
  ~Database();

  Database(const Database &) = delete;
  Database &operator=(const Database &) = delete;

  bool open(const QString &dbPath, bool readOnly = false);
  void close();
  bool isOpen() const { return m_db != nullptr; }
  QString path() const { return m_path; }
  QString lastError() const;

  /* Film CRUD */
  bool insertFilm(Film &film);
  bool updateFilm(const Film &film);
  bool deleteFilm(int64_t filmId);
  bool clearFilmAssociations(int64_t filmId);
  std::optional<Film> getFilmById(int64_t filmId) const;
  std::optional<Film> getFilmByPath(const QString &filePath) const;

  /* Film queries */
  QVector<Film> getFilms(const FilterState &filter, int limit = -1,
                         int offset = 0) const;
  QVector<Film> getUnmatchedFilms() const;
  int countFilms() const;
  int countUnmatchedFilms() const;

  /* Additional file attachments */
  bool attachFilmFile(int64_t filmId, const QString &filePath,
                      const QString &label = {}, int sortOrder = 0);
  bool deleteFilmFile(int64_t filmFileId);
  QVector<FilmFile> getFilmFiles(int64_t filmId) const;
  bool isFileTracked(const QString &filePath) const;

  /* Episodes (for TV seasons) */
  bool insertEpisode(Episode &episode);
  bool updateEpisode(const Episode &episode);
  bool deleteEpisode(int64_t episodeId);
  QVector<Episode> getEpisodesForSeason(int64_t seasonId) const;
  std::optional<Episode> getEpisodeByPath(const QString &filePath) const;
  int countEpisodesForSeason(int64_t seasonId) const;

  /* Genres */
  bool addGenreToFilm(int64_t filmId, const QString &genre);
  QStringList getGenresForFilm(int64_t filmId) const;
  QStringList getAllGenres() const;

  /* Actors */
  bool addActorToFilm(int64_t filmId, const QString &name, const QString &role,
                      int castOrder, int tmdbId);
  QVector<CastMember> getActorsForFilm(int64_t filmId) const;
  QStringList getAllActors() const;

  /* Directors */
  bool addDirectorToFilm(int64_t filmId, const QString &name, int tmdbId);
  QVector<Person> getDirectorsForFilm(int64_t filmId) const;
  QStringList getAllDirectors() const;

private:
  bool initSchema();
  int getOrCreateGenre(const QString &name);
  int getOrCreateActor(const QString &name, int tmdbId);
  int getOrCreateDirector(const QString &name, int tmdbId);

  sqlite3 *m_db = nullptr;
  QString m_path;
};

} // namespace reelvault

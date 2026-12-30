#include "database.h"

#include <QByteArray>
#include <QDebug>
#include <QSet>
#include <algorithm>

namespace reelvault {

namespace {

/* Map TMDB TV compound genres to movie equivalents for UI dropdown & filtering
 * without modifying any rows in the SQLite database. */
QStringList canonicalDisplayGenres(const QString &rawGenre) {
  if (rawGenre.compare(QStringLiteral("Sci-Fi & Fantasy"), Qt::CaseInsensitive) == 0) {
    return {QStringLiteral("Science Fiction"), QStringLiteral("Fantasy")};
  }
  if (rawGenre.compare(QStringLiteral("Action & Adventure"), Qt::CaseInsensitive) == 0) {
    return {QStringLiteral("Action"), QStringLiteral("Adventure")};
  }
  if (rawGenre.compare(QStringLiteral("War & Politics"), Qt::CaseInsensitive) == 0) {
    return {QStringLiteral("War")};
  }
  return {rawGenre};
}

QStringList expandedMatchGenres(const QString &selectedGenre) {
  QStringList names{selectedGenre};
  if (selectedGenre.compare(QStringLiteral("Science Fiction"), Qt::CaseInsensitive) == 0 ||
      selectedGenre.compare(QStringLiteral("Fantasy"), Qt::CaseInsensitive) == 0) {
    names.append(QStringLiteral("Sci-Fi & Fantasy"));
  } else if (selectedGenre.compare(QStringLiteral("Action"), Qt::CaseInsensitive) == 0 ||
             selectedGenre.compare(QStringLiteral("Adventure"), Qt::CaseInsensitive) == 0) {
    names.append(QStringLiteral("Action & Adventure"));
  } else if (selectedGenre.compare(QStringLiteral("War"), Qt::CaseInsensitive) == 0) {
    names.append(QStringLiteral("War & Politics"));
  }
  return names;
}

const char *const kSchemaSql =
    "CREATE TABLE IF NOT EXISTS films ("
    "    id INTEGER PRIMARY KEY,"
    "    file_path TEXT UNIQUE NOT NULL,"
    "    title TEXT,"
    "    year INTEGER,"
    "    runtime_minutes INTEGER,"
    "    plot TEXT,"
    "    poster_path TEXT,"
    "    tmdb_id INTEGER,"
    "    imdb_id TEXT,"
    "    rating REAL,"
    "    added_date INTEGER,"
    "    match_status INTEGER DEFAULT 0,"
    "    media_type INTEGER DEFAULT 0,"
    "    season_number INTEGER DEFAULT 0"
    ");"

    "CREATE TABLE IF NOT EXISTS film_files ("
    "    id INTEGER PRIMARY KEY,"
    "    film_id INTEGER REFERENCES films(id) ON DELETE CASCADE,"
    "    file_path TEXT UNIQUE NOT NULL,"
    "    label TEXT,"
    "    sort_order INTEGER DEFAULT 0"
    ");"

    "CREATE TABLE IF NOT EXISTS episodes ("
    "    id INTEGER PRIMARY KEY,"
    "    season_id INTEGER REFERENCES films(id) ON DELETE CASCADE,"
    "    episode_number INTEGER,"
    "    title TEXT,"
    "    file_path TEXT UNIQUE,"
    "    runtime_minutes INTEGER,"
    "    plot TEXT,"
    "    tmdb_id INTEGER,"
    "    air_date TEXT"
    ");"

    "CREATE TABLE IF NOT EXISTS genres ("
    "    id INTEGER PRIMARY KEY,"
    "    name TEXT UNIQUE"
    ");"

    "CREATE TABLE IF NOT EXISTS film_genres ("
    "    film_id INTEGER REFERENCES films(id) ON DELETE CASCADE,"
    "    genre_id INTEGER REFERENCES genres(id) ON DELETE CASCADE,"
    "    PRIMARY KEY (film_id, genre_id)"
    ");"

    "CREATE TABLE IF NOT EXISTS actors ("
    "    id INTEGER PRIMARY KEY,"
    "    name TEXT UNIQUE,"
    "    tmdb_id INTEGER"
    ");"

    "CREATE TABLE IF NOT EXISTS film_actors ("
    "    film_id INTEGER REFERENCES films(id) ON DELETE CASCADE,"
    "    actor_id INTEGER REFERENCES actors(id) ON DELETE CASCADE,"
    "    role TEXT,"
    "    cast_order INTEGER,"
    "    PRIMARY KEY (film_id, actor_id)"
    ");"

    "CREATE TABLE IF NOT EXISTS directors ("
    "    id INTEGER PRIMARY KEY,"
    "    name TEXT UNIQUE,"
    "    tmdb_id INTEGER"
    ");"

    "CREATE TABLE IF NOT EXISTS film_directors ("
    "    film_id INTEGER REFERENCES films(id) ON DELETE CASCADE,"
    "    director_id INTEGER REFERENCES directors(id) ON DELETE CASCADE,"
    "    PRIMARY KEY (film_id, director_id)"
    ");"

    "CREATE INDEX IF NOT EXISTS idx_films_year ON films(year);"
    "CREATE INDEX IF NOT EXISTS idx_films_title ON films(title);"
    "CREATE INDEX IF NOT EXISTS idx_films_match_status ON films(match_status);"
    "CREATE INDEX IF NOT EXISTS idx_films_tmdb_id ON films(tmdb_id);"
    "CREATE INDEX IF NOT EXISTS idx_films_rating ON films(rating);"
    "CREATE INDEX IF NOT EXISTS idx_films_added_date ON films(added_date);"
    "CREATE INDEX IF NOT EXISTS idx_film_files_film_id ON film_files(film_id);";

struct StmtGuard {
  sqlite3_stmt *stmt = nullptr;
  ~StmtGuard() {
    if (stmt) {
      sqlite3_finalize(stmt);
    }
  }
};

QString colText(sqlite3_stmt *stmt, int col) {
  const unsigned char *text = sqlite3_column_text(stmt, col);
  if (!text) {
    return {};
  }
  return QString::fromUtf8(reinterpret_cast<const char *>(text),
                           sqlite3_column_bytes(stmt, col));
}

void bindNullableText(sqlite3_stmt *stmt, int idx, const QString &val) {
  if (val.isNull()) {
    sqlite3_bind_null(stmt, idx);
  } else {
    const QByteArray utf8 = val.toUtf8();
    sqlite3_bind_text(stmt, idx, utf8.constData(), utf8.size(),
                      SQLITE_TRANSIENT);
  }
}

void bindText(sqlite3_stmt *stmt, int idx, const QString &val) {
  const QByteArray utf8 = val.toUtf8();
  sqlite3_bind_text(stmt, idx, utf8.constData(), utf8.size(), SQLITE_TRANSIENT);
}

Film filmFromRow(sqlite3_stmt *stmt) {
  Film film;
  film.id = sqlite3_column_int64(stmt, 0);
  film.filePath = colText(stmt, 1);
  film.title = colText(stmt, 2);
  film.year = sqlite3_column_int(stmt, 3);
  film.runtimeMinutes = sqlite3_column_int(stmt, 4);
  film.plot = colText(stmt, 5);
  film.posterPath = colText(stmt, 6);
  film.tmdbId = sqlite3_column_int(stmt, 7);
  film.imdbId = colText(stmt, 8);
  film.rating = sqlite3_column_double(stmt, 9);
  film.addedDate = sqlite3_column_int64(stmt, 10);
  film.matchStatus = static_cast<MatchStatus>(sqlite3_column_int(stmt, 11));
  if (sqlite3_column_count(stmt) > 12) {
    film.mediaType = static_cast<MediaType>(sqlite3_column_int(stmt, 12));
    film.seasonNumber = sqlite3_column_int(stmt, 13);
  }
  return film;
}

Episode episodeFromRow(sqlite3_stmt *stmt) {
  Episode ep;
  ep.id = sqlite3_column_int64(stmt, 0);
  ep.seasonId = sqlite3_column_int64(stmt, 1);
  ep.episodeNumber = sqlite3_column_int(stmt, 2);
  ep.title = colText(stmt, 3);
  ep.filePath = colText(stmt, 4);
  ep.runtimeMinutes = sqlite3_column_int(stmt, 5);
  ep.plot = colText(stmt, 6);
  ep.tmdbId = sqlite3_column_int(stmt, 7);
  ep.airDate = colText(stmt, 8);
  return ep;
}

FilmFile filmFileFromRow(sqlite3_stmt *stmt) {
  FilmFile f;
  f.id = sqlite3_column_int64(stmt, 0);
  f.filmId = sqlite3_column_int64(stmt, 1);
  f.filePath = colText(stmt, 2);
  f.label = colText(stmt, 3);
  f.sortOrder = sqlite3_column_int(stmt, 4);
  return f;
}

} // namespace

Database::~Database() { close(); }

bool Database::open(const QString &dbPath, bool readOnly) {
  close();
  m_path = dbPath;

  const QByteArray pathUtf8 = dbPath.toUtf8();
  const int flags =
      readOnly ? SQLITE_OPEN_READONLY
               : (SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE);

  const int rc = sqlite3_open_v2(pathUtf8.constData(), &m_db, flags, nullptr);
  if (rc != SQLITE_OK) {
    qWarning() << "Cannot open database:" << lastError();
    close();
    return false;
  }

  sqlite3_busy_timeout(m_db, 5000);

  if (!readOnly) {
    char *errMsg = nullptr;
    if (sqlite3_exec(m_db, "PRAGMA foreign_keys = ON;", nullptr, nullptr,
                     &errMsg) != SQLITE_OK) {
      qWarning() << "Failed to enable foreign keys:"
                 << (errMsg ? errMsg : "unknown");
      sqlite3_free(errMsg);
    }

    if (!initSchema()) {
      close();
      return false;
    }
  }

  return true;
}

void Database::close() {
  if (m_db) {
    sqlite3_close(m_db);
    m_db = nullptr;
  }
}

QString Database::lastError() const {
  if (!m_db) {
    return QStringLiteral("Database not open");
  }
  return QString::fromUtf8(sqlite3_errmsg(m_db));
}

bool Database::initSchema() {
  char *errMsg = nullptr;
  if (sqlite3_exec(m_db, kSchemaSql, nullptr, nullptr, &errMsg) != SQLITE_OK) {
    qWarning() << "Failed to create schema:" << (errMsg ? errMsg : "unknown");
    sqlite3_free(errMsg);
    return false;
  }

  /* Backward-compatible migrations for older databases */
  sqlite3_exec(m_db,
               "ALTER TABLE films ADD COLUMN media_type INTEGER DEFAULT 0",
               nullptr, nullptr, nullptr);
  sqlite3_exec(m_db,
               "ALTER TABLE films ADD COLUMN season_number INTEGER DEFAULT 0",
               nullptr, nullptr, nullptr);
  sqlite3_exec(m_db,
               "CREATE INDEX IF NOT EXISTS idx_films_rating ON films(rating);",
               nullptr, nullptr, nullptr);
  sqlite3_exec(
      m_db,
      "CREATE INDEX IF NOT EXISTS idx_films_added_date ON films(added_date);",
      nullptr, nullptr, nullptr);

  return true;
}

bool Database::insertFilm(Film &film) {
  if (!m_db)
    return false;

  const char *sql =
      "INSERT INTO films (file_path, title, year, runtime_minutes, plot, "
      "poster_path, tmdb_id, imdb_id, rating, added_date, match_status, "
      "media_type, season_number) "
      "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)";

  StmtGuard g;
  if (sqlite3_prepare_v2(m_db, sql, -1, &g.stmt, nullptr) != SQLITE_OK) {
    return false;
  }

  bindText(g.stmt, 1, film.filePath);
  bindNullableText(g.stmt, 2, film.title);
  sqlite3_bind_int(g.stmt, 3, film.year);
  sqlite3_bind_int(g.stmt, 4, film.runtimeMinutes);
  bindNullableText(g.stmt, 5, film.plot);
  bindNullableText(g.stmt, 6, film.posterPath);
  sqlite3_bind_int(g.stmt, 7, film.tmdbId);
  bindNullableText(g.stmt, 8, film.imdbId);
  sqlite3_bind_double(g.stmt, 9, film.rating);
  sqlite3_bind_int64(g.stmt, 10, film.addedDate);
  sqlite3_bind_int(g.stmt, 11, static_cast<int>(film.matchStatus));
  sqlite3_bind_int(g.stmt, 12, static_cast<int>(film.mediaType));
  sqlite3_bind_int(g.stmt, 13, film.seasonNumber);

  if (sqlite3_step(g.stmt) != SQLITE_DONE) {
    return false;
  }

  film.id = sqlite3_last_insert_rowid(m_db);
  return true;
}

bool Database::updateFilm(const Film &film) {
  if (!m_db)
    return false;

  const char *sql =
      "UPDATE films SET title=?, year=?, runtime_minutes=?, plot=?, "
      "poster_path=?, tmdb_id=?, imdb_id=?, rating=?, match_status=?, "
      "media_type=?, season_number=? "
      "WHERE id=?";

  StmtGuard g;
  if (sqlite3_prepare_v2(m_db, sql, -1, &g.stmt, nullptr) != SQLITE_OK) {
    return false;
  }

  bindNullableText(g.stmt, 1, film.title);
  sqlite3_bind_int(g.stmt, 2, film.year);
  sqlite3_bind_int(g.stmt, 3, film.runtimeMinutes);
  bindNullableText(g.stmt, 4, film.plot);
  bindNullableText(g.stmt, 5, film.posterPath);
  sqlite3_bind_int(g.stmt, 6, film.tmdbId);
  bindNullableText(g.stmt, 7, film.imdbId);
  sqlite3_bind_double(g.stmt, 8, film.rating);
  sqlite3_bind_int(g.stmt, 9, static_cast<int>(film.matchStatus));
  sqlite3_bind_int(g.stmt, 10, static_cast<int>(film.mediaType));
  sqlite3_bind_int(g.stmt, 11, film.seasonNumber);
  sqlite3_bind_int64(g.stmt, 12, film.id);

  return sqlite3_step(g.stmt) == SQLITE_DONE;
}

bool Database::deleteFilm(int64_t filmId) {
  if (!m_db)
    return false;

  StmtGuard g;
  if (sqlite3_prepare_v2(m_db, "DELETE FROM films WHERE id=?", -1, &g.stmt,
                         nullptr) != SQLITE_OK) {
    return false;
  }
  sqlite3_bind_int64(g.stmt, 1, filmId);
  return sqlite3_step(g.stmt) == SQLITE_DONE;
}

bool Database::clearFilmAssociations(int64_t filmId) {
  if (!m_db)
    return false;

  const char *sqls[] = {
      "DELETE FROM film_genres WHERE film_id=?",
      "DELETE FROM film_actors WHERE film_id=?",
      "DELETE FROM film_directors WHERE film_id=?",
  };

  for (const char *sql : sqls) {
    StmtGuard g;
    if (sqlite3_prepare_v2(m_db, sql, -1, &g.stmt, nullptr) != SQLITE_OK) {
      return false;
    }
    sqlite3_bind_int64(g.stmt, 1, filmId);
    if (sqlite3_step(g.stmt) != SQLITE_DONE) {
      return false;
    }
  }
  return true;
}

std::optional<Film> Database::getFilmById(int64_t filmId) const {
  if (!m_db)
    return std::nullopt;

  StmtGuard g;
  if (sqlite3_prepare_v2(m_db, "SELECT * FROM films WHERE id=?", -1, &g.stmt,
                         nullptr) != SQLITE_OK) {
    return std::nullopt;
  }
  sqlite3_bind_int64(g.stmt, 1, filmId);
  if (sqlite3_step(g.stmt) == SQLITE_ROW) {
    return filmFromRow(g.stmt);
  }
  return std::nullopt;
}

std::optional<Film> Database::getFilmByPath(const QString &filePath) const {
  if (!m_db)
    return std::nullopt;

  StmtGuard g;
  if (sqlite3_prepare_v2(m_db, "SELECT * FROM films WHERE file_path=?", -1,
                         &g.stmt, nullptr) != SQLITE_OK) {
    return std::nullopt;
  }
  bindText(g.stmt, 1, filePath);
  if (sqlite3_step(g.stmt) == SQLITE_ROW) {
    return filmFromRow(g.stmt);
  }
  return std::nullopt;
}

QVector<Film> Database::getFilms(const FilterState &filter, int limit,
                                 int offset) const {
  QVector<Film> films;
  if (!m_db)
    return films;

  QString sql = QStringLiteral("SELECT f.* FROM films f");
  QStringList conditions;
  QVector<QString> textBindings;
  QVector<int> intBindings;
  QVector<bool> isIntBinding;

  if (!filter.genre.isEmpty()) {
    const QStringList matchGenres = expandedMatchGenres(filter.genre);
    QStringList placeholders;
    placeholders.reserve(matchGenres.size());
    for (const QString &gname : matchGenres) {
      placeholders.append(QStringLiteral("?"));
      textBindings.append(gname);
      isIntBinding.append(false);
    }
    conditions.append(
        QStringLiteral("EXISTS (SELECT 1 FROM film_genres fg"
                       " JOIN genres g ON fg.genre_id = g.id"
                       " WHERE fg.film_id = f.id AND g.name IN (%1))")
            .arg(placeholders.join(QStringLiteral(", "))));
  }

  if (filter.yearFrom > 0) {
    conditions.append(QStringLiteral("f.year >= ?"));
    intBindings.append(filter.yearFrom);
    isIntBinding.append(true);
  }

  if (filter.yearTo > 0) {
    conditions.append(QStringLiteral("f.year <= ?"));
    intBindings.append(filter.yearTo);
    isIntBinding.append(true);
  }

  if (!filter.searchText.isEmpty()) {
    conditions.append(QStringLiteral("f.title LIKE ?"));
    textBindings.append(QStringLiteral("%") + filter.searchText +
                        QStringLiteral("%"));
    isIntBinding.append(false);
  }

  if (!filter.plotText.isEmpty()) {
    conditions.append(QStringLiteral("f.plot LIKE ?"));
    textBindings.append(QStringLiteral("%") + filter.plotText +
                        QStringLiteral("%"));
    isIntBinding.append(false);
  }

  if (!filter.actor.isEmpty()) {
    conditions.append(
        QStringLiteral("f.id IN (SELECT fa.film_id FROM film_actors fa"
                       " JOIN actors a ON fa.actor_id = a.id"
                       " WHERE a.name LIKE ?)"));
    textBindings.append(QStringLiteral("%") + filter.actor +
                        QStringLiteral("%"));
    isIntBinding.append(false);
  }

  if (!filter.director.isEmpty()) {
    conditions.append(
        QStringLiteral("f.id IN (SELECT fd.film_id FROM film_directors fd"
                       " JOIN directors d ON fd.director_id = d.id"
                       " WHERE d.name LIKE ?)"));
    textBindings.append(QStringLiteral("%") + filter.director +
                        QStringLiteral("%"));
    isIntBinding.append(false);
  }

  if (!conditions.isEmpty()) {
    sql += QStringLiteral(" WHERE ") +
           conditions.join(QStringLiteral(" AND "));
  }

  if (filter.sortBy == QStringLiteral("year")) {
    sql += QStringLiteral(" ORDER BY f.year");
  } else if (filter.sortBy == QStringLiteral("rating")) {
    sql += QStringLiteral(" ORDER BY f.rating");
  } else if (filter.sortBy == QStringLiteral("added")) {
    sql += QStringLiteral(" ORDER BY f.added_date");
  } else {
    sql += QStringLiteral(" ORDER BY f.title COLLATE NOCASE");
  }
  sql += filter.sortAscending ? QStringLiteral(" ASC") : QStringLiteral(" DESC");

  if (limit > 0) {
    sql += QStringLiteral(" LIMIT ? OFFSET ?");
  }

  StmtGuard g;
  const QByteArray sqlUtf8 = sql.toUtf8();
  if (sqlite3_prepare_v2(m_db, sqlUtf8.constData(), sqlUtf8.size(), &g.stmt,
                         nullptr) != SQLITE_OK) {
    qWarning() << "Failed to query films:" << lastError();
    return films;
  }

  int bindIdx = 1;
  int textIdx = 0;
  int intIdx = 0;
  for (bool isInt : isIntBinding) {
    if (isInt) {
      sqlite3_bind_int(g.stmt, bindIdx++, intBindings.at(intIdx++));
    } else {
      bindText(g.stmt, bindIdx++, textBindings.at(textIdx++));
    }
  }

  if (limit > 0) {
    sqlite3_bind_int(g.stmt, bindIdx++, limit);
    sqlite3_bind_int(g.stmt, bindIdx++, offset);
  }

  while (sqlite3_step(g.stmt) == SQLITE_ROW) {
    films.append(filmFromRow(g.stmt));
  }

  return films;
}

QVector<Film> Database::getUnmatchedFilms() const {
  QVector<Film> films;
  if (!m_db)
    return films;

  StmtGuard g;
  if (sqlite3_prepare_v2(
          m_db,
          "SELECT * FROM films WHERE match_status = 0 ORDER BY file_path", -1,
          &g.stmt, nullptr) != SQLITE_OK) {
    return films;
  }

  while (sqlite3_step(g.stmt) == SQLITE_ROW) {
    films.append(filmFromRow(g.stmt));
  }
  return films;
}

int Database::countFilms() const {
  if (!m_db)
    return 0;

  StmtGuard g;
  if (sqlite3_prepare_v2(m_db, "SELECT COUNT(*) FROM films", -1, &g.stmt,
                         nullptr) != SQLITE_OK) {
    return 0;
  }
  if (sqlite3_step(g.stmt) == SQLITE_ROW) {
    return sqlite3_column_int(g.stmt, 0);
  }
  return 0;
}

int Database::countUnmatchedFilms() const {
  if (!m_db)
    return 0;

  StmtGuard g;
  if (sqlite3_prepare_v2(m_db,
                         "SELECT COUNT(*) FROM films WHERE match_status = 0",
                         -1, &g.stmt, nullptr) != SQLITE_OK) {
    return 0;
  }
  if (sqlite3_step(g.stmt) == SQLITE_ROW) {
    return sqlite3_column_int(g.stmt, 0);
  }
  return 0;
}

bool Database::attachFilmFile(int64_t filmId, const QString &filePath,
                              const QString &label, int sortOrder) {
  if (!m_db)
    return false;

  const char *sql =
      "INSERT OR IGNORE INTO film_files (film_id, file_path, label, "
      "sort_order) VALUES (?, ?, ?, ?)";
  StmtGuard g;
  if (sqlite3_prepare_v2(m_db, sql, -1, &g.stmt, nullptr) != SQLITE_OK) {
    return false;
  }
  sqlite3_bind_int64(g.stmt, 1, filmId);
  bindText(g.stmt, 2, filePath);
  bindNullableText(g.stmt, 3, label);
  sqlite3_bind_int(g.stmt, 4, sortOrder);
  return sqlite3_step(g.stmt) == SQLITE_DONE;
}

bool Database::deleteFilmFile(int64_t filmFileId) {
  if (!m_db)
    return false;

  StmtGuard g;
  if (sqlite3_prepare_v2(m_db, "DELETE FROM film_files WHERE id=?", -1, &g.stmt,
                         nullptr) != SQLITE_OK) {
    return false;
  }
  sqlite3_bind_int64(g.stmt, 1, filmFileId);
  return sqlite3_step(g.stmt) == SQLITE_DONE;
}

QVector<FilmFile> Database::getFilmFiles(int64_t filmId) const {
  QVector<FilmFile> files;
  if (!m_db)
    return files;

  const char *sql =
      "SELECT id, film_id, file_path, label, sort_order FROM film_files "
      "WHERE film_id = ? ORDER BY sort_order ASC, id ASC";
  StmtGuard g;
  if (sqlite3_prepare_v2(m_db, sql, -1, &g.stmt, nullptr) != SQLITE_OK) {
    return files;
  }
  sqlite3_bind_int64(g.stmt, 1, filmId);
  while (sqlite3_step(g.stmt) == SQLITE_ROW) {
    files.append(filmFileFromRow(g.stmt));
  }
  return files;
}

bool Database::isFileTracked(const QString &filePath) const {
  if (!m_db)
    return false;

  const char *sql =
      "SELECT 1 FROM films WHERE file_path = ? "
      "UNION ALL "
      "SELECT 1 FROM film_files WHERE file_path = ? "
      "UNION ALL "
      "SELECT 1 FROM episodes WHERE file_path = ? "
      "LIMIT 1";
  StmtGuard g;
  if (sqlite3_prepare_v2(m_db, sql, -1, &g.stmt, nullptr) != SQLITE_OK) {
    return false;
  }
  bindText(g.stmt, 1, filePath);
  bindText(g.stmt, 2, filePath);
  bindText(g.stmt, 3, filePath);
  return sqlite3_step(g.stmt) == SQLITE_ROW;
}

bool Database::insertEpisode(Episode &episode) {
  if (!m_db)
    return false;

  const char *sql =
      "INSERT INTO episodes (season_id, episode_number, title, file_path, "
      "runtime_minutes, plot, tmdb_id, air_date) "
      "VALUES (?, ?, ?, ?, ?, ?, ?, ?)";
  StmtGuard g;
  if (sqlite3_prepare_v2(m_db, sql, -1, &g.stmt, nullptr) != SQLITE_OK) {
    return false;
  }
  sqlite3_bind_int64(g.stmt, 1, episode.seasonId);
  sqlite3_bind_int(g.stmt, 2, episode.episodeNumber);
  bindNullableText(g.stmt, 3, episode.title);
  bindNullableText(g.stmt, 4, episode.filePath);
  sqlite3_bind_int(g.stmt, 5, episode.runtimeMinutes);
  bindNullableText(g.stmt, 6, episode.plot);
  sqlite3_bind_int(g.stmt, 7, episode.tmdbId);
  bindNullableText(g.stmt, 8, episode.airDate);

  if (sqlite3_step(g.stmt) != SQLITE_DONE) {
    return false;
  }
  episode.id = sqlite3_last_insert_rowid(m_db);
  return true;
}

bool Database::updateEpisode(const Episode &episode) {
  if (!m_db)
    return false;

  const char *sql =
      "UPDATE episodes SET season_id=?, episode_number=?, title=?, "
      "runtime_minutes=?, plot=?, tmdb_id=?, air_date=? "
      "WHERE id=?";
  StmtGuard g;
  if (sqlite3_prepare_v2(m_db, sql, -1, &g.stmt, nullptr) != SQLITE_OK) {
    return false;
  }
  sqlite3_bind_int64(g.stmt, 1, episode.seasonId);
  sqlite3_bind_int(g.stmt, 2, episode.episodeNumber);
  bindNullableText(g.stmt, 3, episode.title);
  sqlite3_bind_int(g.stmt, 4, episode.runtimeMinutes);
  bindNullableText(g.stmt, 5, episode.plot);
  sqlite3_bind_int(g.stmt, 6, episode.tmdbId);
  bindNullableText(g.stmt, 7, episode.airDate);
  sqlite3_bind_int64(g.stmt, 8, episode.id);
  return sqlite3_step(g.stmt) == SQLITE_DONE;
}

QVector<Episode> Database::getEpisodesForSeason(int64_t seasonId) const {
  QVector<Episode> list;
  if (!m_db)
    return list;

  StmtGuard g;
  if (sqlite3_prepare_v2(
          m_db,
          "SELECT * FROM episodes WHERE season_id = ? ORDER BY episode_number",
          -1, &g.stmt, nullptr) != SQLITE_OK) {
    return list;
  }
  sqlite3_bind_int64(g.stmt, 1, seasonId);
  while (sqlite3_step(g.stmt) == SQLITE_ROW) {
    list.append(episodeFromRow(g.stmt));
  }
  return list;
}

std::optional<Episode> Database::getEpisodeByPath(const QString &filePath) const {
  if (!m_db)
    return std::nullopt;

  StmtGuard g;
  if (sqlite3_prepare_v2(m_db, "SELECT * FROM episodes WHERE file_path = ?", -1,
                         &g.stmt, nullptr) != SQLITE_OK) {
    return std::nullopt;
  }
  bindText(g.stmt, 1, filePath);
  if (sqlite3_step(g.stmt) == SQLITE_ROW) {
    return episodeFromRow(g.stmt);
  }
  return std::nullopt;
}

int Database::countEpisodesForSeason(int64_t seasonId) const {
  if (!m_db)
    return 0;

  StmtGuard g;
  if (sqlite3_prepare_v2(m_db,
                         "SELECT COUNT(*) FROM episodes WHERE season_id = ?",
                         -1, &g.stmt, nullptr) != SQLITE_OK) {
    return 0;
  }
  sqlite3_bind_int64(g.stmt, 1, seasonId);
  if (sqlite3_step(g.stmt) == SQLITE_ROW) {
    return sqlite3_column_int(g.stmt, 0);
  }
  return 0;
}

int Database::getOrCreateGenre(const QString &name) {
  {
    StmtGuard g;
    if (sqlite3_prepare_v2(m_db, "SELECT id FROM genres WHERE name = ?", -1,
                           &g.stmt, nullptr) == SQLITE_OK) {
      bindText(g.stmt, 1, name);
      if (sqlite3_step(g.stmt) == SQLITE_ROW) {
        return sqlite3_column_int(g.stmt, 0);
      }
    }
  }

  StmtGuard g;
  if (sqlite3_prepare_v2(m_db, "INSERT INTO genres (name) VALUES (?)", -1,
                         &g.stmt, nullptr) == SQLITE_OK) {
    bindText(g.stmt, 1, name);
    if (sqlite3_step(g.stmt) == SQLITE_DONE) {
      return static_cast<int>(sqlite3_last_insert_rowid(m_db));
    }
  }
  return -1;
}

bool Database::addGenreToFilm(int64_t filmId, const QString &genre) {
  if (!m_db || genre.isEmpty())
    return false;

  const int genreId = getOrCreateGenre(genre);
  if (genreId < 0)
    return false;

  StmtGuard g;
  if (sqlite3_prepare_v2(
          m_db,
          "INSERT OR IGNORE INTO film_genres (film_id, genre_id) VALUES (?, ?)",
          -1, &g.stmt, nullptr) != SQLITE_OK) {
    return false;
  }
  sqlite3_bind_int64(g.stmt, 1, filmId);
  sqlite3_bind_int(g.stmt, 2, genreId);
  return sqlite3_step(g.stmt) == SQLITE_DONE;
}

QStringList Database::getGenresForFilm(int64_t filmId) const {
  QStringList genres;
  if (!m_db)
    return genres;

  const char *sql = "SELECT g.name FROM genres g"
                    " JOIN film_genres fg ON g.id = fg.genre_id"
                    " WHERE fg.film_id = ?"
                    " ORDER BY g.name";
  StmtGuard g;
  if (sqlite3_prepare_v2(m_db, sql, -1, &g.stmt, nullptr) != SQLITE_OK) {
    return genres;
  }
  sqlite3_bind_int64(g.stmt, 1, filmId);
  while (sqlite3_step(g.stmt) == SQLITE_ROW) {
    genres.append(colText(g.stmt, 0));
  }
  return genres;
}

QStringList Database::getAllGenres() const {
  QStringList genres;
  if (!m_db)
    return genres;

  const char *sql = "SELECT DISTINCT g.name FROM genres g"
                    " JOIN film_genres fg ON g.id = fg.genre_id"
                    " ORDER BY g.name";
  StmtGuard g;
  if (sqlite3_prepare_v2(m_db, sql, -1, &g.stmt, nullptr) != SQLITE_OK) {
    return genres;
  }

  QSet<QString> unique;
  while (sqlite3_step(g.stmt) == SQLITE_ROW) {
    const QString raw = colText(g.stmt, 0);
    for (const QString &canonical : canonicalDisplayGenres(raw)) {
      if (!canonical.isEmpty()) {
        unique.insert(canonical);
      }
    }
  }

  genres = unique.values();
  std::sort(genres.begin(), genres.end(),
            [](const QString &a, const QString &b) {
              return a.compare(b, Qt::CaseInsensitive) < 0;
            });
  return genres;
}

int Database::getOrCreateActor(const QString &name, int tmdbId) {
  {
    StmtGuard g;
    if (sqlite3_prepare_v2(m_db, "SELECT id FROM actors WHERE name = ?", -1,
                           &g.stmt, nullptr) == SQLITE_OK) {
      bindText(g.stmt, 1, name);
      if (sqlite3_step(g.stmt) == SQLITE_ROW) {
        return sqlite3_column_int(g.stmt, 0);
      }
    }
  }

  StmtGuard g;
  if (sqlite3_prepare_v2(m_db,
                         "INSERT INTO actors (name, tmdb_id) VALUES (?, ?)", -1,
                         &g.stmt, nullptr) == SQLITE_OK) {
    bindText(g.stmt, 1, name);
    sqlite3_bind_int(g.stmt, 2, tmdbId);
    if (sqlite3_step(g.stmt) == SQLITE_DONE) {
      return static_cast<int>(sqlite3_last_insert_rowid(m_db));
    }
  }
  return -1;
}

bool Database::addActorToFilm(int64_t filmId, const QString &name,
                              const QString &role, int castOrder, int tmdbId) {
  if (!m_db || name.isEmpty())
    return false;

  const int actorId = getOrCreateActor(name, tmdbId);
  if (actorId < 0)
    return false;

  StmtGuard g;
  if (sqlite3_prepare_v2(
          m_db,
          "INSERT OR REPLACE INTO film_actors (film_id, actor_id, role, "
          "cast_order) VALUES (?, ?, ?, ?)",
          -1, &g.stmt, nullptr) != SQLITE_OK) {
    return false;
  }
  sqlite3_bind_int64(g.stmt, 1, filmId);
  sqlite3_bind_int(g.stmt, 2, actorId);
  bindNullableText(g.stmt, 3, role);
  sqlite3_bind_int(g.stmt, 4, castOrder);
  return sqlite3_step(g.stmt) == SQLITE_DONE;
}

QVector<CastMember> Database::getActorsForFilm(int64_t filmId) const {
  QVector<CastMember> actors;
  if (!m_db)
    return actors;

  const char *sql =
      "SELECT a.id, a.name, fa.role, fa.cast_order, a.tmdb_id FROM actors a"
      " JOIN film_actors fa ON a.id = fa.actor_id"
      " WHERE fa.film_id = ?"
      " ORDER BY fa.cast_order";
  StmtGuard g;
  if (sqlite3_prepare_v2(m_db, sql, -1, &g.stmt, nullptr) != SQLITE_OK) {
    return actors;
  }
  sqlite3_bind_int64(g.stmt, 1, filmId);
  while (sqlite3_step(g.stmt) == SQLITE_ROW) {
    CastMember m;
    m.id = sqlite3_column_int(g.stmt, 0);
    m.name = colText(g.stmt, 1);
    m.role = colText(g.stmt, 2);
    m.castOrder = sqlite3_column_int(g.stmt, 3);
    m.tmdbId = sqlite3_column_int(g.stmt, 4);
    actors.append(m);
  }
  return actors;
}

QStringList Database::getAllActors() const {
  QStringList actors;
  if (!m_db)
    return actors;

  StmtGuard g;
  if (sqlite3_prepare_v2(m_db,
                         "SELECT DISTINCT name FROM actors ORDER BY name", -1,
                         &g.stmt, nullptr) != SQLITE_OK) {
    return actors;
  }
  while (sqlite3_step(g.stmt) == SQLITE_ROW) {
    actors.append(colText(g.stmt, 0));
  }
  return actors;
}

int Database::getOrCreateDirector(const QString &name, int tmdbId) {
  {
    StmtGuard g;
    if (sqlite3_prepare_v2(m_db, "SELECT id FROM directors WHERE name = ?", -1,
                           &g.stmt, nullptr) == SQLITE_OK) {
      bindText(g.stmt, 1, name);
      if (sqlite3_step(g.stmt) == SQLITE_ROW) {
        return sqlite3_column_int(g.stmt, 0);
      }
    }
  }

  StmtGuard g;
  if (sqlite3_prepare_v2(m_db,
                         "INSERT INTO directors (name, tmdb_id) VALUES (?, ?)",
                         -1, &g.stmt, nullptr) == SQLITE_OK) {
    bindText(g.stmt, 1, name);
    sqlite3_bind_int(g.stmt, 2, tmdbId);
    if (sqlite3_step(g.stmt) == SQLITE_DONE) {
      return static_cast<int>(sqlite3_last_insert_rowid(m_db));
    }
  }
  return -1;
}

bool Database::addDirectorToFilm(int64_t filmId, const QString &name,
                                 int tmdbId) {
  if (!m_db || name.isEmpty())
    return false;

  const int directorId = getOrCreateDirector(name, tmdbId);
  if (directorId < 0)
    return false;

  StmtGuard g;
  if (sqlite3_prepare_v2(
          m_db,
          "INSERT OR IGNORE INTO film_directors (film_id, director_id) "
          "VALUES (?, ?)",
          -1, &g.stmt, nullptr) != SQLITE_OK) {
    return false;
  }
  sqlite3_bind_int64(g.stmt, 1, filmId);
  sqlite3_bind_int(g.stmt, 2, directorId);
  return sqlite3_step(g.stmt) == SQLITE_DONE;
}

QVector<Person> Database::getDirectorsForFilm(int64_t filmId) const {
  QVector<Person> directors;
  if (!m_db)
    return directors;

  const char *sql = "SELECT d.id, d.name, d.tmdb_id FROM directors d"
                    " JOIN film_directors fd ON d.id = fd.director_id"
                    " WHERE fd.film_id = ?";
  StmtGuard g;
  if (sqlite3_prepare_v2(m_db, sql, -1, &g.stmt, nullptr) != SQLITE_OK) {
    return directors;
  }
  sqlite3_bind_int64(g.stmt, 1, filmId);
  while (sqlite3_step(g.stmt) == SQLITE_ROW) {
    Person p;
    p.id = sqlite3_column_int(g.stmt, 0);
    p.name = colText(g.stmt, 1);
    p.tmdbId = sqlite3_column_int(g.stmt, 2);
    directors.append(p);
  }
  return directors;
}

QStringList Database::getAllDirectors() const {
  QStringList directors;
  if (!m_db)
    return directors;

  StmtGuard g;
  if (sqlite3_prepare_v2(m_db,
                         "SELECT DISTINCT name FROM directors ORDER BY name",
                         -1, &g.stmt, nullptr) != SQLITE_OK) {
    return directors;
  }
  while (sqlite3_step(g.stmt) == SQLITE_ROW) {
    directors.append(colText(g.stmt, 0));
  }
  return directors;
}

} // namespace reelvault

#pragma once

#include <QMetaType>
#include <QString>
#include <QStringList>
#include <cstdint>

namespace reelvault {

inline constexpr const char *kAppName = "ReelVault";
inline constexpr const char *kAppId = "com.github.reelvault";
inline constexpr const char *kConfigDirName = "reelvault";
inline constexpr const char *kLegacyDirName = "reelgtk";
inline constexpr const char *kCacheDirName = "reelvault";
inline constexpr const char *kDbFilename = "library.db";
inline constexpr const char *kConfigFilename = "config.ini";
inline constexpr const char *kTmdbDefaultLanguage = "en-US";

inline constexpr int kPosterBaseWidth = 150;
inline constexpr int kPosterBaseHeight = 225;
inline constexpr int kPosterThumbWidth = 150;
inline constexpr int kPosterThumbHeight = 225;
inline constexpr int kPosterFullWidth = 500;

enum class ThemePreference : int {
  System = 0,
  Light = 1,
  Dark = 2,
};

enum class MatchStatus : int {
  Unmatched = 0,
  Auto = 1,
  Manual = 2,
  Ignored = 3,
};

enum class MediaType : int {
  Film = 0,
  TvSeason = 1,
};

struct AppPaths {
  QString configPath;
  QString dbPath;
  QString cachePath;
  QString posterCachePath;
};

struct Film {
  int64_t id = 0;
  QString filePath;
  QString title;
  int year = 0;
  int runtimeMinutes = 0;
  QString plot;
  QString posterPath;
  int tmdbId = 0;
  QString imdbId;
  double rating = 0.0;
  int64_t addedDate = 0;
  MatchStatus matchStatus = MatchStatus::Unmatched;
  MediaType mediaType = MediaType::Film;
  int seasonNumber = 0;
};

struct Episode {
  int64_t id = 0;
  int64_t seasonId = 0;
  int episodeNumber = 0;
  QString title;
  QString filePath;
  int runtimeMinutes = 0;
  QString plot;
  int tmdbId = 0;
  QString airDate;
};

struct FilmFile {
  int64_t id = 0;
  int64_t filmId = 0;
  QString filePath;
  QString label;
  int sortOrder = 0;
};

struct Person {
  int id = 0;
  QString name;
  int tmdbId = 0;
};

struct CastMember {
  int id = 0;
  QString name;
  QString role;
  int castOrder = 0;
  int tmdbId = 0;
};

struct FilterState {
  QString genre; /* Dropdown genre */
  QStringList includeGenres;
  QStringList excludeGenres;

  int yearFrom = 0;
  int yearTo = 0;
  int excludeYearFrom = 0;
  int excludeYearTo = 0;

  QStringList actors;
  QStringList excludeActors;
  QStringList directors;
  QStringList excludeDirectors;

  QString searchText;
  QStringList excludeTitles;
  QString plotText;
  QStringList excludePlots;

  double ratingMin = -1.0;
  bool ratingMinExclusive = false;
  double ratingMax = -1.0;
  bool ratingMaxExclusive = false;

  int runtimeMin = -1;
  bool runtimeMinExclusive = false;
  int runtimeMax = -1;
  bool runtimeMaxExclusive = false;

  int mediaTypeFilter = -1; /* -1 = any, 0 = Film, 1 = TvSeason */

  QString statusFilter; /* matched, unmatched, auto, manual, ignored */
  bool negateStatusFilter = false;

  QStringList includePaths;
  QStringList excludePaths;

  QString imdbIdFilter;
  int tmdbIdFilter = 0;

  QString sortBy = QStringLiteral("title");
  bool sortAscending = true;
};

struct TmdbSearchResult {
  int tmdbId = 0;
  QString title;
  QString originalTitle;
  int year = 0;
  QString posterPath;
  QString overview;
  double voteAverage = 0.0;
  double popularity = 0.0;
  int voteCount = 0;
  bool isTv = false;
};

} // namespace reelvault

Q_DECLARE_METATYPE(reelvault::Film)
Q_DECLARE_METATYPE(reelvault::TmdbSearchResult)

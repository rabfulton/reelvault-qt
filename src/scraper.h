#pragma once

#include "database.h"
#include "models.h"
#include <QString>
#include <QVector>
#include <atomic>
#include <functional>
#include <optional>

namespace reelvault {

struct ScraperConfig {
  QString apiKey;
  QString language;
  QString posterCachePath;
};

struct ParsedSearchInput {
  enum class Kind {
    Title,
    ImdbId,
    TmdbMovieId,
    TmdbTvId,
  };

  Kind kind = Kind::Title;
  QString query;
  QString externalId;
  int tmdbId = 0;
  int year = 0;
};

/* Parse user search input to detect IMDb IDs/URLs, TMDB IDs/URLs, or title + optional year. */
ParsedSearchInput parseMatchSearchInput(const QString &rawInput, bool preferTv);

/* Select the best confident auto-match from TMDB search candidates using title
 * similarity (against both title and originalTitle), year proximity (±1 year
 * tolerance), and popularity tie-breaking. Returns nullopt if ambiguous/weak. */
std::optional<TmdbSearchResult>
selectBestAutoMatch(const QString &queryTitle, int queryYear, bool isTv,
                    const QVector<TmdbSearchResult> &candidates);

/* Generate simplified alternate search queries (e.g. '&' <-> 'and',
 * Roman <-> Arabic numerals) when the primary query yields no confident match. */
QStringList generateFallbackQueries(const QString &title);

/* TMDB HTTP client and metadata scraper using Qt6 Network + JSON.
 * All methods are synchronous and designed to be called from worker threads. */
class Scraper {
public:
  explicit Scraper(ScraperConfig config);

  QVector<TmdbSearchResult>
  searchMovies(const QString &query, int year = 0,
               const std::atomic<bool> *cancelFlag = nullptr) const;

  QVector<TmdbSearchResult>
  searchTv(const QString &query, int year = 0,
           const std::atomic<bool> *cancelFlag = nullptr) const;

  /* Lookup by IMDb ID (e.g. tt0133093) using TMDB /find endpoint. */
  QVector<TmdbSearchResult>
  findByImdbId(const QString &imdbId, bool preferTv = false,
               const std::atomic<bool> *cancelFlag = nullptr) const;

  /* Fetch single movie or TV show summary by TMDB ID. */
  QVector<TmdbSearchResult>
  lookupByTmdbId(int tmdbId, bool isTv,
                 const std::atomic<bool> *cancelFlag = nullptr) const;

  /* Smart manual match search supporting IMDb IDs/URLs, TMDB IDs/URLs, and title + year. */
  QVector<TmdbSearchResult>
  searchManual(const QString &rawInput, bool preferTv,
               const std::atomic<bool> *cancelFlag = nullptr) const;

  bool fetchAndUpdate(Database &db, int64_t filmId, int tmdbId,
                      bool *genresDirty = nullptr,
                      const std::atomic<bool> *cancelFlag = nullptr) const;

  bool downloadPoster(const QString &posterPath, int tmdbId,
                      const std::atomic<bool> *cancelFlag = nullptr) const;

  using ProgressCallback =
      std::function<void(int done, int total, const QString &currentTitle)>;

  /* Scrape all unmatched films in the database with rate limiting. */
  bool scrapeUnmatched(Database &db, const ProgressCallback &progressCb,
                       bool *genresDirty = nullptr,
                       const std::atomic<bool> *cancelFlag = nullptr) const;

private:
  QByteArray httpGet(const QUrl &url, int timeoutMs,
                     const std::atomic<bool> *cancelFlag) const;
  bool downloadFile(const QUrl &url, const QString &destPath,
                    const std::atomic<bool> *cancelFlag) const;
  bool fetchTvSeasonDetails(Database &db, Film &film, int showId,
                            bool *genresDirty,
                            const std::atomic<bool> *cancelFlag) const;

  ScraperConfig m_config;
};

} // namespace reelvault

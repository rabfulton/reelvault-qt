#include "scraper.h"
#include "scanner.h"
#include "utils.h"

#include <QDir>
#include <QEventLoop>
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRegularExpression>
#include <QSaveFile>
#include <QThread>
#include <QTimer>
#include <QUrl>
#include <QUrlQuery>
#include <algorithm>
#include <cmath>

namespace reelvault {

namespace {

const QString kTmdbApiBase = QStringLiteral("https://api.themoviedb.org/3");
const QString kTmdbImageBase = QStringLiteral("https://image.tmdb.org/t/p");

int parseYearFromDate(const QString &date) {
  if (date.size() < 4) {
    return 0;
  }
  return date.left(4).toInt();
}

} // namespace

ParsedSearchInput parseMatchSearchInput(const QString &rawInput, bool preferTv) {
  ParsedSearchInput out;
  const QString trimmed = rawInput.trimmed();
  if (trimmed.isEmpty()) {
    return out;
  }

  /* 1. IMDb ID or IMDb URL (e.g. tt0133093 or https://www.imdb.com/title/tt0133093/) */
  static const QRegularExpression reImdb(
      QStringLiteral("(?:^|[^a-zA-Z0-9])(tt\\d{6,10})(?:$|[^0-9])"),
      QRegularExpression::CaseInsensitiveOption);
  const auto imdbMatch = reImdb.match(trimmed);
  if (imdbMatch.hasMatch()) {
    out.kind = ParsedSearchInput::Kind::ImdbId;
    out.externalId = imdbMatch.captured(1).toLower();
    return out;
  }

  /* 2. TMDB URL (e.g. https://www.themoviedb.org/movie/603-the-matrix or /tv/1396) */
  static const QRegularExpression reTmdbUrl(
      QStringLiteral("themoviedb\\.org/(movie|tv)/(\\d+)"),
      QRegularExpression::CaseInsensitiveOption);
  const auto tmdbUrlMatch = reTmdbUrl.match(trimmed);
  if (tmdbUrlMatch.hasMatch()) {
    const bool isTv =
        tmdbUrlMatch.captured(1).compare(QStringLiteral("tv"), Qt::CaseInsensitive) == 0;
    out.kind = isTv ? ParsedSearchInput::Kind::TmdbTvId
                    : ParsedSearchInput::Kind::TmdbMovieId;
    out.tmdbId = tmdbUrlMatch.captured(2).toInt();
    return out;
  }

  /* 3. Explicit TMDB prefix (e.g. tmdb:603, tmdb:movie:603, tmdb:tv:1396) */
  static const QRegularExpression reTmdbPrefix(
      QStringLiteral("^tmdb\\s*:\\s*(?:(movie|tv)\\s*:\\s*)?(\\d+)$"),
      QRegularExpression::CaseInsensitiveOption);
  const auto tmdbPrefixMatch = reTmdbPrefix.match(trimmed);
  if (tmdbPrefixMatch.hasMatch()) {
    const QString typePart = tmdbPrefixMatch.captured(1);
    const bool isTv =
        typePart.isEmpty()
            ? preferTv
            : (typePart.compare(QStringLiteral("tv"), Qt::CaseInsensitive) == 0);
    out.kind = isTv ? ParsedSearchInput::Kind::TmdbTvId
                    : ParsedSearchInput::Kind::TmdbMovieId;
    out.tmdbId = tmdbPrefixMatch.captured(2).toInt();
    return out;
  }

  /* 4. Title with optional trailing year like "Dune (2021)" or "Dune 2021"
   *    (preserves pure-year titles like "2046" or "1917" since title must be non-empty). */
  static const QRegularExpression reTrailingYear(
      QStringLiteral("^(.+?)\\s+[\\(\\[]?((?:19|20)\\d{2})[\\)\\]]?$"));
  const auto yearMatch = reTrailingYear.match(trimmed);
  if (yearMatch.hasMatch()) {
    const QString titlePart = yearMatch.captured(1).trimmed();
    if (!titlePart.isEmpty()) {
      out.kind = ParsedSearchInput::Kind::Title;
      out.query = titlePart;
      out.year = yearMatch.captured(2).toInt();
      return out;
    }
  }

  out.kind = ParsedSearchInput::Kind::Title;
  out.query = trimmed;
  return out;
}

namespace {

QString stripTvSeasonSuffix(const QString &title) {
  QString out = title;
  static const QRegularExpression reSeasonSuffix(
      QStringLiteral("\\s*(?:-\\s*)?(?:season\\s*\\d+|series\\s*\\d+|specials|s\\d{1,2})\\s*$"),
      QRegularExpression::CaseInsensitiveOption);
  out.remove(reSeasonSuffix);
  return out.trimmed();
}

struct ScoredCandidate {
  const TmdbSearchResult *result = nullptr;
  double titleSim = 0.0;
  double totalScore = -1.0;
};

ScoredCandidate scoreCandidate(const QString &cleanLocalTitle, int queryYear,
                               const TmdbSearchResult &cand) {
  ScoredCandidate sc;
  sc.result = &cand;

  double sim = utils::titleSimilarity(cleanLocalTitle, cand.title);
  if (!cand.originalTitle.isEmpty()) {
    sim = std::max(sim,
                   utils::titleSimilarity(cleanLocalTitle, cand.originalTitle));
  }
  sc.titleSim = sim;

  if (sim < 0.55) {
    sc.totalScore = -1.0;
    return sc;
  }

  double score = sim;

  if (queryYear > 0 && cand.year > 0) {
    const int diff = std::abs(cand.year - queryYear);
    if (diff == 0) {
      score += 0.25;
    } else if (diff == 1) {
      score += 0.10; /* Festival premiere vs wide theatrical release */
    } else if (diff == 2) {
      score -= 0.10;
    } else {
      score -= 0.35;
    }
  }

  /* Gentle tie-breaker favoring established features over 0-vote shorts */
  if (cand.voteCount > 0) {
    const double voteFactor =
        std::min(1.0, std::log10(static_cast<double>(cand.voteCount) + 1.0) / 3.0);
    score += 0.04 * voteFactor;
  }

  sc.totalScore = score;
  return sc;
}

} // namespace

std::optional<TmdbSearchResult>
selectBestAutoMatch(const QString &queryTitle, int queryYear, bool isTv,
                    const QVector<TmdbSearchResult> &candidates) {
  if (candidates.isEmpty()) {
    return std::nullopt;
  }

  QString baseTitle =
      isTv ? stripTvSeasonSuffix(queryTitle) : queryTitle.trimmed();
  const QString cleaned = utils::cleanTmdbQuery(baseTitle);
  if (!cleaned.isEmpty()) {
    baseTitle = cleaned;
  }
  if (baseTitle.isEmpty()) {
    return std::nullopt;
  }

  QVector<ScoredCandidate> scored;
  scored.reserve(candidates.size());
  for (const TmdbSearchResult &cand : candidates) {
    const ScoredCandidate sc = scoreCandidate(baseTitle, queryYear, cand);
    if (sc.totalScore >= 0.0) {
      scored.append(sc);
    }
  }

  if (scored.isEmpty()) {
    return std::nullopt;
  }

  std::sort(scored.begin(), scored.end(),
            [](const ScoredCandidate &a, const ScoredCandidate &b) {
              return a.totalScore > b.totalScore;
            });

  const ScoredCandidate &best = scored.first();
  const double secondScore = (scored.size() > 1) ? scored.at(1).totalScore : 0.0;
  const double margin = best.totalScore - secondScore;

  if (queryYear > 0) {
    const bool yearClose =
        (best.result->year > 0 && std::abs(best.result->year - queryYear) <= 1);
    if (yearClose && best.titleSim >= 0.72 && best.totalScore >= 0.85) {
      if (scored.size() == 1 || margin >= 0.06 || best.titleSim >= 0.96) {
        return *best.result;
      }
    }
    return std::nullopt;
  }

  /* Without a known release year, demand a strong title match and clear winner */
  const double minSim = isTv ? 0.78 : 0.88;
  if (best.titleSim >= minSim) {
    if (scored.size() == 1 || margin >= 0.10) {
      return *best.result;
    }
  }

  return std::nullopt;
}

QStringList generateFallbackQueries(const QString &title) {
  QStringList variants;
  const QString base = title.trimmed();
  if (base.isEmpty()) {
    return variants;
  }

  auto addIfNew = [&](const QString &candidate) {
    const QString c = candidate.trimmed();
    if (!c.isEmpty() && c.compare(base, Qt::CaseInsensitive) != 0 &&
        !variants.contains(c, Qt::CaseInsensitive)) {
      variants.append(c);
    }
  };

  /* Swap '&' <-> 'and' */
  if (base.contains(QLatin1Char('&'))) {
    QString s = base;
    s.replace(QRegularExpression(QStringLiteral("\\s*&\\s*")),
              QStringLiteral(" and "));
    addIfNew(s);
  } else if (base.contains(QRegularExpression(QStringLiteral("\\band\\b"),
                                              QRegularExpression::CaseInsensitiveOption))) {
    QString s = base;
    s.replace(QRegularExpression(QStringLiteral("\\band\\b"),
                                 QRegularExpression::CaseInsensitiveOption),
              QStringLiteral("&"));
    addIfNew(s);
  }

  /* Swap trailing Roman <-> Arabic sequel numerals (e.g. "Part II" <-> "Part 2") */
  static const QPair<QString, QString> kNumerals[] = {
      {QStringLiteral("II"), QStringLiteral("2")},
      {QStringLiteral("III"), QStringLiteral("3")},
      {QStringLiteral("IV"), QStringLiteral("4")},
      {QStringLiteral("V"), QStringLiteral("5")},
  };
  for (const auto &pair : kNumerals) {
    const QRegularExpression reRoman(
        QStringLiteral("\\b%1\\b").arg(pair.first));
    if (reRoman.match(base).hasMatch()) {
      QString s = base;
      s.replace(reRoman, pair.second);
      addIfNew(s);
    }
    const QRegularExpression reArabic(
        QStringLiteral("\\b%1\\b$").arg(pair.second));
    if (reArabic.match(base).hasMatch()) {
      QString s = base;
      s.replace(reArabic, pair.first);
      addIfNew(s);
    }
  }

  /* Simplified alphanumeric/accent-stripped form if punctuation/accents differ */
  const QString stripped = utils::normalizeForCompare(base);
  addIfNew(stripped);

  return variants;
}

Scraper::Scraper(ScraperConfig config) : m_config(std::move(config)) {
  m_config.language = utils::normalizeTmdbLanguage(m_config.language);
}

QByteArray Scraper::httpGet(const QUrl &url, int timeoutMs,
                            const std::atomic<bool> *cancelFlag) const {
  if (cancelFlag && cancelFlag->load()) {
    return {};
  }

  QNetworkAccessManager nam;
  QNetworkRequest req(url);
  req.setHeader(QNetworkRequest::UserAgentHeader,
                QStringLiteral("ReelVault/1.0"));
  req.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                   QNetworkRequest::NoLessSafeRedirectPolicy);

  QNetworkReply *reply = nam.get(req);
  QEventLoop loop;
  QTimer timeoutTimer;
  timeoutTimer.setSingleShot(true);

  QTimer cancelTimer;
  cancelTimer.setInterval(100);

  bool aborted = false;

  QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
  QObject::connect(&timeoutTimer, &QTimer::timeout, &loop, [&]() {
    aborted = true;
    reply->abort();
    loop.quit();
  });
  QObject::connect(&cancelTimer, &QTimer::timeout, &loop, [&]() {
    if (cancelFlag && cancelFlag->load()) {
      aborted = true;
      reply->abort();
      loop.quit();
    }
  });

  timeoutTimer.start(timeoutMs);
  if (cancelFlag) {
    cancelTimer.start();
  }
  loop.exec();

  QByteArray data;
  if (!aborted && reply->error() == QNetworkReply::NoError) {
    data = reply->readAll();
  }
  reply->deleteLater();
  return data;
}

bool Scraper::downloadFile(const QUrl &url, const QString &destPath,
                           const std::atomic<bool> *cancelFlag) const {
  const QByteArray bytes = httpGet(url, 60000, cancelFlag);
  if (bytes.isEmpty()) {
    return false;
  }

  QSaveFile out(destPath);
  if (!out.open(QIODevice::WriteOnly)) {
    return false;
  }
  if (out.write(bytes) != bytes.size()) {
    out.cancelWriting();
    return false;
  }
  return out.commit();
}

QVector<TmdbSearchResult>
Scraper::searchMovies(const QString &query, int year,
                      const std::atomic<bool> *cancelFlag) const {
  QVector<TmdbSearchResult> results;
  if (m_config.apiKey.isEmpty()) {
    return results;
  }

  const QString cleanQuery = utils::cleanTmdbQuery(query);
  if (cleanQuery.isEmpty()) {
    return results;
  }

  QUrl url(kTmdbApiBase + QStringLiteral("/search/movie"));
  QUrlQuery q;
  q.addQueryItem(QStringLiteral("api_key"), m_config.apiKey);
  q.addQueryItem(QStringLiteral("query"), cleanQuery);
  if (year > 0) {
    q.addQueryItem(QStringLiteral("year"), QString::number(year));
  }
  q.addQueryItem(QStringLiteral("language"), m_config.language);
  url.setQuery(q);

  const QByteArray raw = httpGet(url, 30000, cancelFlag);
  if (raw.isEmpty()) {
    return results;
  }

  const QJsonDocument doc = QJsonDocument::fromJson(raw);
  if (!doc.isObject()) {
    return results;
  }

  const QJsonArray arr = doc.object().value(QStringLiteral("results")).toArray();
  const int count = qMin(static_cast<int>(arr.size()), 10);
  for (int i = 0; i < count; ++i) {
    const QJsonObject item = arr.at(i).toObject();
    TmdbSearchResult res;
    res.tmdbId = item.value(QStringLiteral("id")).toInt();
    res.title = item.value(QStringLiteral("title")).toString();
    res.originalTitle = item.value(QStringLiteral("original_title")).toString();
    res.year = parseYearFromDate(
        item.value(QStringLiteral("release_date")).toString());
    res.posterPath = item.value(QStringLiteral("poster_path")).toString();
    res.overview = item.value(QStringLiteral("overview")).toString();
    res.voteAverage = item.value(QStringLiteral("vote_average")).toDouble();
    res.popularity = item.value(QStringLiteral("popularity")).toDouble();
    res.voteCount = item.value(QStringLiteral("vote_count")).toInt();
    res.isTv = false;
    results.append(res);
  }
  return results;
}

QVector<TmdbSearchResult>
Scraper::searchTv(const QString &query, int year,
                  const std::atomic<bool> *cancelFlag) const {
  QVector<TmdbSearchResult> results;
  if (m_config.apiKey.isEmpty()) {
    return results;
  }

  const QString cleanQuery = utils::cleanTmdbQuery(query);
  if (cleanQuery.isEmpty()) {
    return results;
  }

  QUrl url(kTmdbApiBase + QStringLiteral("/search/tv"));
  QUrlQuery q;
  q.addQueryItem(QStringLiteral("api_key"), m_config.apiKey);
  q.addQueryItem(QStringLiteral("query"), cleanQuery);
  if (year > 0) {
    q.addQueryItem(QStringLiteral("first_air_date_year"), QString::number(year));
  }
  q.addQueryItem(QStringLiteral("language"), m_config.language);
  url.setQuery(q);

  const QByteArray raw = httpGet(url, 30000, cancelFlag);
  if (raw.isEmpty()) {
    return results;
  }

  const QJsonDocument doc = QJsonDocument::fromJson(raw);
  if (!doc.isObject()) {
    return results;
  }

  const QJsonArray arr = doc.object().value(QStringLiteral("results")).toArray();
  const int count = qMin(static_cast<int>(arr.size()), 10);
  for (int i = 0; i < count; ++i) {
    const QJsonObject item = arr.at(i).toObject();
    TmdbSearchResult res;
    res.tmdbId = item.value(QStringLiteral("id")).toInt();
    res.title = item.value(QStringLiteral("name")).toString();
    res.originalTitle = item.value(QStringLiteral("original_name")).toString();
    res.year = parseYearFromDate(
        item.value(QStringLiteral("first_air_date")).toString());
    res.posterPath = item.value(QStringLiteral("poster_path")).toString();
    res.overview = item.value(QStringLiteral("overview")).toString();
    res.voteAverage = item.value(QStringLiteral("vote_average")).toDouble();
    res.popularity = item.value(QStringLiteral("popularity")).toDouble();
    res.voteCount = item.value(QStringLiteral("vote_count")).toInt();
    res.isTv = true;
    results.append(res);
  }
  return results;
}

QVector<TmdbSearchResult>
Scraper::findByImdbId(const QString &imdbId, bool preferTv,
                      const std::atomic<bool> *cancelFlag) const {
  QVector<TmdbSearchResult> results;
  if (m_config.apiKey.isEmpty() || imdbId.isEmpty()) {
    return results;
  }

  QUrl url(QStringLiteral("%1/find/%2").arg(kTmdbApiBase, imdbId));
  QUrlQuery q;
  q.addQueryItem(QStringLiteral("api_key"), m_config.apiKey);
  q.addQueryItem(QStringLiteral("external_source"), QStringLiteral("imdb_id"));
  q.addQueryItem(QStringLiteral("language"), m_config.language);
  url.setQuery(q);

  const QByteArray raw = httpGet(url, 30000, cancelFlag);
  if (raw.isEmpty()) {
    return results;
  }

  const QJsonDocument doc = QJsonDocument::fromJson(raw);
  if (!doc.isObject()) {
    return results;
  }
  const QJsonObject root = doc.object();

  auto appendMovies = [&]() {
    const QJsonArray arr = root.value(QStringLiteral("movie_results")).toArray();
    for (const QJsonValue &v : arr) {
      const QJsonObject item = v.toObject();
      TmdbSearchResult res;
      res.tmdbId = item.value(QStringLiteral("id")).toInt();
      res.title = item.value(QStringLiteral("title")).toString();
      res.year = parseYearFromDate(
          item.value(QStringLiteral("release_date")).toString());
      res.posterPath = item.value(QStringLiteral("poster_path")).toString();
      res.overview = item.value(QStringLiteral("overview")).toString();
      res.voteAverage = item.value(QStringLiteral("vote_average")).toDouble();
      res.isTv = false;
      if (res.tmdbId > 0) {
        results.append(res);
      }
    }
  };

  auto appendTv = [&]() {
    const QJsonArray arr = root.value(QStringLiteral("tv_results")).toArray();
    for (const QJsonValue &v : arr) {
      const QJsonObject item = v.toObject();
      TmdbSearchResult res;
      res.tmdbId = item.value(QStringLiteral("id")).toInt();
      res.title = item.value(QStringLiteral("name")).toString();
      res.year = parseYearFromDate(
          item.value(QStringLiteral("first_air_date")).toString());
      res.posterPath = item.value(QStringLiteral("poster_path")).toString();
      res.overview = item.value(QStringLiteral("overview")).toString();
      res.voteAverage = item.value(QStringLiteral("vote_average")).toDouble();
      res.isTv = true;
      if (res.tmdbId > 0) {
        results.append(res);
      }
    }
  };

  if (preferTv) {
    appendTv();
    appendMovies();
  } else {
    appendMovies();
    appendTv();
  }

  return results;
}

QVector<TmdbSearchResult>
Scraper::lookupByTmdbId(int tmdbId, bool isTv,
                        const std::atomic<bool> *cancelFlag) const {
  QVector<TmdbSearchResult> results;
  if (m_config.apiKey.isEmpty() || tmdbId <= 0) {
    return results;
  }

  QUrl url(QStringLiteral("%1/%2/%3")
               .arg(kTmdbApiBase, isTv ? QStringLiteral("tv")
                                       : QStringLiteral("movie"))
               .arg(tmdbId));
  QUrlQuery q;
  q.addQueryItem(QStringLiteral("api_key"), m_config.apiKey);
  q.addQueryItem(QStringLiteral("language"), m_config.language);
  url.setQuery(q);

  const QByteArray raw = httpGet(url, 30000, cancelFlag);
  if (raw.isEmpty()) {
    return results;
  }

  const QJsonDocument doc = QJsonDocument::fromJson(raw);
  if (!doc.isObject()) {
    return results;
  }
  const QJsonObject item = doc.object();
  const int id = item.value(QStringLiteral("id")).toInt();
  if (id <= 0) {
    return results;
  }

  TmdbSearchResult res;
  res.tmdbId = id;
  res.title = item.value(isTv ? QStringLiteral("name")
                              : QStringLiteral("title"))
                  .toString();
  res.year = parseYearFromDate(
      item.value(isTv ? QStringLiteral("first_air_date")
                      : QStringLiteral("release_date"))
          .toString());
  res.posterPath = item.value(QStringLiteral("poster_path")).toString();
  res.overview = item.value(QStringLiteral("overview")).toString();
  res.voteAverage = item.value(QStringLiteral("vote_average")).toDouble();
  res.isTv = isTv;
  results.append(res);
  return results;
}

QVector<TmdbSearchResult>
Scraper::searchManual(const QString &rawInput, bool preferTv,
                      const std::atomic<bool> *cancelFlag) const {
  const ParsedSearchInput parsed = parseMatchSearchInput(rawInput, preferTv);
  switch (parsed.kind) {
  case ParsedSearchInput::Kind::ImdbId:
    return findByImdbId(parsed.externalId, preferTv, cancelFlag);
  case ParsedSearchInput::Kind::TmdbMovieId:
    return lookupByTmdbId(parsed.tmdbId, false, cancelFlag);
  case ParsedSearchInput::Kind::TmdbTvId:
    return lookupByTmdbId(parsed.tmdbId, true, cancelFlag);
  case ParsedSearchInput::Kind::Title: {
    QVector<TmdbSearchResult> res =
        preferTv ? searchTv(parsed.query, parsed.year, cancelFlag)
                 : searchMovies(parsed.query, parsed.year, cancelFlag);
    /* If searching with a trailing year yielded nothing, retry without the year filter */
    if (res.isEmpty() && parsed.year > 0 &&
        !(cancelFlag && cancelFlag->load())) {
      res = preferTv ? searchTv(rawInput, 0, cancelFlag)
                     : searchMovies(rawInput, 0, cancelFlag);
    }
    return res;
  }
  }
  return {};
}

bool Scraper::downloadPoster(const QString &posterPath, int tmdbId,
                             const std::atomic<bool> *cancelFlag) const {
  if (posterPath.isEmpty() || m_config.posterCachePath.isEmpty()) {
    return false;
  }

  const QUrl url(kTmdbImageBase + QStringLiteral("/w500") + posterPath);
  const QString dest = QDir(m_config.posterCachePath)
                           .filePath(QStringLiteral("%1.jpg").arg(tmdbId));
  if (!downloadFile(url, dest, cancelFlag)) {
    return false;
  }

  const QString thumb = QDir(m_config.posterCachePath)
                            .filePath(QStringLiteral("%1_thumb.jpg").arg(tmdbId));
  utils::generateThumbnailAtomic(dest, thumb, kPosterThumbWidth,
                                 kPosterThumbHeight);
  return true;
}

bool Scraper::fetchTvSeasonDetails(Database &db, Film &film, int showId,
                                   bool *genresDirty,
                                   const std::atomic<bool> *cancelFlag) const {
  QUrl seasonUrl(
      QStringLiteral("%1/tv/%2/season/%3")
          .arg(kTmdbApiBase)
          .arg(showId)
          .arg(film.seasonNumber));
  QUrlQuery q;
  q.addQueryItem(QStringLiteral("api_key"), m_config.apiKey);
  q.addQueryItem(QStringLiteral("language"), m_config.language);
  seasonUrl.setQuery(q);

  const QByteArray seasonRaw = httpGet(seasonUrl, 30000, cancelFlag);
  if (seasonRaw.isEmpty()) {
    return false;
  }

  const QJsonDocument seasonDoc = QJsonDocument::fromJson(seasonRaw);
  if (!seasonDoc.isObject()) {
    return false;
  }
  const QJsonObject root = seasonDoc.object();

  const QString seasonName = root.value(QStringLiteral("name")).toString();
  const QString overview = root.value(QStringLiteral("overview")).toString();
  if (!overview.isEmpty()) {
    film.plot = overview;
  }
  const QString airDate = root.value(QStringLiteral("air_date")).toString();
  if (airDate.size() >= 4) {
    film.year = parseYearFromDate(airDate);
  }

  /* Fetch show details for show title and genres */
  QUrl showUrl(QStringLiteral("%1/tv/%2").arg(kTmdbApiBase).arg(showId));
  showUrl.setQuery(q);
  const QByteArray showRaw = httpGet(showUrl, 30000, cancelFlag);
  if (!showRaw.isEmpty()) {
    const QJsonDocument showDoc = QJsonDocument::fromJson(showRaw);
    if (showDoc.isObject()) {
      const QJsonObject showRoot = showDoc.object();
      db.clearFilmAssociations(film.id);
      if (genresDirty) {
        *genresDirty = true;
      }

      const QString showName = showRoot.value(QStringLiteral("name")).toString();
      const QJsonArray genres = showRoot.value(QStringLiteral("genres")).toArray();
      for (const QJsonValue &gv : genres) {
        const QString gname = gv.toObject().value(QStringLiteral("name")).toString();
        if (!gname.isEmpty()) {
          db.addGenreToFilm(film.id, gname);
          if (genresDirty) {
            *genresDirty = true;
          }
        }
      }

      if (!showName.isEmpty()) {
        QString sn = seasonName;
        if (sn.isEmpty()) {
          sn = (film.seasonNumber == 0)
                   ? QStringLiteral("Specials")
                   : QStringLiteral("Season %1").arg(film.seasonNumber);
        }
        film.title = QStringLiteral("%1 - %2").arg(showName, sn);
      }
    }
  }

  const QString posterPath = root.value(QStringLiteral("poster_path")).toString();
  if (!posterPath.isEmpty() && !m_config.posterCachePath.isEmpty()) {
    const QUrl imgUrl(kTmdbImageBase + QStringLiteral("/w500") + posterPath);
    const QString dest =
        QDir(m_config.posterCachePath)
            .filePath(QStringLiteral("tv_%1_s%2.jpg")
                          .arg(showId)
                          .arg(film.seasonNumber));
    if (downloadFile(imgUrl, dest, cancelFlag)) {
      film.posterPath = dest;
      const QString thumb =
          QDir(m_config.posterCachePath)
              .filePath(QStringLiteral("tv_%1_s%2_thumb.jpg")
                            .arg(showId)
                            .arg(film.seasonNumber));
      utils::generateThumbnailAtomic(dest, thumb, kPosterThumbWidth,
                                     kPosterThumbHeight);
    }
  }

  film.tmdbId = showId;
  film.matchStatus = MatchStatus::Auto;
  db.updateFilm(film);

  /* Update matching local episodes */
  const QJsonArray episodes = root.value(QStringLiteral("episodes")).toArray();
  if (!episodes.isEmpty()) {
    QVector<Episode> localEpisodes = db.getEpisodesForSeason(film.id);
    for (const QJsonValue &ev : episodes) {
      const QJsonObject epObj = ev.toObject();
      const int epNum = epObj.value(QStringLiteral("episode_number")).toInt();
      for (Episode &localEp : localEpisodes) {
        if (localEp.episodeNumber == epNum) {
          if (epObj.contains(QStringLiteral("name"))) {
            localEp.title = epObj.value(QStringLiteral("name")).toString();
          }
          if (epObj.contains(QStringLiteral("overview"))) {
            localEp.plot = epObj.value(QStringLiteral("overview")).toString();
          }
          if (epObj.contains(QStringLiteral("runtime"))) {
            localEp.runtimeMinutes =
                epObj.value(QStringLiteral("runtime")).toInt();
          }
          if (epObj.contains(QStringLiteral("id"))) {
            localEp.tmdbId = epObj.value(QStringLiteral("id")).toInt();
          }
          if (epObj.contains(QStringLiteral("air_date"))) {
            localEp.airDate = epObj.value(QStringLiteral("air_date")).toString();
          }
          db.updateEpisode(localEp);
          break;
        }
      }
    }
  }

  return true;
}

bool Scraper::fetchAndUpdate(Database &db, int64_t filmId, int tmdbId,
                             bool *genresDirty,
                             const std::atomic<bool> *cancelFlag) const {
  if (m_config.apiKey.isEmpty()) {
    return false;
  }

  auto filmOpt = db.getFilmById(filmId);
  if (!filmOpt.has_value()) {
    return false;
  }
  Film film = *filmOpt;

  if (film.mediaType == MediaType::TvSeason) {
    return fetchTvSeasonDetails(db, film, tmdbId, genresDirty, cancelFlag);
  }

  QUrl url(QStringLiteral("%1/movie/%2").arg(kTmdbApiBase).arg(tmdbId));
  QUrlQuery q;
  q.addQueryItem(QStringLiteral("api_key"), m_config.apiKey);
  q.addQueryItem(QStringLiteral("append_to_response"), QStringLiteral("credits"));
  q.addQueryItem(QStringLiteral("language"), m_config.language);
  url.setQuery(q);

  const QByteArray raw = httpGet(url, 30000, cancelFlag);
  if (raw.isEmpty()) {
    return false;
  }

  const QJsonDocument doc = QJsonDocument::fromJson(raw);
  if (!doc.isObject()) {
    return false;
  }
  const QJsonObject root = doc.object();

  db.clearFilmAssociations(filmId);
  if (genresDirty) {
    *genresDirty = true;
  }

  if (root.contains(QStringLiteral("title"))) {
    film.title = root.value(QStringLiteral("title")).toString();
  }
  if (root.contains(QStringLiteral("release_date"))) {
    const QString date = root.value(QStringLiteral("release_date")).toString();
    if (date.size() >= 4) {
      film.year = parseYearFromDate(date);
    }
  }
  if (root.contains(QStringLiteral("runtime"))) {
    film.runtimeMinutes = root.value(QStringLiteral("runtime")).toInt();
  }
  if (root.contains(QStringLiteral("overview"))) {
    film.plot = root.value(QStringLiteral("overview")).toString();
  }
  if (root.contains(QStringLiteral("vote_average"))) {
    film.rating = root.value(QStringLiteral("vote_average")).toDouble();
  }
  if (root.contains(QStringLiteral("imdb_id"))) {
    film.imdbId = root.value(QStringLiteral("imdb_id")).toString();
  }

  film.tmdbId = tmdbId;
  film.matchStatus = MatchStatus::Auto;

  const QString posterPath = root.value(QStringLiteral("poster_path")).toString();
  if (!posterPath.isEmpty() && downloadPoster(posterPath, tmdbId, cancelFlag)) {
    film.posterPath = QDir(m_config.posterCachePath)
                          .filePath(QStringLiteral("%1.jpg").arg(tmdbId));
  }

  db.updateFilm(film);

  /* Genres */
  const QJsonArray genres = root.value(QStringLiteral("genres")).toArray();
  for (const QJsonValue &gv : genres) {
    const QString gname = gv.toObject().value(QStringLiteral("name")).toString();
    if (!gname.isEmpty()) {
      db.addGenreToFilm(filmId, gname);
      if (genresDirty) {
        *genresDirty = true;
      }
    }
  }

  /* Credits */
  const QJsonObject credits = root.value(QStringLiteral("credits")).toObject();
  const QJsonArray cast = credits.value(QStringLiteral("cast")).toArray();
  const int castLen = qMin(static_cast<int>(cast.size()), 10);
  for (int i = 0; i < castLen; ++i) {
    const QJsonObject person = cast.at(i).toObject();
    const QString name = person.value(QStringLiteral("name")).toString();
    const QString character =
        person.value(QStringLiteral("character")).toString();
    const int personId = person.value(QStringLiteral("id")).toInt();
    if (!name.isEmpty()) {
      db.addActorToFilm(filmId, name, character, i, personId);
    }
  }

  const QJsonArray crew = credits.value(QStringLiteral("crew")).toArray();
  for (const QJsonValue &cv : crew) {
    const QJsonObject person = cv.toObject();
    if (person.value(QStringLiteral("job")).toString() ==
        QStringLiteral("Director")) {
      const QString name = person.value(QStringLiteral("name")).toString();
      const int personId = person.value(QStringLiteral("id")).toInt();
      if (!name.isEmpty()) {
        db.addDirectorToFilm(filmId, name, personId);
      }
    }
  }

  return true;
}

bool Scraper::scrapeUnmatched(Database &db, const ProgressCallback &progressCb,
                              bool *genresDirty,
                              const std::atomic<bool> *cancelFlag) const {
  if (m_config.apiKey.isEmpty()) {
    return false;
  }

  const QVector<Film> unmatched = db.getUnmatchedFilms();
  const int total = static_cast<int>(unmatched.size());
  int done = 0;

  auto tryAutoMatchQuery = [&](const QString &query, int year,
                               bool isTv) -> std::optional<TmdbSearchResult> {
    if (query.isEmpty() || (cancelFlag && cancelFlag->load())) {
      return std::nullopt;
    }

    /* 1. Try with year filter first when year is known */
    if (year > 0) {
      const QVector<TmdbSearchResult> results =
          isTv ? searchTv(query, year, cancelFlag)
               : searchMovies(query, year, cancelFlag);
      if (auto best = selectBestAutoMatch(query, year, isTv, results)) {
        return best;
      }
      if (cancelFlag && cancelFlag->load()) {
        return std::nullopt;
      }
    }

    /* 2. Retry without strict TMDB year filter so +-1 year premiere/theatrical
     *    discrepancies are returned and scored client-side */
    const QVector<TmdbSearchResult> broadResults =
        isTv ? searchTv(query, 0, cancelFlag)
             : searchMovies(query, 0, cancelFlag);
    return selectBestAutoMatch(query, year, isTv, broadResults);
  };

  /* Pre-index matched TV seasons by parent show directory so sibling seasons
   * in the same show folder can reuse an already-verified TMDB show ID. */
  QHash<QString, int> showDirToTmdbId;
  {
    FilterState allFilter;
    const QVector<Film> allFilms = db.getFilms(allFilter);
    for (const Film &existing : allFilms) {
      if (existing.mediaType == MediaType::TvSeason && existing.tmdbId > 0 &&
          existing.matchStatus != MatchStatus::Unmatched) {
        const QString parentDir = QFileInfo(existing.filePath).dir().path();
        if (!parentDir.isEmpty()) {
          showDirToTmdbId.insert(parentDir, existing.tmdbId);
        }
      }
    }
  }

  for (const Film &film : unmatched) {
    if (cancelFlag && cancelFlag->load()) {
      return false;
    }

    const bool isTv = (film.mediaType == MediaType::TvSeason);
    int matchedTmdbId = 0;

    /* Stage 0 (TV): Reuse TMDB show ID from an already-matched sibling season
     * in the same parent show folder. */
    if (isTv) {
      const QString parentDir = QFileInfo(film.filePath).dir().path();
      const auto it = showDirToTmdbId.constFind(parentDir);
      if (it != showDirToTmdbId.constEnd() && it.value() > 0) {
        matchedTmdbId = it.value();
      }
    }

    /* Stage 1: Exact embedded ID or companion .nfo sidecar file */
    if (matchedTmdbId == 0) {
      if (auto idHint = scanner::detectExternalId(film.filePath, isTv)) {
        if (idHint->kind == scanner::ExternalIdHint::Kind::ImdbId) {
          const QVector<TmdbSearchResult> found =
              findByImdbId(idHint->imdbId, isTv, cancelFlag);
          for (const TmdbSearchResult &r : found) {
            if (r.isTv == isTv) {
              matchedTmdbId = r.tmdbId;
              break;
            }
          }
          if (matchedTmdbId == 0 && !found.isEmpty()) {
            matchedTmdbId = found.first().tmdbId;
          }
        } else if (idHint->tmdbId > 0) {
          matchedTmdbId = idHint->tmdbId;
        }
      }
    }

    /* Infer premiere year from a TV year range like "1988-2020" if film.year == 0 */
    int effectiveYear = film.year;
    if (effectiveYear == 0 && isTv) {
      static const QRegularExpression reYearRangeStart(
          QStringLiteral("\\b((?:19|20)\\d{2})\\s*-\\s*(?:(?:19|20)\\d{2}|present|ongoing)\\b"),
          QRegularExpression::CaseInsensitiveOption);
      auto ym = reYearRangeStart.match(film.title);
      if (!ym.hasMatch()) {
        ym = reYearRangeStart.match(film.filePath);
      }
      if (ym.hasMatch()) {
        effectiveYear = ym.captured(1).toInt();
      }
    }

    /* Stage 2: Primary title + candidate scoring (with and without strict year) */
    if (matchedTmdbId == 0 && !film.title.isEmpty()) {
      if (auto best = tryAutoMatchQuery(film.title, effectiveYear, isTv)) {
        matchedTmdbId = best->tmdbId;
      }
    }

    /* Stage 3: Simplified alternate query fallbacks (& <-> and, numerals, accents) */
    if (matchedTmdbId == 0 && !film.title.isEmpty()) {
      const QString baseTitle =
          utils::cleanTmdbQuery(isTv ? stripTvSeasonSuffix(film.title) : film.title);
      const QStringList fallbacks = generateFallbackQueries(baseTitle);
      for (const QString &alt : fallbacks) {
        if (cancelFlag && cancelFlag->load()) {
          return false;
        }
        if (auto best = tryAutoMatchQuery(alt, effectiveYear, isTv)) {
          matchedTmdbId = best->tmdbId;
          break;
        }
      }
    }

    /* Stage 4: Parent folder name fallback (for movies in named folders) */
    if (matchedTmdbId == 0 && !isTv) {
      QString folderTitle;
      int folderYear = 0;
      if (scanner::parseParentFolderFallback(film.filePath, folderTitle,
                                             folderYear)) {
        const bool differs =
            (folderTitle.compare(film.title, Qt::CaseInsensitive) != 0) ||
            (folderYear > 0 && folderYear != film.year);
        if (differs) {
          const int useYear = (folderYear > 0) ? folderYear : film.year;
          if (auto best = tryAutoMatchQuery(folderTitle, useYear, false)) {
            matchedTmdbId = best->tmdbId;
          }
        }
      }
    }

    if (matchedTmdbId > 0) {
      if (fetchAndUpdate(db, film.id, matchedTmdbId, genresDirty, cancelFlag) &&
          isTv) {
        const QString parentDir = QFileInfo(film.filePath).dir().path();
        if (!parentDir.isEmpty()) {
          showDirToTmdbId.insert(parentDir, matchedTmdbId);
        }
      }
    }

    ++done;
    if (progressCb) {
      progressCb(done, total, film.title);
    }

    /* Rate limit (250ms) while remaining responsive to cancellation */
    for (int i = 0; i < 5; ++i) {
      if (cancelFlag && cancelFlag->load()) {
        return false;
      }
      QThread::msleep(50);
    }
  }

  return true;
}

} // namespace reelvault

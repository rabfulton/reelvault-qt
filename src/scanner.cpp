#include "scanner.h"
#include "utils.h"

#include <QDate>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSet>

namespace reelvault::scanner {

namespace {

int maxValidReleaseYear() { return QDate::currentDate().year() + 1; }

bool isValidReleaseYear(int year) {
  return year >= 1888 && year <= maxValidReleaseYear();
}

bool isGenericLibraryDirName(const QString &dirName) {
  const QString lower = dirName.trimmed().toLower();
  if (lower.size() <= 1) {
    return true;
  }
  static const QSet<QString> kGenericDirs = {
      QStringLiteral("movies"),    QStringLiteral("movie"),
      QStringLiteral("films"),     QStringLiteral("film"),
      QStringLiteral("videos"),    QStringLiteral("video"),
      QStringLiteral("media"),     QStringLiteral("cinema"),
      QStringLiteral("downloads"), QStringLiteral("download"),
      QStringLiteral("tv"),        QStringLiteral("tv shows"),
      QStringLiteral("tvshows"),   QStringLiteral("shows"),
      QStringLiteral("series"),    QStringLiteral("anime"),
      QStringLiteral("bluray"),    QStringLiteral("dvd"),
      QStringLiteral("4k"),        QStringLiteral("uhd"),
      QStringLiteral("1080p"),     QStringLiteral("720p"),
      QStringLiteral("bdmv"),      QStringLiteral("stream"),
      QStringLiteral("video_ts"),  QStringLiteral("library"),
      QStringLiteral("collection"),
  };
  if (kGenericDirs.contains(lower)) {
    return true;
  }
  /* Skip decade/year buckets like "1990s", "2020s", "2023" */
  static const QRegularExpression reBucket(
      QStringLiteral("^(?:19|20)\\d{2}s?$"));
  if (reBucket.match(lower).hasMatch()) {
    return true;
  }
  return false;
}

bool isGenericVideoFilename(const QString &normalizedTitle) {
  const QString lower = normalizedTitle.trimmed().toLower();
  if (lower.isEmpty()) {
    return true;
  }
  static const QRegularExpression reGeneric(
      QStringLiteral("^(?:movie|film|video|feature|main|title\\s*\\d*|"
                     "cd\\s*\\d+|disc\\s*\\d+|disk\\s*\\d+|part\\s*\\d+|"
                     "vts\\s*\\d.*|\\d{1,5})$"));
  return reGeneric.match(lower).hasMatch();
}

std::optional<ExternalIdHint> extractExternalIdFromString(const QString &text,
                                                          bool preferTv) {
  if (text.isEmpty()) {
    return std::nullopt;
  }

  /* IMDb ID (e.g. {imdb-tt0133093}, [tt0133093], imdb.com/title/tt0133093, <imdbid>tt...) */
  static const QRegularExpression reImdb(
      QStringLiteral("(?:^|[^a-zA-Z0-9])(tt\\d{6,10})(?:$|[^0-9])"),
      QRegularExpression::CaseInsensitiveOption);
  const auto imdbMatch = reImdb.match(text);
  if (imdbMatch.hasMatch()) {
    ExternalIdHint hint;
    hint.kind = ExternalIdHint::Kind::ImdbId;
    hint.imdbId = imdbMatch.captured(1).toLower();
    return hint;
  }

  /* TMDB URL (themoviedb.org/movie/603 or themoviedb.org/tv/1396) */
  static const QRegularExpression reTmdbUrl(
      QStringLiteral("themoviedb\\.org/(movie|tv)/(\\d+)"),
      QRegularExpression::CaseInsensitiveOption);
  const auto urlMatch = reTmdbUrl.match(text);
  if (urlMatch.hasMatch()) {
    ExternalIdHint hint;
    const bool isTv =
        urlMatch.captured(1).compare(QStringLiteral("tv"), Qt::CaseInsensitive) == 0;
    hint.kind = isTv ? ExternalIdHint::Kind::TmdbTvId
                     : ExternalIdHint::Kind::TmdbMovieId;
    hint.tmdbId = urlMatch.captured(2).toInt();
    if (hint.tmdbId > 0) {
      return hint;
    }
  }

  /* Plex/Jellyfin/Radarr tag: {tmdb-603}, [tmdbid-603], {tmdb-tv-1396} */
  static const QRegularExpression reTmdbTag(
      QStringLiteral("[\\{\\[\\(]tmdb(?:id)?[-:=](?:(movie|tv)[-:=])?(\\d+)[\\}\\]\\)]"),
      QRegularExpression::CaseInsensitiveOption);
  const auto tagMatch = reTmdbTag.match(text);
  if (tagMatch.hasMatch()) {
    ExternalIdHint hint;
    const QString typePart = tagMatch.captured(1);
    const bool isTv =
        typePart.isEmpty()
            ? preferTv
            : (typePart.compare(QStringLiteral("tv"), Qt::CaseInsensitive) == 0);
    hint.kind = isTv ? ExternalIdHint::Kind::TmdbTvId
                     : ExternalIdHint::Kind::TmdbMovieId;
    hint.tmdbId = tagMatch.captured(2).toInt();
    if (hint.tmdbId > 0) {
      return hint;
    }
  }

  /* Kodi/Jellyfin NFO XML tags: <tmdbid>603</tmdbid> or <uniqueid type="tmdb">603</uniqueid> */
  static const QRegularExpression reNfoTmdb(
      QStringLiteral("<(?:tmdbid|uniqueid[^>]*type=[\"']tmdb[\"'][^>]*)>\\s*(\\d+)\\s*<"),
      QRegularExpression::CaseInsensitiveOption);
  const auto nfoTmdbMatch = reNfoTmdb.match(text);
  if (nfoTmdbMatch.hasMatch()) {
    ExternalIdHint hint;
    hint.kind = preferTv ? ExternalIdHint::Kind::TmdbTvId
                         : ExternalIdHint::Kind::TmdbMovieId;
    hint.tmdbId = nfoTmdbMatch.captured(1).toInt();
    if (hint.tmdbId > 0) {
      return hint;
    }
  }

  return std::nullopt;
}

std::optional<ExternalIdHint> readNfoExternalId(const QString &nfoPath,
                                                bool preferTv) {
  QFile f(nfoPath);
  if (!f.exists() || !f.open(QIODevice::ReadOnly)) {
    return std::nullopt;
  }
  const QByteArray bytes = f.read(65536);
  const QString content = QString::fromUtf8(bytes);
  return extractExternalIdFromString(content, preferTv);
}

bool isSeasonDirectory(const QString &name, int &seasonNumber) {
  if (name.startsWith(QStringLiteral("Season"), Qt::CaseInsensitive) ||
      name.startsWith(QStringLiteral("Series"), Qt::CaseInsensitive)) {
    const QString rest = name.mid(6);
    static const QRegularExpression reDigits(QStringLiteral("(\\d+)"));
    const auto m = reDigits.match(rest);
    if (m.hasMatch()) {
      seasonNumber = m.captured(1).toInt();
      return true;
    }
  } else if (!name.isEmpty() && name.at(0).toUpper() == QLatin1Char('S')) {
    int idx = 1;
    while (idx < name.size() &&
           (name.at(idx) == QLatin1Char(' ') || name.at(idx) == QLatin1Char('-') ||
            name.at(idx) == QLatin1Char('_') || name.at(idx) == QLatin1Char('.'))) {
      ++idx;
    }
    if (idx < name.size() && name.at(idx).isDigit()) {
      static const QRegularExpression reLeadingInt(QStringLiteral("^(\\d+)"));
      const auto m = reLeadingInt.match(name.mid(idx));
      if (m.hasMatch()) {
        seasonNumber = m.captured(1).toInt();
        return true;
      }
    }
  } else if (name.compare(QStringLiteral("Specials"), Qt::CaseInsensitive) == 0) {
    seasonNumber = 0;
    return true;
  }
  return false;
}

bool parseSxxEyyFromFilename(const QString &name, int &seasonNumber,
                             int &episodeNumber) {
  seasonNumber = 0;
  episodeNumber = 0;
  if (name.isEmpty()) {
    return false;
  }

  static const QRegularExpression re(QStringLiteral("[Ss](\\d{1,2})[Ee](\\d{1,2})"));
  const auto m = re.match(name);
  if (!m.hasMatch()) {
    return false;
  }

  seasonNumber = m.captured(1).toInt();
  episodeNumber = m.captured(2).toInt();
  return true;
}

bool detectSeasonFromEpisodeFilenames(const QString &path, int &seasonNumber) {
  seasonNumber = 0;
  QDir dir(path);
  if (!dir.exists()) {
    return false;
  }

  static const QRegularExpression re(QStringLiteral("[Ss](\\d{1,2})[Ee](\\d{1,2})"));
  bool found = false;
  int season = 0;

  const QStringList entries =
      dir.entryList(QDir::Files | QDir::NoDotAndDotDot);
  for (const QString &name : entries) {
    if (name.startsWith(QLatin1Char('.'))) {
      continue;
    }
    if (!utils::isVideoFile(name)) {
      continue;
    }
    const auto m = re.match(name);
    if (m.hasMatch()) {
      const int s = m.captured(1).toInt();
      if (!found) {
        found = true;
        season = s;
      } else if (s != season) {
        found = false;
        break;
      }
    }
  }

  if (found && season >= 0) {
    seasonNumber = season;
    return true;
  }
  return false;
}

QString deriveShowNameFromDirname(const QString &dirName) {
  if (dirName.isEmpty()) {
    return {};
  }

  QString show = utils::cleanTmdbQuery(dirName);
  if (show.isEmpty()) {
    return {};
  }

  const qsizetype sep = show.indexOf(QStringLiteral(" - "));
  if (sep >= 0) {
    show.truncate(sep);
  }
  return show.trimmed();
}

QString deriveShowNameFromEpisodeFilename(const QString &name) {
  if (name.isEmpty()) {
    return {};
  }

  QString normalized = utils::normalizeTitle(name);
  if (normalized.isEmpty()) {
    return {};
  }

  static const QRegularExpression re(
      QStringLiteral("\\bS\\s*\\d{1,2}\\s*E\\s*\\d{1,2}\\b"),
      QRegularExpression::CaseInsensitiveOption);
  const auto m = re.match(normalized);
  if (m.hasMatch() && m.capturedStart(0) > 0) {
    normalized.truncate(m.capturedStart(0));
  }
  return normalized.trimmed();
}

int scanTvSeason(Database &db, const QString &path, int seasonNum,
                 const QString &showName, const std::atomic<bool> *cancelFlag) {
  if (cancelFlag && cancelFlag->load()) {
    return 0;
  }

  int added = 0;
  std::optional<Film> seasonOpt = db.getFilmByPath(path);
  Film season;
  if (!seasonOpt.has_value()) {
    season.filePath = path;
    season.title = QStringLiteral("%1 - Season %2").arg(showName).arg(seasonNum);
    season.year = 0;
    season.mediaType = MediaType::TvSeason;
    season.seasonNumber = seasonNum;
    season.addedDate = QDateTime::currentSecsSinceEpoch();
    season.matchStatus = MatchStatus::Unmatched;

    if (!db.insertFilm(season)) {
      return 0;
    }
  } else {
    season = *seasonOpt;
    if (season.mediaType != MediaType::TvSeason ||
        season.seasonNumber != seasonNum) {
      season.mediaType = MediaType::TvSeason;
      season.seasonNumber = seasonNum;
      if (season.title.isEmpty()) {
        season.title =
            QStringLiteral("%1 - Season %2").arg(showName).arg(seasonNum);
      }
      db.updateFilm(season);
    }
  }

  QDir dir(path);
  const QFileInfoList entries =
      dir.entryInfoList(QDir::Files | QDir::NoDotAndDotDot);
  static const QRegularExpression epRegex(QStringLiteral("[Ee](\\d+)"));

  for (const QFileInfo &fi : entries) {
    if (cancelFlag && cancelFlag->load()) {
      break;
    }
    const QString name = fi.fileName();
    if (name.startsWith(QLatin1Char('.'))) {
      continue;
    }
    if (!utils::isVideoFile(name)) {
      continue;
    }

    const QString fullPath = fi.filePath();

    /* Remove if previously mistakenly inserted as a standalone film */
    if (auto wrongFilm = db.getFilmByPath(fullPath)) {
      db.deleteFilm(wrongFilm->id);
    }

    if (!db.getEpisodeByPath(fullPath).has_value()) {
      Episode ep;
      ep.seasonId = season.id;
      ep.filePath = fullPath;
      ep.title = name;
      const auto m = epRegex.match(name);
      if (m.hasMatch()) {
        ep.episodeNumber = m.captured(1).toInt();
      }
      if (db.insertEpisode(ep)) {
        ++added;
      }
    }
  }

  return added;
}

int scanDirectoryRecursive(Database &db, const QString &path, int depth,
                           const std::atomic<bool> *cancelFlag) {
  if (depth > 10 || (cancelFlag && cancelFlag->load())) {
    return 0;
  }

  QDir dir(path);
  if (!dir.exists()) {
    return 0;
  }

  int added = 0;
  const QFileInfoList entries =
      dir.entryInfoList(QDir::Dirs | QDir::Files | QDir::NoDotAndDotDot);

  for (const QFileInfo &fi : entries) {
    if (cancelFlag && cancelFlag->load()) {
      break;
    }

    const QString name = fi.fileName();
    if (name.startsWith(QLatin1Char('.'))) {
      continue;
    }

    const QString fullPath = fi.filePath();

    if (fi.isDir()) {
      int seasonNum = 0;
      if (isSeasonDirectory(name, seasonNum)) {
        const QString showName = deriveShowNameFromDirname(QFileInfo(path).fileName());
        added += scanTvSeason(db, fullPath, seasonNum,
                              showName.isEmpty() ? QFileInfo(path).fileName() : showName,
                              cancelFlag);
      } else if (detectSeasonFromEpisodeFilenames(fullPath, seasonNum)) {
        QString showName = deriveShowNameFromDirname(name);
        if (showName.isEmpty()) {
          showName = utils::normalizeTitle(name);
        }
        added += scanTvSeason(db, fullPath, seasonNum, showName, cancelFlag);
      } else {
        added += scanDirectoryRecursive(db, fullPath, depth + 1, cancelFlag);
      }
    } else if (utils::isVideoFile(name)) {
      int seasonNum = 0;
      int episodeNum = 0;
      if (parseSxxEyyFromFilename(name, seasonNum, episodeNum)) {
        Q_UNUSED(episodeNum);
        const QString dirBasename = QFileInfo(path).fileName();
        int inferredSeason = 0;
        const bool isSeasonDir = isSeasonDirectory(dirBasename, inferredSeason);
        const bool singleSeasonDir =
            isSeasonDir ||
            detectSeasonFromEpisodeFilenames(path, inferredSeason);

        if (singleSeasonDir) {
          if (inferredSeason > 0) {
            seasonNum = inferredSeason;
          }

          QString showName;
          if (isSeasonDir) {
            const QString parentDir = QFileInfo(path).dir().path();
            showName = deriveShowNameFromDirname(QFileInfo(parentDir).fileName());
          } else {
            showName = deriveShowNameFromDirname(dirBasename);
            if (showName.isEmpty()) {
              showName = deriveShowNameFromEpisodeFilename(name);
            }
          }
          if (showName.isEmpty()) {
            showName = utils::normalizeTitle(dirBasename);
          }

          added += scanTvSeason(db, path, seasonNum, showName, cancelFlag);
          continue;
        }
      }

      if (db.isFileTracked(fullPath)) {
        continue;
      }

      QString title;
      int year = 0;
      parseFilename(name, title, year);

      /* If the video filename is generic (e.g. movie.mkv, disc1.mkv) or lacks a
       * release year while its parent folder has a clean title/year, prefer the
       * parent folder's info. */
      QString folderTitle;
      int folderYear = 0;
      if (parseParentFolderFallback(fullPath, folderTitle, folderYear)) {
        if (isGenericVideoFilename(title)) {
          title = folderTitle;
          year = folderYear;
        } else if (year == 0 && folderYear > 0 &&
                   utils::titleSimilarity(title, folderTitle) >= 0.5) {
          year = folderYear;
        }
      }

      Film film;
      film.filePath = fullPath;
      film.title = title;
      film.year = year;
      film.addedDate = QDateTime::currentSecsSinceEpoch();
      film.matchStatus = MatchStatus::Unmatched;
      film.mediaType = MediaType::Film;

      if (db.insertFilm(film)) {
        ++added;
      }
    }
  }

  return added;
}

} // namespace

bool parseFilename(const QString &filename, QString &outTitle, int &outYear) {
  outTitle.clear();
  outYear = 0;

  QString basename = QFileInfo(filename).fileName();
  if (utils::isVideoFile(basename)) {
    const qsizetype dot = basename.lastIndexOf(QLatin1Char('.'));
    if (dot > 0) {
      basename.truncate(dot);
    }
  }

  /* Strip embedded ID tags like {imdb-tt0133093} or {tmdb-603} before year scan */
  static const QRegularExpression reCurly(QStringLiteral("\\{[^\\}]*\\}"));
  QString cleanBase = basename;
  cleanBase.remove(reCurly);

  /* Pass 1: Prefer a parenthesized or bracketed valid release year (e.g. "(2017)")
   * after the title start, picking the LAST valid one so "Blade Runner 2049 (2017)"
   * and "1917 (2019)" extract 2017 / 2019 cleanly. */
  static const QRegularExpression reParenYear(
      QStringLiteral("[\\(\\[]\\s*((?:18[89]\\d|19\\d\\d|20\\d\\d))\\s*[\\)\\]]"));
  qsizetype chosenCutPos = -1;
  int chosenYear = 0;

  auto it = reParenYear.globalMatch(cleanBase);
  while (it.hasNext()) {
    const auto m = it.next();
    const int y = m.captured(1).toInt();
    if (isValidReleaseYear(y) && m.capturedStart(0) > 0) {
      chosenYear = y;
      chosenCutPos = m.capturedStart(0);
    }
  }

  /* Pass 2: If no parenthesized/bracketed year, scan delimiter-bounded 4-digit years
   * in [1888, currentYear + 1] and pick the LAST one with startPos > 0.
   * This preserves "2046.mkv", "1917.mkv", and "Blade Runner 2049.mkv" while
   * handling "2001.A.Space.Odyssey.1968.1080p.mkv" and "1984.1984.BluRay.mkv". */
  if (chosenYear == 0) {
    static const QRegularExpression reBareYear(
        QStringLiteral("(?<![\\p{L}\\p{N}])((?:18[89]\\d|19\\d\\d|20\\d\\d))(?![\\p{L}\\p{N}])"));
    auto it2 = reBareYear.globalMatch(cleanBase);
    while (it2.hasNext()) {
      const auto m = it2.next();
      const int y = m.captured(1).toInt();
      if (isValidReleaseYear(y) && m.capturedStart(0) > 0) {
        chosenYear = y;
        chosenCutPos = m.capturedStart(0);
      }
    }
  }

  if (chosenYear > 0 && chosenCutPos > 0) {
    outYear = chosenYear;
    outTitle = utils::normalizeTitle(cleanBase.left(chosenCutPos));
  }

  if (outTitle.isEmpty()) {
    outTitle = utils::normalizeTitle(cleanBase);
  }

  return !outTitle.isEmpty();
}

bool parseParentFolderFallback(const QString &filePath, QString &outTitle,
                               int &outYear) {
  outTitle.clear();
  outYear = 0;
  if (filePath.isEmpty()) {
    return false;
  }

  const QFileInfo fi(filePath);
  const QDir parentDir = fi.dir();
  const QString dirName = parentDir.dirName();
  if (dirName.isEmpty() || isGenericLibraryDirName(dirName)) {
    return false;
  }

  return parseFilename(dirName, outTitle, outYear);
}

std::optional<ExternalIdHint> detectExternalId(const QString &filePath,
                                               bool preferTv) {
  if (filePath.isEmpty()) {
    return std::nullopt;
  }

  const QFileInfo fi(filePath);

  /* 1. Filename itself (or season folder name for TV) */
  if (auto hint = extractExternalIdFromString(fi.fileName(), preferTv)) {
    return hint;
  }

  /* 2. Immediate parent directory name */
  const QString parentName = fi.dir().dirName();
  if (!parentName.isEmpty() && !isGenericLibraryDirName(parentName)) {
    if (auto hint = extractExternalIdFromString(parentName, preferTv)) {
      return hint;
    }
  }

  /* 3. Sidecar .nfo files next to the media */
  if (fi.isDir()) {
    /* TV Season folder: check tvshow.nfo inside parent show folder or season folder */
    if (auto hint = readNfoExternalId(fi.dir().filePath(QStringLiteral("tvshow.nfo")), true)) {
      return hint;
    }
    if (auto hint = readNfoExternalId(QDir(filePath).filePath(QStringLiteral("tvshow.nfo")), true)) {
      return hint;
    }
  } else {
    const QString baseNoExt = fi.completeBaseName();
    if (!baseNoExt.isEmpty()) {
      if (auto hint = readNfoExternalId(
              fi.dir().filePath(baseNoExt + QStringLiteral(".nfo")), preferTv)) {
        return hint;
      }
    }
    if (auto hint = readNfoExternalId(
            fi.dir().filePath(QStringLiteral("movie.nfo")), preferTv)) {
      return hint;
    }
  }

  return std::nullopt;
}

int scanDirectory(Database &db, const QString &path,
                  const std::atomic<bool> *cancelFlag) {
  return scanDirectoryRecursive(db, path, 0, cancelFlag);
}

int pruneMissing(Database &db, const QStringList &scanPaths,
                 const std::atomic<bool> *cancelFlag) {
  if (cancelFlag && cancelFlag->load()) {
    return 0;
  }

  /* Collect only mounted, readable, non-empty roots so an unmounted external
   * drive or empty mountpoint never wipes the library database. */
  QStringList activeRoots;
  for (const QString &rawRoot : scanPaths) {
    if (rawRoot.isEmpty()) {
      continue;
    }
    const QFileInfo rootInfo(rawRoot);
    if (!rootInfo.exists() || !rootInfo.isDir() || !rootInfo.isReadable()) {
      continue;
    }
    QDir rootDir(rawRoot);
    if (rootDir.entryList(QDir::AllEntries | QDir::NoDotAndDotDot).isEmpty()) {
      continue;
    }
    activeRoots.append(QDir::cleanPath(rootInfo.absoluteFilePath()));
  }

  if (activeRoots.isEmpty()) {
    return 0;
  }

  auto isUnderActiveRoot = [&](const QString &entryPath) -> bool {
    if (entryPath.isEmpty()) {
      return false;
    }
    const QString clean = QDir::cleanPath(entryPath);
    for (const QString &root : activeRoots) {
      if (clean == root || clean.startsWith(root + QLatin1Char('/'))) {
        return true;
      }
    }
    return false;
  };

  int removed = 0;
  FilterState allFilter;
  const QVector<Film> films = db.getFilms(allFilter);

  for (const Film &film : films) {
    if (cancelFlag && cancelFlag->load()) {
      break;
    }

    /* Prune missing attached files first */
    const QVector<FilmFile> attached = db.getFilmFiles(film.id);
    for (const FilmFile &ff : attached) {
      if (isUnderActiveRoot(ff.filePath) && !QFileInfo::exists(ff.filePath)) {
        if (db.deleteFilmFile(ff.id)) {
          ++removed;
        }
      }
    }

    if (film.mediaType == MediaType::TvSeason) {
      /* Prune missing episode files */
      const QVector<Episode> episodes = db.getEpisodesForSeason(film.id);
      for (const Episode &ep : episodes) {
        if (isUnderActiveRoot(ep.filePath) && !QFileInfo::exists(ep.filePath)) {
          if (db.deleteEpisode(ep.id)) {
            ++removed;
          }
        }
      }

      /* Remove season if its folder is gone or it has no remaining episodes */
      if (isUnderActiveRoot(film.filePath)) {
        const bool folderMissing = !QFileInfo::exists(film.filePath);
        const bool noEpisodes = (db.countEpisodesForSeason(film.id) == 0);
        if (folderMissing || noEpisodes) {
          if (db.deleteFilm(film.id)) {
            ++removed;
          }
        }
      }
    } else {
      /* Regular film: remove if primary file no longer exists on disk */
      if (isUnderActiveRoot(film.filePath) && !QFileInfo::exists(film.filePath)) {
        if (db.deleteFilm(film.id)) {
          ++removed;
        }
      }
    }
  }

  return removed;
}

} // namespace reelvault::scanner

#include <QtTest/QtTest>

#include "config.h"
#include "database.h"
#include "detail_dialog.h"
#include "film_model.h"
#include "main_window.h"
#include "match_dialog.h"
#include "scanner.h"
#include "scraper.h"
#include "settings_dialog.h"
#include "theme.h"
#include "utils.h"

#include <QDir>
#include <QFile>
#include <QImage>
#include <QLineEdit>
#include <QPainter>
#include <QTemporaryDir>
#include <QTextStream>
#include <cmath>
#include <sqlite3.h>

using namespace reelvault;

class ReelVaultTests : public QObject {
  Q_OBJECT

private slots:
  void testConfigRoundTripGtkCompatibility() {
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    const QString iniPath = tmp.filePath(QStringLiteral("config.ini"));

    /* Write an exact GTK3 GKeyFile-style config.ini */
    {
      QFile f(iniPath);
      QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Text));
      QTextStream out(&f);
      out << "[tmdb]\n"
          << "api_key=abc123secret\n"
          << "language=es_ES\n\n"
          << "[player]\n"
          << "command=mpv --fs\n\n"
          << "[library]\n"
          << "paths=/mnt/media/Movies;/mnt/media/TV, Shows;/home/user/Films\n\n"
          << "[ui]\n"
          << "theme=2\n"
          << "gtk_theme=Adwaita-dark\n"
          << "window_width=1440\n"
          << "window_height=900\n"
          << "window_x=120\n"
          << "window_y=80\n"
          << "window_maximized=true\n";
    }

    Config cfg;
    QVERIFY(cfg.load(iniPath));
    QCOMPARE(cfg.tmdbApiKey, QStringLiteral("abc123secret"));
    QCOMPARE(cfg.tmdbLanguage, QStringLiteral("es-ES"));
    QCOMPARE(cfg.playerCommand, QStringLiteral("mpv --fs"));
    QCOMPARE(cfg.libraryPaths.size(), 3);
    QCOMPARE(cfg.libraryPaths.at(0), QStringLiteral("/mnt/media/Movies"));
    QCOMPARE(cfg.libraryPaths.at(1), QStringLiteral("/mnt/media/TV, Shows"));
    QCOMPARE(cfg.libraryPaths.at(2), QStringLiteral("/home/user/Films"));
    QCOMPARE(cfg.themePreference, ThemePreference::Dark);
    QCOMPARE(cfg.colorScheme, QStringLiteral("dark"));
    QCOMPARE(cfg.gtkThemeName, QStringLiteral("Adwaita-dark"));
    QVERIFY(cfg.windowGeometryValid);
    QCOMPARE(cfg.windowWidth, 1440);
    QCOMPARE(cfg.windowHeight, 900);
    QCOMPARE(cfg.windowX, 120);
    QCOMPARE(cfg.windowY, 80);
    QVERIFY(cfg.windowMaximized);

    /* Save back and ensure no quotes/corrupt escaping were introduced */
    const QString outPath = tmp.filePath(QStringLiteral("config_out.ini"));
    QVERIFY(cfg.save(outPath));

    QFile saved(outPath);
    QVERIFY(saved.open(QIODevice::ReadOnly | QIODevice::Text));
    const QString content = QString::fromUtf8(saved.readAll());
    QVERIFY(content.contains(
        QStringLiteral("paths=/mnt/media/Movies;/mnt/media/TV, Shows;/home/user/Films\n")));
    QVERIFY(content.contains(QStringLiteral("gtk_theme=Adwaita-dark\n")));
    QVERIFY(content.contains(QStringLiteral("window_maximized=true\n")));
    QVERIFY(content.contains(QStringLiteral("theme=2\n")));

    Config cfg2;
    QVERIFY(cfg2.load(outPath));
    QCOMPARE(cfg2.libraryPaths, cfg.libraryPaths);
    QCOMPARE(cfg2.tmdbApiKey, cfg.tmdbApiKey);
    QCOMPARE(cfg2.gtkThemeName, cfg.gtkThemeName);
    QCOMPARE(cfg2.colorScheme, QStringLiteral("dark"));
    QCOMPARE(cfg2.windowMaximized, true);

    /* Save a named DeskMD scheme and verify legacy theme integer stays synced */
    cfg2.colorScheme = QStringLiteral("tokyo-night");
    cfg2.themePreference = theme::legacyThemePreferenceForScheme(cfg2.colorScheme);
    const QString outPath2 = tmp.filePath(QStringLiteral("config_tokyo.ini"));
    QVERIFY(cfg2.save(outPath2));
    Config cfg3;
    QVERIFY(cfg3.load(outPath2));
    QCOMPARE(cfg3.colorScheme, QStringLiteral("tokyo-night"));
    QCOMPARE(cfg3.themePreference, ThemePreference::Dark);
  }

  void testAllColorSchemesContrast() {
    /* WCAG relative luminance + contrast ratio check for every preset */
    auto relLum = [](const QColor &c) {
      auto lin = [](double v) {
        return v <= 0.03928 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4);
      };
      return 0.2126 * lin(c.redF()) + 0.7152 * lin(c.greenF()) +
             0.0722 * lin(c.blueF());
    };
    auto contrast = [&](const QColor &a, const QColor &b) {
      const double l1 = relLum(a);
      const double l2 = relLum(b);
      return (std::max(l1, l2) + 0.05) / (std::min(l1, l2) + 0.05);
    };

    const auto &schemes = theme::availableSchemes();
    QCOMPARE(schemes.size(), 11);
    for (const auto &s : schemes) {
      const auto t = theme::colorsForScheme(s.id);
      /* Text/glyphs on button surface must have strong contrast (>= 4.5:1) */
      const double btnRatio = contrast(t.text, t.surfaceBg);
      QVERIFY2(btnRatio >= 4.5,
               qPrintable(QStringLiteral("Low button contrast for %1: %2")
                              .arg(s.id)
                              .arg(btnRatio)));
      /* Text on window background must also have strong contrast */
      const double winRatio = contrast(t.text, t.windowBg);
      QVERIFY2(winRatio >= 4.5,
               qPrintable(QStringLiteral("Low window contrast for %1: %2")
                              .arg(s.id)
                              .arg(winRatio)));
      /* Primary/default button text on accent must have >= 4.5:1 contrast */
      const double accRatio = contrast(t.accentText, t.accent);
      QVERIFY2(accRatio >= 4.5,
               qPrintable(QStringLiteral("Low accent contrast for %1: %2")
                              .arg(s.id)
                              .arg(accRatio)));
    }
  }

  void testLegacyPathResolution() {
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    const QString cfgHome = tmp.filePath(QStringLiteral("config"));
    const QString cacheHome = tmp.filePath(QStringLiteral("cache"));

    QVERIFY(QDir().mkpath(cfgHome + QStringLiteral("/reelgtk")));
    QVERIFY(QDir().mkpath(cacheHome + QStringLiteral("/reelgtk")));
    QFile legacyDb(cfgHome + QStringLiteral("/reelgtk/library.db"));
    QVERIFY(legacyDb.open(QIODevice::WriteOnly));
    legacyDb.close();

    AppPaths paths;
    QVERIFY(utils::resolveAppPaths(paths, cfgHome, cacheHome));
    QCOMPARE(paths.dbPath, cfgHome + QStringLiteral("/reelgtk/library.db"));
    QCOMPARE(paths.cachePath, cacheHome + QStringLiteral("/reelgtk"));
  }

  void testSearchQueryParser() {
    FilterState f;
    utils::parseSearchQuery(QStringLiteral("actor:\"Jason Momoa\" dune"), f);
    QCOMPARE(f.actors, (QStringList{QStringLiteral("Jason Momoa")}));
    QCOMPARE(f.searchText, QStringLiteral("dune"));
    QVERIFY(f.plotText.isEmpty());

    utils::parseSearchQuery(QStringLiteral("plot:\"time travel\" title:alien"),
                            f);
    QCOMPARE(f.plotText, QStringLiteral("time travel"));
    QCOMPARE(f.searchText, QStringLiteral("alien"));
    QVERIFY(f.actors.isEmpty());

    utils::parseSearchQuery(QStringLiteral("cast: Nick"), f);
    QCOMPARE(f.actors, (QStringList{QStringLiteral("Nick")}));
    QVERIFY(f.searchText.isEmpty());

    /* Decades & year ranges/comparisons */
    FilterState yf;
    utils::parseSearchQuery(QStringLiteral("decade:90s director:\"Christopher Nolan\""), yf);
    QCOMPARE(yf.yearFrom, 1990);
    QCOMPARE(yf.yearTo, 1999);
    QCOMPARE(yf.directors, (QStringList{QStringLiteral("Christopher Nolan")}));

    FilterState yf2;
    utils::parseSearchQuery(QStringLiteral("year:>=2015 rating:8+ runtime:<1h45m"), yf2);
    QCOMPARE(yf2.yearFrom, 2015);
    QCOMPARE(yf2.yearTo, 0);
    QCOMPARE(yf2.ratingMin, 8.0);
    QCOMPARE(yf2.runtimeMax, 105);
    QVERIFY(yf2.runtimeMaxExclusive);

    FilterState yf3;
    utils::parseSearchQuery(
        QStringLiteral("genre:sci-fi -genre:horror -type:tv status:unmatched path:4k imdb:tt0133093 tmdb:603"),
        yf3);
    QCOMPARE(yf3.includeGenres, (QStringList{QStringLiteral("Science Fiction")}));
    QCOMPARE(yf3.excludeGenres, (QStringList{QStringLiteral("horror")}));
    QCOMPARE(yf3.mediaTypeFilter, static_cast<int>(MediaType::Film));
    QCOMPARE(yf3.statusFilter, QStringLiteral("unmatched"));
    QCOMPARE(yf3.includePaths, (QStringList{QStringLiteral("4k")}));
    QCOMPARE(yf3.imdbIdFilter, QStringLiteral("tt0133093"));
    QCOMPARE(yf3.tmdbIdFilter, 603);
  }

  void testMatchSearchInputParsingAndTooltip() {
    /* IMDb ID */
    auto p = parseMatchSearchInput(QStringLiteral("tt0133093"), false);
    QCOMPARE(p.kind, ParsedSearchInput::Kind::ImdbId);
    QCOMPARE(p.externalId, QStringLiteral("tt0133093"));

    /* IMDb URL */
    p = parseMatchSearchInput(
        QStringLiteral("https://www.imdb.com/title/TT0133093/?ref_=fn_al_tt_1"),
        false);
    QCOMPARE(p.kind, ParsedSearchInput::Kind::ImdbId);
    QCOMPARE(p.externalId, QStringLiteral("tt0133093"));

    /* TMDB movie URL */
    p = parseMatchSearchInput(
        QStringLiteral("https://www.themoviedb.org/movie/603-the-matrix"),
        false);
    QCOMPARE(p.kind, ParsedSearchInput::Kind::TmdbMovieId);
    QCOMPARE(p.tmdbId, 603);

    /* TMDB TV URL */
    p = parseMatchSearchInput(
        QStringLiteral("https://www.themoviedb.org/tv/1396-breaking-bad"),
        false);
    QCOMPARE(p.kind, ParsedSearchInput::Kind::TmdbTvId);
    QCOMPARE(p.tmdbId, 1396);

    /* Explicit TMDB prefix */
    p = parseMatchSearchInput(QStringLiteral("tmdb:603"), false);
    QCOMPARE(p.kind, ParsedSearchInput::Kind::TmdbMovieId);
    QCOMPARE(p.tmdbId, 603);

    p = parseMatchSearchInput(QStringLiteral("tmdb:tv:1396"), false);
    QCOMPARE(p.kind, ParsedSearchInput::Kind::TmdbTvId);
    QCOMPARE(p.tmdbId, 1396);

    /* Title with trailing year */
    p = parseMatchSearchInput(QStringLiteral("Dune (2021)"), false);
    QCOMPARE(p.kind, ParsedSearchInput::Kind::Title);
    QCOMPARE(p.query, QStringLiteral("Dune"));
    QCOMPARE(p.year, 2021);

    /* Pure-year title must not be stripped */
    p = parseMatchSearchInput(QStringLiteral("2046"), false);
    QCOMPARE(p.kind, ParsedSearchInput::Kind::Title);
    QCOMPARE(p.query, QStringLiteral("2046"));
    QCOMPARE(p.year, 0);

    /* Rich-text word-wrapped tooltip with HTML escaping */
    const QString tip = MatchDialog::formatOverviewTooltip(
        QStringLiteral("A <script> & long movie overview."));
    QVERIFY(Qt::mightBeRichText(tip));
    QVERIFY(tip.contains(QStringLiteral("&lt;script&gt;")));
    QVERIFY(tip.contains(QStringLiteral("&amp;")));
  }

  void testDatabaseCompatibilityAndQueries() {
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    const QString dbPath = tmp.filePath(QStringLiteral("library.db"));

    /* Simulate an older GTK3 database missing media_type/season_number columns */
    {
      sqlite3 *raw = nullptr;
      QCOMPARE(sqlite3_open(dbPath.toUtf8().constData(), &raw), SQLITE_OK);
      const char *oldSql =
          "CREATE TABLE films ("
          "  id INTEGER PRIMARY KEY,"
          "  file_path TEXT UNIQUE NOT NULL,"
          "  title TEXT, year INTEGER, runtime_minutes INTEGER, plot TEXT,"
          "  poster_path TEXT, tmdb_id INTEGER, imdb_id TEXT, rating REAL,"
          "  added_date INTEGER, match_status INTEGER DEFAULT 0"
          ");"
          "INSERT INTO films (file_path, title, year, plot, rating, added_date, match_status) "
          "VALUES ('/movies/schindler.mkv', 'Schindler''s List', 1993, 'Historical drama in Poland', 8.9, 1700000000, 1);";
      QCOMPARE(sqlite3_exec(raw, oldSql, nullptr, nullptr, nullptr), SQLITE_OK);
      sqlite3_close(raw);
    }

    Database db;
    QVERIFY(db.open(dbPath, false));
    QCOMPARE(db.countFilms(), 1);
    QCOMPARE(db.countUnmatchedFilms(), 0);

    /* Ensure single-quote search works safely with parameterized queries */
    FilterState filter;
    filter.searchText = QStringLiteral("Schindler's");
    auto res = db.getFilms(filter);
    QCOMPARE(res.size(), 1);
    QCOMPARE(res.first().title, QStringLiteral("Schindler's List"));
    QCOMPARE(res.first().year, 1993);

    const int64_t filmId = res.first().id;
    QVERIFY(db.addGenreToFilm(filmId, QStringLiteral("Drama")));
    QVERIFY(db.addGenreToFilm(filmId, QStringLiteral("History")));
    QVERIFY(db.addActorToFilm(filmId, QStringLiteral("Liam Neeson"),
                              QStringLiteral("Oskar Schindler"), 0, 3896));
    QVERIFY(db.addDirectorToFilm(filmId, QStringLiteral("Steven Spielberg"),
                                 488));
    QVERIFY(db.attachFilmFile(filmId, QStringLiteral("/movies/schindler_cd2.mkv"),
                              QStringLiteral("Disc 2"), 1));

    QVERIFY(db.isFileTracked(QStringLiteral("/movies/schindler.mkv")));
    QVERIFY(db.isFileTracked(QStringLiteral("/movies/schindler_cd2.mkv")));
    QCOMPARE(db.getAllGenres(),
             (QStringList{QStringLiteral("Drama"), QStringLiteral("History")}));

    /* Filter by actor + genre + decade */
    FilterState actorFilter;
    actorFilter.genre = QStringLiteral("Drama");
    actorFilter.actors = {QStringLiteral("Neeson")};
    actorFilter.yearFrom = 1990;
    actorFilter.yearTo = 1999;
    QCOMPARE(db.getFilms(actorFilter).size(), 1);

    /* Clear associations */
    QVERIFY(db.clearFilmAssociations(filmId));
    QVERIFY(db.getGenresForFilm(filmId).isEmpty());
    QVERIFY(db.getActorsForFilm(filmId).isEmpty());
    QVERIFY(db.getDirectorsForFilm(filmId).isEmpty());

    /* Query-level TV/Movie genre normalization (without mutating DB rows) */
    Film scifiMovie;
    scifiMovie.filePath = QStringLiteral("/movies/dune.mkv");
    scifiMovie.title = QStringLiteral("Dune");
    scifiMovie.year = 2021;
    scifiMovie.mediaType = MediaType::Film;
    QVERIFY(db.insertFilm(scifiMovie));
    QVERIFY(db.addGenreToFilm(scifiMovie.id, QStringLiteral("Science Fiction")));

    Film scifiTv;
    scifiTv.filePath = QStringLiteral("/tv/Red Dwarf/Season 1");
    scifiTv.title = QStringLiteral("Red Dwarf - Series I");
    scifiTv.year = 1988;
    scifiTv.mediaType = MediaType::TvSeason;
    scifiTv.seasonNumber = 1;
    QVERIFY(db.insertFilm(scifiTv));
    QVERIFY(db.addGenreToFilm(scifiTv.id, QStringLiteral("Sci-Fi & Fantasy")));
    QVERIFY(db.addGenreToFilm(scifiTv.id, QStringLiteral("Action & Adventure")));
    QVERIFY(db.addGenreToFilm(scifiTv.id, QStringLiteral("War & Politics")));

    /* Stored raw DB genres remain untouched */
    QVERIFY(db.getGenresForFilm(scifiTv.id).contains(QStringLiteral("Sci-Fi & Fantasy")));

    /* Unified dropdown list hides compound TV duplicates */
    const QStringList allGenres = db.getAllGenres();
    QVERIFY(allGenres.contains(QStringLiteral("Science Fiction")));
    QVERIFY(allGenres.contains(QStringLiteral("Fantasy")));
    QVERIFY(allGenres.contains(QStringLiteral("Action")));
    QVERIFY(allGenres.contains(QStringLiteral("Adventure")));
    QVERIFY(allGenres.contains(QStringLiteral("War")));
    QVERIFY(!allGenres.contains(QStringLiteral("Sci-Fi & Fantasy")));
    QVERIFY(!allGenres.contains(QStringLiteral("Action & Adventure")));
    QVERIFY(!allGenres.contains(QStringLiteral("War & Politics")));

    /* Filtering by "Science Fiction" returns both movie and TV season */
    FilterState sfFilter;
    sfFilter.genre = QStringLiteral("Science Fiction");
    QCOMPARE(db.getFilms(sfFilter).size(), 2);

    /* Filtering by "Fantasy", "Action", "Adventure", and "War" each match the TV season */
    for (const QString &g : {QStringLiteral("Fantasy"), QStringLiteral("Action"),
                             QStringLiteral("Adventure"), QStringLiteral("War")}) {
      FilterState gf;
      gf.genre = g;
      const auto matched = db.getFilms(gf);
      QCOMPARE(matched.size(), 1);
      QCOMPARE(matched.first().id, scifiTv.id);
    }

    /* End-to-end advanced search queries against SQLite */
    scifiMovie.runtimeMinutes = 155;
    scifiMovie.rating = 8.0;
    scifiMovie.imdbId = QStringLiteral("tt1160419");
    scifiMovie.tmdbId = 438631;
    scifiMovie.matchStatus = MatchStatus::Auto;
    QVERIFY(db.updateFilm(scifiMovie));
    QVERIFY(db.addDirectorToFilm(scifiMovie.id, QStringLiteral("Denis Villeneuve"), 137427));

    auto runSearch = [&](const QString &q) {
      FilterState fs;
      utils::parseSearchQuery(q, fs);
      return db.getFilms(fs);
    };

    QCOMPARE(runSearch(QStringLiteral("decade:2020s director:villeneuve")).size(), 1);
    QCOMPARE(runSearch(QStringLiteral("decade:80s type:tv")).size(), 1);
    QCOMPARE(runSearch(QStringLiteral("genre:sci-fi -type:tv")).size(), 1);
    QCOMPARE(runSearch(QStringLiteral("genre:sci-fi -genre:war")).size(), 1);
    QCOMPARE(runSearch(QStringLiteral("rating:>=8 runtime:>2h")).size(), 1);
    QCOMPARE(runSearch(QStringLiteral("runtime:<2h")).size(), 0); /* unrated/0-runtime entries excluded */
    QCOMPARE(runSearch(QStringLiteral("status:unmatched")).size(), 1); /* scifiTv has matchStatus=Unmatched */
    QCOMPARE(runSearch(QStringLiteral("imdb:tt1160419")).size(), 1);
    QCOMPARE(runSearch(QStringLiteral("tmdb:438631")).size(), 1);
    QCOMPARE(runSearch(QStringLiteral("path:/tv/")).size(), 1);
    QCOMPARE(runSearch(QStringLiteral("-decade:2020s -type:tv")).size(), 1); /* Schindler's List (1993) */
  }

  void testScannerMoviesAndTvSeasons() {
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    const QString libDir = tmp.filePath(QStringLiteral("library"));
    QVERIFY(QDir().mkpath(libDir + QStringLiteral("/Movies")));
    QVERIFY(QDir().mkpath(libDir + QStringLiteral("/Andor/Season 1")));

    auto touch = [](const QString &p) {
      QFile f(p);
      return f.open(QIODevice::WriteOnly);
    };
    QVERIFY(touch(libDir + QStringLiteral("/Movies/Blade.Runner.1982.1080p.BluRay.mkv")));
    QVERIFY(touch(libDir + QStringLiteral("/Andor/Season 1/Andor.S01E01.mkv")));
    QVERIFY(touch(libDir + QStringLiteral("/Andor/Season 1/Andor.S01E02.mkv")));

    Database db;
    QVERIFY(db.open(tmp.filePath(QStringLiteral("scan.db")), false));
    const int added = scanner::scanDirectory(db, libDir);
    QCOMPARE(added, 3); /* 1 movie + 2 episodes */
    QCOMPARE(db.countFilms(), 2); /* 1 movie + 1 TV season */

    auto movie = db.getFilmByPath(
        libDir + QStringLiteral("/Movies/Blade.Runner.1982.1080p.BluRay.mkv"));
    QVERIFY(movie.has_value());
    QCOMPARE(movie->title, QStringLiteral("Blade Runner"));
    QCOMPARE(movie->year, 1982);
    QCOMPARE(movie->mediaType, MediaType::Film);

    auto season = db.getFilmByPath(libDir + QStringLiteral("/Andor/Season 1"));
    QVERIFY(season.has_value());
    QCOMPARE(season->mediaType, MediaType::TvSeason);
    QCOMPARE(season->seasonNumber, 1);
    QCOMPARE(db.countEpisodesForSeason(season->id), 2);

    /* Add a second movie and an attached extra file, plus a movie on another root */
    const QString keepMoviePath =
        libDir + QStringLiteral("/Movies/Arrival.2016.mkv");
    const QString extraPartPath =
        libDir + QStringLiteral("/Movies/Arrival.2016.cd2.mkv");
    QVERIFY(touch(keepMoviePath));
    QVERIFY(touch(extraPartPath));
    QCOMPARE(scanner::scanDirectory(db, libDir), 2);
    auto arrival = db.getFilmByPath(keepMoviePath);
    QVERIFY(arrival.has_value());
    QVERIFY(db.deleteFilm(db.getFilmByPath(extraPartPath)->id));
    QVERIFY(db.attachFilmFile(arrival->id, extraPartPath, QStringLiteral("CD2")));

    Film otherDriveFilm;
    otherDriveFilm.filePath = QStringLiteral("/unmounted-drive/Movies/Alien.1979.mkv");
    otherDriveFilm.title = QStringLiteral("Alien");
    otherDriveFilm.year = 1979;
    QVERIFY(db.insertFilm(otherDriveFilm));

    /* Delete Blade Runner, Arrival CD2, and Andor E01 from disk */
    QVERIFY(QFile::remove(
        libDir + QStringLiteral("/Movies/Blade.Runner.1982.1080p.BluRay.mkv")));
    QVERIFY(QFile::remove(extraPartPath));
    QVERIFY(QFile::remove(libDir + QStringLiteral("/Andor/Season 1/Andor.S01E01.mkv")));

    /* Prune against libDir + an unmounted drive path */
    const int pruned = scanner::pruneMissing(
        db, {libDir, QStringLiteral("/unmounted-drive/Movies")});
    QCOMPARE(pruned, 3); /* Blade Runner + Arrival CD2 + Andor E01 */

    QVERIFY(!db.getFilmByPath(
        libDir + QStringLiteral("/Movies/Blade.Runner.1982.1080p.BluRay.mkv")).has_value());
    QVERIFY(db.getFilmByPath(keepMoviePath).has_value());
    QVERIFY(db.getFilmFiles(arrival->id).isEmpty());
    QCOMPARE(db.countEpisodesForSeason(season->id), 1);
    /* Entry on unmounted drive MUST NOT be pruned */
    QVERIFY(db.getFilmByPath(otherDriveFilm.filePath).has_value());

    /* Deleting the last remaining episode also prunes the empty TV season */
    QVERIFY(QFile::remove(libDir + QStringLiteral("/Andor/Season 1/Andor.S01E02.mkv")));
    QCOMPARE(scanner::pruneMissing(db, {libDir}), 2); /* E02 + empty season */
    QVERIFY(!db.getFilmByPath(libDir + QStringLiteral("/Andor/Season 1")).has_value());

    /* Safety: an empty mountpoint directory MUST NOT prune entries */
    const QString emptyMount = tmp.filePath(QStringLiteral("empty_mount"));
    QVERIFY(QDir().mkpath(emptyMount));
    Film mountedFilm;
    mountedFilm.filePath = emptyMount + QStringLiteral("/Heat.1995.mkv");
    mountedFilm.title = QStringLiteral("Heat");
    mountedFilm.year = 1995;
    QVERIFY(db.insertFilm(mountedFilm));
    QCOMPARE(scanner::pruneMissing(db, {emptyMount}), 0);
    QVERIFY(db.getFilmByPath(mountedFilm.filePath).has_value());
  }

  void testImprovedFilenameAndIdParsing() {
    auto parse = [](const QString &name) {
      QString title;
      int year = 0;
      scanner::parseFilename(name, title, year);
      return QPair<QString, int>(title, year);
    };

    /* Word-boundary tag stripping must not corrupt real titles */
    QCOMPARE(parse(QStringLiteral("Climax (2018) 1080p.mkv")),
             (QPair<QString, int>(QStringLiteral("Climax"), 2018)));
    QCOMPARE(parse(QStringLiteral("A.Proper.Gentleman.2020.BluRay.mkv")),
             (QPair<QString, int>(QStringLiteral("A Proper Gentleman"), 2020)));
    QCOMPARE(parse(QStringLiteral("Isaac.2019.AAC.x264.mkv")),
             (QPair<QString, int>(QStringLiteral("Isaac"), 2019)));
    QCOMPARE(parse(QStringLiteral("[YTS.MX] Dune (2021) (Extended Cut) [1080p] [HDR10].mkv")),
             (QPair<QString, int>(QStringLiteral("Dune"), 2021)));

    /* Years embedded in titles */
    QCOMPARE(parse(QStringLiteral("Blade.Runner.2049.(2017).2160p.BluRay.mkv")),
             (QPair<QString, int>(QStringLiteral("Blade Runner 2049"), 2017)));
    QCOMPARE(parse(QStringLiteral("Blade.Runner.2049.1080p.mkv")),
             (QPair<QString, int>(QStringLiteral("Blade Runner 2049"), 0)));
    QCOMPARE(parse(QStringLiteral("2001.A.Space.Odyssey.1968.1080p.mkv")),
             (QPair<QString, int>(QStringLiteral("2001 A Space Odyssey"), 1968)));
    QCOMPARE(parse(QStringLiteral("1917 (2019).mkv")),
             (QPair<QString, int>(QStringLiteral("1917"), 2019)));
    QCOMPARE(parse(QStringLiteral("1984.1984.BluRay.mkv")),
             (QPair<QString, int>(QStringLiteral("1984"), 1984)));
    QCOMPARE(parse(QStringLiteral("2046.mkv")),
             (QPair<QString, int>(QStringLiteral("2046"), 0)));

    /* Parent folder fallback & embedded ID / .nfo detection */
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    const QString matrixDir = tmp.filePath(QStringLiteral("Movies/The Matrix (1999)"));
    QVERIFY(QDir().mkpath(matrixDir));
    const QString matrixFile = matrixDir + QStringLiteral("/movie.mkv");
    {
      QFile f(matrixFile);
      QVERIFY(f.open(QIODevice::WriteOnly));
    }
    {
      QFile nfo(matrixDir + QStringLiteral("/movie.nfo"));
      QVERIFY(nfo.open(QIODevice::WriteOnly | QIODevice::Text));
      nfo.write("<movie><tmdbid>603</tmdbid></movie>");
    }

    QString folderTitle;
    int folderYear = 0;
    QVERIFY(scanner::parseParentFolderFallback(matrixFile, folderTitle, folderYear));
    QCOMPARE(folderTitle, QStringLiteral("The Matrix"));
    QCOMPARE(folderYear, 1999);

    auto nfoHint = scanner::detectExternalId(matrixFile, false);
    QVERIFY(nfoHint.has_value());
    QCOMPARE(nfoHint->kind, scanner::ExternalIdHint::Kind::TmdbMovieId);
    QCOMPARE(nfoHint->tmdbId, 603);

    /* Generic filename inside named movie folder picks up folder title/year on scan */
    Database scanDb;
    QVERIFY(scanDb.open(tmp.filePath(QStringLiteral("fallback.db")), false));
    QCOMPARE(scanner::scanDirectory(scanDb, tmp.filePath(QStringLiteral("Movies"))), 1);
    auto scannedMatrix = scanDb.getFilmByPath(matrixFile);
    QVERIFY(scannedMatrix.has_value());
    QCOMPARE(scannedMatrix->title, QStringLiteral("The Matrix"));
    QCOMPARE(scannedMatrix->year, 1999);

    /* Embedded IMDb tag in parent folder */
    const QString parasiteDir =
        tmp.filePath(QStringLiteral("Movies/Parasite (2019) {imdb-tt6751668}"));
    QVERIFY(QDir().mkpath(parasiteDir));
    const QString parasiteFile = parasiteDir + QStringLiteral("/gisaengchung.mkv");
    auto imdbHint = scanner::detectExternalId(parasiteFile, false);
    QVERIFY(imdbHint.has_value());
    QCOMPARE(imdbHint->kind, scanner::ExternalIdHint::Kind::ImdbId);
    QCOMPARE(imdbHint->imdbId, QStringLiteral("tt6751668"));
  }

  void testCandidateScoringAndFallbacks() {
    /* 1. Picks best candidate even when it is NOT index 0 */
    TmdbSearchResult wrongPopular;
    wrongPopular.tmdbId = 1;
    wrongPopular.title = QStringLiteral("Crash Course");
    wrongPopular.year = 2004;
    wrongPopular.voteCount = 500;

    TmdbSearchResult exactMatch;
    exactMatch.tmdbId = 2;
    exactMatch.title = QStringLiteral("Crash");
    exactMatch.year = 2004;
    exactMatch.voteCount = 3000;

    auto best = selectBestAutoMatch(QStringLiteral("Crash"), 2004, false,
                                    {wrongPopular, exactMatch});
    QVERIFY(best.has_value());
    QCOMPARE(best->tmdbId, 2);

    /* 2. Accepts +-1 year premiere vs theatrical release */
    TmdbSearchResult festivalFilm;
    festivalFilm.tmdbId = 42;
    festivalFilm.title = QStringLiteral("Past Lives");
    festivalFilm.year = 2023;
    festivalFilm.voteCount = 1800;

    best = selectBestAutoMatch(QStringLiteral("Past Lives"), 2024, false,
                               {festivalFilm});
    QVERIFY(best.has_value());
    QCOMPARE(best->tmdbId, 42);

    /* 3. Matches via originalTitle and strips accents */
    TmdbSearchResult foreignFilm;
    foreignFilm.tmdbId = 496243;
    foreignFilm.title = QStringLiteral("Parasite");
    foreignFilm.originalTitle = QStringLiteral("Gisaengchung");
    foreignFilm.year = 2019;
    foreignFilm.voteCount = 17000;

    best = selectBestAutoMatch(QStringLiteral("Gisaengchung"), 2019, false,
                               {foreignFilm});
    QVERIFY(best.has_value());
    QCOMPARE(best->tmdbId, 496243);

    TmdbSearchResult amelie;
    amelie.tmdbId = 194;
    amelie.title = QStringLiteral("Amélie");
    amelie.year = 2001;
    amelie.voteCount = 11000;
    best = selectBestAutoMatch(QStringLiteral("Amelie"), 2001, false, {amelie});
    QVERIFY(best.has_value());
    QCOMPARE(best->tmdbId, 194);

    /* 4. Rejects unrelated title even if year matches */
    TmdbSearchResult unrelated;
    unrelated.tmdbId = 999;
    unrelated.title = QStringLiteral("Completely Different Film");
    unrelated.year = 2018;
    unrelated.voteCount = 500;
    best = selectBestAutoMatch(QStringLiteral("Climax"), 2018, false, {unrelated});
    QVERIFY(!best.has_value());

    /* 5. Fallback query generation */
    const QStringList alts1 = generateFallbackQueries(QStringLiteral("Pride & Prejudice"));
    QVERIFY(alts1.contains(QStringLiteral("Pride and Prejudice")));
    const QStringList alts2 = generateFallbackQueries(QStringLiteral("The Godfather Part II"));
    QVERIFY(alts2.contains(QStringLiteral("The Godfather Part 2")));

    /* 6. Complete-series TV pack titles like "Red.Dwarf.S01-S12.1988-2020.1080p.BluRay.HEVC.x265.BONE - Season 5" */
    const QString dirtyRedDwarf = QStringLiteral(
        "Red.Dwarf.S01-S12.1988-2020.1080p.BluRay.HEVC.x265.BONE - Season 5");
    QCOMPARE(utils::cleanTmdbQuery(dirtyRedDwarf), QStringLiteral("Red Dwarf"));

    TmdbSearchResult redDwarfShow;
    redDwarfShow.tmdbId = 326;
    redDwarfShow.title = QStringLiteral("Red Dwarf");
    redDwarfShow.year = 1988;
    redDwarfShow.voteCount = 500;
    redDwarfShow.isTv = true;

    best = selectBestAutoMatch(dirtyRedDwarf, 1988, true, {redDwarfShow});
    QVERIFY(best.has_value());
    QCOMPARE(best->tmdbId, 326);

    /* Also matches without year */
    best = selectBestAutoMatch(dirtyRedDwarf, 0, true, {redDwarfShow});
    QVERIFY(best.has_value());
    QCOMPARE(best->tmdbId, 326);
  }

  void testMainWindowSmokeOffscreen() {
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());

    AppPaths paths;
    paths.configPath = tmp.filePath(QStringLiteral("config.ini"));
    paths.dbPath = tmp.filePath(QStringLiteral("library.db"));
    paths.cachePath = tmp.filePath(QStringLiteral("cache"));
    paths.posterCachePath = tmp.filePath(QStringLiteral("cache/posters"));
    QVERIFY(QDir().mkpath(paths.posterCachePath));

    /* Create sample poster images */
    auto makePoster = [&](int id, QColor bg, const QString &label) {
      const QString p =
          paths.posterCachePath + QStringLiteral("/%1.jpg").arg(id);
      QImage img(300, 450, QImage::Format_RGB32);
      img.fill(bg);
      QPainter painter(&img);
      painter.setPen(Qt::white);
      QFont font;
      font.setPointSize(24);
      font.setBold(true);
      painter.setFont(font);
      painter.drawText(img.rect().adjusted(16, 16, -16, -16),
                       Qt::AlignCenter | Qt::TextWordWrap, label);
      img.save(p, "JPEG", 90);
      return p;
    };

    Database db;
    QVERIFY(db.open(paths.dbPath, false));

    struct Sample {
      QString title;
      int year;
      QColor color;
      MatchStatus status;
      int tmdbId;
    };
    const QVector<Sample> samples = {
        {QStringLiteral("10 Cloverfield Lane"), 2016, QColor(0x23, 0x3b, 0x4d),
         MatchStatus::Auto, 100},
        {QStringLiteral("13 Assassins"), 2010, QColor(0x6b, 0x16, 0x1a),
         MatchStatus::Auto, 101},
        {QStringLiteral("2046"), 2004, QColor(0x52, 0x22, 0x3c),
         MatchStatus::Auto, 102},
        {QStringLiteral("Blade Runner"), 1982, QColor(0x1b, 0x2a, 0x4a),
         MatchStatus::Auto, 103},
        {QStringLiteral("Dune"), 2021, QColor(0x8a, 0x5a, 0x2b),
         MatchStatus::Auto, 104},
        {QStringLiteral("Unmatched Film"), 0, QColor(0x30, 0x30, 0x30),
         MatchStatus::Unmatched, 0},
    };

    int64_t firstId = 0;
    for (int i = 0; i < samples.size(); ++i) {
      const auto &s = samples.at(i);
      Film f;
      f.filePath = QStringLiteral("/movies/sample_%1.mkv").arg(i);
      f.title = s.title;
      f.year = s.year;
      f.runtimeMinutes = 128;
      f.rating = 8.1;
      f.plot = QStringLiteral("A gripping science-fiction drama set across distant worlds.");
      f.tmdbId = s.tmdbId;
      if (s.tmdbId > 0) {
        f.posterPath = makePoster(s.tmdbId, s.color, s.title);
      }
      f.matchStatus = s.status;
      QVERIFY(db.insertFilm(f));
      if (i == 0) {
        firstId = f.id;
      }
      QVERIFY(db.addGenreToFilm(f.id, QStringLiteral("Sci-Fi")));
      QVERIFY(db.addGenreToFilm(f.id, QStringLiteral("Drama")));
      QVERIFY(db.addDirectorToFilm(f.id, QStringLiteral("Denis Villeneuve"), 1));
      QVERIFY(db.addActorToFilm(f.id, QStringLiteral("Timothée Chalamet"),
                                QStringLiteral("Paul Atreides"), 0, 2));
    }

    Config cfg;
    cfg.colorScheme = QStringLiteral("tokyo-night");
    cfg.themePreference = ThemePreference::Dark;
    cfg.tmdbApiKey = QStringLiteral("demo_key");
    cfg.libraryPaths = {QStringLiteral("/mnt/media/Movies")};
    theme::initialize();
    theme::apply(cfg);

    MainWindow win(cfg, db, paths);
    win.resize(1120, 720);
    win.show();
    QTest::qWait(250);
    QVERIFY(win.isVisible());

    /* Verify pressing Enter in MatchDialog search box does NOT apply/close dialog */
    {
      Config noKeyCfg = cfg;
      noKeyCfg.tmdbApiKey.clear();
      MatchDialog matchDlg(db, noKeyCfg, paths, firstId, &win);
      matchDlg.show();
      QTest::qWait(50);
      auto *searchEdit = matchDlg.findChild<QLineEdit *>();
      QVERIFY(searchEdit != nullptr);
      searchEdit->setText(QString()); /* Empty query: Return invokes search (no-op), must not apply */
      searchEdit->setFocus();
      QTest::keyClick(searchEdit, Qt::Key_Return);
      QTest::qWait(50);
      QVERIFY(matchDlg.isVisible());
      QCOMPARE(matchDlg.outcome(), MatchDialog::Outcome::Canceled);
      matchDlg.close();
    }

    const QString dumpDir = qEnvironmentVariable("REELVAULT_DUMP_SCREENSHOTS");
    if (!dumpDir.isEmpty()) {
      QDir().mkpath(dumpDir);
      win.grab().save(dumpDir + QStringLiteral("/main_tokyo_night.png"));

      /* Also test an awkward width (1050px) that leaves ~130px leftover to verify row centering */
      win.resize(1050, 720);
      QTest::qWait(100);
      win.grab().save(dumpDir + QStringLiteral("/main_tokyo_night_1050.png"));
      win.resize(1120, 720);

      DetailDialog detail(db, cfg, firstId, &win);
      detail.show();
      QTest::qWait(100);
      detail.grab().save(dumpDir + QStringLiteral("/detail_tokyo_night.png"));
      detail.close();

      SettingsDialog settings(cfg, &win);
      settings.show();
      QTest::qWait(100);
      settings.grab().save(dumpDir + QStringLiteral("/settings_tokyo_night.png"));
      settings.close();

      /* Also render a light scheme (Latte Cream) to verify light-mode contrast */
      cfg.colorScheme = QStringLiteral("latte-cream");
      cfg.themePreference = ThemePreference::Light;
      theme::apply(cfg);
      MainWindow winLight(cfg, db, paths);
      winLight.resize(1120, 720);
      winLight.show();
      QTest::qWait(200);
      winLight.grab().save(dumpDir + QStringLiteral("/main_latte_cream.png"));
      winLight.close();
    }

    win.close();
  }
};

QTEST_MAIN(ReelVaultTests)
#include "test_reelvault.moc"

#pragma once

#include "database.h"
#include <QString>
#include <atomic>
#include <optional>

namespace reelvault::scanner {

struct ExternalIdHint {
  enum class Kind {
    ImdbId,
    TmdbMovieId,
    TmdbTvId,
  };

  Kind kind = Kind::ImdbId;
  QString imdbId;
  int tmdbId = 0;
};

/* Parse a video filename (or folder name) into a normalized title and optional release year. */
bool parseFilename(const QString &filename, QString &outTitle, int &outYear);

/* Attempt to extract a better title/year from the immediate parent folder
 * (ignoring generic roots like "Movies", "Films", "A", "1990s"). */
bool parseParentFolderFallback(const QString &filePath, QString &outTitle,
                               int &outYear);

/* Detect embedded IMDb/TMDB IDs in the filename, parent directory, or a
 * companion .nfo file (<basename>.nfo, movie.nfo, tvshow.nfo). */
std::optional<ExternalIdHint> detectExternalId(const QString &filePath,
                                               bool preferTv = false);

/* Scan a directory recursively for films and TV seasons and add to DB.
 * Returns number of newly added entries (films + episodes). */
int scanDirectory(Database &db, const QString &path,
                  const std::atomic<bool> *cancelFlag = nullptr);

} // namespace reelvault::scanner

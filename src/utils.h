#pragma once

#include "models.h"
#include <QImage>
#include <QString>

namespace reelvault::utils {

/* Resolve config, database, and cache paths with backward compatibility for
 * legacy "reelgtk" directories. Creates missing directories as needed. */
bool resolveAppPaths(AppPaths &outPaths, const QString &configHomeOverride = {},
                     const QString &cacheHomeOverride = {});

/* Normalize a raw filename/folder string into a clean title. */
QString normalizeTitle(const QString &raw);

/* Normalize a title for fuzzy/accent-insensitive comparison (lowercase, no
 * accents, no punctuation, '&' -> 'and'). */
QString normalizeForCompare(const QString &text);

/* Similarity ratio in [0.0, 1.0] between two strings using normalized
 * Levenshtein + token overlap. */
double titleSimilarity(const QString &a, const QString &b);

/* Normalize a TMDB language code (e.g. en_US -> en-US, empty -> en-US). */
QString normalizeTmdbLanguage(const QString &language);

/* Format runtime minutes as "Xh Ym" or "Ym" or "Unknown". */
QString formatRuntime(int minutes);

/* Parse advanced search input (actor:, cast:, plot:, title:, quoted terms). */
void parseSearchQuery(const QString &text, FilterState &filter);

/* Clean a title/filename/path for TMDB search queries. */
QString cleanTmdbQuery(const QString &query);

/* Check if a filename has a supported video extension. */
bool isVideoFile(const QString &filename);

/* Build "<base>_thumb.<ext>" for a given poster path. */
QString thumbPathForPoster(const QString &posterPath);

/* Returns true if thumb exists and is at least as new as original. */
bool isThumbFresh(const QString &originalPath, const QString &thumbPath);

/* Load an image scaled to fit within targetSize (preserving aspect ratio). */
QImage loadImageScaled(const QString &path, int maxWidth, int maxHeight);

/* Atomically generate a JPEG thumbnail (quality 85) from originalPath. */
bool generateThumbnailAtomic(const QString &originalPath,
                             const QString &thumbPath,
                             int maxWidth = kPosterThumbWidth,
                             int maxHeight = kPosterThumbHeight);

} // namespace reelvault::utils

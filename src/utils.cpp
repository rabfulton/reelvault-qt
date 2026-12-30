#include "utils.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <QStandardPaths>
#include <algorithm>
#include <vector>

namespace reelvault::utils {

namespace {

/* Technical release/codec/source tags that unambiguously mark the end of a title. */
const char *const kHardStripTags[] = {
    "2160p",   "1080p",   "1080i",   "720p",     "576p",     "480p",
    "4k",      "uhd",     "hdr",     "hdr10",    "hdr10plus","dovi",
    "10bit",   "8bit",    "bluray",  "blu-ray",  "bdrip",    "brrip",
    "dvdrip",  "dvdscr",  "hdtv",    "pdtv",     "webrip",   "web-dl",
    "webdl",   "x264",    "x265",    "h264",     "h265",     "hevc",
    "avc",     "xvid",    "divx",    "av1",      "aac",      "ac3",
    "eac3",    "ddp",     "ddp5",    "dd5",      "dts",      "dtshd",
    "dts-hd",  "truehd",  "atmos",   "remux",    "yify",     "yts",
    "rarbg",   "ettv",    "eztv",    "amzn",     "dsnp",     "hmax",
    "atvp",    "tigole",  "qxr",     "sparks",   "geckos",   "cmrg",
};

/* Edition/release words that could appear in real titles ("A Proper Gentleman",
 * "The Unrated"); only strip these in parentheses/brackets or as trailing tags. */
const char *const kTrailingEditionTags[] = {
    "director's cut", "directors cut", "extended edition", "extended cut",
    "theatrical cut", "theatrical edition", "special edition", "ultimate edition",
    "final cut", "unrated", "extended", "remastered", "criterion", "open matte",
    "dual audio", "proper", "repack", "rerip", "imax", "internal", "limited",
};

const char *const kVideoExtensions[] = {
    ".mkv", ".mp4", ".avi", ".mov", ".m4v", ".wmv", ".flv", ".webm",
};

QStringList shellSplitArgs(const QString &text, bool &ok) {
  QStringList args;
  QString current;
  bool inSingle = false;
  bool inDouble = false;
  bool escaped = false;
  bool hasToken = false;

  for (int i = 0; i < text.size(); ++i) {
    const QChar c = text.at(i);

    if (escaped) {
      current.append(c);
      escaped = false;
      hasToken = true;
      continue;
    }

    if (inSingle) {
      if (c == QLatin1Char('\'')) {
        inSingle = false;
      } else {
        current.append(c);
      }
      hasToken = true;
      continue;
    }

    if (inDouble) {
      if (c == QLatin1Char('\\') && i + 1 < text.size()) {
        const QChar next = text.at(i + 1);
        if (next == QLatin1Char('"') || next == QLatin1Char('\\')) {
          escaped = true;
          continue;
        }
      }
      if (c == QLatin1Char('"')) {
        inDouble = false;
      } else {
        current.append(c);
      }
      hasToken = true;
      continue;
    }

    if (c == QLatin1Char('\\')) {
      escaped = true;
      hasToken = true;
    } else if (c == QLatin1Char('\'')) {
      inSingle = true;
      hasToken = true;
    } else if (c == QLatin1Char('"')) {
      inDouble = true;
      hasToken = true;
    } else if (c.isSpace()) {
      if (hasToken) {
        args.append(current);
        current.clear();
        hasToken = false;
      }
    } else {
      current.append(c);
      hasToken = true;
    }
  }

  if (inSingle || inDouble) {
    ok = false;
    return {};
  }

  if (hasToken) {
    args.append(current);
  }
  ok = true;
  return args;
}

} // namespace

bool resolveAppPaths(AppPaths &outPaths, const QString &configHomeOverride,
                     const QString &cacheHomeOverride) {
  const QString configHome =
      configHomeOverride.isEmpty()
          ? QStandardPaths::writableLocation(
                QStandardPaths::GenericConfigLocation)
          : configHomeOverride;
  const QString cacheHome =
      cacheHomeOverride.isEmpty()
          ? QStandardPaths::writableLocation(
                QStandardPaths::GenericCacheLocation)
          : cacheHomeOverride;

  const QString configDir =
      QDir(configHome).filePath(QString::fromLatin1(kConfigDirName));
  const QString oldConfigDir =
      QDir(configHome).filePath(QString::fromLatin1(kLegacyDirName));

  const QString candidateConfig =
      QDir(configDir).filePath(QString::fromLatin1(kConfigFilename));
  const QString candidateDb =
      QDir(configDir).filePath(QString::fromLatin1(kDbFilename));
  const QString oldConfig =
      QDir(oldConfigDir).filePath(QString::fromLatin1(kConfigFilename));
  const QString oldDb =
      QDir(oldConfigDir).filePath(QString::fromLatin1(kDbFilename));

  const bool haveNew =
      QFileInfo::exists(candidateDb) || QFileInfo::exists(candidateConfig);
  const bool haveOld = QFileInfo::exists(oldDb) || QFileInfo::exists(oldConfig);

  QString useConfigDir = configDir;
  if (!haveNew && haveOld) {
    useConfigDir = oldConfigDir;
  } else {
    if (!QDir().mkpath(configDir)) {
      return false;
    }
  }

  outPaths.configPath =
      QDir(useConfigDir).filePath(QString::fromLatin1(kConfigFilename));
  outPaths.dbPath =
      QDir(useConfigDir).filePath(QString::fromLatin1(kDbFilename));

  const QString cacheDir =
      QDir(cacheHome).filePath(QString::fromLatin1(kCacheDirName));
  const QString oldCacheDir =
      QDir(cacheHome).filePath(QString::fromLatin1(kLegacyDirName));

  QString useCacheDir = cacheDir;
  if (!QFileInfo(cacheDir).isDir() && QFileInfo(oldCacheDir).isDir()) {
    useCacheDir = oldCacheDir;
  } else {
    if (!QDir().mkpath(cacheDir)) {
      return false;
    }
  }

  outPaths.cachePath = useCacheDir;
  if (!QDir().mkpath(outPaths.cachePath)) {
    return false;
  }

  outPaths.posterCachePath =
      QDir(outPaths.cachePath).filePath(QStringLiteral("posters"));
  if (!QDir().mkpath(outPaths.posterCachePath)) {
    return false;
  }

  return true;
}

QString normalizeTitle(const QString &raw) {
  if (raw.isEmpty()) {
    return {};
  }

  QString result = raw;

  /* Strip embedded Plex/Jellyfin/Radarr ID tags and bracketed release junk
   * like {imdb-tt0133093}, [YTS.MX], [1080p], etc. */
  static const QRegularExpression reCurly(QStringLiteral("\\{[^\\}]*\\}"));
  static const QRegularExpression reSquare(QStringLiteral("\\[[^\\]]*\\]"));
  result.remove(reCurly);
  result.remove(reSquare);

  /* Strip parenthesized edition/tech tags like (Extended Cut), (Remastered), (1080p) */
  static const QRegularExpression reParenEdition(
      QStringLiteral("\\(\\s*(?:extended(?:\\s+(?:cut|edition))?|unrated|"
                     "director'?s\\s+cut|theatrical(?:\\s+(?:cut|edition))?|"
                     "remastered|criterion|imax|special\\s+edition|final\\s+cut|"
                     "1080p|720p|2160p|4k|uhd|hdr10?|bluray|web-?dl|webrip|"
                     "dubbed|subbed|dual\\s+audio)\\s*\\)"),
      QRegularExpression::CaseInsensitiveOption);
  result.remove(reParenEdition);

  /* Replace dots and underscores with spaces */
  for (QChar &c : result) {
    if (c == QLatin1Char('.') || c == QLatin1Char('_')) {
      c = QLatin1Char(' ');
    }
  }

  /* Truncate at the earliest unambiguous technical release tag using strict
   * word boundaries (so "Climax" is never truncated by "imax", nor "Isaac" by "aac"). */
  static const QRegularExpression reHardTags = []() {
    QStringList alts;
    for (const char *tag : kHardStripTags) {
      alts.append(QRegularExpression::escape(QLatin1String(tag)));
    }
    return QRegularExpression(
        QStringLiteral("(?<![\\p{L}\\p{N}])(?:") + alts.join(QLatin1Char('|')) +
            QStringLiteral(")(?![\\p{L}\\p{N}])"),
        QRegularExpression::CaseInsensitiveOption);
  }();

  const auto hardMatch = reHardTags.match(result);
  if (hardMatch.hasMatch() && hardMatch.capturedStart(0) > 0) {
    result.truncate(hardMatch.capturedStart(0));
  }

  /* Strip trailing edition tags (e.g. "Aliens Extended", "Blade Runner Directors Cut") */
  static const QRegularExpression reTrailingEdition = []() {
    QStringList alts;
    for (const char *tag : kTrailingEditionTags) {
      alts.append(QRegularExpression::escape(QLatin1String(tag)));
    }
    return QRegularExpression(
        QStringLiteral("(?:\\s+-\\s*|\\s+)(?:") + alts.join(QLatin1Char('|')) +
            QStringLiteral(")\\s*$"),
        QRegularExpression::CaseInsensitiveOption);
  }();
  while (true) {
    const auto m = reTrailingEdition.match(result);
    if (!m.hasMatch() || m.capturedStart(0) <= 0) {
      break;
    }
    result.truncate(m.capturedStart(0));
  }

  /* Strip trailing disc/CD markers like "- CD1" or "Disc 2" */
  static const QRegularExpression reDiscMarker(
      QStringLiteral("(?:\\s*-\\s*|\\s+)(?:cd|disc|disk)\\s*\\d+\\s*$"),
      QRegularExpression::CaseInsensitiveOption);
  const auto discMatch = reDiscMarker.match(result);
  if (discMatch.hasMatch() && discMatch.capturedStart(0) > 0) {
    result.truncate(discMatch.capturedStart(0));
  }

  static const QRegularExpression reMultiWs(QStringLiteral("\\s{2,}"));
  result.replace(reMultiWs, QStringLiteral(" "));
  result = result.trimmed();

  while (!result.isEmpty() &&
         (result.endsWith(QLatin1Char('-')) || result.endsWith(QLatin1Char(' ')) ||
          result.endsWith(QLatin1Char('(')) || result.endsWith(QLatin1Char('[')))) {
    result.chop(1);
  }
  result = result.trimmed();

  /* Capitalize first letter of each word (preserving existing interior capitals like McDonald) */
  bool capNext = true;
  for (QChar &c : result) {
    if (capNext && c >= QLatin1Char('a') && c <= QLatin1Char('z')) {
      c = QChar(c.unicode() - 'a' + 'A');
    }
    capNext = (c == QLatin1Char(' '));
  }

  return result;
}

QString normalizeForCompare(const QString &text) {
  if (text.isEmpty()) {
    return {};
  }

  /* Unicode NFKD decomposition + strip combining accents (e.g. Amélie -> Amelie) */
  const QString decomposed = text.normalized(QString::NormalizationForm_KD);
  QString ascii;
  ascii.reserve(decomposed.size());
  for (const QChar &c : decomposed) {
    const auto cat = c.category();
    if (cat == QChar::Mark_NonSpacing || cat == QChar::Mark_SpacingCombining ||
        cat == QChar::Mark_Enclosing) {
      continue;
    }
    ascii.append(c.toLower());
  }

  /* Normalize '&' -> 'and', drop apostrophes so "Schindler's" == "Schindlers" */
  ascii.replace(QLatin1Char('&'), QStringLiteral(" and "));
  ascii.remove(QLatin1Char('\''));
  ascii.remove(QChar(0x2019)); /* curly apostrophe */

  QString out;
  out.reserve(ascii.size());
  bool lastSpace = true;
  for (const QChar &c : ascii) {
    if (c.isLetterOrNumber()) {
      out.append(c);
      lastSpace = false;
    } else if (!lastSpace) {
      out.append(QLatin1Char(' '));
      lastSpace = true;
    }
  }
  return out.trimmed();
}

namespace {

int levenshteinDistance(const QString &a, const QString &b) {
  const int n = static_cast<int>(a.size());
  const int m = static_cast<int>(b.size());
  if (n == 0)
    return m;
  if (m == 0)
    return n;

  std::vector<int> prev(m + 1), curr(m + 1);
  for (int j = 0; j <= m; ++j)
    prev[j] = j;

  for (int i = 1; i <= n; ++i) {
    curr[0] = i;
    for (int j = 1; j <= m; ++j) {
      const int cost = (a.at(i - 1) == b.at(j - 1)) ? 0 : 1;
      curr[j] = std::min({prev[j] + 1, curr[j - 1] + 1, prev[j - 1] + cost});
    }
    std::swap(prev, curr);
  }
  return prev[m];
}

QString stripLeadingArticle(const QString &s) {
  if (s.startsWith(QStringLiteral("the ")) && s.size() > 4) {
    return s.mid(4);
  }
  if (s.startsWith(QStringLiteral("a ")) && s.size() > 2) {
    return s.mid(2);
  }
  if (s.startsWith(QStringLiteral("an ")) && s.size() > 3) {
    return s.mid(3);
  }
  return s;
}

double rawStringSimilarity(const QString &na, const QString &nb) {
  if (na.isEmpty() || nb.isEmpty()) {
    return 0.0;
  }
  if (na == nb) {
    return 1.0;
  }

  const int maxLen = std::max(static_cast<int>(na.size()),
                              static_cast<int>(nb.size()));
  const double editSim =
      1.0 - static_cast<double>(levenshteinDistance(na, nb)) / maxLen;

  const QStringList toksA = na.split(QLatin1Char(' '), Qt::SkipEmptyParts);
  const QStringList toksB = nb.split(QLatin1Char(' '), Qt::SkipEmptyParts);
  const QSet<QString> setA(toksA.cbegin(), toksA.cend());
  const QSet<QString> setB(toksB.cbegin(), toksB.cend());
  int intersection = 0;
  for (const QString &tok : setA) {
    if (setB.contains(tok)) {
      ++intersection;
    }
  }
  const int uni = static_cast<int>(setA.size() + setB.size()) - intersection;
  const double jaccard = (uni > 0) ? (static_cast<double>(intersection) / uni) : 0.0;

  return 0.65 * editSim + 0.35 * jaccard;
}

} // namespace

double titleSimilarity(const QString &a, const QString &b) {
  const QString na = normalizeForCompare(a);
  const QString nb = normalizeForCompare(b);
  if (na.isEmpty() || nb.isEmpty()) {
    return 0.0;
  }
  double best = rawStringSimilarity(na, nb);

  const QString sa = stripLeadingArticle(na);
  const QString sb = stripLeadingArticle(nb);
  if (sa != na || sb != nb) {
    /* Tiny discount (0.98) so exact article matches still win ties */
    best = std::max(best, rawStringSimilarity(sa, sb) * 0.98);
  }
  return best;
}

QString normalizeTmdbLanguage(const QString &language) {
  QString normalized = language.trimmed();
  normalized.replace(QLatin1Char('_'), QLatin1Char('-'));
  if (normalized.isEmpty()) {
    return QString::fromLatin1(kTmdbDefaultLanguage);
  }
  return normalized;
}

QString formatRuntime(int minutes) {
  if (minutes <= 0) {
    return QStringLiteral("Unknown");
  }
  const int hours = minutes / 60;
  const int mins = minutes % 60;
  if (hours > 0) {
    return QStringLiteral("%1h %2m").arg(hours).arg(mins);
  }
  return QStringLiteral("%1m").arg(mins);
}

namespace {

bool parseDecadeValue(const QString &raw, int &outFrom, int &outTo) {
  QString s = raw.trimmed().toLower();
  if (s.endsWith(QLatin1Char('s'))) {
    s.chop(1);
  }
  bool ok = false;
  int val = s.toInt(&ok);
  if (!ok) {
    return false;
  }
  if (s.size() == 2 && val >= 0 && val <= 99) {
    const int base = (val <= 29) ? (2000 + (val / 10) * 10) : (1900 + (val / 10) * 10);
    outFrom = base;
    outTo = base + 9;
    return true;
  }
  if (s.size() == 4 && val >= 1880 && val <= 2099) {
    const int base = (val / 10) * 10;
    outFrom = base;
    outTo = base + 9;
    return true;
  }
  return false;
}

bool parseYearSpec(const QString &raw, int &outFrom, int &outTo) {
  outFrom = 0;
  outTo = 0;
  const QString s = raw.trimmed().toLower();
  if (s.isEmpty()) {
    return false;
  }

  /* Decade shorthand inside year:, e.g. year:90s or year:1990s */
  if (s.endsWith(QLatin1Char('s'))) {
    return parseDecadeValue(s, outFrom, outTo);
  }

  /* Comparisons: >=2010, >2010, <=1989, <1980 */
  static const QRegularExpression reCmp(QStringLiteral("^(>=|<=|>|<)(\\d{4})$"));
  const auto cmpMatch = reCmp.match(s);
  if (cmpMatch.hasMatch()) {
    const QString op = cmpMatch.captured(1);
    const int y = cmpMatch.captured(2).toInt();
    if (op == QLatin1String(">=")) {
      outFrom = y;
    } else if (op == QLatin1String(">")) {
      outFrom = y + 1;
    } else if (op == QLatin1String("<=")) {
      outTo = y;
    } else if (op == QLatin1String("<")) {
      outTo = y - 1;
    }
    return true;
  }

  /* Ranges: 1990-1999, 1990..1999, 1990-, -1999, ..1999 */
  static const QRegularExpression reRange(
      QStringLiteral("^(\\d{4})?(?:-|\\.\\.)(\\d{4})?$"));
  const auto rangeMatch = reRange.match(s);
  if (rangeMatch.hasMatch() &&
      (!rangeMatch.captured(1).isEmpty() || !rangeMatch.captured(2).isEmpty())) {
    if (!rangeMatch.captured(1).isEmpty()) {
      outFrom = rangeMatch.captured(1).toInt();
    }
    if (!rangeMatch.captured(2).isEmpty()) {
      outTo = rangeMatch.captured(2).toInt();
    }
    if (outFrom > 0 && outTo > 0 && outFrom > outTo) {
      std::swap(outFrom, outTo);
    }
    return true;
  }

  /* Exact year: 1999 */
  static const QRegularExpression reExact(QStringLiteral("^(\\d{4})$"));
  const auto exactMatch = reExact.match(s);
  if (exactMatch.hasMatch()) {
    const int y = exactMatch.captured(1).toInt();
    outFrom = y;
    outTo = y;
    return true;
  }

  return false;
}

bool parseRatingSpec(const QString &raw, bool negated, FilterState &filter) {
  const QString s = raw.trimmed();
  if (s.isEmpty()) {
    return false;
  }

  /* Range: 7-8.5 or 7..8.5 */
  static const QRegularExpression reRange(
      QStringLiteral("^(\\d+(?:\\.\\d+)?)(?:-|\\.\\.)(\\d+(?:\\.\\d+)?)$"));
  const auto rm = reRange.match(s);
  if (rm.hasMatch()) {
    double lo = rm.captured(1).toDouble();
    double hi = rm.captured(2).toDouble();
    if (lo > hi) {
      std::swap(lo, hi);
    }
    if (!negated) {
      filter.ratingMin = lo;
      filter.ratingMinExclusive = false;
      filter.ratingMax = hi;
      filter.ratingMaxExclusive = false;
    }
    return true;
  }

  /* Comparison: >=8, >7.5, <=5, <6 */
  static const QRegularExpression reCmp(
      QStringLiteral("^(>=|<=|>|<)(\\d+(?:\\.\\d+)?)$"));
  const auto cm = reCmp.match(s);
  if (cm.hasMatch()) {
    const QString op = cm.captured(1);
    const double v = cm.captured(2).toDouble();
    if (!negated) {
      if (op == QLatin1String(">=")) {
        filter.ratingMin = v;
        filter.ratingMinExclusive = false;
      } else if (op == QLatin1String(">")) {
        filter.ratingMin = v;
        filter.ratingMinExclusive = true;
      } else if (op == QLatin1String("<=")) {
        filter.ratingMax = v;
        filter.ratingMaxExclusive = false;
      } else if (op == QLatin1String("<")) {
        filter.ratingMax = v;
        filter.ratingMaxExclusive = true;
      }
    } else {
      if (op == QLatin1String(">=")) {
        filter.ratingMax = v;
        filter.ratingMaxExclusive = true;
      } else if (op == QLatin1String(">")) {
        filter.ratingMax = v;
        filter.ratingMaxExclusive = false;
      } else if (op == QLatin1String("<=")) {
        filter.ratingMin = v;
        filter.ratingMinExclusive = true;
      } else if (op == QLatin1String("<")) {
        filter.ratingMin = v;
        filter.ratingMinExclusive = false;
      }
    }
    return true;
  }

  /* Bare value or trailing '+': rating:8 or rating:7.5+ -> >= val */
  static const QRegularExpression reBare(QStringLiteral("^(\\d+(?:\\.\\d+)?)\\+?$"));
  const auto bm = reBare.match(s);
  if (bm.hasMatch()) {
    const double v = bm.captured(1).toDouble();
    if (!negated) {
      filter.ratingMin = v;
      filter.ratingMinExclusive = false;
    } else {
      filter.ratingMax = v;
      filter.ratingMaxExclusive = true;
    }
    return true;
  }
  return false;
}

int parseDurationMinutes(const QString &raw) {
  const QString s = raw.trimmed().toLower();
  if (s.isEmpty()) {
    return -1;
  }

  /* e.g. 1h30m, 1h30, 2h, 1.5h */
  static const QRegularExpression reHm(
      QStringLiteral("^(\\d+(?:\\.\\d+)?)h(?:(\\d+)m?)?$"));
  const auto hm = reHm.match(s);
  if (hm.hasMatch()) {
    const double hours = hm.captured(1).toDouble();
    const int extraMins =
        hm.captured(2).isEmpty() ? 0 : hm.captured(2).toInt();
    return static_cast<int>(hours * 60.0 + 0.5) + extraMins;
  }

  /* e.g. 90, 90m, 90min */
  static const QRegularExpression reMin(QStringLiteral("^(\\d+)(?:m|min)?$"));
  const auto mm = reMin.match(s);
  if (mm.hasMatch()) {
    return mm.captured(1).toInt();
  }
  return -1;
}

bool parseRuntimeSpec(const QString &raw, bool negated, FilterState &filter) {
  const QString s = raw.trimmed().toLower();
  if (s.isEmpty()) {
    return false;
  }

  /* Range: 90-120, 1h-2h, 90..120 */
  static const QRegularExpression reRange(
      QStringLiteral("^([^-\\.]+)(?:-|\\.\\.)([^-\\.]+)$"));
  const auto rm = reRange.match(s);
  if (rm.hasMatch()) {
    int lo = parseDurationMinutes(rm.captured(1));
    int hi = parseDurationMinutes(rm.captured(2));
    if (lo >= 0 && hi >= 0) {
      if (lo > hi) {
        std::swap(lo, hi);
      }
      if (!negated) {
        filter.runtimeMin = lo;
        filter.runtimeMinExclusive = false;
        filter.runtimeMax = hi;
        filter.runtimeMaxExclusive = false;
      }
      return true;
    }
  }

  /* Comparison: <90, <=1h45m, >=2h, >150 */
  static const QRegularExpression reCmp(QStringLiteral("^(>=|<=|>|<)(.+)$"));
  const auto cm = reCmp.match(s);
  if (cm.hasMatch()) {
    const int mins = parseDurationMinutes(cm.captured(2));
    if (mins < 0) {
      return false;
    }
    const QString op = cm.captured(1);
    if (!negated) {
      if (op == QLatin1String(">=")) {
        filter.runtimeMin = mins;
        filter.runtimeMinExclusive = false;
      } else if (op == QLatin1String(">")) {
        filter.runtimeMin = mins;
        filter.runtimeMinExclusive = true;
      } else if (op == QLatin1String("<=")) {
        filter.runtimeMax = mins;
        filter.runtimeMaxExclusive = false;
      } else if (op == QLatin1String("<")) {
        filter.runtimeMax = mins;
        filter.runtimeMaxExclusive = true;
      }
    } else {
      if (op == QLatin1String(">=")) {
        filter.runtimeMax = mins;
        filter.runtimeMaxExclusive = true;
      } else if (op == QLatin1String(">")) {
        filter.runtimeMax = mins;
        filter.runtimeMaxExclusive = false;
      } else if (op == QLatin1String("<=")) {
        filter.runtimeMin = mins;
        filter.runtimeMinExclusive = true;
      } else if (op == QLatin1String("<")) {
        filter.runtimeMin = mins;
        filter.runtimeMinExclusive = false;
      }
    }
    return true;
  }

  /* Trailing '+' means >= duration (e.g. runtime:2h+) */
  if (s.endsWith(QLatin1Char('+'))) {
    const int mins = parseDurationMinutes(s.left(s.size() - 1));
    if (mins >= 0) {
      if (!negated) {
        filter.runtimeMin = mins;
        filter.runtimeMinExclusive = false;
      } else {
        filter.runtimeMax = mins;
        filter.runtimeMaxExclusive = true;
      }
      return true;
    }
  }

  /* Bare value: exact duration (e.g. runtime:90) */
  const int mins = parseDurationMinutes(s);
  if (mins >= 0 && !negated) {
    filter.runtimeMin = mins;
    filter.runtimeMinExclusive = false;
    filter.runtimeMax = mins;
    filter.runtimeMaxExclusive = false;
    return true;
  }
  return false;
}

QString normalizeGenreSearchAlias(const QString &raw) {
  const QString lower = raw.trimmed().toLower();
  if (lower == QLatin1String("sci-fi") || lower == QLatin1String("scifi") ||
      lower == QLatin1String("sf")) {
    return QStringLiteral("Science Fiction");
  }
  if (lower == QLatin1String("doc") || lower == QLatin1String("docs")) {
    return QStringLiteral("Documentary");
  }
  return raw.trimmed();
}

bool applyMediaTypeValue(const QString &raw, bool negated,
                         FilterState &filter) {
  const QString v = raw.trimmed().toLower();
  if (v == QLatin1String("movie") || v == QLatin1String("movies") ||
      v == QLatin1String("film") || v == QLatin1String("films")) {
    filter.mediaTypeFilter =
        negated ? static_cast<int>(MediaType::TvSeason)
                : static_cast<int>(MediaType::Film);
    return true;
  }
  if (v == QLatin1String("tv") || v == QLatin1String("series") ||
      v == QLatin1String("show") || v == QLatin1String("shows") ||
      v == QLatin1String("season") || v == QLatin1String("seasons")) {
    filter.mediaTypeFilter =
        negated ? static_cast<int>(MediaType::Film)
                : static_cast<int>(MediaType::TvSeason);
    return true;
  }
  return false;
}

bool applyStatusValue(const QString &raw, bool negated, FilterState &filter) {
  const QString v = raw.trimmed().toLower();
  if (v == QLatin1String("unmatched") || v == QLatin1String("matched") ||
      v == QLatin1String("auto") || v == QLatin1String("manual") ||
      v == QLatin1String("ignored")) {
    filter.statusFilter = v;
    filter.negateStatusFilter = negated;
    return true;
  }
  return false;
}

bool isKnownSearchKey(const QString &key) {
  static const QSet<QString> kKeys = {
      QStringLiteral("actor"),    QStringLiteral("cast"),
      QStringLiteral("director"), QStringLiteral("dir"),
      QStringLiteral("plot"),     QStringLiteral("overview"),
      QStringLiteral("title"),    QStringLiteral("genre"),
      QStringLiteral("year"),     QStringLiteral("y"),
      QStringLiteral("decade"),   QStringLiteral("rating"),
      QStringLiteral("rate"),     QStringLiteral("runtime"),
      QStringLiteral("length"),   QStringLiteral("type"),
      QStringLiteral("media"),    QStringLiteral("status"),
      QStringLiteral("is"),       QStringLiteral("path"),
      QStringLiteral("file"),     QStringLiteral("imdb"),
      QStringLiteral("tmdb"),
  };
  return kKeys.contains(key);
}

} // namespace

void parseSearchQuery(const QString &text, FilterState &filter) {
  filter.searchText.clear();
  filter.excludeTitles.clear();
  filter.actors.clear();
  filter.excludeActors.clear();
  filter.directors.clear();
  filter.excludeDirectors.clear();
  filter.plotText.clear();
  filter.excludePlots.clear();
  filter.includeGenres.clear();
  filter.excludeGenres.clear();
  filter.excludeYearFrom = 0;
  filter.excludeYearTo = 0;
  filter.ratingMin = -1.0;
  filter.ratingMinExclusive = false;
  filter.ratingMax = -1.0;
  filter.ratingMaxExclusive = false;
  filter.runtimeMin = -1;
  filter.runtimeMinExclusive = false;
  filter.runtimeMax = -1;
  filter.runtimeMaxExclusive = false;
  filter.mediaTypeFilter = -1;
  filter.statusFilter.clear();
  filter.negateStatusFilter = false;
  filter.includePaths.clear();
  filter.excludePaths.clear();
  filter.imdbIdFilter.clear();
  filter.tmdbIdFilter = 0;

  if (text.isEmpty()) {
    return;
  }

  bool ok = false;
  const QStringList argv = shellSplitArgs(text, ok);
  if (!ok || argv.isEmpty()) {
    filter.searchText = text;
    return;
  }

  QStringList titleParts;
  QStringList plotParts;

  for (int i = 0; i < argv.size(); ++i) {
    const QString &rawTok = argv.at(i);
    if (rawTok.isEmpty()) {
      continue;
    }

    bool negated = false;
    QString tok = rawTok;
    if (tok.startsWith(QLatin1Char('-')) && tok.size() > 1) {
      negated = true;
      tok = tok.mid(1);
    }

    const qsizetype colon = tok.indexOf(QLatin1Char(':'));
    QString key;
    QString value;
    if (colon > 0) {
      const QString candidateKey = tok.left(colon).toLower();
      if (isKnownSearchKey(candidateKey)) {
        key = candidateKey;
        value = tok.mid(colon + 1);
        if (value.isEmpty() && (i + 1) < argv.size()) {
          value = argv.at(++i);
        }
      }
    }

    if (!key.isEmpty() && !value.isEmpty()) {
      if (key == QLatin1String("actor") || key == QLatin1String("cast")) {
        (negated ? filter.excludeActors : filter.actors).append(value);
        continue;
      }
      if (key == QLatin1String("director") || key == QLatin1String("dir")) {
        (negated ? filter.excludeDirectors : filter.directors).append(value);
        continue;
      }
      if (key == QLatin1String("plot") || key == QLatin1String("overview")) {
        if (negated) {
          filter.excludePlots.append(value);
        } else {
          plotParts.append(value);
        }
        continue;
      }
      if (key == QLatin1String("title")) {
        if (negated) {
          filter.excludeTitles.append(value);
        } else {
          titleParts.append(value);
        }
        continue;
      }
      if (key == QLatin1String("genre")) {
        const QString g = normalizeGenreSearchAlias(value);
        (negated ? filter.excludeGenres : filter.includeGenres).append(g);
        continue;
      }
      if (key == QLatin1String("year") || key == QLatin1String("y") ||
          key == QLatin1String("decade")) {
        int yFrom = 0;
        int yTo = 0;
        const bool parsed = (key == QLatin1String("decade"))
                                ? parseDecadeValue(value, yFrom, yTo)
                                : parseYearSpec(value, yFrom, yTo);
        if (parsed) {
          if (negated) {
            filter.excludeYearFrom = yFrom;
            filter.excludeYearTo = yTo;
          } else {
            if (yFrom > 0) {
              filter.yearFrom =
                  (filter.yearFrom > 0) ? std::max(filter.yearFrom, yFrom) : yFrom;
            }
            if (yTo > 0) {
              filter.yearTo =
                  (filter.yearTo > 0) ? std::min(filter.yearTo, yTo) : yTo;
            }
          }
          continue;
        }
      }
      if (key == QLatin1String("rating") || key == QLatin1String("rate")) {
        if (parseRatingSpec(value, negated, filter)) {
          continue;
        }
      }
      if (key == QLatin1String("runtime") || key == QLatin1String("length")) {
        if (parseRuntimeSpec(value, negated, filter)) {
          continue;
        }
      }
      if (key == QLatin1String("type") || key == QLatin1String("media")) {
        if (applyMediaTypeValue(value, negated, filter)) {
          continue;
        }
      }
      if (key == QLatin1String("status")) {
        if (applyStatusValue(value, negated, filter)) {
          continue;
        }
      }
      if (key == QLatin1String("is")) {
        if (applyStatusValue(value, negated, filter) ||
            applyMediaTypeValue(value, negated, filter)) {
          continue;
        }
      }
      if (key == QLatin1String("path") || key == QLatin1String("file")) {
        (negated ? filter.excludePaths : filter.includePaths).append(value);
        continue;
      }
      if (key == QLatin1String("imdb")) {
        static const QRegularExpression reImdb(
            QStringLiteral("(tt\\d{6,10})"),
            QRegularExpression::CaseInsensitiveOption);
        const auto m = reImdb.match(value);
        if (m.hasMatch()) {
          filter.imdbIdFilter = m.captured(1).toLower();
          continue;
        }
      }
      if (key == QLatin1String("tmdb")) {
        bool numOk = false;
        const int id = value.toInt(&numOk);
        if (numOk && id > 0) {
          filter.tmdbIdFilter = id;
          continue;
        }
      }
    }

    titleParts.append(rawTok);
  }

  if (!titleParts.isEmpty()) {
    filter.searchText = titleParts.join(QLatin1Char(' '));
  }
  if (!plotParts.isEmpty()) {
    filter.plotText = plotParts.join(QLatin1Char(' '));
  }
}

QString cleanTmdbQuery(const QString &query) {
  if (query.isEmpty()) {
    return {};
  }

  QString input = query;
  if (input.contains(QLatin1Char('/'))) {
    input = QFileInfo(input).fileName();
  }

  if (isVideoFile(input)) {
    const qsizetype dot = input.lastIndexOf(QLatin1Char('.'));
    if (dot > 0) {
      input.truncate(dot);
    }
  }

  QString normalized = normalizeTitle(input);
  if (normalized.isEmpty()) {
    return {};
  }

  /* Strip season/episode ranges & markers: S01-S12, S01E01-E10, S01E01, S01,
   * "Season 1-12", "Season 5", "Complete Series", etc. */
  static const QRegularExpression reSeasonRange(
      QStringLiteral("\\bS\\s*\\d{1,2}\\s*(?:-|to)\\s*S?\\s*\\d{1,2}\\b"),
      QRegularExpression::CaseInsensitiveOption);
  static const QRegularExpression reSxxEyy(
      QStringLiteral("\\bS\\s*\\d{1,2}\\s*E\\s*\\d{1,2}(?:\\s*-\\s*E?\\d{1,2})?\\b"),
      QRegularExpression::CaseInsensitiveOption);
  static const QRegularExpression reSxx(
      QStringLiteral("\\bS\\s*\\d{1,2}\\b"),
      QRegularExpression::CaseInsensitiveOption);
  static const QRegularExpression reSeasonWord(
      QStringLiteral("\\b(?:Seasons?|Series)\\s*\\d+(?:\\s*(?:-|to)\\s*\\d+)?\\b"),
      QRegularExpression::CaseInsensitiveOption);
  static const QRegularExpression reComplete(
      QStringLiteral("\\bComplete(?:\\s+(?:Series|Collection|Box\\s*Set))?\\b"),
      QRegularExpression::CaseInsensitiveOption);
  /* Strip TV year ranges like "1988-2020" or "(1988-2020)" */
  static const QRegularExpression reYearRange(
      QStringLiteral("[\\(\\[]?\\b(?:18[89]\\d|19\\d\\d|20\\d\\d)\\s*-\\s*(?:(?:18[89]\\d|19\\d\\d|20\\d\\d)|present|ongoing)?\\b[\\)\\]]?"),
      QRegularExpression::CaseInsensitiveOption);
  static const QRegularExpression reTrailingDash(
      QStringLiteral("(?:\\s*-\\s*)+$"));
  static const QRegularExpression reStrayDash(
      QStringLiteral("\\s+-\\s+"));
  static const QRegularExpression reWs(QStringLiteral("\\s{2,}"));

  normalized.remove(reSeasonRange);
  normalized.remove(reSxxEyy);
  normalized.remove(reSxx);
  normalized.remove(reSeasonWord);
  normalized.remove(reComplete);
  normalized.remove(reYearRange);
  normalized.replace(reStrayDash, QStringLiteral(" "));
  normalized.replace(reWs, QStringLiteral(" "));
  normalized = normalized.trimmed();
  normalized.remove(reTrailingDash);
  return normalized.trimmed();
}

bool isVideoFile(const QString &filename) {
  const qsizetype dot = filename.lastIndexOf(QLatin1Char('.'));
  if (dot < 0) {
    return false;
  }
  const QString ext = filename.mid(dot);
  for (const char *candidate : kVideoExtensions) {
    if (ext.compare(QLatin1String(candidate), Qt::CaseInsensitive) == 0) {
      return true;
    }
  }
  return false;
}

QString thumbPathForPoster(const QString &posterPath) {
  if (posterPath.isEmpty()) {
    return {};
  }
  const qsizetype dot = posterPath.lastIndexOf(QLatin1Char('.'));
  if (dot < 0) {
    return {};
  }
  return posterPath.left(dot) + QStringLiteral("_thumb") + posterPath.mid(dot);
}

bool isThumbFresh(const QString &originalPath, const QString &thumbPath) {
  if (originalPath.isEmpty() || thumbPath.isEmpty()) {
    return false;
  }
  const QFileInfo origInfo(originalPath);
  const QFileInfo thumbInfo(thumbPath);
  if (!origInfo.exists() || !thumbInfo.exists()) {
    return false;
  }
  return thumbInfo.lastModified() >= origInfo.lastModified();
}

QImage loadImageScaled(const QString &path, int maxWidth, int maxHeight) {
  if (path.isEmpty() || !QFileInfo::exists(path)) {
    return {};
  }

  QImageReader reader(path);
  reader.setAutoTransform(true);

  if (maxWidth > 0 && maxHeight > 0) {
    const QSize origSize = reader.size();
    if (origSize.isValid() && !origSize.isEmpty()) {
      QSize target = origSize.scaled(maxWidth, maxHeight, Qt::KeepAspectRatio);
      if (target.width() < origSize.width() ||
          target.height() < origSize.height()) {
        reader.setScaledSize(target);
      }
    }
  }

  QImage img = reader.read();
  if (img.isNull()) {
    return {};
  }

  if (maxWidth > 0 && maxHeight > 0 &&
      (img.width() > maxWidth || img.height() > maxHeight)) {
    img = img.scaled(maxWidth, maxHeight, Qt::KeepAspectRatio,
                     Qt::SmoothTransformation);
  }
  return img;
}

bool generateThumbnailAtomic(const QString &originalPath,
                             const QString &thumbPath, int maxWidth,
                             int maxHeight) {
  if (originalPath.isEmpty() || thumbPath.isEmpty()) {
    return false;
  }

  QImage img = loadImageScaled(originalPath, maxWidth, maxHeight);
  if (img.isNull()) {
    return false;
  }

  QSaveFile saveFile(thumbPath);
  if (!saveFile.open(QIODevice::WriteOnly)) {
    return false;
  }
  if (!img.save(&saveFile, "JPEG", 85)) {
    saveFile.cancelWriting();
    return false;
  }
  return saveFile.commit();
}

} // namespace reelvault::utils

#pragma once

#include <QCache>
#include <QImage>
#include <QObject>
#include <QPixmap>
#include <QSet>
#include <QString>
#include <QThreadPool>
#include <cstdint>

namespace reelvault {

/* Asynchronous, memory-bounded poster thumbnail loader. */
class PosterLoader : public QObject {
  Q_OBJECT

public:
  explicit PosterLoader(QObject *parent = nullptr);
  ~PosterLoader() override;

  /* Returns cached pixmap if available, otherwise schedules async load and
   * returns null pixmap. Emits posterReady(filmId, posterPath) when finished. */
  QPixmap requestPoster(int64_t filmId, const QString &posterPath, qreal dpr);

  /* Remove cached entries for a given poster path (e.g. after manual rematch). */
  void invalidatePoster(const QString &posterPath);

  /* Clear all cached thumbnails. */
  void clear();

  /* Internal delivery hook invoked on the GUI thread from worker tasks. */
  void handlePosterDecoded(int generation, int64_t filmId,
                           const QString &posterPath, const QString &key,
                           qreal dpr, const QImage &image);

signals:
  void posterReady(int64_t filmId, const QString &posterPath);

private:
  QString cacheKey(const QString &posterPath, qreal dpr) const;

  QThreadPool m_pool;
  QCache<QString, QPixmap> m_cache;
  QSet<QString> m_inFlight;
  int m_generation = 0;
};

} // namespace reelvault

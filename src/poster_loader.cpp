#include "poster_loader.h"
#include "models.h"
#include "utils.h"

#include <QFileInfo>
#include <QImage>
#include <QMetaObject>
#include <QPointer>
#include <QRunnable>
#include <cmath>

namespace reelvault {

namespace {

class PosterLoadTask : public QRunnable {
public:
  PosterLoadTask(QPointer<PosterLoader> loader, int generation, int64_t filmId,
                 QString posterPath, QString key, qreal dpr)
      : m_loader(std::move(loader)), m_generation(generation), m_filmId(filmId),
        m_posterPath(std::move(posterPath)), m_key(std::move(key)), m_dpr(dpr) {
    setAutoDelete(true);
  }

  void run() override {
    if (!m_loader || !QFileInfo::exists(m_posterPath)) {
      deliver({});
      return;
    }

    const int targetW = qMax(
        kPosterThumbWidth,
        static_cast<int>(std::lround(kPosterBaseWidth * m_dpr)));
    const int targetH = qMax(
        kPosterThumbHeight,
        static_cast<int>(std::lround(kPosterBaseHeight * m_dpr)));

    QString thumbPath;
    if (!m_posterPath.endsWith(QStringLiteral("_thumb.jpg"),
                               Qt::CaseInsensitive)) {
      thumbPath = utils::thumbPathForPoster(m_posterPath);
      if (!thumbPath.isEmpty() &&
          !utils::isThumbFresh(m_posterPath, thumbPath)) {
        utils::generateThumbnailAtomic(m_posterPath, thumbPath,
                                       kPosterThumbWidth, kPosterThumbHeight);
      }
    }

    QImage img;
    /* Use 1x cached thumb when DPR is ~1.0; for HiDPI screens decode scaled
     * from the full poster so posters stay crisp. */
    if (m_dpr <= 1.25 && !thumbPath.isEmpty() && QFileInfo::exists(thumbPath)) {
      img = utils::loadImageScaled(thumbPath, targetW, targetH);
    }
    if (img.isNull()) {
      img = utils::loadImageScaled(m_posterPath, targetW, targetH);
    }

    deliver(img);
  }

private:
  void deliver(const QImage &img) {
    if (!m_loader) {
      return;
    }
    QMetaObject::invokeMethod(
        m_loader.data(),
        [loader = m_loader, gen = m_generation, filmId = m_filmId,
         path = m_posterPath, key = m_key, dpr = m_dpr, img]() {
          if (loader) {
            loader->handlePosterDecoded(gen, filmId, path, key, dpr, img);
          }
        },
        Qt::QueuedConnection);
  }

  QPointer<PosterLoader> m_loader;
  int m_generation;
  int64_t m_filmId;
  QString m_posterPath;
  QString m_key;
  qreal m_dpr;
};

} // namespace

PosterLoader::PosterLoader(QObject *parent) : QObject(parent), m_cache(600) {
  m_pool.setMaxThreadCount(4);
}

PosterLoader::~PosterLoader() {
  ++m_generation;
  m_pool.clear();
  m_pool.waitForDone(2000);
}

QString PosterLoader::cacheKey(const QString &posterPath, qreal dpr) const {
  const int dprBucket = qMax(100, static_cast<int>(std::lround(dpr * 100.0)));
  return QStringLiteral("%1@%2").arg(posterPath).arg(dprBucket);
}

QPixmap PosterLoader::requestPoster(int64_t filmId, const QString &posterPath,
                                    qreal dpr) {
  if (posterPath.isEmpty()) {
    return {};
  }

  const QString key = cacheKey(posterPath, dpr);
  if (QPixmap *cached = m_cache.object(key)) {
    return *cached;
  }

  if (!m_inFlight.contains(key)) {
    m_inFlight.insert(key);
    auto *task =
        new PosterLoadTask(this, m_generation, filmId, posterPath, key, dpr);
    m_pool.start(task);
  }

  return {};
}

void PosterLoader::handlePosterDecoded(int generation, int64_t filmId,
                                       const QString &posterPath,
                                       const QString &key, qreal dpr,
                                       const QImage &image) {
  m_inFlight.remove(key);
  if (generation != m_generation) {
    return;
  }
  if (!image.isNull()) {
    auto *pm = new QPixmap(QPixmap::fromImage(image));
    pm->setDevicePixelRatio(dpr > 0.0 ? dpr : 1.0);
    m_cache.insert(key, pm, 1);
    emit posterReady(filmId, posterPath);
  }
}

void PosterLoader::invalidatePoster(const QString &posterPath) {
  if (posterPath.isEmpty()) {
    return;
  }
  const QString prefix = posterPath + QLatin1Char('@');
  const QList<QString> keys = m_cache.keys();
  for (const QString &k : keys) {
    if (k.startsWith(prefix)) {
      m_cache.remove(k);
    }
  }
}

void PosterLoader::clear() {
  ++m_generation;
  m_pool.clear();
  m_inFlight.clear();
  m_cache.clear();
}

} // namespace reelvault

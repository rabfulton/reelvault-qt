#include "import_dialog.h"
#include "database.h"
#include "scanner.h"
#include "scraper.h"

#include <QCloseEvent>
#include <QHBoxLayout>
#include <QLabel>
#include <QMetaObject>
#include <QPointer>
#include <QProgressBar>
#include <QPushButton>
#include <QThread>
#include <QVBoxLayout>

namespace reelvault {

ImportDialog::ImportDialog(const Config &config, const AppPaths &paths,
                           const QStringList &scanPaths, QWidget *parent)
    : QDialog(parent), m_config(config), m_paths(paths),
      m_scanPaths(scanPaths) {
  setWindowTitle(QStringLiteral("Import Library"));
  resize(520, 150);
  setMinimumWidth(420);

  auto *layout = new QVBoxLayout(this);
  layout->setContentsMargins(16, 16, 16, 16);
  layout->setSpacing(10);

  m_statusLabel = new QLabel(QStringLiteral("Scanning library..."), this);
  layout->addWidget(m_statusLabel);

  m_progressBar = new QProgressBar(this);
  m_progressBar->setRange(0, 0); /* indeterminate during scan */
  layout->addWidget(m_progressBar);

  auto *btnRow = new QHBoxLayout();
  btnRow->addStretch(1);
  m_cancelBtn = new QPushButton(QStringLiteral("Cancel"), this);
  btnRow->addWidget(m_cancelBtn);
  layout->addLayout(btnRow);

  connect(m_cancelBtn, &QPushButton::clicked, this,
          &ImportDialog::onCancelClicked);

  startWork();
}

ImportDialog::~ImportDialog() {
  if (m_cancelFlag) {
    m_cancelFlag->store(true);
  }
  if (m_workerThread) {
    m_workerThread->quit();
    m_workerThread->wait(5000);
    delete m_workerThread;
    m_workerThread = nullptr;
  }
}

void ImportDialog::closeEvent(QCloseEvent *event) {
  if (!m_finished) {
    onCancelClicked();
    event->ignore();
    return;
  }
  QDialog::closeEvent(event);
}

void ImportDialog::onCancelClicked() {
  m_canceled = true;
  if (m_cancelFlag) {
    m_cancelFlag->store(true);
  }
  m_cancelBtn->setEnabled(false);
  m_statusLabel->setText(QStringLiteral("Canceling..."));
}

void ImportDialog::startWork() {
  auto cancelFlag = std::make_shared<std::atomic<bool>>(false);
  m_cancelFlag = cancelFlag;

  const QString dbPath = m_paths.dbPath;
  const QStringList paths = m_scanPaths;
  ScraperConfig scraperCfg{m_config.tmdbApiKey, m_config.tmdbLanguage,
                           m_paths.posterCachePath};

  QPointer<ImportDialog> self(this);
  m_workerThread = QThread::create([self, dbPath, paths, scraperCfg,
                                    cancelFlag]() {
    bool genresDirty = false;
    Database threadDb;
    if (threadDb.open(dbPath, false)) {
      int newFilms = 0;
      for (const QString &dirPath : paths) {
        if (cancelFlag->load()) {
          break;
        }
        if (dirPath.isEmpty()) {
          continue;
        }
        if (self) {
          QMetaObject::invokeMethod(
              self.data(),
              [self, dirPath]() {
                if (self && !self->m_canceled) {
                  self->m_statusLabel->setText(
                      QStringLiteral("Scanning: %1").arg(dirPath));
                }
              },
              Qt::QueuedConnection);
        }
        newFilms += scanner::scanDirectory(threadDb, dirPath, cancelFlag.get());
      }

      if (!cancelFlag->load()) {
        if (self) {
          QMetaObject::invokeMethod(
              self.data(),
              [self]() {
                if (self && !self->m_canceled) {
                  self->m_statusLabel->setText(
                      QStringLiteral("Checking for removed files..."));
                }
              },
              Qt::QueuedConnection);
        }
        const int pruned =
            scanner::pruneMissing(threadDb, paths, cancelFlag.get());
        if (pruned > 0) {
          genresDirty = true;
        }
      }

      if (!cancelFlag->load() && !scraperCfg.apiKey.isEmpty() &&
          (newFilms > 0 || threadDb.countUnmatchedFilms() > 0)) {
        if (self) {
          QMetaObject::invokeMethod(
              self.data(),
              [self]() {
                if (self && !self->m_canceled) {
                  self->m_statusLabel->setText(
                      QStringLiteral("Fetching metadata from TMDB..."));
                  self->m_progressBar->setRange(0, 100);
                  self->m_progressBar->setValue(0);
                }
              },
              Qt::QueuedConnection);
        }

        Scraper scraper(scraperCfg);
        scraper.scrapeUnmatched(
            threadDb,
            [self](int done, int total, const QString &title) {
              if (!self) {
                return;
              }
              QMetaObject::invokeMethod(
                  self.data(),
                  [self, done, total, title]() {
                    if (!self || self->m_canceled) {
                      return;
                    }
                    const int safeTotal = qMax(1, total);
                    self->m_progressBar->setRange(0, safeTotal);
                    self->m_progressBar->setValue(done);
                    self->m_statusLabel->setText(
                        QStringLiteral("Fetching metadata (%1/%2): %3")
                            .arg(done)
                            .arg(safeTotal)
                            .arg(title));
                  },
                  Qt::QueuedConnection);
            },
            &genresDirty, cancelFlag.get());
      }

      threadDb.close();
    }

    if (self) {
      const bool canceled = cancelFlag->load();
      QMetaObject::invokeMethod(
          self.data(),
          [self, genresDirty, canceled]() {
            if (!self) {
              return;
            }
            self->m_genresDirty = genresDirty;
            self->m_canceled = self->m_canceled || canceled;
            self->m_finished = true;
            self->accept();
          },
          Qt::QueuedConnection);
    }
  });
  m_workerThread->start();
}

} // namespace reelvault

#include "match_dialog.h"
#include "scanner.h"
#include "scraper.h"
#include "utils.h"

#include <QCheckBox>
#include <QDir>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QMetaObject>
#include <QPointer>
#include <QProgressBar>
#include <QPushButton>
#include <QThread>
#include <QVBoxLayout>

namespace reelvault {

namespace {
constexpr int kRoleTmdbId = Qt::UserRole;
constexpr int kRoleIsTv = Qt::UserRole + 1;
} // namespace

QString MatchDialog::formatOverviewTooltip(const QString &overview) {
  const QString trimmed = overview.trimmed();
  if (trimmed.isEmpty()) {
    return {};
  }
  return QStringLiteral("<p>%1</p>").arg(trimmed.toHtmlEscaped());
}

MatchDialog::MatchDialog(Database &db, const Config &config,
                         const AppPaths &paths, int64_t filmId,
                         QWidget *parent)
    : QDialog(parent), m_db(db), m_config(config), m_paths(paths),
      m_filmId(filmId) {
  resize(620, 460);
  setMinimumSize(480, 360);

  const auto filmOpt = m_db.getFilmById(m_filmId);
  if (!filmOpt.has_value()) {
    reject();
    return;
  }
  const Film &film = *filmOpt;
  m_initialMediaType = film.mediaType;

  setWindowTitle(film.mediaType == MediaType::TvSeason
                     ? QStringLiteral("Match TV Season")
                     : QStringLiteral("Match Film"));

  auto *layout = new QVBoxLayout(this);
  layout->setContentsMargins(14, 14, 14, 14);
  layout->setSpacing(10);

  /* File info */
  const QString baseName = QFileInfo(film.filePath).fileName();
  auto *fileLabel = new QLabel(
      QStringLiteral("<b>File:</b> %1").arg(baseName.toHtmlEscaped()), this);
  fileLabel->setToolTip(film.filePath);
  fileLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
  layout->addWidget(fileLabel);

  /* Search row */
  auto *searchRow = new QHBoxLayout();
  searchRow->setSpacing(8);

  m_searchEdit = new QLineEdit(this);
  m_searchEdit->setPlaceholderText(
      film.mediaType == MediaType::TvSeason
          ? QStringLiteral("Search TV title, IMDb ID (tt...), or TMDB ID/URL...")
          : QStringLiteral("Search title, IMDb ID (tt...), or TMDB ID/URL..."));
  m_searchEdit->setToolTip(QStringLiteral(
      "<p>Search by title (optionally with year, e.g. <b>Dune (2021)</b>), "
      "IMDb ID (<b>tt0133093</b>) or URL, or TMDB ID (<b>tmdb:603</b>) or URL.</p>"));
  m_searchEdit->setText(film.title);
  m_searchEdit->installEventFilter(this);
  searchRow->addWidget(m_searchEdit, 1);

  m_searchBtn = new QPushButton(QStringLiteral("Search"), this);
  m_searchBtn->setAutoDefault(false);
  m_searchBtn->setDefault(false);
  searchRow->addWidget(m_searchBtn);
  layout->addLayout(searchRow);

  /* TV series toggle */
  m_tvCheckBox = new QCheckBox(QStringLiteral("Search TV series"), this);
  m_tvCheckBox->setChecked(film.mediaType == MediaType::TvSeason);
  layout->addWidget(m_tvCheckBox);

  /* Results list */
  m_resultsList = new QListWidget(this);
  m_resultsList->setSelectionMode(QAbstractItemView::SingleSelection);
  m_resultsList->installEventFilter(this);
  layout->addWidget(m_resultsList, 1);

  /* Status + indeterminate progress */
  auto *statusRow = new QHBoxLayout();
  m_statusLabel = new QLabel(this);
  m_statusLabel->setVisible(false);
  m_progressBar = new QProgressBar(this);
  m_progressBar->setRange(0, 0);
  m_progressBar->setMaximumHeight(14);
  m_progressBar->setVisible(false);
  statusRow->addWidget(m_statusLabel);
  statusRow->addWidget(m_progressBar, 1);
  layout->addLayout(statusRow);

  /* Buttons */
  auto *btnRow = new QHBoxLayout();
  btnRow->setSpacing(8);

  m_noMatchBtn = new QPushButton(QStringLiteral("Mark as No Match"), this);
  m_noMatchBtn->setAutoDefault(false);
  m_noMatchBtn->setDefault(false);
  btnRow->addWidget(m_noMatchBtn);
  btnRow->addStretch(1);

  auto *cancelBtn = new QPushButton(QStringLiteral("Cancel"), this);
  cancelBtn->setAutoDefault(false);
  cancelBtn->setDefault(false);
  btnRow->addWidget(cancelBtn);

  /* Style as primary action without making it the dialog default button,
   * so pressing Enter in the search box searches instead of applying. */
  m_applyBtn = new QPushButton(QStringLiteral("Apply Match"), this);
  m_applyBtn->setAutoDefault(false);
  m_applyBtn->setDefault(false);
  m_applyBtn->setProperty("primary", true);
  btnRow->addWidget(m_applyBtn);

  layout->addLayout(btnRow);

  connect(m_searchBtn, &QPushButton::clicked, this,
          &MatchDialog::onSearchClicked);
  connect(m_tvCheckBox, &QCheckBox::toggled, this,
          &MatchDialog::onTvCheckboxToggled);
  connect(m_applyBtn, &QPushButton::clicked, this,
          &MatchDialog::onApplyClicked);
  connect(m_resultsList, &QListWidget::itemDoubleClicked, this,
          [this](QListWidgetItem *) { onApplyClicked(); });
  connect(m_noMatchBtn, &QPushButton::clicked, this,
          &MatchDialog::onMarkNoMatchClicked);
  connect(cancelBtn, &QPushButton::clicked, this, &QDialog::reject);
}

MatchDialog::~MatchDialog() { cancelActiveThread(); }

bool MatchDialog::eventFilter(QObject *watched, QEvent *event) {
  if (event->type() == QEvent::KeyPress) {
    auto *ke = static_cast<QKeyEvent *>(event);
    if (ke->key() == Qt::Key_Return || ke->key() == Qt::Key_Enter) {
      if (watched == m_searchEdit) {
        onSearchClicked();
        return true;
      }
      if (watched == m_resultsList) {
        onApplyClicked();
        return true;
      }
    }
  }
  return QDialog::eventFilter(watched, event);
}

void MatchDialog::keyPressEvent(QKeyEvent *event) {
  if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) {
    if (m_searchEdit && m_searchEdit->hasFocus()) {
      onSearchClicked();
      event->accept();
      return;
    }
    /* Ignore stray Return/Enter so QDialog never unexpectedly applies. */
    event->accept();
    return;
  }
  QDialog::keyPressEvent(event);
}

void MatchDialog::cancelActiveThread() {
  if (m_cancelFlag) {
    m_cancelFlag->store(true);
  }
  if (m_workerThread) {
    m_workerThread->quit();
    m_workerThread->wait(3000);
    delete m_workerThread;
    m_workerThread = nullptr;
  }
}

void MatchDialog::setBusy(bool busy, const QString &message) {
  m_searchEdit->setEnabled(!busy);
  m_searchBtn->setEnabled(!busy);
  m_tvCheckBox->setEnabled(!busy);
  m_resultsList->setEnabled(!busy);
  m_applyBtn->setEnabled(!busy);
  m_noMatchBtn->setEnabled(!busy);
  m_statusLabel->setText(message);
  m_statusLabel->setVisible(busy && !message.isEmpty());
  m_progressBar->setVisible(busy);
}

void MatchDialog::onTvCheckboxToggled(bool checked) {
  m_searchEdit->setPlaceholderText(
      checked ? QStringLiteral("Search TV title, IMDb ID (tt...), or TMDB ID/URL...")
              : QStringLiteral("Search title, IMDb ID (tt...), or TMDB ID/URL..."));
  m_results.clear();
  m_resultsList->clear();
}

void MatchDialog::onSearchClicked() {
  const QString query = m_searchEdit->text().trimmed();
  if (query.isEmpty()) {
    return;
  }

  if (m_config.tmdbApiKey.isEmpty()) {
    QMessageBox::warning(
        this, QStringLiteral("No API Key"),
        QStringLiteral(
            "No TMDB API key configured.\nPlease set your API key in Settings."));
    return;
  }

  cancelActiveThread();
  m_results.clear();
  m_resultsList->clear();
  setBusy(true, QStringLiteral("Searching TMDB..."));

  const bool searchTv = m_tvCheckBox->isChecked();
  ScraperConfig scraperCfg{m_config.tmdbApiKey, m_config.tmdbLanguage,
                           m_paths.posterCachePath};
  auto cancelFlag = std::make_shared<std::atomic<bool>>(false);
  m_cancelFlag = cancelFlag;

  QPointer<MatchDialog> self(this);
  m_workerThread = QThread::create([self, scraperCfg, query, searchTv,
                                    cancelFlag]() {
    Scraper scraper(scraperCfg);
    const QVector<TmdbSearchResult> results =
        scraper.searchManual(query, searchTv, cancelFlag.get());

    if (self && !cancelFlag->load()) {
      QMetaObject::invokeMethod(
          self.data(),
          [self, results]() {
            if (!self) {
              return;
            }
            self->setBusy(false);
            self->populateResults(results);
          },
          Qt::QueuedConnection);
    }
  });
  m_workerThread->start();
}

void MatchDialog::populateResults(const QVector<TmdbSearchResult> &results) {
  m_results = results;
  m_resultsList->clear();

  if (results.isEmpty()) {
    auto *item = new QListWidgetItem(QStringLiteral("No results found"));
    item->setFlags(Qt::NoItemFlags);
    m_resultsList->addItem(item);
    return;
  }

  for (const TmdbSearchResult &r : results) {
    QString text = r.year > 0 ? QStringLiteral("%1 (%2)").arg(r.title).arg(r.year)
                              : r.title;
    if (r.isTv) {
      text = QStringLiteral("[TV] ") + text;
    }
    if (r.voteAverage > 0.0) {
      text += QStringLiteral("   ★ %1").arg(r.voteAverage, 0, 'f', 1);
    }
    auto *item = new QListWidgetItem(text);
    item->setData(kRoleTmdbId, r.tmdbId);
    item->setData(kRoleIsTv, r.isTv);
    const QString tooltip = formatOverviewTooltip(r.overview);
    if (!tooltip.isEmpty()) {
      item->setToolTip(tooltip);
    }
    m_resultsList->addItem(item);
  }
  m_resultsList->setCurrentRow(0);
}

void MatchDialog::onApplyClicked() {
  QListWidgetItem *selected = m_resultsList->currentItem();
  if (!selected || !selected->data(kRoleTmdbId).isValid()) {
    QMessageBox::warning(this, QStringLiteral("No Selection"),
                         QStringLiteral("Please select a match from the list."));
    return;
  }

  const int tmdbId = selected->data(kRoleTmdbId).toInt();
  if (tmdbId <= 0) {
    return;
  }

  const bool convertToTv = selected->data(kRoleIsTv).isValid()
                               ? selected->data(kRoleIsTv).toBool()
                               : m_tvCheckBox->isChecked();
  cancelActiveThread();
  setBusy(true, QStringLiteral("Fetching details from TMDB..."));

  ScraperConfig scraperCfg{m_config.tmdbApiKey, m_config.tmdbLanguage,
                           m_paths.posterCachePath};
  const QString dbPath = m_paths.dbPath;
  const int64_t filmId = m_filmId;
  auto cancelFlag = std::make_shared<std::atomic<bool>>(false);
  m_cancelFlag = cancelFlag;

  QPointer<MatchDialog> self(this);
  m_workerThread = QThread::create([self, scraperCfg, dbPath, filmId, tmdbId,
                                    convertToTv, cancelFlag]() {
    bool success = false;
    bool genresDirty = false;
    Database threadDb;
    if (threadDb.open(dbPath, false)) {
      if (auto film = threadDb.getFilmById(filmId)) {
        if (convertToTv) {
          film->mediaType = MediaType::TvSeason;
          if (film->seasonNumber <= 0) {
            film->seasonNumber = 1;
          }
        } else {
          film->mediaType = MediaType::Film;
        }
        threadDb.updateFilm(*film);
      }

      Scraper scraper(scraperCfg);
      success = scraper.fetchAndUpdate(threadDb, filmId, tmdbId, &genresDirty,
                                       cancelFlag.get());
      if (success) {
        if (auto film = threadDb.getFilmById(filmId)) {
          film->matchStatus = MatchStatus::Manual;
          threadDb.updateFilm(*film);
        }
      }
      threadDb.close();
    }

    if (self && !cancelFlag->load()) {
      QMetaObject::invokeMethod(
          self.data(),
          [self, success, genresDirty]() {
            if (!self) {
              return;
            }
            self->setBusy(false);
            if (success) {
              self->m_genresDirty = genresDirty || true;
              self->m_outcome = Outcome::Matched;
              self->accept();
            } else {
              QMessageBox::critical(
                  self.data(), QStringLiteral("TMDB Error"),
                  QStringLiteral("Failed to fetch film details from TMDB."));
            }
          },
          Qt::QueuedConnection);
    }
  });
  m_workerThread->start();
}

void MatchDialog::onMarkNoMatchClicked() {
  cancelActiveThread();
  resetFilmToUnmatched();
  m_genresDirty = true;
  m_outcome = Outcome::ResetToUnmatched;
  accept();
}

void MatchDialog::resetFilmToUnmatched() {
  auto filmOpt = m_db.getFilmById(m_filmId);
  if (!filmOpt.has_value()) {
    return;
  }
  Film film = *filmOpt;

  m_db.clearFilmAssociations(m_filmId);

  film.matchStatus = MatchStatus::Unmatched;
  film.tmdbId = 0;
  film.imdbId = QString();
  film.rating = 0.0;
  film.runtimeMinutes = 0;
  film.plot = QString();
  film.posterPath = QString();
  film.title.clear();
  film.year = 0;

  if (film.mediaType == MediaType::TvSeason) {
    const QString parentDir = QFileInfo(film.filePath).dir().path();
    QString showName = utils::normalizeTitle(QFileInfo(parentDir).fileName());
    if (showName.isEmpty()) {
      showName = QStringLiteral("Unknown Show");
    }
    if (film.seasonNumber == 0) {
      film.title = QStringLiteral("%1 - Specials").arg(showName);
    } else {
      if (film.seasonNumber < 0) {
        film.seasonNumber = 1;
      }
      film.title =
          QStringLiteral("%1 - Season %2").arg(showName).arg(film.seasonNumber);
    }
  } else {
    const QString base = QFileInfo(film.filePath).fileName();
    QString parsedTitle;
    int parsedYear = 0;
    if (scanner::parseFilename(base, parsedTitle, parsedYear) &&
        !parsedTitle.isEmpty()) {
      film.title = parsedTitle;
      film.year = parsedYear;
    } else {
      film.title = utils::normalizeTitle(base.isEmpty() ? QStringLiteral("Unknown")
                                                        : base);
      film.year = 0;
    }
  }

  m_db.updateFilm(film);
}

} // namespace reelvault

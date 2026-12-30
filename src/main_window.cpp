#include "main_window.h"
#include "detail_dialog.h"
#include "film_model.h"
#include "filter_bar.h"
#include "import_dialog.h"
#include "match_dialog.h"
#include "player.h"
#include "poster_delegate.h"
#include "poster_loader.h"
#include "settings_dialog.h"
#include "theme.h"

#include <QApplication>
#include <QCloseEvent>
#include <QKeyEvent>
#include <QLabel>
#include <QListView>
#include <QMenu>
#include <QMessageBox>
#include <QMetaObject>
#include <QMoveEvent>
#include <QPointer>
#include <QResizeEvent>
#include <QScrollBar>
#include <QShortcut>
#include <QStackedWidget>
#include <QThread>
#include <QTimer>
#include <QVBoxLayout>

namespace reelvault {

class PosterGridView : public QListView {
public:
  explicit PosterGridView(QWidget *parent = nullptr) : QListView(parent) {
    setObjectName(QStringLiteral("PosterGrid"));
    setViewMode(QListView::IconMode);
    setFlow(QListView::LeftToRight);
    setWrapping(true);
    setResizeMode(QListView::Adjust);
    setMovement(QListView::Static);
    setUniformItemSizes(true);
    setSelectionMode(QAbstractItemView::SingleSelection);
    setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    verticalScrollBar()->setSingleStep(36);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setMouseTracking(true);
    viewport()->setAttribute(Qt::WA_Hover, true);
    setSpacing(0);

    const QSize card = PosterDelegate::cardSize();
    m_cellSize = QSize(card.width(), card.height() + 6);
    setGridSize(m_cellSize);

    /* Re-center if the vertical scrollbar appears or disappears */
    connect(verticalScrollBar(), &QScrollBar::rangeChanged, this,
            [this]() { updateCenteredMargins(); });
  }

protected:
  void resizeEvent(QResizeEvent *event) override {
    QListView::resizeEvent(event);
    updateCenteredMargins();
  }

  void showEvent(QShowEvent *event) override {
    QListView::showEvent(event);
    updateCenteredMargins();
  }

private:
  void updateCenteredMargins() {
    if (m_updatingMargins) {
      return;
    }
    m_updatingMargins = true;

    const int sbExtent =
        qMax(12, style() ? style()->pixelMetric(QStyle::PM_ScrollBarExtent,
                                                nullptr, this)
                         : 12);
    const int availW = contentsRect().width() - sbExtent;
    const int cellW = m_cellSize.width();
    if (availW > 0 && cellW > 0) {
      const int cols = qMax(1, availW / cellW);
      const int usedW = cols * cellW;
      const int leftPad = qMax(0, (availW - usedW) / 2);
      if (leftPad != m_lastLeft) {
        m_lastLeft = leftPad;
        /* Keep right viewport margin at 0 so the vertical scrollbar stays flush
         * against the window edge and never squeezes out the last column. */
        setViewportMargins(leftPad, 8, 0, 8);
      }
    }

    m_updatingMargins = false;
  }

  QSize m_cellSize;
  int m_lastLeft = -1;
  bool m_updatingMargins = false;
};

MainWindow::MainWindow(Config &config, Database &db, const AppPaths &paths,
                       QWidget *parent)
    : QMainWindow(parent), m_config(config), m_db(db), m_paths(paths) {
  setWindowTitle(QString::fromLatin1(kAppName));
  setWindowIcon(QIcon(QStringLiteral(":/icons/reelvault.svg")));

  auto *central = new QWidget(this);
  auto *layout = new QVBoxLayout(central);
  layout->setContentsMargins(0, 0, 0, 0);
  layout->setSpacing(0);

  /* Filter bar */
  m_filterBar = new FilterBar(central);
  layout->addWidget(m_filterBar);

  /* Stacked area: Poster Grid vs Empty State */
  m_stack = new QStackedWidget(central);
  layout->addWidget(m_stack, 1);

  m_posterLoader = new PosterLoader(this);
  m_model = new FilmModel(this);
  m_delegate = new PosterDelegate(m_posterLoader, this);

  m_gridView = new PosterGridView(m_stack);
  m_gridView->setModel(m_model);
  m_gridView->setItemDelegate(m_delegate);
  m_gridView->setContextMenuPolicy(Qt::CustomContextMenu);
  m_gridView->installEventFilter(this);

  m_emptyLabel = new QLabel(m_stack);
  m_emptyLabel->setAlignment(Qt::AlignCenter);
  m_emptyLabel->setWordWrap(true);
  QFont emptyFont = m_emptyLabel->font();
  emptyFont.setPointSize(12);
  m_emptyLabel->setFont(emptyFont);

  m_stack->addWidget(m_gridView);
  m_stack->addWidget(m_emptyLabel);

  setCentralWidget(central);

  /* Signals */
  connect(m_filterBar, &FilterBar::filterChanged, this,
          &MainWindow::onFilterChanged);
  connect(m_filterBar, &FilterBar::scanRequested, this,
          &MainWindow::onScanRequested);
  connect(m_filterBar, &FilterBar::settingsRequested, this,
          &MainWindow::onSettingsRequested);

  connect(m_posterLoader, &PosterLoader::posterReady, m_model,
          &FilmModel::notifyPosterLoaded);

  connect(m_gridView, &QListView::clicked, this, [this](const QModelIndex &idx) {
    if (!idx.isValid()) {
      return;
    }
    const int64_t filmId = idx.data(FilmModel::IdRole).toLongLong();
    if (filmId > 0) {
      openFilmDetail(filmId);
    }
  });
  connect(m_gridView, &QListView::customContextMenuRequested, this,
          &MainWindow::onGridContextMenu);

  /* Shortcuts */
  auto *findShortcut = new QShortcut(QKeySequence::Find, this);
  connect(findShortcut, &QShortcut::activated, m_filterBar,
          &FilterBar::focusSearch);

  restoreWindowGeometry();
  refreshGenres();
  refreshFilms();
}

MainWindow::~MainWindow() = default;

void MainWindow::restoreWindowGeometry() {
  if (m_config.windowGeometryValid && m_config.windowWidth > 0 &&
      m_config.windowHeight > 0) {
    resize(m_config.windowWidth, m_config.windowHeight);
    if (!m_config.windowMaximized) {
      move(m_config.windowX, m_config.windowY);
    }
  } else {
    resize(1200, 800);
  }
  m_geometryRestored = true;
}

void MainWindow::recordNormalGeometry() {
  if (!m_geometryRestored || isMaximized() || isFullScreen()) {
    return;
  }
  if (width() > 0 && height() > 0) {
    m_config.windowWidth = width();
    m_config.windowHeight = height();
    m_config.windowX = x();
    m_config.windowY = y();
    m_config.windowGeometryValid = true;
  }
}

bool MainWindow::eventFilter(QObject *watched, QEvent *event) {
  if (watched == m_gridView && event->type() == QEvent::KeyPress) {
    auto *ke = static_cast<QKeyEvent *>(event);
    if (ke->key() == Qt::Key_Return || ke->key() == Qt::Key_Enter) {
      const QModelIndex idx = m_gridView->currentIndex();
      if (idx.isValid()) {
        const int64_t filmId = idx.data(FilmModel::IdRole).toLongLong();
        if (filmId > 0) {
          openFilmDetail(filmId);
          return true;
        }
      }
    }
  }
  return QMainWindow::eventFilter(watched, event);
}

void MainWindow::moveEvent(QMoveEvent *event) {
  QMainWindow::moveEvent(event);
  recordNormalGeometry();
}

void MainWindow::resizeEvent(QResizeEvent *event) {
  QMainWindow::resizeEvent(event);
  recordNormalGeometry();
}

void MainWindow::changeEvent(QEvent *event) {
  QMainWindow::changeEvent(event);
  if (event->type() == QEvent::WindowStateChange && m_geometryRestored) {
    m_config.windowMaximized = isMaximized();
  }
}

void MainWindow::closeEvent(QCloseEvent *event) {
  recordNormalGeometry();
  m_config.windowMaximized = isMaximized();
  m_config.save(m_paths.configPath);
  QMainWindow::closeEvent(event);
}

void MainWindow::refreshGenres() {
  m_filterBar->setGenres(m_db.getAllGenres());
}

void MainWindow::refreshFilms() {
  const uint64_t gen = ++m_loadGen;
  m_isLoading = true;
  const FilterState filter = m_filterBar->filterState();
  const QString dbPath = m_paths.dbPath;

  QPointer<MainWindow> self(this);
  QThread *thread = QThread::create([self, gen, dbPath, filter]() {
    QVector<Film> films;
    Database roDb;
    if (roDb.open(dbPath, true)) {
      films = roDb.getFilms(filter);
      roDb.close();
    }

    if (self) {
      QMetaObject::invokeMethod(
          self.data(),
          [self, gen, films = std::move(films)]() mutable {
            if (!self || gen != self->m_loadGen) {
              return;
            }
            self->m_isLoading = false;
            self->m_model->setFilms(std::move(films));
            self->m_gridView->scrollToTop();
            self->updateEmptyState();
          },
          Qt::QueuedConnection);
    }
  });
  connect(thread, &QThread::finished, thread, &QObject::deleteLater);
  thread->start();
}

void MainWindow::refreshFilm(int64_t filmId) {
  const auto updated = m_db.getFilmById(filmId);
  if (!updated.has_value()) {
    m_model->removeFilm(filmId);
    updateEmptyState();
    return;
  }

  if (!updated->posterPath.isEmpty()) {
    m_posterLoader->invalidatePoster(updated->posterPath);
  }
  m_model->updateFilm(*updated);
}

void MainWindow::updateEmptyState() {
  if (m_model->rowCount() > 0) {
    m_stack->setCurrentWidget(m_gridView);
    return;
  }

  if (m_isLoading) {
    return;
  }

  const int totalCount = m_db.countFilms();
  if (totalCount == 0) {
    m_emptyLabel->setText(QStringLiteral(
        "No films in library yet.\n\n"
        "Click the Settings button to add your film directories and TMDB API key."));
  } else {
    m_emptyLabel->setText(QStringLiteral("No films match the current filter."));
  }
  m_stack->setCurrentWidget(m_emptyLabel);
}

void MainWindow::onFilterChanged() { refreshFilms(); }

void MainWindow::onScanRequested() {
  if (m_config.libraryPaths.isEmpty()) {
    QMessageBox::information(
        this, QStringLiteral("No Library Paths"),
        QStringLiteral(
            "No library paths configured.\n"
            "Go to Settings to add your film directories."));
    return;
  }
  scanPaths(m_config.libraryPaths);
}

void MainWindow::scanPaths(const QStringList &paths) {
  if (paths.isEmpty()) {
    return;
  }

  ImportDialog dlg(m_config, m_paths, paths, this);
  dlg.exec();

  if (dlg.genresDirty()) {
    refreshGenres();
  }
  refreshFilms();
}

void MainWindow::onSettingsRequested() {
  SettingsDialog dlg(m_config, this);
  connect(&dlg, &SettingsDialog::themePreviewChanged, this, [this]() {
    m_filterBar->refreshIcons();
    m_gridView->viewport()->update();
  });
  if (dlg.exec() != QDialog::Accepted) {
    m_filterBar->refreshIcons();
    m_gridView->viewport()->update();
    return;
  }

  m_config = dlg.updatedConfig();
  theme::apply(m_config);
  m_filterBar->refreshIcons();
  m_gridView->viewport()->update();
  m_config.save(m_paths.configPath);

  const QStringList added = dlg.addedPaths();
  if (!added.isEmpty()) {
    QTimer::singleShot(0, this, [this, added]() { scanPaths(added); });
  }
}

void MainWindow::openFilmDetail(int64_t filmId) {
  DetailDialog dlg(m_db, m_config, filmId, this);
  dlg.exec();

  const auto action = dlg.resultAction();
  if (action == DetailDialog::ResultAction::Deleted) {
    refreshGenres();
    refreshFilms();
  } else if (action == DetailDialog::ResultAction::EditMatchRequested) {
    openMatchDialog(filmId);
  } else if (dlg.libraryModified()) {
    refreshFilms();
  }
}

void MainWindow::openMatchDialog(int64_t filmId) {
  MatchDialog dlg(m_db, m_config, m_paths, filmId, this);
  if (dlg.exec() != QDialog::Accepted) {
    return;
  }

  if (dlg.genresDirty()) {
    refreshGenres();
  }

  if (dlg.outcome() == MatchDialog::Outcome::ResetToUnmatched) {
    refreshFilms();
  } else if (dlg.outcome() == MatchDialog::Outcome::Matched) {
    refreshFilm(filmId);
  }
}

void MainWindow::onGridContextMenu(const QPoint &pos) {
  const QModelIndex idx = m_gridView->indexAt(pos);
  if (!idx.isValid()) {
    return;
  }
  const int64_t filmId = idx.data(FilmModel::IdRole).toLongLong();
  const auto mediaType =
      static_cast<MediaType>(idx.data(FilmModel::MediaTypeRole).toInt());
  const QString filePath = idx.data(FilmModel::FilePathRole).toString();

  QMenu menu(this);
  if (mediaType == MediaType::Film && !filePath.isEmpty()) {
    QAction *playAct = menu.addAction(
        theme::icon(QStringLiteral("media-playback-start-symbolic"),
                    QStringLiteral("play")),
        QStringLiteral("Play"));
    connect(playAct, &QAction::triggered, this, [this, filePath]() {
      player::launch(m_config.playerCommand, filePath, this);
    });
  }

  QAction *detailsAct = menu.addAction(QStringLiteral("Details..."));
  connect(detailsAct, &QAction::triggered, this,
          [this, filmId]() { openFilmDetail(filmId); });

  QAction *matchAct = menu.addAction(QStringLiteral("Edit Match..."));
  connect(matchAct, &QAction::triggered, this,
          [this, filmId]() { openMatchDialog(filmId); });

  menu.addSeparator();

  QAction *deleteAct = menu.addAction(QStringLiteral("Delete..."));
  connect(deleteAct, &QAction::triggered, this, [this, filmId]() {
    const auto resp = QMessageBox::warning(
        this, QStringLiteral("Delete Entry"),
        QStringLiteral("Delete this entry from the database?\n\n"
                       "This removes the film/season and any associated data "
                       "from the library."),
        QMessageBox::Ok | QMessageBox::Cancel, QMessageBox::Cancel);
    if (resp == QMessageBox::Ok && m_db.deleteFilm(filmId)) {
      refreshGenres();
      refreshFilms();
    }
  });

  menu.exec(m_gridView->viewport()->mapToGlobal(pos));
}

} // namespace reelvault

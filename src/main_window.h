#pragma once

#include "config.h"
#include "database.h"
#include "models.h"
#include <QMainWindow>
#include <QStringList>
#include <cstdint>

class QLabel;
class QListView;
class QStackedWidget;

namespace reelvault {

class FilmModel;
class FilterBar;
class PosterDelegate;
class PosterGridView;
class PosterLoader;

class MainWindow : public QMainWindow {
  Q_OBJECT

public:
  MainWindow(Config &config, Database &db, const AppPaths &paths,
             QWidget *parent = nullptr);
  ~MainWindow() override;

  void refreshFilms();
  void refreshFilm(int64_t filmId);
  void refreshGenres();

protected:
  bool eventFilter(QObject *watched, QEvent *event) override;
  void moveEvent(QMoveEvent *event) override;
  void resizeEvent(QResizeEvent *event) override;
  void changeEvent(QEvent *event) override;
  void closeEvent(QCloseEvent *event) override;

private slots:
  void onFilterChanged();
  void onScanRequested();
  void onSettingsRequested();
  void onGridContextMenu(const QPoint &pos);

private:
  void openFilmDetail(int64_t filmId);
  void openMatchDialog(int64_t filmId);
  void scanPaths(const QStringList &paths);
  void updateEmptyState();
  void restoreWindowGeometry();
  void recordNormalGeometry();

  Config &m_config;
  Database &m_db;
  AppPaths m_paths;

  FilterBar *m_filterBar = nullptr;
  QStackedWidget *m_stack = nullptr;
  PosterGridView *m_gridView = nullptr;
  QLabel *m_emptyLabel = nullptr;

  FilmModel *m_model = nullptr;
  PosterLoader *m_posterLoader = nullptr;
  PosterDelegate *m_delegate = nullptr;

  uint64_t m_loadGen = 0;
  bool m_geometryRestored = false;
  bool m_isLoading = false;
};

} // namespace reelvault

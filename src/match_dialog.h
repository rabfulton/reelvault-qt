#pragma once

#include "config.h"
#include "database.h"
#include "models.h"
#include <QDialog>
#include <QVector>
#include <atomic>
#include <cstdint>
#include <memory>

class QCheckBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QProgressBar;
class QPushButton;
class QThread;

namespace reelvault {

class MatchDialog : public QDialog {
  Q_OBJECT

public:
  enum class Outcome {
    Canceled,
    Matched,
    ResetToUnmatched,
  };

  MatchDialog(Database &db, const Config &config, const AppPaths &paths,
              int64_t filmId, QWidget *parent = nullptr);
  ~MatchDialog() override;

  Outcome outcome() const { return m_outcome; }
  bool genresDirty() const { return m_genresDirty; }

  /* Format an overview string as a word-wrapped rich-text tooltip. */
  static QString formatOverviewTooltip(const QString &overview);

protected:
  bool eventFilter(QObject *watched, QEvent *event) override;
  void keyPressEvent(QKeyEvent *event) override;

private slots:
  void onSearchClicked();
  void onTvCheckboxToggled(bool checked);
  void onApplyClicked();
  void onMarkNoMatchClicked();

private:
  void setBusy(bool busy, const QString &message = {});
  void cancelActiveThread();
  void populateResults(const QVector<TmdbSearchResult> &results);
  void resetFilmToUnmatched();

  Database &m_db;
  const Config &m_config;
  AppPaths m_paths;
  int64_t m_filmId;
  MediaType m_initialMediaType = MediaType::Film;
  Outcome m_outcome = Outcome::Canceled;
  bool m_genresDirty = false;

  QLineEdit *m_searchEdit = nullptr;
  QPushButton *m_searchBtn = nullptr;
  QCheckBox *m_tvCheckBox = nullptr;
  QListWidget *m_resultsList = nullptr;
  QLabel *m_statusLabel = nullptr;
  QProgressBar *m_progressBar = nullptr;
  QPushButton *m_applyBtn = nullptr;
  QPushButton *m_noMatchBtn = nullptr;

  QVector<TmdbSearchResult> m_results;
  QThread *m_workerThread = nullptr;
  std::shared_ptr<std::atomic<bool>> m_cancelFlag;
};

} // namespace reelvault

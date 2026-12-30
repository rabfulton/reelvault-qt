#pragma once

#include "config.h"
#include "models.h"
#include <QDialog>
#include <QStringList>
#include <atomic>
#include <memory>

class QLabel;
class QProgressBar;
class QPushButton;
class QThread;

namespace reelvault {

/* Modal progress dialog that scans library folders and scrapes TMDB metadata
 * on a background worker thread with live progress and cancel support. */
class ImportDialog : public QDialog {
  Q_OBJECT

public:
  ImportDialog(const Config &config, const AppPaths &paths,
               const QStringList &scanPaths, QWidget *parent = nullptr);
  ~ImportDialog() override;

  bool genresDirty() const { return m_genresDirty; }
  bool wasCanceled() const { return m_canceled; }

protected:
  void closeEvent(QCloseEvent *event) override;

private slots:
  void onCancelClicked();

private:
  void startWork();

  Config m_config;
  AppPaths m_paths;
  QStringList m_scanPaths;

  QLabel *m_statusLabel = nullptr;
  QProgressBar *m_progressBar = nullptr;
  QPushButton *m_cancelBtn = nullptr;

  QThread *m_workerThread = nullptr;
  std::shared_ptr<std::atomic<bool>> m_cancelFlag;
  bool m_finished = false;
  bool m_canceled = false;
  bool m_genresDirty = false;
};

} // namespace reelvault

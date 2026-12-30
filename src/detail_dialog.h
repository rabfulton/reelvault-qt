#pragma once

#include "config.h"
#include "database.h"
#include <QDialog>
#include <cstdint>

class QVBoxLayout;

namespace reelvault {

class DetailDialog : public QDialog {
  Q_OBJECT

public:
  enum class ResultAction {
    Closed,
    Deleted,
    EditMatchRequested,
  };

  DetailDialog(Database &db, const Config &config, int64_t filmId,
               QWidget *parent = nullptr);

  ResultAction resultAction() const { return m_action; }
  bool libraryModified() const { return m_libraryModified; }

private slots:
  void onAddFileClicked();
  void onDeleteClicked();
  void onEditMatchClicked();

private:
  void rebuildUi();
  void playFile(const QString &filePath);
  void removeAttachedFile(int64_t filmFileId);

  Database &m_db;
  const Config &m_config;
  int64_t m_filmId;
  ResultAction m_action = ResultAction::Closed;
  bool m_libraryModified = false;

  QVBoxLayout *m_rootLayout = nullptr;
};

} // namespace reelvault

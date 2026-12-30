#pragma once

#include "models.h"
#include <QStringList>
#include <QWidget>

class QAction;
class QComboBox;
class QLineEdit;
class QTimer;
class QToolButton;

namespace reelvault {

class FilterBar : public QWidget {
  Q_OBJECT

public:
  explicit FilterBar(QWidget *parent = nullptr);

  FilterState filterState() const;
  void setGenres(const QStringList &genres);
  void resetFilters();
  void focusSearch();
  void refreshIcons();

signals:
  void filterChanged();
  void scanRequested();
  void settingsRequested();

private slots:
  void onSortOrderToggled();
  void onSearchTextChanged();

private:
  void updateSortOrderIcon();

  QComboBox *m_genreCombo = nullptr;
  QComboBox *m_yearCombo = nullptr;
  QLineEdit *m_searchEdit = nullptr;
  QAction *m_searchIconAction = nullptr;
  QComboBox *m_sortCombo = nullptr;
  QToolButton *m_sortOrderBtn = nullptr;
  QToolButton *m_scanBtn = nullptr;
  QToolButton *m_settingsBtn = nullptr;
  QTimer *m_searchDebounce = nullptr;

  bool m_sortAscending = true;
};

} // namespace reelvault

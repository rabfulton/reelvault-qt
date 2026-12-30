#include "filter_bar.h"
#include "theme.h"
#include "utils.h"

#include <QAction>
#include <QComboBox>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QSignalBlocker>
#include <QTimer>
#include <QToolButton>

namespace reelvault {

FilterBar::FilterBar(QWidget *parent) : QWidget(parent) {
  setObjectName(QStringLiteral("FilterBar"));
  setAttribute(Qt::WA_StyledBackground, true);

  auto *grid = new QGridLayout(this);
  grid->setContentsMargins(14, 10, 14, 10);
  grid->setHorizontalSpacing(12);
  grid->setVerticalSpacing(0);

  constexpr int kControlHeight = 32;

  /* Left controls: Genre & Year */
  auto *leftWidget = new QWidget(this);
  auto *leftLayout = new QHBoxLayout(leftWidget);
  leftLayout->setContentsMargins(0, 0, 0, 0);
  leftLayout->setSpacing(8);

  m_genreCombo = new QComboBox(leftWidget);
  m_genreCombo->setSizeAdjustPolicy(QComboBox::AdjustToContents);
  m_genreCombo->addItem(QStringLiteral("All Genres"), QString());
  m_genreCombo->setMinimumWidth(132);
  m_genreCombo->setFixedHeight(kControlHeight);
  leftLayout->addWidget(m_genreCombo);

  m_yearCombo = new QComboBox(leftWidget);
  m_yearCombo->setSizeAdjustPolicy(QComboBox::AdjustToContents);
  m_yearCombo->addItem(QStringLiteral("All Years"), QString());
  m_yearCombo->addItem(QStringLiteral("2020s"), QStringLiteral("2020s"));
  m_yearCombo->addItem(QStringLiteral("2010s"), QStringLiteral("2010s"));
  m_yearCombo->addItem(QStringLiteral("2000s"), QStringLiteral("2000s"));
  m_yearCombo->addItem(QStringLiteral("1990s"), QStringLiteral("1990s"));
  m_yearCombo->addItem(QStringLiteral("1980s"), QStringLiteral("1980s"));
  m_yearCombo->addItem(QStringLiteral("Before 1980"), QStringLiteral("older"));
  m_yearCombo->setMinimumWidth(116);
  m_yearCombo->setFixedHeight(kControlHeight);
  leftLayout->addWidget(m_yearCombo);
  leftLayout->addStretch(1);

  /* Center: Search entry */
  m_searchEdit = new QLineEdit(this);
  m_searchEdit->setObjectName(QStringLiteral("SearchEdit"));
  m_searchEdit->setPlaceholderText(QStringLiteral("Search films..."));
  m_searchEdit->setClearButtonEnabled(true);
  m_searchEdit->setMinimumWidth(340);
  m_searchEdit->setMaximumWidth(480);
  m_searchEdit->setFixedHeight(kControlHeight);
  m_searchEdit->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
  m_searchEdit->setToolTip(QStringLiteral(
      "<p>Search by title, or combine <b>key:value</b> tokens (prefix with <b>-</b> to exclude):<br>"
      "<b>year:</b>1999, 1990-1999, &gt;=2015, 90s &nbsp;|&nbsp; <b>decade:</b>80s<br>"
      "<b>actor:</b>/<b>cast:</b>Name &nbsp;|&nbsp; <b>director:</b>Name &nbsp;|&nbsp; <b>genre:</b>sci-fi<br>"
      "<b>rating:</b>&gt;=8, 7-8.5 &nbsp;|&nbsp; <b>runtime:</b>&lt;2h, 90-120<br>"
      "<b>type:</b>movie|tv &nbsp;|&nbsp; <b>status:</b>unmatched|matched|manual &nbsp;|&nbsp; <b>is:</b>tv<br>"
      "<b>plot:</b>keyword &nbsp;|&nbsp; <b>path:</b>4k &nbsp;|&nbsp; <b>imdb:</b>tt... &nbsp;|&nbsp; <b>tmdb:</b>603</p>"));
  m_searchIconAction = m_searchEdit->addAction(
      theme::icon(QStringLiteral("edit-find-symbolic"),
                  QStringLiteral("search")),
      QLineEdit::LeadingPosition);

  /* Right controls: Sort, Order, Scan, Settings */
  auto *rightWidget = new QWidget(this);
  auto *rightLayout = new QHBoxLayout(rightWidget);
  rightLayout->setContentsMargins(0, 0, 0, 0);
  rightLayout->setSpacing(6);
  rightLayout->addStretch(1);

  auto *sortLabel = new QLabel(QStringLiteral("Sort:"), rightWidget);
  rightLayout->addWidget(sortLabel);

  m_sortCombo = new QComboBox(rightWidget);
  m_sortCombo->setSizeAdjustPolicy(QComboBox::AdjustToContents);
  m_sortCombo->addItem(QStringLiteral("Title"), QStringLiteral("title"));
  m_sortCombo->addItem(QStringLiteral("Year"), QStringLiteral("year"));
  m_sortCombo->addItem(QStringLiteral("Rating"), QStringLiteral("rating"));
  m_sortCombo->addItem(QStringLiteral("Date Added"), QStringLiteral("added"));
  m_sortCombo->setMinimumWidth(112);
  m_sortCombo->setFixedHeight(kControlHeight);
  rightLayout->addWidget(m_sortCombo);

  auto setupIconButton = [&](QToolButton *btn, const QString &tooltip) {
    btn->setAutoRaise(false);
    btn->setFixedSize(kControlHeight, kControlHeight);
    btn->setIconSize(QSize(16, 16));
    btn->setToolTip(tooltip);
  };

  m_sortOrderBtn = new QToolButton(rightWidget);
  setupIconButton(m_sortOrderBtn, QStringLiteral("Toggle sort order"));
  rightLayout->addWidget(m_sortOrderBtn);

  rightLayout->addSpacing(4);

  m_scanBtn = new QToolButton(rightWidget);
  setupIconButton(m_scanBtn, QStringLiteral("Scan Library"));
  rightLayout->addWidget(m_scanBtn);

  m_settingsBtn = new QToolButton(rightWidget);
  setupIconButton(m_settingsBtn, QStringLiteral("Settings"));
  rightLayout->addWidget(m_settingsBtn);

  /* Balanced 3-column grid keeps the search entry centered */
  grid->addWidget(leftWidget, 0, 0);
  grid->addWidget(m_searchEdit, 0, 1, Qt::AlignCenter);
  grid->addWidget(rightWidget, 0, 2);
  grid->setColumnStretch(0, 1);
  grid->setColumnStretch(1, 2);
  grid->setColumnStretch(2, 1);

  refreshIcons();

  m_searchDebounce = new QTimer(this);
  m_searchDebounce->setSingleShot(true);
  m_searchDebounce->setInterval(120);
  connect(m_searchDebounce, &QTimer::timeout, this, &FilterBar::filterChanged);

  connect(m_genreCombo, &QComboBox::currentIndexChanged, this,
          &FilterBar::filterChanged);
  connect(m_yearCombo, &QComboBox::currentIndexChanged, this,
          &FilterBar::filterChanged);
  connect(m_sortCombo, &QComboBox::currentIndexChanged, this,
          &FilterBar::filterChanged);
  connect(m_searchEdit, &QLineEdit::textChanged, this,
          &FilterBar::onSearchTextChanged);
  connect(m_searchEdit, &QLineEdit::returnPressed, this, [this]() {
    m_searchDebounce->stop();
    emit filterChanged();
  });
  connect(m_sortOrderBtn, &QToolButton::clicked, this,
          &FilterBar::onSortOrderToggled);
  connect(m_scanBtn, &QToolButton::clicked, this, &FilterBar::scanRequested);
  connect(m_settingsBtn, &QToolButton::clicked, this,
          &FilterBar::settingsRequested);
}

FilterState FilterBar::filterState() const {
  FilterState state;

  state.genre = m_genreCombo->currentData().toString();

  const QString yearId = m_yearCombo->currentData().toString();
  if (yearId == QStringLiteral("2020s")) {
    state.yearFrom = 2020;
    state.yearTo = 2029;
  } else if (yearId == QStringLiteral("2010s")) {
    state.yearFrom = 2010;
    state.yearTo = 2019;
  } else if (yearId == QStringLiteral("2000s")) {
    state.yearFrom = 2000;
    state.yearTo = 2009;
  } else if (yearId == QStringLiteral("1990s")) {
    state.yearFrom = 1990;
    state.yearTo = 1999;
  } else if (yearId == QStringLiteral("1980s")) {
    state.yearFrom = 1980;
    state.yearTo = 1989;
  } else if (yearId == QStringLiteral("older")) {
    state.yearTo = 1979;
  }

  state.sortBy = m_sortCombo->currentData().toString();
  if (state.sortBy.isEmpty()) {
    state.sortBy = QStringLiteral("title");
  }
  state.sortAscending = m_sortAscending;

  utils::parseSearchQuery(m_searchEdit->text(), state);
  return state;
}

void FilterBar::setGenres(const QStringList &genres) {
  const QString prevGenre = m_genreCombo->currentData().toString();
  const QSignalBlocker blocker(m_genreCombo);

  m_genreCombo->clear();
  m_genreCombo->addItem(QStringLiteral("All Genres"), QString());
  for (const QString &g : genres) {
    m_genreCombo->addItem(g, g);
  }

  const int idx =
      prevGenre.isEmpty() ? 0 : m_genreCombo->findData(prevGenre);
  m_genreCombo->setCurrentIndex(idx >= 0 ? idx : 0);
}

void FilterBar::resetFilters() {
  {
    const QSignalBlocker b1(m_genreCombo);
    const QSignalBlocker b2(m_yearCombo);
    const QSignalBlocker b3(m_sortCombo);
    const QSignalBlocker b4(m_searchEdit);
    m_genreCombo->setCurrentIndex(0);
    m_yearCombo->setCurrentIndex(0);
    m_sortCombo->setCurrentIndex(0);
    m_searchEdit->clear();
    m_sortAscending = true;
    updateSortOrderIcon();
  }
  m_searchDebounce->stop();
  emit filterChanged();
}

void FilterBar::focusSearch() {
  m_searchEdit->setFocus(Qt::ShortcutFocusReason);
  m_searchEdit->selectAll();
}

void FilterBar::refreshIcons() {
  if (m_searchIconAction) {
    m_searchIconAction->setIcon(theme::icon(QStringLiteral("edit-find-symbolic"),
                                            QStringLiteral("search")));
  }
  updateSortOrderIcon();
  m_scanBtn->setIcon(theme::icon(QStringLiteral("view-refresh-symbolic"),
                                 QStringLiteral("refresh")));
  m_settingsBtn->setIcon(theme::icon(QStringLiteral("emblem-system-symbolic"),
                                     QStringLiteral("settings")));
}

void FilterBar::updateSortOrderIcon() {
  if (m_sortAscending) {
    m_sortOrderBtn->setIcon(
        theme::icon(QStringLiteral("view-sort-ascending-symbolic"),
                    QStringLiteral("sort-asc")));
    m_sortOrderBtn->setToolTip(QStringLiteral("Sort ascending (click to toggle)"));
  } else {
    m_sortOrderBtn->setIcon(
        theme::icon(QStringLiteral("view-sort-descending-symbolic"),
                    QStringLiteral("sort-desc")));
    m_sortOrderBtn->setToolTip(
        QStringLiteral("Sort descending (click to toggle)"));
  }
}

void FilterBar::onSortOrderToggled() {
  m_sortAscending = !m_sortAscending;
  updateSortOrderIcon();
  emit filterChanged();
}

void FilterBar::onSearchTextChanged() { m_searchDebounce->start(); }

} // namespace reelvault

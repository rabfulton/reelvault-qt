#include "detail_dialog.h"
#include "player.h"
#include "theme.h"
#include "utils.h"

#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFrame>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QScrollArea>
#include <QToolButton>
#include <QVBoxLayout>

namespace reelvault {

namespace {

void clearLayout(QLayout *layout) {
  if (!layout) {
    return;
  }
  while (QLayoutItem *item = layout->takeAt(0)) {
    if (QWidget *w = item->widget()) {
      w->deleteLater();
    } else if (QLayout *child = item->layout()) {
      clearLayout(child);
    }
    delete item;
  }
}

} // namespace

DetailDialog::DetailDialog(Database &db, const Config &config, int64_t filmId,
                           QWidget *parent)
    : QDialog(parent), m_db(db), m_config(config), m_filmId(filmId) {
  resize(900, 650);
  setMinimumSize(680, 500);

  m_rootLayout = new QVBoxLayout(this);
  m_rootLayout->setContentsMargins(16, 16, 16, 16);
  m_rootLayout->setSpacing(12);

  rebuildUi();
}

void DetailDialog::rebuildUi() {
  clearLayout(m_rootLayout);

  const auto filmOpt = m_db.getFilmById(m_filmId);
  if (!filmOpt.has_value()) {
    reject();
    return;
  }
  const Film &film = *filmOpt;

  const QString displayTitle =
      film.title.isEmpty() ? QStringLiteral("Film Details") : film.title;
  setWindowTitle(displayTitle);

  /* Main top horizontal section: poster + metadata */
  auto *topLayout = new QHBoxLayout();
  topLayout->setSpacing(18);
  m_rootLayout->addLayout(topLayout, 1);

  /* Poster column */
  auto *posterLabel = new QLabel(this);
  posterLabel->setAlignment(Qt::AlignTop | Qt::AlignHCenter);
  posterLabel->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Preferred);

  QPixmap posterPm;
  if (!film.posterPath.isEmpty() && QFileInfo::exists(film.posterPath)) {
    const qreal dpr = devicePixelRatioF();
    const QImage img = utils::loadImageScaled(
        film.posterPath, static_cast<int>(340 * dpr),
        static_cast<int>(510 * dpr));
    if (!img.isNull()) {
      posterPm = QPixmap::fromImage(img);
      posterPm.setDevicePixelRatio(dpr > 0.0 ? dpr : 1.0);
    }
  }

  if (!posterPm.isNull()) {
    posterLabel->setPixmap(posterPm);
  } else {
    const theme::ColorTokens &colors = theme::activeColors();
    posterLabel->setFixedSize(260, 390);
    posterLabel->setAlignment(Qt::AlignCenter);
    posterLabel->setStyleSheet(
        QStringLiteral("background-color: %1; border: 1px solid %2; "
                       "border-radius: 6px; color: %3; font-size: 15px;")
            .arg(colors.surfaceBg.name(), colors.border.name(),
                 colors.secondaryText.name()));
    posterLabel->setText(QStringLiteral("No Poster"));
  }
  topLayout->addWidget(posterLabel, 0, Qt::AlignTop);

  /* Scrollable info column */
  auto *infoScroll = new QScrollArea(this);
  infoScroll->setWidgetResizable(true);
  infoScroll->setFrameShape(QFrame::NoFrame);

  auto *infoWidget = new QWidget(infoScroll);
  auto *infoLayout = new QVBoxLayout(infoWidget);
  infoLayout->setContentsMargins(0, 0, 8, 0);
  infoLayout->setSpacing(8);

  /* Title + Year */
  const QString escapedTitle = displayTitle.toHtmlEscaped();
  QString titleHtml;
  if (film.year > 0) {
    titleHtml = QStringLiteral(
                    "<span style='font-size:18pt; font-weight:700;'>%1</span> "
                    "<span style='font-size:14pt;'>(%2)</span>")
                    .arg(escapedTitle)
                    .arg(film.year);
  } else {
    titleHtml = QStringLiteral(
                    "<span style='font-size:18pt; font-weight:700;'>%1</span>")
                    .arg(escapedTitle);
  }
  auto *titleLabel = new QLabel(titleHtml, infoWidget);
  titleLabel->setWordWrap(true);
  titleLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
  infoLayout->addWidget(titleLabel);

  /* Rating | Runtime | Genres */
  QStringList metaParts;
  if (film.rating > 0.0) {
    metaParts.append(
        QStringLiteral("★ %1/10").arg(film.rating, 0, 'f', 1));
  }
  if (film.runtimeMinutes > 0) {
    metaParts.append(utils::formatRuntime(film.runtimeMinutes));
  }
  const QStringList genres = m_db.getGenresForFilm(m_filmId);
  if (!genres.isEmpty()) {
    metaParts.append(genres.join(QStringLiteral(", ")));
  }
  if (!metaParts.isEmpty()) {
    auto *metaLabel =
        new QLabel(metaParts.join(QStringLiteral("  │  ")), infoWidget);
    metaLabel->setWordWrap(true);
    infoLayout->addWidget(metaLabel);
  }

  /* Directors */
  const QVector<Person> directors = m_db.getDirectorsForFilm(m_filmId);
  if (!directors.isEmpty()) {
    QStringList names;
    for (const Person &p : directors) {
      names.append(p.name.toHtmlEscaped());
    }
    auto *dirLabel = new QLabel(
        QStringLiteral("<b>Director:</b> %1").arg(names.join(QStringLiteral(", "))),
        infoWidget);
    dirLabel->setWordWrap(true);
    infoLayout->addWidget(dirLabel);
  }

  /* Cast (top 6) */
  const QVector<CastMember> cast = m_db.getActorsForFilm(m_filmId);
  if (!cast.isEmpty()) {
    auto *castHeader = new QLabel(QStringLiteral("<b>Cast:</b>"), infoWidget);
    infoLayout->addWidget(castHeader);

    const int count = qMin(static_cast<int>(cast.size()), 6);
    for (int i = 0; i < count; ++i) {
      const CastMember &m = cast.at(i);
      const QString line =
          m.role.isEmpty()
              ? QStringLiteral("  • %1").arg(m.name)
              : QStringLiteral("  • %1 as %2").arg(m.name, m.role);
      auto *itemLabel = new QLabel(line, infoWidget);
      itemLabel->setWordWrap(true);
      infoLayout->addWidget(itemLabel);
    }
  }

  /* Plot */
  if (!film.plot.isEmpty()) {
    auto *plotHeader = new QLabel(QStringLiteral("<b>Plot:</b>"), infoWidget);
    plotHeader->setContentsMargins(0, 6, 0, 0);
    infoLayout->addWidget(plotHeader);

    auto *plotLabel = new QLabel(film.plot, infoWidget);
    plotLabel->setWordWrap(true);
    plotLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    infoLayout->addWidget(plotLabel);
  }

  /* Episodes (TV Seasons) */
  if (film.mediaType == MediaType::TvSeason) {
    auto *epHeader = new QLabel(QStringLiteral("<b>Episodes:</b>"), infoWidget);
    epHeader->setContentsMargins(0, 10, 0, 0);
    infoLayout->addWidget(epHeader);

    const QVector<Episode> episodes = m_db.getEpisodesForSeason(m_filmId);
    if (episodes.isEmpty()) {
      infoLayout->addWidget(
          new QLabel(QStringLiteral("No episodes found."), infoWidget));
    } else {
      for (const Episode &ep : episodes) {
        auto *epRow = new QHBoxLayout();
        epRow->setContentsMargins(0, 1, 0, 1);
        epRow->setSpacing(8);

        const QString epTitle =
            ep.title.isEmpty() ? QStringLiteral("Episode") : ep.title;
        auto *lbl = new QLabel(
            QStringLiteral("<b>%1.</b> %2")
                .arg(ep.episodeNumber)
                .arg(epTitle.toHtmlEscaped()),
            infoWidget);
        lbl->setWordWrap(false);
        lbl->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
        epRow->addWidget(lbl, 1);

        auto *playBtn = new QToolButton(infoWidget);
        playBtn->setFixedSize(28, 28);
        playBtn->setIcon(theme::icon(QStringLiteral("media-playback-start-symbolic"),
                                     QStringLiteral("play")));
        playBtn->setToolTip(QStringLiteral("Play Episode"));
        const QString epPath = ep.filePath;
        connect(playBtn, &QToolButton::clicked, this,
                [this, epPath]() { playFile(epPath); });
        epRow->addWidget(playBtn);

        infoLayout->addLayout(epRow);
      }
    }
  }

  infoLayout->addStretch(1);
  infoScroll->setWidget(infoWidget);
  topLayout->addWidget(infoScroll, 1);

  /* Files group box */
  auto *fileGroup = new QGroupBox(
      film.mediaType == MediaType::Film ? QStringLiteral("Files")
                                        : QStringLiteral("File"),
      this);
  auto *filesLayout = new QVBoxLayout(fileGroup);
  filesLayout->setSpacing(6);

  /* Primary file row */
  {
    auto *primaryRow = new QHBoxLayout();
    primaryRow->setSpacing(8);

    auto *pathLabel = new QLabel(film.filePath, fileGroup);
    pathLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    pathLabel->setWordWrap(false);
    pathLabel->setToolTip(film.filePath);
    pathLabel->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    primaryRow->addWidget(pathLabel, 1);

    if (film.mediaType == MediaType::Film) {
      auto *playBtn = new QToolButton(fileGroup);
      playBtn->setFixedSize(28, 28);
      playBtn->setIcon(theme::icon(QStringLiteral("media-playback-start-symbolic"),
                                   QStringLiteral("play")));
      playBtn->setToolTip(QStringLiteral("Play"));
      const QString fpath = film.filePath;
      connect(playBtn, &QToolButton::clicked, this,
              [this, fpath]() { playFile(fpath); });
      primaryRow->addWidget(playBtn);
    }

    filesLayout->addLayout(primaryRow);
  }

  /* Attached files */
  const QVector<FilmFile> attached = m_db.getFilmFiles(m_filmId);
  for (const FilmFile &ff : attached) {
    auto *row = new QHBoxLayout();
    row->setSpacing(8);

    const QString display = ff.label.isEmpty() ? ff.filePath : ff.label;
    auto *lbl = new QLabel(display, fileGroup);
    lbl->setTextInteractionFlags(Qt::TextSelectableByMouse);
    lbl->setToolTip(ff.filePath);
    lbl->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    row->addWidget(lbl, 1);

    auto *playBtn = new QToolButton(fileGroup);
    playBtn->setFixedSize(28, 28);
    playBtn->setIcon(theme::icon(QStringLiteral("media-playback-start-symbolic"),
                                 QStringLiteral("play")));
    playBtn->setToolTip(QStringLiteral("Play"));
    const QString fpath = ff.filePath;
    connect(playBtn, &QToolButton::clicked, this,
            [this, fpath]() { playFile(fpath); });
    row->addWidget(playBtn);

    auto *removeBtn = new QPushButton(QStringLiteral("Remove"), fileGroup);
    const int64_t ffId = ff.id;
    connect(removeBtn, &QPushButton::clicked, this,
            [this, ffId]() { removeAttachedFile(ffId); });
    row->addWidget(removeBtn);

    filesLayout->addLayout(row);
  }

  m_rootLayout->addWidget(fileGroup);

  /* Action button row */
  auto *btnRow = new QHBoxLayout();
  btnRow->setSpacing(8);

  auto *addFileBtn = new QPushButton(QStringLiteral("Add File..."), this);
  connect(addFileBtn, &QPushButton::clicked, this,
          &DetailDialog::onAddFileClicked);
  btnRow->addWidget(addFileBtn);

  auto *deleteBtn = new QPushButton(QStringLiteral("Delete"), this);
  connect(deleteBtn, &QPushButton::clicked, this,
          &DetailDialog::onDeleteClicked);
  btnRow->addWidget(deleteBtn);

  btnRow->addStretch(1);

  auto *editMatchBtn = new QPushButton(QStringLiteral("Edit Match..."), this);
  connect(editMatchBtn, &QPushButton::clicked, this,
          &DetailDialog::onEditMatchClicked);
  btnRow->addWidget(editMatchBtn);

  auto *closeBtn = new QPushButton(QStringLiteral("Close"), this);
  closeBtn->setDefault(true);
  connect(closeBtn, &QPushButton::clicked, this, &QDialog::accept);
  btnRow->addWidget(closeBtn);

  m_rootLayout->addLayout(btnRow);
}

void DetailDialog::playFile(const QString &filePath) {
  player::launch(m_config.playerCommand, filePath, this);
}

void DetailDialog::removeAttachedFile(int64_t filmFileId) {
  const auto resp = QMessageBox::warning(
      this, QStringLiteral("Remove File"),
      QStringLiteral("Remove this file from the entry?"),
      QMessageBox::Ok | QMessageBox::Cancel, QMessageBox::Cancel);
  if (resp != QMessageBox::Ok) {
    return;
  }

  if (!m_db.deleteFilmFile(filmFileId)) {
    QMessageBox::critical(this, QStringLiteral("Error"),
                          QStringLiteral("Failed to remove file."));
    return;
  }

  m_libraryModified = true;
  rebuildUi();
}

void DetailDialog::onAddFileClicked() {
  QString startDir;
  if (auto film = m_db.getFilmById(m_filmId)) {
    if (film->mediaType == MediaType::TvSeason &&
        QFileInfo(film->filePath).isDir()) {
      startDir = film->filePath;
    } else {
      startDir = QFileInfo(film->filePath).dir().path();
    }
  }

  const QString path =
      QFileDialog::getOpenFileName(this, QStringLiteral("Attach File"), startDir);
  if (path.isEmpty()) {
    return;
  }

  if (auto ep = m_db.getEpisodeByPath(path)) {
    if (ep->seasonId == m_filmId) {
      QMessageBox::information(
          this, QStringLiteral("Already Attached"),
          QStringLiteral("That file is already part of this season as an episode."));
    } else {
      QMessageBox::warning(
          this, QStringLiteral("Already Tracked"),
          QStringLiteral("That file is already tracked in another season."));
    }
    return;
  }

  auto existing = m_db.getFilmByPath(path);
  if (existing.has_value() && existing->id != m_filmId) {
    const auto mergeResp = QMessageBox::question(
        this, QStringLiteral("Merge Entry"),
        QStringLiteral("That file already exists as a separate entry.\n"
                       "Merge it into this one?\n\n"
                       "The other entry will be removed and its file will be "
                       "attached here."),
        QMessageBox::Ok | QMessageBox::Cancel, QMessageBox::Cancel);
    if (mergeResp != QMessageBox::Ok) {
      return;
    }
  }

  if (!m_db.attachFilmFile(m_filmId, path)) {
    QMessageBox::critical(this, QStringLiteral("Error"),
                          QStringLiteral("Failed to attach file."));
    return;
  }

  if (existing.has_value() && existing->id != m_filmId) {
    m_db.deleteFilm(existing->id);
  }

  m_libraryModified = true;
  rebuildUi();
}

void DetailDialog::onDeleteClicked() {
  const auto resp = QMessageBox::warning(
      this, QStringLiteral("Delete Entry"),
      QStringLiteral("Delete this entry from the database?\n\n"
                     "This removes the film/season and any associated data "
                     "from the library."),
      QMessageBox::Ok | QMessageBox::Cancel, QMessageBox::Cancel);
  if (resp != QMessageBox::Ok) {
    return;
  }

  if (!m_db.deleteFilm(m_filmId)) {
    QMessageBox::critical(this, QStringLiteral("Error"),
                          QStringLiteral("Failed to delete entry."));
    return;
  }

  m_action = ResultAction::Deleted;
  m_libraryModified = true;
  accept();
}

void DetailDialog::onEditMatchClicked() {
  m_action = ResultAction::EditMatchRequested;
  accept();
}

} // namespace reelvault

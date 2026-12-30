#include "settings_dialog.h"
#include "theme.h"

#include <QComboBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLineEdit>
#include <QListWidget>
#include <QPainter>
#include <QPushButton>
#include <QStyleFactory>
#include <QVBoxLayout>

namespace reelvault {

class SchemePreviewWidget : public QWidget {
public:
  explicit SchemePreviewWidget(QWidget *parent = nullptr) : QWidget(parent) {
    setFixedHeight(36);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
  }

  void setSchemeId(const QString &schemeId) {
    m_tokens = theme::colorsForScheme(schemeId);
    update();
  }

protected:
  void paintEvent(QPaintEvent *) override {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);

    const QRectF r = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
    p.setPen(QPen(m_tokens.border, 1.0));
    p.setBrush(m_tokens.baseBg);
    p.drawRoundedRect(r, 6.0, 6.0);

    int x = 10;
    const int midY = height() / 2;

    /* Sample Title */
    QFont f = font();
    f.setPointSizeF(9.5);
    f.setBold(true);
    p.setFont(f);
    p.setPen(m_tokens.boldText);
    const QString titleSample = QStringLiteral("Title");
    p.drawText(QRect(x, 0, 44, height()), Qt::AlignVCenter | Qt::AlignLeft,
               titleSample);
    x += QFontMetrics(f).horizontalAdvance(titleSample) + 12;

    /* Sample normal text */
    f.setBold(false);
    p.setFont(f);
    p.setPen(m_tokens.text);
    const QString textSample = QStringLiteral("Text");
    p.drawText(QRect(x, 0, 44, height()), Qt::AlignVCenter | Qt::AlignLeft,
               textSample);
    x += QFontMetrics(f).horizontalAdvance(textSample) + 12;

    /* Sample button chip */
    const QString btnSample = QStringLiteral("Button");
    const int chipW = QFontMetrics(f).horizontalAdvance(btnSample) + 16;
    const QRectF chipRect(x, midY - 11, chipW, 22);
    p.setPen(QPen(m_tokens.border, 1.0));
    p.setBrush(m_tokens.surfaceBg);
    p.drawRoundedRect(chipRect, 4.0, 4.0);
    p.setPen(m_tokens.text);
    p.drawText(chipRect, Qt::AlignCenter, btnSample);
    x += chipW + 8;

    /* Sample primary accent chip */
    const QString actSample = QStringLiteral("Play");
    const int actW = QFontMetrics(f).horizontalAdvance(actSample) + 16;
    const QRectF actRect(x, midY - 11, actW, 22);
    p.setPen(Qt::NoPen);
    p.setBrush(m_tokens.accent);
    p.drawRoundedRect(actRect, 4.0, 4.0);
    p.setPen(m_tokens.accentText);
    p.drawText(actRect, Qt::AlignCenter, actSample);

    /* Right-side accent swatch dots */
    int dotX = width() - 14;
    for (int i = static_cast<int>(m_tokens.previewAccents.size()) - 1; i >= 0;
         --i) {
      p.setPen(Qt::NoPen);
      p.setBrush(m_tokens.previewAccents.at(i));
      p.drawEllipse(QPointF(dotX, midY), 5.0, 5.0);
      dotX -= 14;
    }
  }

private:
  theme::ColorTokens m_tokens;
};

SettingsDialog::SettingsDialog(const Config &config, QWidget *parent)
    : QDialog(parent), m_originalConfig(config), m_config(config) {
  setWindowTitle(QStringLiteral("Settings"));
  resize(540, 620);
  setMinimumSize(480, 560);

  auto *layout = new QVBoxLayout(this);
  layout->setContentsMargins(14, 14, 14, 14);
  layout->setSpacing(12);

  /* Appearance */
  auto *appearanceGroup = new QGroupBox(QStringLiteral("Appearance"), this);
  auto *appearanceForm = new QFormLayout(appearanceGroup);
  appearanceForm->setSpacing(8);

  m_schemeCombo = new QComboBox(appearanceGroup);
  for (const theme::SchemeInfo &s : theme::availableSchemes()) {
    m_schemeCombo->addItem(s.name, s.id);
  }
  const QString currentScheme = theme::normalizeSchemeId(m_config.colorScheme);
  const int schemeIdx = m_schemeCombo->findData(currentScheme);
  m_schemeCombo->setCurrentIndex(schemeIdx >= 0 ? schemeIdx : 0);
  appearanceForm->addRow(QStringLiteral("Color scheme:"), m_schemeCombo);

  m_schemePreview = new SchemePreviewWidget(appearanceGroup);
  m_schemePreview->setSchemeId(currentScheme);
  appearanceForm->addRow(QString(), m_schemePreview);

  m_styleCombo = new QComboBox(appearanceGroup);
  m_styleCombo->addItem(QStringLiteral("System Default"), QString());
  const QStringList styles = QStyleFactory::keys();
  for (const QString &s : styles) {
    m_styleCombo->addItem(s, s);
  }
  if (!m_config.qtStyleName.isEmpty()) {
    int idx = m_styleCombo->findData(m_config.qtStyleName);
    if (idx < 0) {
      m_styleCombo->addItem(m_config.qtStyleName, m_config.qtStyleName);
      idx = m_styleCombo->count() - 1;
    }
    m_styleCombo->setCurrentIndex(idx);
  }
  appearanceForm->addRow(QStringLiteral("Qt style:"), m_styleCombo);
  layout->addWidget(appearanceGroup);

  /* TMDB */
  auto *tmdbGroup = new QGroupBox(QStringLiteral("TMDB"), this);
  auto *tmdbForm = new QFormLayout(tmdbGroup);
  tmdbForm->setSpacing(8);

  m_apiKeyEdit = new QLineEdit(tmdbGroup);
  m_apiKeyEdit->setPlaceholderText(QStringLiteral("Enter your TMDB API key"));
  m_apiKeyEdit->setText(m_config.tmdbApiKey);
  tmdbForm->addRow(QStringLiteral("API Key:"), m_apiKeyEdit);

  m_languageEdit = new QLineEdit(tmdbGroup);
  m_languageEdit->setPlaceholderText(
      QStringLiteral("Metadata language code (e.g., en-US, es-ES, fr-FR)"));
  m_languageEdit->setText(
      m_config.tmdbLanguage.isEmpty()
          ? QString::fromLatin1(kTmdbDefaultLanguage)
          : m_config.tmdbLanguage);
  tmdbForm->addRow(QStringLiteral("Language:"), m_languageEdit);
  layout->addWidget(tmdbGroup);

  /* Video Player */
  auto *playerGroup = new QGroupBox(QStringLiteral("Video Player"), this);
  auto *playerLayout = new QVBoxLayout(playerGroup);
  m_playerEdit = new QLineEdit(playerGroup);
  m_playerEdit->setPlaceholderText(
      QStringLiteral("Command to launch video player (e.g., mpv, vlc)"));
  m_playerEdit->setText(m_config.playerCommand);
  playerLayout->addWidget(m_playerEdit);
  layout->addWidget(playerGroup);

  /* Library Paths */
  auto *libGroup = new QGroupBox(QStringLiteral("Library Paths"), this);
  auto *libLayout = new QVBoxLayout(libGroup);
  libLayout->setSpacing(8);

  m_libraryList = new QListWidget(libGroup);
  m_libraryList->setSelectionMode(QAbstractItemView::SingleSelection);
  m_libraryList->setMinimumHeight(72);
  m_libraryList->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
  for (const QString &path : m_config.libraryPaths) {
    m_libraryList->addItem(path);
  }
  libLayout->addWidget(m_libraryList, 1);

  auto *libBtnRow = new QHBoxLayout();
  auto *addBtn = new QPushButton(QStringLiteral("Add Folder..."), libGroup);
  auto *removeBtn = new QPushButton(QStringLiteral("Remove Selected"), libGroup);
  libBtnRow->addWidget(addBtn);
  libBtnRow->addWidget(removeBtn);
  libBtnRow->addStretch(1);
  libLayout->addLayout(libBtnRow);
  layout->addWidget(libGroup, 1);

  /* Save / Cancel */
  auto *btnRow = new QHBoxLayout();
  btnRow->addStretch(1);
  auto *cancelBtn = new QPushButton(QStringLiteral("Cancel"), this);
  auto *saveBtn = new QPushButton(QStringLiteral("Save"), this);
  saveBtn->setDefault(true);
  btnRow->addWidget(cancelBtn);
  btnRow->addWidget(saveBtn);
  layout->addLayout(btnRow);

  connect(m_schemeCombo, &QComboBox::currentIndexChanged, this,
          &SettingsDialog::onAppearanceChanged);
  connect(m_styleCombo, &QComboBox::currentIndexChanged, this,
          &SettingsDialog::onAppearanceChanged);
  connect(addBtn, &QPushButton::clicked, this,
          &SettingsDialog::onAddFolderClicked);
  connect(removeBtn, &QPushButton::clicked, this,
          &SettingsDialog::onRemoveFolderClicked);
  connect(saveBtn, &QPushButton::clicked, this,
          &SettingsDialog::onSaveClicked);
  connect(cancelBtn, &QPushButton::clicked, this, &SettingsDialog::reject);
}

void SettingsDialog::onAppearanceChanged() {
  const QString schemeId =
      theme::normalizeSchemeId(m_schemeCombo->currentData().toString());
  m_schemePreview->setSchemeId(schemeId);

  Config previewCfg = m_config;
  previewCfg.colorScheme = schemeId;
  previewCfg.themePreference = theme::legacyThemePreferenceForScheme(schemeId);
  previewCfg.qtStyleName = m_styleCombo->currentData().toString();
  theme::apply(previewCfg);
  emit themePreviewChanged();
}

void SettingsDialog::reject() {
  /* Revert live theme preview if user cancels */
  theme::apply(m_originalConfig);
  emit themePreviewChanged();
  QDialog::reject();
}

void SettingsDialog::onAddFolderClicked() {
  const QString folder = QFileDialog::getExistingDirectory(
      this, QStringLiteral("Select Film Directory"));
  if (folder.isEmpty() || m_config.hasLibraryPath(folder)) {
    return;
  }

  m_config.addLibraryPath(folder);
  m_libraryList->addItem(folder);
  m_addedPaths.append(folder);
}

void SettingsDialog::onRemoveFolderClicked() {
  QListWidgetItem *item = m_libraryList->currentItem();
  if (!item) {
    return;
  }
  const QString path = item->text();
  m_config.removeLibraryPath(path);
  m_addedPaths.removeAll(path);
  delete item;
}

void SettingsDialog::onSaveClicked() {
  const QString schemeId =
      theme::normalizeSchemeId(m_schemeCombo->currentData().toString());
  m_config.colorScheme = schemeId;
  m_config.themePreference = theme::legacyThemePreferenceForScheme(schemeId);
  m_config.qtStyleName = m_styleCombo->currentData().toString();

  const QString apiKey = m_apiKeyEdit->text().trimmed();
  if (!apiKey.isEmpty() || m_config.tmdbApiKey.isEmpty()) {
    m_config.tmdbApiKey = apiKey;
  }
  m_config.setTmdbLanguage(m_languageEdit->text());

  const QString playerCmd = m_playerEdit->text().trimmed();
  if (!playerCmd.isEmpty()) {
    m_config.playerCommand = playerCmd;
  }

  accept();
}

} // namespace reelvault

#pragma once

#include "config.h"
#include <QDialog>
#include <QStringList>

class QComboBox;
class QLineEdit;
class QListWidget;

namespace reelvault {

class SchemePreviewWidget;

class SettingsDialog : public QDialog {
  Q_OBJECT

public:
  explicit SettingsDialog(const Config &config, QWidget *parent = nullptr);

  Config updatedConfig() const { return m_config; }
  QStringList addedPaths() const { return m_addedPaths; }

signals:
  void themePreviewChanged();

protected:
  void reject() override;

private slots:
  void onAppearanceChanged();
  void onAddFolderClicked();
  void onRemoveFolderClicked();
  void onSaveClicked();

private:
  Config m_originalConfig;
  Config m_config;
  QStringList m_addedPaths;

  QComboBox *m_schemeCombo = nullptr;
  SchemePreviewWidget *m_schemePreview = nullptr;
  QComboBox *m_styleCombo = nullptr;
  QLineEdit *m_apiKeyEdit = nullptr;
  QLineEdit *m_languageEdit = nullptr;
  QLineEdit *m_playerEdit = nullptr;
  QListWidget *m_libraryList = nullptr;
};

} // namespace reelvault

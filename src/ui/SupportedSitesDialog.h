#pragma once

#include <QDialog>
#include <QTableWidget>
#include <QLineEdit>
#include <QVBoxLayout>
#include <QMap>
#include <QString>
#include <QStringList>

class ConfigManager;

class SupportedSitesDialog : public QDialog {
    Q_OBJECT
public:
    explicit SupportedSitesDialog(ConfigManager *configManager, QWidget* parent = nullptr);

signals:
    void navigateToExternalTools();

private slots:
    void filterSites(const QString& text);

private:
    void loadExtractors();
    void populateTable();
    QStringList missingGalleryTools() const;

    QLineEdit* m_searchBox;
    QTableWidget* m_tableWidget;
    ConfigManager *m_configManager;
    
    // Maps domain to an integer flag: 1 = Video/Audio, 2 = Gallery, 3 = Both
    QMap<QString, int> m_domainMap; 
};

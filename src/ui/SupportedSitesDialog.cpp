#include "SupportedSitesDialog.h"
#include "core/ConfigManager.h"
#include "core/ProcessUtils.h"
#include <QHeaderView>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QCoreApplication>
#include <QLabel>
#include <QDir>
#include <QHBoxLayout>
#include <QPushButton>

SupportedSitesDialog::SupportedSitesDialog(ConfigManager *configManager, QWidget* parent)
    : QDialog(parent), m_configManager(configManager) {
    setWindowTitle(tr("Supported Sites"));
    resize(600, 700);

    auto* layout = new QVBoxLayout(this);

    auto* descLabel = new QLabel(tr("Search for a domain to see what type of media can be downloaded:"), this);
    layout->addWidget(descLabel);

    auto *galleryHelpLayout = new QHBoxLayout();
    auto *galleryHelpLabel = new QLabel(this);
    galleryHelpLabel->setWordWrap(true);
    galleryHelpLabel->setTextFormat(Qt::RichText);
    const QStringList missingTools = missingGalleryTools();
    if (missingTools.isEmpty()) {
        galleryHelpLabel->setText(tr("<b>Image Gallery sites:</b> Select Gallery to download images. "
                                     "Gallery downloads use gallery-dl, FFmpeg, and FFprobe."));
    } else {
        galleryHelpLabel->setText(tr("<b>Image Gallery sites:</b> These downloads need gallery-dl, FFmpeg, "
                                     "and FFprobe. Missing on this computer: <b>%1</b>. "
                                     "Set them up before starting a gallery download.")
                                      .arg(missingTools.join(QStringLiteral(", ")).toHtmlEscaped()));
    }
    galleryHelpLayout->addWidget(galleryHelpLabel, 1);
    auto *toolsButton = new QPushButton(
        missingTools.isEmpty() ? tr("Manage Tools") : tr("Set Up Missing Tools"), this);
    toolsButton->setObjectName(QStringLiteral("supportedSitesToolsButton"));
    toolsButton->setAccessibleName(tr("Open External Tools to set up gallery download requirements"));
    toolsButton->setToolTip(tr("Open Advanced Settings → External Tools, where you can install or configure the required tools."));
    connect(toolsButton, &QPushButton::clicked, this, [this]() {
        emit navigateToExternalTools();
        accept();
    });
    galleryHelpLayout->addWidget(toolsButton);
    layout->addLayout(galleryHelpLayout);

    m_searchBox = new QLineEdit(this);
    m_searchBox->setPlaceholderText(tr("Search domains (e.g. youtube.com, deviantart)..."));
    m_searchBox->setClearButtonEnabled(true);
    layout->addWidget(m_searchBox);

    m_tableWidget = new QTableWidget(0, 2, this);
    m_tableWidget->setHorizontalHeaderLabels({tr("Domain"), tr("Supported Media")});
    m_tableWidget->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_tableWidget->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    m_tableWidget->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_tableWidget->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_tableWidget->setAlternatingRowColors(true);
    m_tableWidget->verticalHeader()->setVisible(false);
    layout->addWidget(m_tableWidget);

    connect(m_searchBox, &QLineEdit::textChanged, this, &SupportedSitesDialog::filterSites);

    loadExtractors();
    populateTable();
}

QStringList SupportedSitesDialog::missingGalleryTools() const {
    QStringList missing;
    if (!m_configManager) {
        return missing;
    }
    const QStringList required = {QStringLiteral("gallery-dl"), QStringLiteral("ffmpeg"),
                                  QStringLiteral("ffprobe")};
    for (const QString &name : required) {
        const auto binary = ProcessUtils::findBinary(name, m_configManager);
        if (binary.source == QStringLiteral("Not Found")
            || binary.source == QStringLiteral("Invalid Custom")) {
            missing << name;
        }
    }
    return missing;
}

void SupportedSitesDialog::loadExtractors() {
    auto parseFile = [this](const QString& fileName, int flag) {
        QFile file(QDir(QCoreApplication::applicationDirPath()).filePath(fileName));
        if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
            return;
        }
        QJsonParseError parseError;
        QJsonDocument doc = QJsonDocument::fromJson(file.readAll(), &parseError);
        if (parseError.error == QJsonParseError::NoError && doc.isObject()) {
            QJsonObject root = doc.object();
            for (auto it = root.begin(); it != root.end(); ++it) {
                if (it.value().isObject()) {
                    QJsonObject extObj = it.value().toObject();
                    if (extObj.contains(QStringLiteral("domains")) && extObj.value(QStringLiteral("domains")).isArray()) {
                        for (const QJsonValue& val : extObj.value(QStringLiteral("domains")).toArray()) {
                            if (val.isString()) {
                                m_domainMap[val.toString()] |= flag; // Automatically alphabetized by QMap
                            }
                        }
                    }
                }
            }
        }
    };

    parseFile(QStringLiteral("extractors_yt-dlp.json"), 1);
    parseFile(QStringLiteral("extractors_gallery-dl.json"), 2);
}

void SupportedSitesDialog::populateTable() {
    m_tableWidget->setUpdatesEnabled(false);
    m_tableWidget->setRowCount(m_domainMap.size());
    int row = 0;
    for (auto it = m_domainMap.begin(); it != m_domainMap.end(); ++it) {
        m_tableWidget->setItem(row, 0, new QTableWidgetItem(it.key()));
        
        QString typeStr = (it.value() == 3) ? tr("Video/Audio, Image Gallery") : 
                          (it.value() == 2) ? tr("Image Gallery") : tr("Video/Audio");
        m_tableWidget->setItem(row, 1, new QTableWidgetItem(typeStr));
        row++;
    }
    m_tableWidget->setUpdatesEnabled(true);
}

void SupportedSitesDialog::filterSites(const QString& text) {
    for (int i = 0; i < m_tableWidget->rowCount(); ++i) {
        QTableWidgetItem* item = m_tableWidget->item(i, 0);
        if (item) {
            bool match = item->text().contains(text, Qt::CaseInsensitive);
            m_tableWidget->setRowHidden(i, !match);
        }
    }
}

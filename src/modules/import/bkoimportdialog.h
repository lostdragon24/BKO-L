#ifndef BKOIMPORTDIALOG_H
#define BKOIMPORTDIALOG_H

#include <QDialog>
#include <QString>
#include <memory>

class QLineEdit;
class QLabel;
class QTableWidget;
class QCheckBox;
class QProgressBar;
class QTextEdit;
class QPushButton;
class BkoSource;

/** Диалог импорта данных из legacy-базы BKO. */
class BkoImportDialog : public QDialog
{
    Q_OBJECT

public:
    explicit BkoImportDialog(QWidget *parent = nullptr);
    ~BkoImportDialog() override;

    QString sourcePath() const;
    bool importPerformed() const { return m_importPerformed; }

private slots:
    void browse();
    void openSource();
    void runImport();
    void updateImportButton();

private:
    void buildUi();
    void showSourceInfo();
    void setBusy(bool busy);

    QLineEdit *m_pathEdit = nullptr;
    QPushButton *m_browseBtn = nullptr;
    QPushButton *m_openBtn = nullptr;
    QLabel *m_sourceLabel = nullptr;
    QTableWidget *m_tablesTable = nullptr;

    QCheckBox *m_directoriesCheck = nullptr;
    QCheckBox *m_equipmentCheck = nullptr;
    QCheckBox *m_componentsCheck = nullptr;
    QCheckBox *m_movementsCheck = nullptr;
    QCheckBox *m_repairsCheck = nullptr;
    QCheckBox *m_cartridgesCheck = nullptr;
    QCheckBox *m_softwareCheck = nullptr;
    QCheckBox *m_warehouseCheck = nullptr;
    // дозаполнение legacy-таблиц BKO.
    QCheckBox *m_usersCheck = nullptr;
    QCheckBox *m_notesCheck = nullptr;
    QCheckBox *m_guaranteesCheck = nullptr;
    QCheckBox *m_componentWarrantyCheck = nullptr;
    QCheckBox *m_netPortsCheck = nullptr;
    QCheckBox *m_repairEventsCheck = nullptr;
    QCheckBox *m_cableCheck = nullptr;
    QCheckBox *m_pprCheck = nullptr;
    QCheckBox *m_encodingCheck = nullptr;

    QProgressBar *m_progress = nullptr;
    QTextEdit *m_log = nullptr;
    QPushButton *m_importBtn = nullptr;
    QPushButton *m_closeBtn = nullptr;

    std::shared_ptr<BkoSource> m_source;
    bool m_importPerformed = false;
};

#endif // BKOIMPORTDIALOG_H

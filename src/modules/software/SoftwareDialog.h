#ifndef SOFTWAREDIALOG_H
#define SOFTWAREDIALOG_H

#include <QDialog>
#include <QString>

class QTabWidget;
class QTableWidget;
class QLineEdit;
class QComboBox;

/**
 * Модуль учёта программного обеспечения.
 *
 * Вкладка Каталог ПО работает с таблицей software_catalog,
 * вкладка Установленное ПО - с software_installations (JOIN equipment).
 */
class SoftwareDialog : public QDialog
{
    Q_OBJECT

public:
    explicit SoftwareDialog(QWidget *parent = nullptr);

private slots:
    void reloadAll();
    void loadCatalog();
    void loadInstallations();

    void addCatalogItem();
    void editCatalogItem();
    void deleteCatalogItem();
    void exportCatalogCsv();

    void addInstallation();
    void editInstallation();
    void deleteInstallation();
    void exportInstallationsCsv();

private:
    void setupUi();
    void fillEquipmentFilter();
    QString selectedId(QTableWidget *table) const;

    QTabWidget *m_tabs = nullptr;

    QTableWidget *m_catalogTable = nullptr;
    QTableWidget *m_installTable = nullptr;

    QLineEdit *m_installSearch = nullptr;
    QComboBox *m_installEquipmentFilter = nullptr;

    bool m_loading = false;
};

#endif // SOFTWAREDIALOG_H

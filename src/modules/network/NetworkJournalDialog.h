#ifndef NETWORKJOURNALDIALOG_H
#define NETWORKJOURNALDIALOG_H

// Модуль кабельного журнала (СКС).
// Таблица cable_journal с JOIN на equipment (колонка СВТ).

#include <QDialog>
#include <QString>

class QLineEdit;
class QPushButton;
class QTableWidget;

class NetworkJournalDialog : public QDialog
{
    Q_OBJECT

public:
    explicit NetworkJournalDialog(QWidget *parent = nullptr);

private slots:
    void loadData();
    void applyFilter(const QString &text);
    void addRecord();
    void editRecord();
    void removeRecord();
    void exportCsv();

private:
    void setupUi();
    void fillTable(const QString &filter);
    QString selectedRecordId() const;

    QLineEdit    *m_search      = nullptr;
    QTableWidget *m_table       = nullptr;
    QPushButton  *m_btnAdd      = nullptr;
    QPushButton  *m_btnEdit     = nullptr;
    QPushButton  *m_btnRemove   = nullptr;
    QPushButton  *m_btnRefresh  = nullptr;
    QPushButton  *m_btnExport   = nullptr;
};

#endif // NETWORKJOURNALDIALOG_H

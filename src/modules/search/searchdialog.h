#ifndef SEARCHDIALOG_H
#define SEARCHDIALOG_H

#include <QDialog>
#include <QString>

class QLineEdit;
class QComboBox;
class QCheckBox;
class QTableWidget;

/**
 * Глобальный поиск по технике (аналог legacy frmSearch).
 * Ищет по наименованию, инвентарному/серийному номеру, сетевому имени,
 * IP/MAC, ответственному и локации. Двойной клик - выбор записи.
 */
class SearchDialog : public QDialog
{
    Q_OBJECT
public:
    explicit SearchDialog(QWidget *parent = nullptr);

    QString selectedEquipmentId() const { return m_selectedId; }
    QString selectedEquipmentName() const { return m_selectedName; }

private slots:
    void runSearch();
    void onRowDoubleClicked(int row, int column);

private:
    void setupUi();

    QLineEdit*    m_query = nullptr;
    QComboBox*    m_type = nullptr;
    QComboBox*    m_location = nullptr;
    QCheckBox*    m_onlyActive = nullptr;
    QTableWidget* m_table = nullptr;

    QString m_selectedId;
    QString m_selectedName;
};

#endif // SEARCHDIALOG_H

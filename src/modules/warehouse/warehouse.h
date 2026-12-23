#ifndef WAREHOUSE_H
#define WAREHOUSE_H

// Модуль 'Склад и акты' (перенос legacy frmSclad / frmSclad_ADD / frmSclad_treb /
// frmAct_Treb / frmACT_OS / frm_os3 / frmTreb_Act_treb).
//
// Канонические таблицы: warehouse_items, warehouse_requests,
// warehouse_request_lines, acts (одна таблица с полем act_type:
// 'commissioning' | 'write_off' | 'requirement').

#include <QDialog>

class QTabWidget;
class QTableWidget;
class QLineEdit;
class QComboBox;
class QDateEdit;
class QDoubleSpinBox;
class QSpinBox;
class QTextEdit;

// ---------------------------------------------------------------------
// Диалог добавления/правки позиции склада (аналог frmSclad_ADD)
// ---------------------------------------------------------------------
class WarehouseItemDialog : public QDialog
{
    Q_OBJECT
public:
    explicit WarehouseItemDialog(QWidget *parent = nullptr);

    // Загрузить существующую позицию по id (режим редактирования).
    void loadItem(const QString &id);
    QString itemId() const { return m_id; }

private slots:
    void onAccept();

private:
    QString m_id;               // пусто = создание новой записи

    QLineEdit *m_name;
    QLineEdit *m_category;
    QLineEdit *m_model;
    QComboBox *m_manufacturer;
    QLineEdit *m_serial;
    QDoubleSpinBox *m_quantity;
    QDoubleSpinBox *m_price;
    QDateEdit *m_receiptDate;
    QLineEdit *m_invoice;
    QComboBox *m_location;
    QTextEdit *m_notes;
};

// ---------------------------------------------------------------------
// Диалог добавления/правки требования (аналог frmSclad_treb / frmTreb_Act_treb)
// ---------------------------------------------------------------------
class WarehouseRequestDialog : public QDialog
{
    Q_OBJECT
public:
    explicit WarehouseRequestDialog(QWidget *parent = nullptr);

    void loadRequest(const QString &id);
    QString requestId() const { return m_id; }

private slots:
    void onAccept();

private:
    QString m_id;

    QLineEdit *m_number;
    QDateEdit *m_date;
    QComboBox *m_responsible;
    QLineEdit *m_department;
    QTextEdit *m_notes;
};

// ---------------------------------------------------------------------
// Диалог добавления/правки строки требования
// ---------------------------------------------------------------------
class RequestLineDialog : public QDialog
{
    Q_OBJECT
public:
    explicit RequestLineDialog(QWidget *parent = nullptr);

    void loadLine(const QString &id);
    QString lineId() const { return m_id; }
    void setRequestId(const QString &id) { m_requestId = id; }

private slots:
    void onAccept();

private:
    QString m_id;
    QString m_requestId;

    QComboBox *m_item;
    QLineEdit *m_itemName;
    QDoubleSpinBox *m_quantity;
    QDoubleSpinBox *m_price;
    QTextEdit *m_notes;
};

// ---------------------------------------------------------------------
// Диалог добавления/правки акта (аналог frmACT_OS / frm_os3 / frmAct_Treb)
// ---------------------------------------------------------------------
class ActDialog : public QDialog
{
    Q_OBJECT
public:
    explicit ActDialog(QWidget *parent = nullptr);

    void loadAct(const QString &id);
    void setActType(const QString &type);
    QString actId() const { return m_id; }

private slots:
    void onAccept();

private:
    QString m_id;

    QLineEdit *m_number;
    QComboBox *m_actType;
    QDateEdit *m_date;
    QLineEdit *m_department;
    QLineEdit *m_model;
    QLineEdit *m_inventory;
    QDoubleSpinBox *m_price;
    QComboBox *m_supplier;
    QLineEdit *m_issueYear;
    QLineEdit *m_orderNumber;
    QDateEdit *m_orderDate;
    QTextEdit *m_notes;
};

// ---------------------------------------------------------------------
// Главный диалог модуля - вкладки 'Склад', 'Требования', 'Акты'
// ---------------------------------------------------------------------
class WarehouseDialog : public QDialog
{
    Q_OBJECT
public:
    explicit WarehouseDialog(QWidget *parent = nullptr);

private slots:
    // --- вкладка 'Склад' ---
    void reloadItems();
    void addItem();
    void editItem();
    void deleteItem();
    void exportItemsCsv();

    // --- вкладка 'Требования' ---
    void reloadRequests();
    void addRequest();
    void editRequest();
    void deleteRequest();
    void exportRequestsCsv();
    void onRequestSelected();
    void reloadRequestLines();
    void addRequestLine();
    void editRequestLine();
    void deleteRequestLine();

    // --- вкладка 'Акты' ---
    void reloadActs();
    void addAct();
    void editAct();
    void deleteAct();
    void exportActsCsv();

private:
    void buildItemsTab(QTabWidget *tabs);
    void buildRequestsTab(QTabWidget *tabs);
    void buildActsTab(QTabWidget *tabs);

    QString currentId(QTableWidget *table) const;
    int currentRow(QTableWidget *table) const;

    QString selectedRequestId() const;

    // --- виджеты вкладки 'Склад' ---
    QTableWidget *m_itemsTable;

    // --- виджеты вкладки 'Требования' ---
    QTableWidget *m_requestsTable;
    QTableWidget *m_linesTable;

    // --- виджеты вкладки 'Акты' ---
    QComboBox *m_actFilter;
    QTableWidget *m_actsTable;
};

#endif // WAREHOUSE_H

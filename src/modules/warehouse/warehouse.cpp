#include "warehouse.h"

#include <QTabWidget>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QFormLayout>
#include <QGroupBox>
#include <QLabel>
#include <QLineEdit>
#include <QComboBox>
#include <QDateEdit>
#include <QDoubleSpinBox>
#include <QTextEdit>
#include <QPushButton>
#include <QTableWidget>
#include <QHeaderView>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QMessageBox>
#include <QTableWidgetItem>
#include <QDate>
#include <QFile>
#include <QTextStream>
#include <QSqlQuery>
#include <QVariant>
#include <QStringConverter>

#include "database/db_utils.h"
#include "database/databasemanager.h"
#include "database/dbquery.h"

namespace {

// Человекочитаемые названия типов актов.
QString actTypeTitle(const QString &type)
{
    if (type == QLatin1String("commissioning"))
        return QStringLiteral("Ввод в эксплуатацию");
    if (type == QLatin1String("write_off"))
        return QStringLiteral("Списание");
    if (type == QLatin1String("requirement"))
        return QStringLiteral("Требование");
    return type;
}

// Экранирование значения для CSV.
QString csvField(const QString &value)
{
    QString v = value;
    v.replace(QLatin1Char('"'), QLatin1String("\"\""));
    if (v.contains(QLatin1Char(';')) || v.contains(QLatin1Char('"')) || v.contains(QLatin1Char('\n')))
        v = QLatin1Char('"') + v + QLatin1Char('"');
    return v;
}

// Экспорт таблицы в CSV (с BOM, чтобы Excel корректно открывал UTF-8).
void exportTableToCsv(QWidget *parent, QTableWidget *table, const QString &title)
{
    if (!table || table->rowCount() == 0) {
        QMessageBox::information(parent, QStringLiteral("Экспорт"),
                                 QStringLiteral("Нет данных для экспорта."));
        return;
    }
    const QString path = QFileDialog::getSaveFileName(
        parent, QStringLiteral("Сохранить в CSV"),
        title + QStringLiteral(".csv"), QStringLiteral("CSV (*.csv)"));
    if (path.isEmpty())
        return;

    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        dbu::showError(parent, QStringLiteral("Не удалось открыть файл:\n") + path);
        return;
    }
    QTextStream out(&file);
    out.setEncoding(QStringConverter::Utf8);
    out << QChar(0xFEFF); // BOM

    QStringList headers;
    for (int c = 0; c < table->columnCount(); ++c)
        headers << csvField(table->horizontalHeaderItem(c) ? table->horizontalHeaderItem(c)->text() : QString());
    out << headers.join(QLatin1Char(';')) << '\n';

    for (int r = 0; r < table->rowCount(); ++r) {
        QStringList cells;
        for (int c = 0; c < table->columnCount(); ++c) {
            QTableWidgetItem *it = table->item(r, c);
            cells << csvField(it ? it->text() : QString());
        }
        out << cells.join(QLatin1Char(';')) << '\n';
    }
    file.close();
    QMessageBox::information(parent, QStringLiteral("Экспорт"),
                             QStringLiteral("Данные сохранены в файл:\n") + path);
}

// Создать нередактируемый элемент таблицы.
QTableWidgetItem *roItem(const QString &text)
{
    QTableWidgetItem *it = new QTableWidgetItem(text);
    it->setFlags(it->flags() & ~Qt::ItemIsEditable);
    return it;
}

} // namespace

// =====================================================================
// WarehouseItemDialog - позиция склада
// =====================================================================
WarehouseItemDialog::WarehouseItemDialog(QWidget *parent)
    : QDialog(parent), m_id()
{
    setWindowTitle(QStringLiteral("Позиция склада"));
    resize(460, 520);

    m_name = new QLineEdit(this);
    m_category = new QLineEdit(this);
    m_model = new QLineEdit(this);
    m_manufacturer = new QComboBox(this);
    m_serial = new QLineEdit(this);
    m_quantity = new QDoubleSpinBox(this);
    m_quantity->setMaximum(1000000);
    m_quantity->setDecimals(2);
    m_price = new QDoubleSpinBox(this);
    m_price->setMaximum(1000000000);
    m_price->setDecimals(2);
    m_receiptDate = new QDateEdit(QDate::currentDate(), this);
    m_receiptDate->setCalendarPopup(true);
    m_receiptDate->setDisplayFormat(QStringLiteral("dd.MM.yyyy"));
    m_invoice = new QLineEdit(this);
    m_location = new QComboBox(this);
    m_notes = new QTextEdit(this);

    dbu::fillCombo(m_manufacturer,
                   QStringLiteral("SELECT id,name FROM manufacturers ORDER BY name"),
                   {}, QStringLiteral("(не указан)"));
    dbu::fillCombo(m_location,
                   QStringLiteral("SELECT id,name FROM locations ORDER BY name"),
                   {}, QStringLiteral("(не указана)"));

    QFormLayout *form = new QFormLayout;
    form->addRow(QStringLiteral("Наименование*:"), m_name);
    form->addRow(QStringLiteral("Категория:"), m_category);
    form->addRow(QStringLiteral("Модель:"), m_model);
    form->addRow(QStringLiteral("Производитель:"), m_manufacturer);
    form->addRow(QStringLiteral("Серийный номер:"), m_serial);
    form->addRow(QStringLiteral("Количество:"), m_quantity);
    form->addRow(QStringLiteral("Цена:"), m_price);
    form->addRow(QStringLiteral("Дата поступления:"), m_receiptDate);
    form->addRow(QStringLiteral("Номер накладной:"), m_invoice);
    form->addRow(QStringLiteral("Локация:"), m_location);
    form->addRow(QStringLiteral("Примечания:"), m_notes);

    QDialogButtonBox *buttons = new QDialogButtonBox(
        QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    buttons->button(QDialogButtonBox::Ok)->setText(QStringLiteral("Сохранить"));
    buttons->button(QDialogButtonBox::Cancel)->setText(QStringLiteral("Отмена"));
    connect(buttons, &QDialogButtonBox::accepted, this, &WarehouseItemDialog::onAccept);
    connect(buttons, &QDialogButtonBox::rejected, this, &WarehouseItemDialog::reject);

    QVBoxLayout *layout = new QVBoxLayout(this);
    layout->addLayout(form);
    layout->addWidget(buttons);
}

void WarehouseItemDialog::loadItem(const QString &id)
{
    m_id = id;
    DbQuery q = dbu::select(
        QStringLiteral("SELECT name,category,model,manufacturer_id,serial_number,quantity,"
                       "price,receipt_date,invoice_number,location_id,notes "
                       "FROM warehouse_items WHERE id=?"),
        {id});
    if (!q.next())
        return;

    m_name->setText(q.value(0).toString());
    m_category->setText(q.value(1).toString());
    m_model->setText(q.value(2).toString());
    int mi = m_manufacturer->findData(q.value(3));
    m_manufacturer->setCurrentIndex(mi < 0 ? 0 : mi);
    m_serial->setText(q.value(4).toString());
    m_quantity->setValue(q.value(5).toDouble());
    m_price->setValue(q.value(6).toDouble());
    if (!q.value(7).toString().isEmpty())
        m_receiptDate->setDate(QDate::fromString(q.value(7).toString(), Qt::ISODate));
    m_invoice->setText(q.value(8).toString());
    int li = m_location->findData(q.value(9));
    m_location->setCurrentIndex(li < 0 ? 0 : li);
    m_notes->setPlainText(q.value(10).toString());
}

void WarehouseItemDialog::onAccept()
{
    if (m_name->text().trimmed().isEmpty()) {
        dbu::showError(this, QStringLiteral("Укажите наименование позиции."));
        return;
    }

    const QString name = m_name->text().trimmed();
    const QString category = m_category->text().trimmed();
    const QString model = m_model->text().trimmed();
    const QVariant manufacturer = m_manufacturer->currentData();
    const QString serial = m_serial->text().trimmed();
    const double quantity = m_quantity->value();
    const double price = m_price->value();
    const QString receipt = m_receiptDate->date().toString(Qt::ISODate);
    const QString invoice = m_invoice->text().trimmed();
    const QVariant location = m_location->currentData();
    const QString notes = m_notes->toPlainText().trimmed();

    bool ok;
    if (m_id.isEmpty()) {
        m_id = dbu::uuid();
        ok = dbu::execute(
            QStringLiteral("INSERT INTO warehouse_items "
                           "(id,name,category,model,manufacturer_id,serial_number,quantity,price,"
                           "receipt_date,invoice_number,location_id,notes) "
                           "VALUES (?,?,?,?,?,?,?,?,?,?,?,?)"),
            {m_id, name, category, model, manufacturer, serial, quantity, price,
             receipt, invoice, location, notes});
        if (ok)
            DatabaseManager::instance().logAction(QStringLiteral("create"),
                QStringLiteral("warehouse_item"), m_id, name);
    } else {
        ok = dbu::execute(
            QStringLiteral("UPDATE warehouse_items SET name=?,category=?,model=?,manufacturer_id=?,"
                           "serial_number=?,quantity=?,price=?,receipt_date=?,invoice_number=?,"
                           "location_id=?,notes=? WHERE id=?"),
            {name, category, model, manufacturer, serial, quantity, price,
             receipt, invoice, location, notes, m_id});
        if (ok)
            DatabaseManager::instance().logAction(QStringLiteral("update"),
                QStringLiteral("warehouse_item"), m_id, name);
    }

    if (!ok) {
        dbu::showError(this, QStringLiteral("Не удалось сохранить позицию склада."));
        return;
    }
    accept();
}

// =====================================================================
// WarehouseRequestDialog - требование
// =====================================================================
WarehouseRequestDialog::WarehouseRequestDialog(QWidget *parent)
    : QDialog(parent), m_id()
{
    setWindowTitle(QStringLiteral("Требование"));
    resize(440, 320);

    m_number = new QLineEdit(this);
    m_date = new QDateEdit(QDate::currentDate(), this);
    m_date->setCalendarPopup(true);
    m_date->setDisplayFormat(QStringLiteral("dd.MM.yyyy"));
    m_responsible = new QComboBox(this);
    m_department = new QLineEdit(this);
    m_notes = new QTextEdit(this);

    dbu::fillCombo(m_responsible,
                   QStringLiteral("SELECT id,name FROM responsible_persons ORDER BY name"),
                   {}, QStringLiteral("(не указан)"));

    QFormLayout *form = new QFormLayout;
    form->addRow(QStringLiteral("Номер:"), m_number);
    form->addRow(QStringLiteral("Дата:"), m_date);
    form->addRow(QStringLiteral("Ответственный:"), m_responsible);
    form->addRow(QStringLiteral("Подразделение:"), m_department);
    form->addRow(QStringLiteral("Примечания:"), m_notes);

    QDialogButtonBox *buttons = new QDialogButtonBox(
        QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    buttons->button(QDialogButtonBox::Ok)->setText(QStringLiteral("Сохранить"));
    buttons->button(QDialogButtonBox::Cancel)->setText(QStringLiteral("Отмена"));
    connect(buttons, &QDialogButtonBox::accepted, this, &WarehouseRequestDialog::onAccept);
    connect(buttons, &QDialogButtonBox::rejected, this, &WarehouseRequestDialog::reject);

    QVBoxLayout *layout = new QVBoxLayout(this);
    layout->addLayout(form);
    layout->addWidget(buttons);
}

void WarehouseRequestDialog::loadRequest(const QString &id)
{
    m_id = id;
    DbQuery q = dbu::select(
        QStringLiteral("SELECT number,date,responsible_id,department,notes "
                       "FROM warehouse_requests WHERE id=?"),
        {id});
    if (!q.next())
        return;

    m_number->setText(q.value(0).toString());
    if (!q.value(1).toString().isEmpty())
        m_date->setDate(QDate::fromString(q.value(1).toString(), Qt::ISODate));
    int ri = m_responsible->findData(q.value(2));
    m_responsible->setCurrentIndex(ri < 0 ? 0 : ri);
    m_department->setText(q.value(3).toString());
    m_notes->setPlainText(q.value(4).toString());
}

void WarehouseRequestDialog::onAccept()
{
    const QString number = m_number->text().trimmed();
    const QString date = m_date->date().toString(Qt::ISODate);
    const QVariant responsible = m_responsible->currentData();
    const QString department = m_department->text().trimmed();
    const QString notes = m_notes->toPlainText().trimmed();

    bool ok;
    if (m_id.isEmpty()) {
        m_id = dbu::uuid();
        ok = dbu::execute(
            QStringLiteral("INSERT INTO warehouse_requests "
                           "(id,number,date,responsible_id,department,notes) VALUES (?,?,?,?,?,?)"),
            {m_id, number, date, responsible, department, notes});
        if (ok)
            DatabaseManager::instance().logAction(QStringLiteral("create"),
                QStringLiteral("warehouse_request"), m_id, number);
    } else {
        ok = dbu::execute(
            QStringLiteral("UPDATE warehouse_requests SET number=?,date=?,responsible_id=?,"
                           "department=?,notes=? WHERE id=?"),
            {number, date, responsible, department, notes, m_id});
        if (ok)
            DatabaseManager::instance().logAction(QStringLiteral("update"),
                QStringLiteral("warehouse_request"), m_id, number);
    }

    if (!ok) {
        dbu::showError(this, QStringLiteral("Не удалось сохранить требование."));
        return;
    }
    accept();
}

// =====================================================================
// RequestLineDialog - строка требования
// =====================================================================
RequestLineDialog::RequestLineDialog(QWidget *parent)
    : QDialog(parent), m_id(), m_requestId()
{
    setWindowTitle(QStringLiteral("Строка требования"));
    resize(440, 300);

    m_item = new QComboBox(this);
    m_itemName = new QLineEdit(this);
    m_quantity = new QDoubleSpinBox(this);
    m_quantity->setMaximum(1000000);
    m_quantity->setDecimals(2);
    m_quantity->setValue(1);
    m_price = new QDoubleSpinBox(this);
    m_price->setMaximum(1000000000);
    m_price->setDecimals(2);
    m_notes = new QTextEdit(this);

    dbu::fillCombo(m_item,
                   QStringLiteral("SELECT id,name FROM warehouse_items ORDER BY name"),
                   {}, QStringLiteral("(выбрать со склада)"));

    // Выбор позиции склада подставляет наименование и цену.
    connect(m_item, &QComboBox::currentIndexChanged, this, [this](int) {
        const QVariant id = m_item->currentData();
        if (id.toString().isEmpty())
            return;
        const QVariant name = dbu::scalar(
            QStringLiteral("SELECT name FROM warehouse_items WHERE id=?"), {id});
        const QVariant price = dbu::scalar(
            QStringLiteral("SELECT price FROM warehouse_items WHERE id=?"), {id});
        if (name.isValid())
            m_itemName->setText(name.toString());
        if (price.isValid())
            m_price->setValue(price.toDouble());
    });

    QFormLayout *form = new QFormLayout;
    form->addRow(QStringLiteral("Номенклатура склада:"), m_item);
    form->addRow(QStringLiteral("Наименование*:"), m_itemName);
    form->addRow(QStringLiteral("Количество:"), m_quantity);
    form->addRow(QStringLiteral("Цена:"), m_price);
    form->addRow(QStringLiteral("Примечания:"), m_notes);

    QDialogButtonBox *buttons = new QDialogButtonBox(
        QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    buttons->button(QDialogButtonBox::Ok)->setText(QStringLiteral("Сохранить"));
    buttons->button(QDialogButtonBox::Cancel)->setText(QStringLiteral("Отмена"));
    connect(buttons, &QDialogButtonBox::accepted, this, &RequestLineDialog::onAccept);
    connect(buttons, &QDialogButtonBox::rejected, this, &RequestLineDialog::reject);

    QVBoxLayout *layout = new QVBoxLayout(this);
    layout->addLayout(form);
    layout->addWidget(buttons);
}

void RequestLineDialog::loadLine(const QString &id)
{
    m_id = id;
    DbQuery q = dbu::select(
        QStringLiteral("SELECT request_id,item_id,item_name,quantity,price,notes "
                       "FROM warehouse_request_lines WHERE id=?"),
        {id});
    if (!q.next())
        return;

    m_requestId = q.value(0).toString();
    int ii = m_item->findData(q.value(1));
    m_item->setCurrentIndex(ii < 0 ? 0 : ii);
    m_itemName->setText(q.value(2).toString());
    m_quantity->setValue(q.value(3).toDouble());
    m_price->setValue(q.value(4).toDouble());
    m_notes->setPlainText(q.value(5).toString());
}

void RequestLineDialog::onAccept()
{
    if (m_requestId.isEmpty()) {
        dbu::showError(this, QStringLiteral("Не выбрано требование."));
        return;
    }
    if (m_itemName->text().trimmed().isEmpty()) {
        dbu::showError(this, QStringLiteral("Укажите наименование позиции."));
        return;
    }

    const QVariant itemId = m_item->currentData();
    const QString itemName = m_itemName->text().trimmed();
    const double quantity = m_quantity->value();
    const double price = m_price->value();
    const QString notes = m_notes->toPlainText().trimmed();

    bool ok;
    const bool isNew = m_id.isEmpty();
    if (isNew) {
        m_id = dbu::uuid();
        ok = dbu::execute(
            QStringLiteral("INSERT INTO warehouse_request_lines "
                           "(id,request_id,item_id,item_name,quantity,price,notes) "
                           "VALUES (?,?,?,?,?,?,?)"),
            {m_id, m_requestId, itemId, itemName, quantity, price, notes});
    } else {
        ok = dbu::execute(
            QStringLiteral("UPDATE warehouse_request_lines SET item_id=?,item_name=?,"
                           "quantity=?,price=?,notes=? WHERE id=?"),
            {itemId, itemName, quantity, price, notes, m_id});
    }

    if (!ok) {
        dbu::showError(this, QStringLiteral("Не удалось сохранить строку требования."));
        return;
    }
    DatabaseManager::instance().logAction(isNew ? QStringLiteral("create")
                                                : QStringLiteral("update"),
        QStringLiteral("warehouse_request_line"), m_id, itemName);
    accept();
}

// =====================================================================
// ActDialog - акт (ввод в эксплуатацию / списание / требование)
// =====================================================================
ActDialog::ActDialog(QWidget *parent)
    : QDialog(parent), m_id()
{
    setWindowTitle(QStringLiteral("Акт"));
    resize(500, 560);

    m_number = new QLineEdit(this);
    m_actType = new QComboBox(this);
    m_actType->addItem(QStringLiteral("Ввод в эксплуатацию"), QStringLiteral("commissioning"));
    m_actType->addItem(QStringLiteral("Списание"), QStringLiteral("write_off"));
    m_actType->addItem(QStringLiteral("Требование"), QStringLiteral("requirement"));

    m_date = new QDateEdit(QDate::currentDate(), this);
    m_date->setCalendarPopup(true);
    m_date->setDisplayFormat(QStringLiteral("dd.MM.yyyy"));
    m_department = new QLineEdit(this);
    m_model = new QLineEdit(this);
    m_inventory = new QLineEdit(this);
    m_price = new QDoubleSpinBox(this);
    m_price->setMaximum(1000000000);
    m_price->setDecimals(2);
    m_supplier = new QComboBox(this);
    m_issueYear = new QLineEdit(this);
    m_orderNumber = new QLineEdit(this);
    m_orderDate = new QDateEdit(QDate::currentDate(), this);
    m_orderDate->setCalendarPopup(true);
    m_orderDate->setDisplayFormat(QStringLiteral("dd.MM.yyyy"));
    m_notes = new QTextEdit(this);

    dbu::fillCombo(m_supplier,
                   QStringLiteral("SELECT id,name FROM suppliers ORDER BY name"),
                   {}, QStringLiteral("(не указан)"));

    QFormLayout *form = new QFormLayout;
    form->addRow(QStringLiteral("Номер:"), m_number);
    form->addRow(QStringLiteral("Тип акта:"), m_actType);
    form->addRow(QStringLiteral("Дата:"), m_date);
    form->addRow(QStringLiteral("Подразделение:"), m_department);
    form->addRow(QStringLiteral("Модель:"), m_model);
    form->addRow(QStringLiteral("Инвентарный номер:"), m_inventory);
    form->addRow(QStringLiteral("Стоимость:"), m_price);
    form->addRow(QStringLiteral("Поставщик:"), m_supplier);
    form->addRow(QStringLiteral("Год выпуска:"), m_issueYear);
    form->addRow(QStringLiteral("Номер приказа:"), m_orderNumber);
    form->addRow(QStringLiteral("Дата приказа:"), m_orderDate);
    form->addRow(QStringLiteral("Примечания:"), m_notes);

    QDialogButtonBox *buttons = new QDialogButtonBox(
        QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    buttons->button(QDialogButtonBox::Ok)->setText(QStringLiteral("Сохранить"));
    buttons->button(QDialogButtonBox::Cancel)->setText(QStringLiteral("Отмена"));
    connect(buttons, &QDialogButtonBox::accepted, this, &ActDialog::onAccept);
    connect(buttons, &QDialogButtonBox::rejected, this, &ActDialog::reject);

    QVBoxLayout *layout = new QVBoxLayout(this);
    layout->addLayout(form);
    layout->addWidget(buttons);
}

void ActDialog::setActType(const QString &type)
{
    int idx = m_actType->findData(type);
    if (idx >= 0)
        m_actType->setCurrentIndex(idx);
}

void ActDialog::loadAct(const QString &id)
{
    m_id = id;
    DbQuery q = dbu::select(
        QStringLiteral("SELECT number,act_type,date,department,model,inventory_number,price,"
                       "supplier_id,issue_year,order_number,order_date,notes "
                       "FROM acts WHERE id=?"),
        {id});
    if (!q.next())
        return;

    m_number->setText(q.value(0).toString());
    setActType(q.value(1).toString());
    if (!q.value(2).toString().isEmpty())
        m_date->setDate(QDate::fromString(q.value(2).toString(), Qt::ISODate));
    m_department->setText(q.value(3).toString());
    m_model->setText(q.value(4).toString());
    m_inventory->setText(q.value(5).toString());
    m_price->setValue(q.value(6).toDouble());
    int si = m_supplier->findData(q.value(7));
    m_supplier->setCurrentIndex(si < 0 ? 0 : si);
    m_issueYear->setText(q.value(8).toString());
    m_orderNumber->setText(q.value(9).toString());
    if (!q.value(10).toString().isEmpty())
        m_orderDate->setDate(QDate::fromString(q.value(10).toString(), Qt::ISODate));
    m_notes->setPlainText(q.value(11).toString());
}

void ActDialog::onAccept()
{
    const QString number = m_number->text().trimmed();
    const QString actType = m_actType->currentData().toString();
    const QString date = m_date->date().toString(Qt::ISODate);
    const QString department = m_department->text().trimmed();
    const QString model = m_model->text().trimmed();
    const QString inventory = m_inventory->text().trimmed();
    const double price = m_price->value();
    const QVariant supplier = m_supplier->currentData();
    const QString issueYear = m_issueYear->text().trimmed();
    const QString orderNumber = m_orderNumber->text().trimmed();
    const QString orderDate = m_orderDate->date().toString(Qt::ISODate);
    const QString notes = m_notes->toPlainText().trimmed();

    bool ok;
    if (m_id.isEmpty()) {
        m_id = dbu::uuid();
        ok = dbu::execute(
            QStringLiteral("INSERT INTO acts "
                           "(id,number,act_type,date,department,model,inventory_number,price,"
                           "supplier_id,issue_year,order_number,order_date,notes) "
                           "VALUES (?,?,?,?,?,?,?,?,?,?,?,?,?)"),
            {m_id, number, actType, date, department, model, inventory, price,
             supplier, issueYear, orderNumber, orderDate, notes});
        if (ok)
            DatabaseManager::instance().logAction(QStringLiteral("create"),
                QStringLiteral("act"), m_id, actTypeTitle(actType) + QStringLiteral(" №") + number);
    } else {
        ok = dbu::execute(
            QStringLiteral("UPDATE acts SET number=?,act_type=?,date=?,department=?,model=?,"
                           "inventory_number=?,price=?,supplier_id=?,issue_year=?,order_number=?,"
                           "order_date=?,notes=? WHERE id=?"),
            {number, actType, date, department, model, inventory, price, supplier,
             issueYear, orderNumber, orderDate, notes, m_id});
        if (ok)
            DatabaseManager::instance().logAction(QStringLiteral("update"),
                QStringLiteral("act"), m_id, actTypeTitle(actType) + QStringLiteral(" №") + number);
    }

    if (!ok) {
        dbu::showError(this, QStringLiteral("Не удалось сохранить акт."));
        return;
    }
    accept();
}

// =====================================================================
// WarehouseDialog - главное окно модуля
// =====================================================================
WarehouseDialog::WarehouseDialog(QWidget *parent)
    : QDialog(parent), m_itemsTable(nullptr), m_requestsTable(nullptr),
      m_linesTable(nullptr), m_actFilter(nullptr), m_actsTable(nullptr)
{
    setWindowTitle(QStringLiteral("Склад и акты"));
    resize(1080, 680);

    QTabWidget *tabs = new QTabWidget(this);
    buildItemsTab(tabs);
    buildRequestsTab(tabs);
    buildActsTab(tabs);

    QDialogButtonBox *buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
    buttons->button(QDialogButtonBox::Close)->setText(QStringLiteral("Закрыть"));
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

    QVBoxLayout *layout = new QVBoxLayout(this);
    layout->addWidget(tabs);
    layout->addWidget(buttons);

    reloadItems();
    reloadRequests();
    reloadActs();
}

int WarehouseDialog::currentRow(QTableWidget *table) const
{
    if (!table)
        return -1;
    int row = table->currentRow();
    if (row < 0 && table->rowCount() > 0)
        row = 0;
    return row;
}

QString WarehouseDialog::currentId(QTableWidget *table) const
{
    const int row = currentRow(table);
    if (row < 0)
        return QString();
    QTableWidgetItem *it = table->item(row, 0);
    return it ? it->data(Qt::UserRole).toString() : QString();
}

// ---------------------------------------------------------------------
// Вкладка 'Склад'
// ---------------------------------------------------------------------
void WarehouseDialog::buildItemsTab(QTabWidget *tabs)
{
    m_itemsTable = new QTableWidget(this);
    m_itemsTable->setColumnCount(11);
    m_itemsTable->setHorizontalHeaderLabels({
        QStringLiteral("Наименование"), QStringLiteral("Категория"), QStringLiteral("Модель"),
        QStringLiteral("Производитель"), QStringLiteral("Серийный номер"),
        QStringLiteral("Количество"), QStringLiteral("Цена"),
        QStringLiteral("Дата поступления"), QStringLiteral("Номер накладной"),
        QStringLiteral("Локация"), QStringLiteral("Примечания")});
    m_itemsTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_itemsTable->setSelectionMode(QAbstractItemView::SingleSelection);
    m_itemsTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_itemsTable->horizontalHeader()->setStretchLastSection(true);
    connect(m_itemsTable, &QTableWidget::doubleClicked, this, &WarehouseDialog::editItem);

    QPushButton *btnAdd = new QPushButton(QStringLiteral("Добавить"), this);
    QPushButton *btnEdit = new QPushButton(QStringLiteral("Редактировать"), this);
    QPushButton *btnDel = new QPushButton(QStringLiteral("Удалить"), this);
    QPushButton *btnRefresh = new QPushButton(QStringLiteral("Обновить"), this);
    QPushButton *btnExport = new QPushButton(QStringLiteral("Экспорт CSV"), this);
    connect(btnAdd, &QPushButton::clicked, this, &WarehouseDialog::addItem);
    connect(btnEdit, &QPushButton::clicked, this, &WarehouseDialog::editItem);
    connect(btnDel, &QPushButton::clicked, this, &WarehouseDialog::deleteItem);
    connect(btnRefresh, &QPushButton::clicked, this, &WarehouseDialog::reloadItems);
    connect(btnExport, &QPushButton::clicked, this, &WarehouseDialog::exportItemsCsv);

    QHBoxLayout *toolbar = new QHBoxLayout;
    toolbar->addWidget(btnAdd);
    toolbar->addWidget(btnEdit);
    toolbar->addWidget(btnDel);
    toolbar->addWidget(btnRefresh);
    toolbar->addStretch();
    toolbar->addWidget(btnExport);

    QWidget *page = new QWidget(this);
    QVBoxLayout *pageLayout = new QVBoxLayout(page);
    pageLayout->addLayout(toolbar);
    pageLayout->addWidget(m_itemsTable);
    tabs->addTab(page, QStringLiteral("Склад"));
}

void WarehouseDialog::reloadItems()
{
    m_itemsTable->setRowCount(0);
    DbQuery q = dbu::select(
        QStringLiteral("SELECT w.id,w.name,w.category,w.model,COALESCE(m.name,''),"
                       "w.serial_number,w.quantity,w.price,w.receipt_date,w.invoice_number,"
                       "COALESCE(l.name,''),w.notes "
                       "FROM warehouse_items w "
                       "LEFT JOIN manufacturers m ON m.id=w.manufacturer_id "
                       "LEFT JOIN locations l ON l.id=w.location_id "
                       "ORDER BY w.name"));
    while (q.next()) {
        const int row = m_itemsTable->rowCount();
        m_itemsTable->insertRow(row);
        QTableWidgetItem *idItem = roItem(q.value(1).toString());
        idItem->setData(Qt::UserRole, q.value(0).toString());
        m_itemsTable->setItem(row, 0, idItem);
        m_itemsTable->setItem(row, 1, roItem(q.value(2).toString()));
        m_itemsTable->setItem(row, 2, roItem(q.value(3).toString()));
        m_itemsTable->setItem(row, 3, roItem(q.value(4).toString()));
        m_itemsTable->setItem(row, 4, roItem(q.value(5).toString()));
        m_itemsTable->setItem(row, 5, roItem(q.value(6).toString()));
        m_itemsTable->setItem(row, 6, roItem(QString::number(q.value(7).toDouble(), 'f', 2)));
        m_itemsTable->setItem(row, 7, roItem(q.value(8).toString()));
        m_itemsTable->setItem(row, 8, roItem(q.value(9).toString()));
        m_itemsTable->setItem(row, 9, roItem(q.value(10).toString()));
        m_itemsTable->setItem(row, 10, roItem(q.value(11).toString()));
    }
    m_itemsTable->resizeColumnsToContents();
}

void WarehouseDialog::addItem()
{
    WarehouseItemDialog dlg(this);
    if (dlg.exec() == QDialog::Accepted)
        reloadItems();
}

void WarehouseDialog::editItem()
{
    const QString id = currentId(m_itemsTable);
    if (id.isEmpty()) {
        QMessageBox::information(this, QStringLiteral("Склад"),
                                 QStringLiteral("Выберите позицию для редактирования."));
        return;
    }
    WarehouseItemDialog dlg(this);
    dlg.loadItem(id);
    if (dlg.exec() == QDialog::Accepted)
        reloadItems();
}

void WarehouseDialog::deleteItem()
{
    const QString id = currentId(m_itemsTable);
    if (id.isEmpty()) {
        QMessageBox::information(this, QStringLiteral("Склад"),
                                 QStringLiteral("Выберите позицию для удаления."));
        return;
    }
    if (QMessageBox::question(this, QStringLiteral("Удаление"),
            QStringLiteral("Удалить выбранную позицию склада?")) != QMessageBox::Yes)
        return;

    if (dbu::execute(QStringLiteral("DELETE FROM warehouse_items WHERE id=?"), {id})) {
        DatabaseManager::instance().logAction(QStringLiteral("delete"),
            QStringLiteral("warehouse_item"), id);
        reloadItems();
    } else {
        dbu::showError(this, QStringLiteral("Не удалось удалить позицию."));
    }
}

void WarehouseDialog::exportItemsCsv()
{
    exportTableToCsv(this, m_itemsTable, QStringLiteral("sklad"));
}

// ---------------------------------------------------------------------
// Вкладка 'Требования'
// ---------------------------------------------------------------------
void WarehouseDialog::buildRequestsTab(QTabWidget *tabs)
{
    m_requestsTable = new QTableWidget(this);
    m_requestsTable->setColumnCount(5);
    m_requestsTable->setHorizontalHeaderLabels({
        QStringLiteral("Номер"), QStringLiteral("Дата"), QStringLiteral("Ответственный"),
        QStringLiteral("Подразделение"), QStringLiteral("Примечания")});
    m_requestsTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_requestsTable->setSelectionMode(QAbstractItemView::SingleSelection);
    m_requestsTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_requestsTable->horizontalHeader()->setStretchLastSection(true);
    connect(m_requestsTable, &QTableWidget::itemSelectionChanged,
            this, &WarehouseDialog::onRequestSelected);
    connect(m_requestsTable, &QTableWidget::doubleClicked,
            this, &WarehouseDialog::editRequest);

    QPushButton *btnAdd = new QPushButton(QStringLiteral("Добавить требование"), this);
    QPushButton *btnEdit = new QPushButton(QStringLiteral("Редактировать"), this);
    QPushButton *btnDel = new QPushButton(QStringLiteral("Удалить"), this);
    QPushButton *btnRefresh = new QPushButton(QStringLiteral("Обновить"), this);
    QPushButton *btnExport = new QPushButton(QStringLiteral("Экспорт CSV"), this);
    connect(btnAdd, &QPushButton::clicked, this, &WarehouseDialog::addRequest);
    connect(btnEdit, &QPushButton::clicked, this, &WarehouseDialog::editRequest);
    connect(btnDel, &QPushButton::clicked, this, &WarehouseDialog::deleteRequest);
    connect(btnRefresh, &QPushButton::clicked, this, &WarehouseDialog::reloadRequests);
    connect(btnExport, &QPushButton::clicked, this, &WarehouseDialog::exportRequestsCsv);

    QHBoxLayout *reqToolbar = new QHBoxLayout;
    reqToolbar->addWidget(btnAdd);
    reqToolbar->addWidget(btnEdit);
    reqToolbar->addWidget(btnDel);
    reqToolbar->addWidget(btnRefresh);
    reqToolbar->addStretch();
    reqToolbar->addWidget(btnExport);

    m_linesTable = new QTableWidget(this);
    m_linesTable->setColumnCount(3);
    m_linesTable->setHorizontalHeaderLabels({
        QStringLiteral("Наименование"), QStringLiteral("Количество"), QStringLiteral("Цена")});
    m_linesTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_linesTable->setSelectionMode(QAbstractItemView::SingleSelection);
    m_linesTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_linesTable->horizontalHeader()->setStretchLastSection(true);
    connect(m_linesTable, &QTableWidget::doubleClicked,
            this, &WarehouseDialog::editRequestLine);

    QPushButton *btnLineAdd = new QPushButton(QStringLiteral("Добавить строку"), this);
    QPushButton *btnLineEdit = new QPushButton(QStringLiteral("Редактировать строку"), this);
    QPushButton *btnLineDel = new QPushButton(QStringLiteral("Удалить строку"), this);
    connect(btnLineAdd, &QPushButton::clicked, this, &WarehouseDialog::addRequestLine);
    connect(btnLineEdit, &QPushButton::clicked, this, &WarehouseDialog::editRequestLine);
    connect(btnLineDel, &QPushButton::clicked, this, &WarehouseDialog::deleteRequestLine);

    QHBoxLayout *lineToolbar = new QHBoxLayout;
    lineToolbar->addWidget(btnLineAdd);
    lineToolbar->addWidget(btnLineEdit);
    lineToolbar->addWidget(btnLineDel);
    lineToolbar->addStretch();

    QWidget *page = new QWidget(this);
    QVBoxLayout *pageLayout = new QVBoxLayout(page);
    pageLayout->addLayout(reqToolbar);
    pageLayout->addWidget(m_requestsTable, 3);
    pageLayout->addWidget(new QLabel(QStringLiteral("Строки требования:"), page));
    pageLayout->addLayout(lineToolbar);
    pageLayout->addWidget(m_linesTable, 2);
    tabs->addTab(page, QStringLiteral("Требования"));
}

void WarehouseDialog::reloadRequests()
{
    m_requestsTable->setRowCount(0);
    DbQuery q = dbu::select(
        QStringLiteral("SELECT r.id,r.number,r.date,COALESCE(p.name,''),r.department,r.notes "
                       "FROM warehouse_requests r "
                       "LEFT JOIN responsible_persons p ON p.id=r.responsible_id "
                       "ORDER BY r.date DESC, r.number"));
    while (q.next()) {
        const int row = m_requestsTable->rowCount();
        m_requestsTable->insertRow(row);
        QTableWidgetItem *idItem = roItem(q.value(1).toString());
        idItem->setData(Qt::UserRole, q.value(0).toString());
        m_requestsTable->setItem(row, 0, idItem);
        m_requestsTable->setItem(row, 1, roItem(q.value(2).toString()));
        m_requestsTable->setItem(row, 2, roItem(q.value(3).toString()));
        m_requestsTable->setItem(row, 3, roItem(q.value(4).toString()));
        m_requestsTable->setItem(row, 4, roItem(q.value(5).toString()));
    }
    m_requestsTable->resizeColumnsToContents();
    reloadRequestLines();
}

void WarehouseDialog::addRequest()
{
    WarehouseRequestDialog dlg(this);
    if (dlg.exec() == QDialog::Accepted)
        reloadRequests();
}

void WarehouseDialog::editRequest()
{
    const QString id = currentId(m_requestsTable);
    if (id.isEmpty()) {
        QMessageBox::information(this, QStringLiteral("Требования"),
                                 QStringLiteral("Выберите требование для редактирования."));
        return;
    }
    WarehouseRequestDialog dlg(this);
    dlg.loadRequest(id);
    if (dlg.exec() == QDialog::Accepted)
        reloadRequests();
}

void WarehouseDialog::deleteRequest()
{
    const QString id = currentId(m_requestsTable);
    if (id.isEmpty()) {
        QMessageBox::information(this, QStringLiteral("Требования"),
                                 QStringLiteral("Выберите требование для удаления."));
        return;
    }
    if (QMessageBox::question(this, QStringLiteral("Удаление"),
            QStringLiteral("Удалить выбранное требование вместе со строками?")) != QMessageBox::Yes)
        return;

    if (dbu::execute(QStringLiteral("DELETE FROM warehouse_requests WHERE id=?"), {id})) {
        DatabaseManager::instance().logAction(QStringLiteral("delete"),
            QStringLiteral("warehouse_request"), id);
        reloadRequests();
    } else {
        dbu::showError(this, QStringLiteral("Не удалось удалить требование."));
    }
}

void WarehouseDialog::exportRequestsCsv()
{
    exportTableToCsv(this, m_requestsTable, QStringLiteral("trebovaniya"));
}

QString WarehouseDialog::selectedRequestId() const
{
    return currentId(m_requestsTable);
}

void WarehouseDialog::onRequestSelected()
{
    reloadRequestLines();
}

void WarehouseDialog::reloadRequestLines()
{
    if (!m_linesTable)
        return;
    m_linesTable->setRowCount(0);
    const QString reqId = selectedRequestId();
    if (reqId.isEmpty())
        return;

    DbQuery q = dbu::select(
        QStringLiteral("SELECT id,item_name,quantity,price "
                       "FROM warehouse_request_lines WHERE request_id=? ORDER BY item_name"),
        {reqId});
    while (q.next()) {
        const int row = m_linesTable->rowCount();
        m_linesTable->insertRow(row);
        QTableWidgetItem *idItem = roItem(q.value(1).toString());
        idItem->setData(Qt::UserRole, q.value(0).toString());
        m_linesTable->setItem(row, 0, idItem);
        m_linesTable->setItem(row, 1, roItem(q.value(2).toString()));
        m_linesTable->setItem(row, 2, roItem(QString::number(q.value(3).toDouble(), 'f', 2)));
    }
    m_linesTable->resizeColumnsToContents();
}

void WarehouseDialog::addRequestLine()
{
    const QString reqId = selectedRequestId();
    if (reqId.isEmpty()) {
        QMessageBox::information(this, QStringLiteral("Требования"),
                                 QStringLiteral("Сначала выберите требование."));
        return;
    }
    RequestLineDialog dlg(this);
    dlg.setRequestId(reqId);
    if (dlg.exec() == QDialog::Accepted)
        reloadRequestLines();
}

void WarehouseDialog::editRequestLine()
{
    const QString id = currentId(m_linesTable);
    if (id.isEmpty()) {
        QMessageBox::information(this, QStringLiteral("Строки требования"),
                                 QStringLiteral("Выберите строку для редактирования."));
        return;
    }
    RequestLineDialog dlg(this);
    dlg.loadLine(id);
    if (dlg.exec() == QDialog::Accepted)
        reloadRequestLines();
}

void WarehouseDialog::deleteRequestLine()
{
    const QString id = currentId(m_linesTable);
    if (id.isEmpty()) {
        QMessageBox::information(this, QStringLiteral("Строки требования"),
                                 QStringLiteral("Выберите строку для удаления."));
        return;
    }
    if (QMessageBox::question(this, QStringLiteral("Удаление"),
            QStringLiteral("Удалить выбранную строку требования?")) != QMessageBox::Yes)
        return;

    if (dbu::execute(QStringLiteral("DELETE FROM warehouse_request_lines WHERE id=?"), {id})) {
        DatabaseManager::instance().logAction(QStringLiteral("delete"),
            QStringLiteral("warehouse_request_line"), id);
        reloadRequestLines();
    } else {
        dbu::showError(this, QStringLiteral("Не удалось удалить строку."));
    }
}

// ---------------------------------------------------------------------
// Вкладка 'Акты'
// ---------------------------------------------------------------------
void WarehouseDialog::buildActsTab(QTabWidget *tabs)
{
    m_actFilter = new QComboBox(this);
    m_actFilter->addItem(QStringLiteral("Все"), QString());
    m_actFilter->addItem(QStringLiteral("Ввод в эксплуатацию"), QStringLiteral("commissioning"));
    m_actFilter->addItem(QStringLiteral("Списание"), QStringLiteral("write_off"));
    m_actFilter->addItem(QStringLiteral("Требование"), QStringLiteral("requirement"));
    connect(m_actFilter, &QComboBox::currentIndexChanged, this, &WarehouseDialog::reloadActs);

    QPushButton *btnAdd = new QPushButton(QStringLiteral("Добавить"), this);
    QPushButton *btnEdit = new QPushButton(QStringLiteral("Редактировать"), this);
    QPushButton *btnDel = new QPushButton(QStringLiteral("Удалить"), this);
    QPushButton *btnRefresh = new QPushButton(QStringLiteral("Обновить"), this);
    QPushButton *btnExport = new QPushButton(QStringLiteral("Экспорт CSV"), this);
    connect(btnAdd, &QPushButton::clicked, this, &WarehouseDialog::addAct);
    connect(btnEdit, &QPushButton::clicked, this, &WarehouseDialog::editAct);
    connect(btnDel, &QPushButton::clicked, this, &WarehouseDialog::deleteAct);
    connect(btnRefresh, &QPushButton::clicked, this, &WarehouseDialog::reloadActs);
    connect(btnExport, &QPushButton::clicked, this, &WarehouseDialog::exportActsCsv);

    m_actsTable = new QTableWidget(this);
    m_actsTable->setColumnCount(12);
    m_actsTable->setHorizontalHeaderLabels({
        QStringLiteral("Номер"), QStringLiteral("Тип"), QStringLiteral("Дата"),
        QStringLiteral("Подразделение"), QStringLiteral("Модель"),
        QStringLiteral("Инв. номер"), QStringLiteral("Цена"), QStringLiteral("Поставщик"),
        QStringLiteral("Год выпуска"), QStringLiteral("№ приказа"),
        QStringLiteral("Дата приказа"), QStringLiteral("Примечания")});
    m_actsTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_actsTable->setSelectionMode(QAbstractItemView::SingleSelection);
    m_actsTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_actsTable->horizontalHeader()->setStretchLastSection(true);
    connect(m_actsTable, &QTableWidget::doubleClicked, this, &WarehouseDialog::editAct);

    QHBoxLayout *toolbar = new QHBoxLayout;
    toolbar->addWidget(new QLabel(QStringLiteral("Тип акта:"), this));
    toolbar->addWidget(m_actFilter);
    toolbar->addWidget(btnAdd);
    toolbar->addWidget(btnEdit);
    toolbar->addWidget(btnDel);
    toolbar->addWidget(btnRefresh);
    toolbar->addStretch();
    toolbar->addWidget(btnExport);

    QWidget *page = new QWidget(this);
    QVBoxLayout *pageLayout = new QVBoxLayout(page);
    pageLayout->addLayout(toolbar);
    pageLayout->addWidget(m_actsTable);
    tabs->addTab(page, QStringLiteral("Акты"));
}

void WarehouseDialog::reloadActs()
{
    m_actsTable->setRowCount(0);
    const QString type = m_actFilter ? m_actFilter->currentData().toString() : QString();

    DbQuery q;
    if (type.isEmpty()) {
        q = dbu::select(
            QStringLiteral("SELECT a.id,a.number,a.act_type,a.date,a.department,a.model,"
                           "a.inventory_number,a.price,COALESCE(s.name,''),a.issue_year,"
                           "a.order_number,a.order_date,a.notes "
                           "FROM acts a LEFT JOIN suppliers s ON s.id=a.supplier_id "
                           "ORDER BY a.date DESC, a.number"));
    } else {
        q = dbu::select(
            QStringLiteral("SELECT a.id,a.number,a.act_type,a.date,a.department,a.model,"
                           "a.inventory_number,a.price,COALESCE(s.name,''),a.issue_year,"
                           "a.order_number,a.order_date,a.notes "
                           "FROM acts a LEFT JOIN suppliers s ON s.id=a.supplier_id "
                           "WHERE a.act_type=? "
                           "ORDER BY a.date DESC, a.number"),
            {type});
    }

    while (q.next()) {
        const int row = m_actsTable->rowCount();
        m_actsTable->insertRow(row);
        QTableWidgetItem *idItem = roItem(q.value(1).toString());
        idItem->setData(Qt::UserRole, q.value(0).toString());
        m_actsTable->setItem(row, 0, idItem);
        m_actsTable->setItem(row, 1, roItem(actTypeTitle(q.value(2).toString())));
        m_actsTable->setItem(row, 2, roItem(q.value(3).toString()));
        m_actsTable->setItem(row, 3, roItem(q.value(4).toString()));
        m_actsTable->setItem(row, 4, roItem(q.value(5).toString()));
        m_actsTable->setItem(row, 5, roItem(q.value(6).toString()));
        m_actsTable->setItem(row, 6, roItem(QString::number(q.value(7).toDouble(), 'f', 2)));
        m_actsTable->setItem(row, 7, roItem(q.value(8).toString()));
        m_actsTable->setItem(row, 8, roItem(q.value(9).toString()));
        m_actsTable->setItem(row, 9, roItem(q.value(10).toString()));
        m_actsTable->setItem(row, 10, roItem(q.value(11).toString()));
        m_actsTable->setItem(row, 11, roItem(q.value(12).toString()));
    }
    m_actsTable->resizeColumnsToContents();
}

void WarehouseDialog::addAct()
{
    ActDialog dlg(this);
    if (m_actFilter)
        dlg.setActType(m_actFilter->currentData().toString());
    if (dlg.exec() == QDialog::Accepted)
        reloadActs();
}

void WarehouseDialog::editAct()
{
    const QString id = currentId(m_actsTable);
    if (id.isEmpty()) {
        QMessageBox::information(this, QStringLiteral("Акты"),
                                 QStringLiteral("Выберите акт для редактирования."));
        return;
    }
    ActDialog dlg(this);
    dlg.loadAct(id);
    if (dlg.exec() == QDialog::Accepted)
        reloadActs();
}

void WarehouseDialog::deleteAct()
{
    const QString id = currentId(m_actsTable);
    if (id.isEmpty()) {
        QMessageBox::information(this, QStringLiteral("Акты"),
                                 QStringLiteral("Выберите акт для удаления."));
        return;
    }
    if (QMessageBox::question(this, QStringLiteral("Удаление"),
            QStringLiteral("Удалить выбранный акт?")) != QMessageBox::Yes)
        return;

    if (dbu::execute(QStringLiteral("DELETE FROM acts WHERE id=?"), {id})) {
        DatabaseManager::instance().logAction(QStringLiteral("delete"),
            QStringLiteral("act"), id);
        reloadActs();
    } else {
        dbu::showError(this, QStringLiteral("Не удалось удалить акт."));
    }
}

void WarehouseDialog::exportActsCsv()
{
    exportTableToCsv(this, m_actsTable, QStringLiteral("akty"));
}

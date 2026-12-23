#include "cartridgeeditdialog.h"

#include "database/db_utils.h"
#include "database/databasemanager.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDateEdit>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QSqlQuery>
#include <QSpinBox>
#include <QTextEdit>
#include <QVBoxLayout>
#include "database/dbquery.h"

namespace {

// Пустое значение в комбобоксе сохраняем как NULL.
QVariant idOrNull(QComboBox *combo)
{
    const QString value = combo->currentData().toString();
    return value.isEmpty() ? QVariant() : QVariant(value);
}

// Значения по умолчанию, если справочник dictionaries пуст.
const QStringList &fallbackTypes()
{
    static const QStringList types = {
        QStringLiteral("Струйный"),
        QStringLiteral("Матричный"),
        QStringLiteral("Лазерный"),
        QStringLiteral("Барабан"),
        QStringLiteral("Термо Пленка"),
        QStringLiteral("Фотокондуктор")
    };
    return types;
}

const QStringList &fallbackColors()
{
    static const QStringList colors = {
        QStringLiteral("Чёрный"),
        QStringLiteral("Голубой"),
        QStringLiteral("Пурпурный"),
        QStringLiteral("Жёлтый"),
        QStringLiteral("Триколор")
    };
    return colors;
}

} // namespace

CartridgeEditDialog::CartridgeEditDialog(QWidget *parent, const QString &cartridgeId)
    : QDialog(parent)
    , m_id(cartridgeId)
{
    setWindowTitle(m_id.isEmpty() ? QStringLiteral("Добавление картриджа")
                                  : QStringLiteral("Редактирование картриджа"));
    resize(560, 660);

    buildUi();
    loadCombos();
    if (!m_id.isEmpty())
        loadData();
}

void CartridgeEditDialog::setPresetEquipmentId(const QString &equipmentId)
{
    // Только для режима добавления: в редактировании оборудование уже в БД.
    if (!m_id.isEmpty() || equipmentId.isEmpty() || !m_equipment)
        return;
    m_presetEquipmentId = equipmentId;
    const int idx = m_equipment->findData(QVariant(equipmentId));
    if (idx >= 0)
        m_equipment->setCurrentIndex(idx);
    // Статус по умолчанию - 'В работе' (картридж сразу привязывается к устройству).
    const int statusIdx = m_status->findData(QStringLiteral("in_use"));
    if (statusIdx >= 0)
        m_status->setCurrentIndex(statusIdx);
}

void CartridgeEditDialog::buildUi()
{
    auto *layout = new QVBoxLayout(this);
    auto *form = new QFormLayout();
    form->setLabelAlignment(Qt::AlignRight);

    m_model = new QLineEdit(this);
    m_model->setPlaceholderText(QStringLiteral("Например: HP CF283A"));

    m_type = new QComboBox(this);
    m_type->setEditable(true);

    m_color = new QComboBox(this);
    m_color->setEditable(true);

    m_serial = new QLineEdit(this);

    m_yield = new QSpinBox(this);
    m_yield->setRange(0, 100000000);
    m_yield->setSuffix(QStringLiteral(" стр."));

    m_price = new QDoubleSpinBox(this);
    m_price->setRange(0, 100000000);
    m_price->setDecimals(2);
    m_price->setSuffix(QStringLiteral(" \u20BD"));

    m_invoice = new QLineEdit(this);
    m_invoice->setPlaceholderText(QStringLiteral("Номер счёта-фактуры"));

    m_supplier = new QComboBox(this);

    m_receiptKnown = new QCheckBox(QStringLiteral("указана"), this);
    m_receiptDate = new QDateEdit(QDate::currentDate(), this);
    m_receiptDate->setCalendarPopup(true);
    m_receiptDate->setDisplayFormat(QStringLiteral("dd.MM.yyyy"));
    {
        // Дата включается только при установленном флажке (иначе в БД NULL).
        auto *dateRow = new QWidget(this);
        auto *dateLayout = new QHBoxLayout(dateRow);
        dateLayout->setContentsMargins(0, 0, 0, 0);
        dateLayout->addWidget(m_receiptDate);
        dateLayout->addWidget(m_receiptKnown);
        connect(m_receiptKnown, &QCheckBox::toggled,
                m_receiptDate, &QWidget::setEnabled);
        m_receiptDate->setEnabled(false);

        form->addRow(QStringLiteral("Дата поступления:"), dateRow);
    }

    m_status = new QComboBox(this);
    m_status->addItem(QStringLiteral("В работе"), QStringLiteral("in_use"));
    m_status->addItem(QStringLiteral("На складе"), QStringLiteral("stock"));
    m_status->addItem(QStringLiteral("Заправлен"), QStringLiteral("refilled"));
    m_status->addItem(QStringLiteral("Списан"), QStringLiteral("written_off"));

    m_manufacturer = new QComboBox(this);
    m_equipment = new QComboBox(this);
    m_location = new QComboBox(this);

    m_refillable = new QCheckBox(QStringLiteral("Заправляемый"), this);
    m_refillable->setChecked(true);
    m_worn = new QCheckBox(QStringLiteral("Изношен"), this);

    m_pagesPrinted = new QSpinBox(this);
    m_pagesPrinted->setRange(0, 100000000);
    m_pagesPrinted->setSuffix(QStringLiteral(" стр."));

    m_refillCount = new QLabel(QStringLiteral("0"), this);
    m_refillCount->setToolTip(QStringLiteral("Количество заправок (только чтение)"));

    m_notes = new QTextEdit(this);
    m_notes->setFixedHeight(80);

    form->addRow(QStringLiteral("Модель:"), m_model);
    form->addRow(QStringLiteral("Тип:"), m_type);
    form->addRow(QStringLiteral("Цвет:"), m_color);
    form->addRow(QStringLiteral("Серийный номер:"), m_serial);
    form->addRow(QStringLiteral("Ресурс, страниц:"), m_yield);
    form->addRow(QStringLiteral("Цена:"), m_price);
    form->addRow(QStringLiteral("Счёт-фактура:"), m_invoice);
    form->addRow(QStringLiteral("Поставщик:"), m_supplier);
    form->addRow(QStringLiteral("Статус:"), m_status);
    form->addRow(QStringLiteral("Производитель:"), m_manufacturer);
    form->addRow(QStringLiteral("Оборудование:"), m_equipment);
    form->addRow(QStringLiteral("Локация:"), m_location);
    form->addRow(QString(), m_refillable);
    form->addRow(QString(), m_worn);
    form->addRow(QStringLiteral("Напечатано:"), m_pagesPrinted);
    form->addRow(QStringLiteral("Кол-во заправок:"), m_refillCount);
    form->addRow(QStringLiteral("Заметки:"), m_notes);

    layout->addLayout(form);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel, this);
    buttons->button(QDialogButtonBox::Save)->setText(QStringLiteral("Сохранить"));
    buttons->button(QDialogButtonBox::Cancel)->setText(QStringLiteral("Отмена"));
    connect(buttons, &QDialogButtonBox::accepted, this, &CartridgeEditDialog::save);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    layout->addWidget(buttons);
}

void CartridgeEditDialog::loadCombos()
{
    // Тип: сначала справочник dictionaries(dict_type='cartridge_type'),
    // при отсутствии записей - фиксированный список.
    {
        DbQuery q = dbu::select(
            QStringLiteral("SELECT name FROM dictionaries "
                           "WHERE dict_type = 'cartridge_type' AND COALESCE(is_archived,0) = 0 "
                           "ORDER BY name"));
        QStringList values;
        while (q.next())
            values << q.value(0).toString();
        if (values.isEmpty())
            values = fallbackTypes();
        m_type->clear();
        for (const QString &value : values)
            m_type->addItem(value);
    }

    // Цвет: аналогично dictionaries(dict_type='cartridge_color').
    {
        DbQuery q = dbu::select(
            QStringLiteral("SELECT name FROM dictionaries "
                           "WHERE dict_type = 'cartridge_color' AND COALESCE(is_archived,0) = 0 "
                           "ORDER BY name"));
        QStringList values;
        while (q.next())
            values << q.value(0).toString();
        if (values.isEmpty())
            values = fallbackColors();
        m_color->clear();
        m_color->addItem(QStringLiteral("- не задан -"), QString());
        for (const QString &value : values)
            m_color->addItem(value, value);
    }

    dbu::fillCombo(m_manufacturer,
                   QStringLiteral("SELECT id, name FROM manufacturers ORDER BY name"),
                   {}, QStringLiteral("- не выбран -"));

    dbu::fillCombo(m_supplier,
                   QStringLiteral("SELECT id, name FROM suppliers ORDER BY name"),
                   {}, QStringLiteral("- не выбран -"));

    // Оборудование показываем как 'инвентарный номер - модель'.
    dbu::fillCombo(m_equipment,
                   QStringLiteral("SELECT id, "
                                  "TRIM(COALESCE(inventory_number,'') || ' ' || COALESCE(model,'')) "
                                  "FROM equipment ORDER BY inventory_number, model"),
                   {}, QStringLiteral("- не выбрано -"));

    dbu::fillCombo(m_location,
                   QStringLiteral("SELECT id, name FROM locations ORDER BY name"),
                   {}, QStringLiteral("- не выбрана -"));
}

void CartridgeEditDialog::loadData()
{
    DbQuery q = dbu::select(
        QStringLiteral("SELECT model, cartridge_type, color, serial_number, yield_pages, "
                       "price, status, manufacturer_id, equipment_id, location_id, notes, "
                       "invoice_number, supplier_id, receipt_date, is_refillable, is_worn, "
                       "pages_printed, refill_count "
                       "FROM cartridges WHERE id = ?"),
        { m_id });
    if (!q.next())
        return;

    m_model->setText(q.value(0).toString());
    m_type->setCurrentText(q.value(1).toString());
    {
        const QString color = q.value(2).toString();
        const int idx = m_color->findData(color);
        if (idx >= 0)
            m_color->setCurrentIndex(idx);
        else if (!color.isEmpty())
            m_color->setCurrentText(color);
        else
            m_color->setCurrentIndex(0);
    }
    m_serial->setText(q.value(3).toString());
    m_yield->setValue(q.value(4).toInt());
    m_price->setValue(q.value(5).toDouble());
    {
        const int idx = m_status->findData(q.value(6).toString());
        if (idx >= 0)
            m_status->setCurrentIndex(idx);
    }
    {
        const int idx = m_manufacturer->findData(q.value(7).toString());
        m_manufacturer->setCurrentIndex(idx >= 0 ? idx : 0);
    }
    {
        const int idx = m_equipment->findData(q.value(8).toString());
        m_equipment->setCurrentIndex(idx >= 0 ? idx : 0);
    }
    {
        const int idx = m_location->findData(q.value(9).toString());
        m_location->setCurrentIndex(idx >= 0 ? idx : 0);
    }
    m_notes->setPlainText(q.value(10).toString());

    m_invoice->setText(q.value(11).toString());
    {
        const int idx = m_supplier->findData(q.value(12).toString());
        m_supplier->setCurrentIndex(idx >= 0 ? idx : 0);
    }
    {
        const QString receipt = q.value(13).toString();
        const QDate date = QDate::fromString(receipt, Qt::ISODate);
        if (date.isValid()) {
            m_receiptDate->setDate(date);
            m_receiptKnown->setChecked(true);
        } else {
            m_receiptKnown->setChecked(false);
        }
    }
    m_refillable->setChecked(q.value(14).isNull() ? true : q.value(14).toBool());
    m_worn->setChecked(q.value(15).toBool());
    m_pagesPrinted->setValue(q.value(16).toInt());
    m_refillCount->setText(QString::number(q.value(17).toInt()));
}

void CartridgeEditDialog::save()
{
    if (m_model->text().trimmed().isEmpty()) {
        QMessageBox::warning(this, QStringLiteral("Проверка"),
                             QStringLiteral("Укажите модель картриджа."));
        m_model->setFocus();
        return;
    }

    const QString serial = m_serial->text().trimmed().isEmpty()
                               ? QStringLiteral("Б/Н")
                               : m_serial->text().trimmed();

    const QVariant receipt = m_receiptKnown->isChecked()
                                 ? QVariant(m_receiptDate->date().toString(Qt::ISODate))
                                 : QVariant();

    const QVariantList values = {
        m_model->text().trimmed(),
        idOrNull(m_manufacturer),
        m_type->currentText().trimmed(),
        m_color->currentData().toString().isEmpty()
            ? m_color->currentText().trimmed() // свободный ввод цвета
            : m_color->currentData().toString(),
        serial,
        m_yield->value(),
        m_price->value(),
        m_status->currentData().toString(),
        idOrNull(m_equipment),
        idOrNull(m_location),
        m_notes->toPlainText().trimmed(),
        m_invoice->text().trimmed(),
        idOrNull(m_supplier),
        receipt,
        m_refillable->isChecked() ? 1 : 0,
        m_worn->isChecked() ? 1 : 0,
        m_pagesPrinted->value()
    };

    bool ok = false;
    if (m_id.isEmpty()) {
        m_id = dbu::uuid();
        ok = dbu::execute(
            QStringLiteral("INSERT INTO cartridges "
                           "(id, model, manufacturer_id, cartridge_type, color, serial_number, "
                           "yield_pages, price, status, equipment_id, location_id, notes, "
                           "invoice_number, supplier_id, receipt_date, is_refillable, is_worn, "
                           "pages_printed, refill_count, created_at, updated_at) "
                           "VALUES (?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,0, CURRENT_TIMESTAMP, CURRENT_TIMESTAMP)"),
            QVariantList{ m_id } + values);
        if (ok) {
            DatabaseManager::instance().logAction(
                QStringLiteral("create"), QStringLiteral("cartridge"), m_id,
                QStringLiteral("Добавлен картридж: ") + m_model->text().trimmed());
        }
    } else {
        ok = dbu::execute(
            QStringLiteral("UPDATE cartridges SET model=?, manufacturer_id=?, cartridge_type=?, "
                           "color=?, serial_number=?, yield_pages=?, price=?, status=?, "
                           "equipment_id=?, location_id=?, notes=?, invoice_number=?, "
                           "supplier_id=?, receipt_date=?, is_refillable=?, is_worn=?, "
                           "pages_printed=?, updated_at=CURRENT_TIMESTAMP "
                           "WHERE id=?"),
            values + QVariantList{ m_id });
        if (ok) {
            DatabaseManager::instance().logAction(
                QStringLiteral("update"), QStringLiteral("cartridge"), m_id,
                QStringLiteral("Изменён картридж: ") + m_model->text().trimmed());
        }
    }

    if (!ok) {
        dbu::showError(this, QStringLiteral("Не удалось сохранить картридж."));
        return;
    }
    accept();
}

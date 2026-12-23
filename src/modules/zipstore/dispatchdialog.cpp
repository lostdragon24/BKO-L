#include "dispatchdialog.h"

#include "zipstore.h"

#include "database/db_utils.h"

#include <QComboBox>
#include <QDateEdit>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QVBoxLayout>

DispatchToStoreDialog::DispatchToStoreDialog(const QVariantMap &defaults,
                                             QWidget *parent)
    : QDialog(parent)
    , m_defaults(defaults)
    , m_isComponent(defaults.contains("component_id"))
{
    setupUi();
}

void DispatchToStoreDialog::setupUi()
{
    setWindowTitle(m_isComponent
        ? QStringLiteral("Отправить комплектующее на склад")
        : QStringLiteral("Отправить устройство на склад"));
    setMinimumWidth(480);

    // Такая карточка уже числится на складе - диалог только предупреждает.
    const bool onStore = m_defaults.value("on_store", 0).toInt() != 0;
    const bool blocked = onStore;   // повторная отправка запрещена

    m_typeCombo = new QComboBox(this);
    m_typeCombo->setEditable(true);
    fillEditable(m_typeCombo, zipstore::materialTypes(),
                 m_defaults.value("type").toString());

    m_manufacturerCombo = new QComboBox(this);
    m_manufacturerCombo->setEditable(true);
    fillEditable(m_manufacturerCombo, zipstore::manufacturers(),
                 m_defaults.value("manufacturer").toString());

    m_modelCombo = new QComboBox(this);
    m_modelCombo->setEditable(true);
    fillEditable(m_modelCombo, QStringList(), m_defaults.value("model").toString());
    // Модели выбираются по паре 'тип + производитель' (как в ZIP).
    auto refreshModels = [this]() {
        const QString type = m_typeCombo->currentText().trimmed();
        const QString maker = m_manufacturerCombo->currentText().trimmed();
        const QString keep = m_modelCombo->currentText().trimmed();
        const QStringList models = (type.isEmpty() || maker.isEmpty())
            ? QStringList()
            : zipstore::modelsByTypeAndManufacturer(type, maker);
        const QString savedValue = m_defaults.value("model").toString();
        fillEditable(m_modelCombo, models, keep.isEmpty() ? savedValue : keep);
    };
    connect(m_typeCombo, &QComboBox::currentTextChanged, this, refreshModels);
    connect(m_manufacturerCombo, &QComboBox::currentTextChanged, this, refreshModels);
    refreshModels();

    m_partNumberEdit = new QLineEdit(m_defaults.value("part_number").toString(), this);
    m_serialEdit = new QLineEdit(m_defaults.value("serial_number").toString(), this);
    m_capacityEdit = new QLineEdit(m_defaults.value("capacity").toString(), this);
    m_interfaceEdit = new QLineEdit(m_defaults.value("interface_type").toString(), this);
    m_invoiceEdit = new QLineEdit(m_defaults.value("invoice_number").toString(), this);
    // Серийный номер определяет единицу - править его не нужно.
    m_serialEdit->setReadOnly(true);

    m_arrivalEdit = new QDateEdit(QDate::currentDate(), this);
    m_arrivalEdit->setCalendarPopup(true);
    m_arrivalEdit->setDisplayFormat(QStringLiteral("dd.MM.yyyy"));

    m_notesEdit = new QPlainTextEdit(this);
    m_notesEdit->setFixedHeight(64);
    m_notesEdit->setPlainText(m_defaults.value("notes").toString());

    auto *form = new QFormLayout;
    form->addRow(QStringLiteral("Тип:*"), m_typeCombo);
    form->addRow(QStringLiteral("Производитель:"), m_manufacturerCombo);
    form->addRow(QStringLiteral("Модель:*"), m_modelCombo);
    form->addRow(QStringLiteral("Партномер (P/N):"), m_partNumberEdit);
    form->addRow(QStringLiteral("Серийный №:"), m_serialEdit);
    form->addRow(QStringLiteral("Объём:"), m_capacityEdit);
    form->addRow(QStringLiteral("Интерфейс:"), m_interfaceEdit);
    form->addRow(QStringLiteral("Дата прихода:"), m_arrivalEdit);
    form->addRow(QStringLiteral("Накладная:"), m_invoiceEdit);
    form->addRow(QStringLiteral("Комментарий:"), m_notesEdit);

    m_titleLabel = new QLabel(this);
    if (m_isComponent) {
        m_titleLabel->setText(QStringLiteral(
            "Комплектующее <b>%1</b> будет снято с <b>%2</b>: строка из карточки "
            "удаляется, данные сохранятся в позиции склада ЗИП.")
            .arg(m_defaults.value("model").toString(),
                 m_defaults.value("host_model").toString()));
    } else {
        m_titleLabel->setText(QStringLiteral(
            "Карточка <b>%1</b> получит состояние <b>На складе</b>, все поля карточки "
            "будут заблокированы до возврата в учёт. На складе появится "
            "позиция раздела <b>Устройства</b> с обратной ссылкой на карточку.")
            .arg(m_defaults.value("model").toString()));
    }
    m_titleLabel->setWordWrap(true);
    m_titleLabel->setStyleSheet(QStringLiteral("color:#555;"));

    QLabel *warnLabel = nullptr;
    if (blocked) {
        warnLabel = new QLabel(QStringLiteral(
            "⚠ Уже числится на складе ЗИП - повторная отправка запрещена."),
            this);
        warnLabel->setStyleSheet(QStringLiteral("color:#b35c00; font-weight:bold;"));
    }

    auto *buttonBox = new QDialogButtonBox(
        QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    m_okButton = buttonBox->button(QDialogButtonBox::Ok);
    m_okButton->setText(QStringLiteral("📦 Отправить"));
    if (blocked)
        m_okButton->setEnabled(false);
    connect(buttonBox, &QDialogButtonBox::accepted, this, &DispatchToStoreDialog::apply);
    connect(buttonBox, &QDialogButtonBox::rejected, this, &QDialog::reject);

    auto *layout = new QVBoxLayout(this);
    layout->addWidget(m_titleLabel);
    if (warnLabel)
        layout->addWidget(warnLabel);
    layout->addLayout(form);
    layout->addWidget(buttonBox);
}

void DispatchToStoreDialog::fillEditable(QComboBox *combo,
                                         const QStringList &items,
                                         const QString &value)
{
    if (!combo)
        return;
    combo->blockSignals(true);
    combo->clear();
    combo->addItems(items);
    if (!value.trimmed().isEmpty()) {
        const int idx = combo->findText(value.trimmed(), Qt::MatchExactly);
        if (idx >= 0)
            combo->setCurrentIndex(idx);
        else
            combo->setEditText(value.trimmed());
    }
    combo->blockSignals(false);
}

void DispatchToStoreDialog::apply()
{
    QVariantMap fields;
    fields.insert("type", m_typeCombo->currentText().trimmed());
    fields.insert("manufacturer",
                  m_manufacturerCombo->currentText().trimmed());
    fields.insert("model", m_modelCombo->currentText().trimmed());
    fields.insert("part_number", m_partNumberEdit->text().trimmed());
    fields.insert("serial_number", m_serialEdit->text().trimmed());
    fields.insert("capacity", m_capacityEdit->text().trimmed());
    fields.insert("interface_type", m_interfaceEdit->text().trimmed());
    fields.insert("invoice_number", m_invoiceEdit->text().trimmed());
    fields.insert("arrival_date", m_arrivalEdit->date());
    fields.insert("notes", m_notesEdit->toPlainText().trimmed());

    if (fields.value("type").toString().isEmpty()
        || fields.value("manufacturer").toString().isEmpty()
        || fields.value("model").toString().isEmpty()) {
        dbu::showError(this, QStringLiteral(
            "Заполните тип, производителя и модель (manufacturer_id в "
            "складе обязателен; при отсутствии бренда укажите 'Без бренда')."));
        return;
    }

    int rc = -1;
    if (m_isComponent)
        rc = zipstore::sendComponentToStore(
            m_defaults.value("component_id").toString(), fields);
    else
        rc = zipstore::sendEquipmentToStore(
            m_defaults.value("equipment_id").toString(), fields);

    if (rc == -2) {
        dbu::showError(this, QStringLiteral(
            "Эта карточка уже числится на складе ЗИП."));
        return;
    }
    if (rc == -4) {
        dbu::showError(this, QStringLiteral(
            "Списанное устройство нельзя отправить на склад."));
        return;
    }
    if (rc == -3) {
        dbu::showError(this, QStringLiteral(
            "На складе уже есть приход этого же комплектующего "
            "(та же модель и серийный номер) из этого объекта - "
            "дубль не создаётся."));
        return;
    }
    if (rc <= 0) {
        dbu::showError(this, QStringLiteral(
            "Не удалось сохранить позицию склада. Проверьте журнал ошибок."));
        return;
    }
    m_performed = true;
    m_itemId = rc;
    accept();
}

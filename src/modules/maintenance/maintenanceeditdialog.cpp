#include "maintenanceeditdialog.h"

#include "database/db_utils.h"
#include "database/databasemanager.h"

#include <QComboBox>
#include <QDateEdit>
#include <QDateTime>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QLabel>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QCheckBox>
#include <QVBoxLayout>
#include "database/dbquery.h"

MaintenanceEditDialog::MaintenanceEditDialog(const QString& equipmentId,
                                             const QString& maintenanceId,
                                             QWidget* parent)
    : QDialog(parent)
    , m_maintenanceId(maintenanceId)
    , m_equipmentId(equipmentId)
{
    setWindowTitle(m_maintenanceId.isEmpty()
                       ? QStringLiteral("Новая запись ТО")
                       : QStringLiteral("Редактирование записи ТО"));
    resize(560, 560);

    setupUi();
    loadEquipment();
    loadTypes();
    loadResponsible();

    if (!m_maintenanceId.isEmpty())
        loadRecord();
}

void MaintenanceEditDialog::setupUi()
{
    auto* form = new QFormLayout;

    // Оборудование
    m_equipmentCombo = new QComboBox(this);
    m_equipmentCombo->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    form->addRow(QStringLiteral("Оборудование:"), m_equipmentCombo);

    // Дата ТО (обязательна)
    m_dateEdit = new QDateEdit(QDate::currentDate(), this);
    m_dateEdit->setCalendarPopup(true);
    m_dateEdit->setDisplayFormat(QStringLiteral("dd.MM.yyyy"));
    form->addRow(QStringLiteral("Дата ТО:"), m_dateEdit);

    // Тип ТО из справочника dictionaries(dict_type=tip_to)
    m_typeCombo = new QComboBox(this);
    m_typeCombo->setEditable(true); // допускаем ручной ввод, если справочник пуст
    form->addRow(QStringLiteral("Тип ТО:"), m_typeCombo);

    // Описание работ
    m_workEdit = new QPlainTextEdit(this);
    m_workEdit->setPlaceholderText(QStringLiteral("Перечень выполненных/планируемых работ"));
    m_workEdit->setMinimumHeight(90);
    form->addRow(QStringLiteral("Описание работ:"), m_workEdit);

    // Ответственный
    m_responsibleCombo = new QComboBox(this);
    form->addRow(QStringLiteral("Ответственный:"), m_responsibleCombo);

    // Факт выполнения
    m_completedCheck = new QCheckBox(QStringLiteral("Выполнено"), this);
    form->addRow(QString(), m_completedCheck);

    m_completionEdit = new QDateEdit(QDate::currentDate(), this);
    m_completionEdit->setCalendarPopup(true);
    m_completionEdit->setDisplayFormat(QStringLiteral("dd.MM.yyyy"));
    m_completionEdit->setEnabled(false);
    form->addRow(QStringLiteral("Дата завершения:"), m_completionEdit);

    // Стоимость
    m_costSpin = new QDoubleSpinBox(this);
    m_costSpin->setDecimals(2);
    m_costSpin->setMaximum(1000000000.0);
    m_costSpin->setSuffix(QStringLiteral(" руб."));
    form->addRow(QStringLiteral("Стоимость:"), m_costSpin);

    // Примечания
    m_notesEdit = new QPlainTextEdit(this);
    m_notesEdit->setMinimumHeight(70);
    form->addRow(QStringLiteral("Примечания:"), m_notesEdit);

    auto* buttons = new QDialogButtonBox(
        QDialogButtonBox::Save | QDialogButtonBox::Cancel, this);
    buttons->button(QDialogButtonBox::Save)->setText(QStringLiteral("Сохранить"));
    buttons->button(QDialogButtonBox::Cancel)->setText(QStringLiteral("Отмена"));

    auto* layout = new QVBoxLayout(this);
    layout->addLayout(form);
    layout->addWidget(buttons);

    connect(buttons, &QDialogButtonBox::accepted, this, &MaintenanceEditDialog::onSave);
    connect(buttons, &QDialogButtonBox::rejected, this, &MaintenanceEditDialog::reject);
    connect(m_completedCheck, &QCheckBox::toggled,
            this, &MaintenanceEditDialog::onCompletedToggled);
}

void MaintenanceEditDialog::loadEquipment()
{
    // Этап 21 (доработка): сетевое имя -> псевдоним -> модель
    // (у самосборной техники модели нет, сетевое имя/псевдоним -
    // обязательные поля); инвентарный номер - в скобках.
    dbu::fillCombo(m_equipmentCombo,
        QStringLiteral("SELECT id, "
                       "TRIM(COALESCE(NULLIF(TRIM(network_name),''), "
                       "NULLIF(TRIM(alias),''), NULLIF(TRIM(model),''), '') || "
                       "CASE WHEN COALESCE(inventory_number,'') <> '' "
                       "THEN ' (' || inventory_number || ')' ELSE '' END) "
                       "FROM equipment ORDER BY 2"));

    if (!m_equipmentId.isEmpty()) {
        int idx = m_equipmentCombo->findData(m_equipmentId);
        if (idx >= 0)
            m_equipmentCombo->setCurrentIndex(idx);
    }
}

void MaintenanceEditDialog::loadTypes()
{
    // Типы ТО из универсального справочника
    DbQuery q = dbu::select(
        QStringLiteral("SELECT name FROM dictionaries "
                       "WHERE dict_type='tip_to' AND COALESCE(is_archived,0)=0 "
                       "ORDER BY name"));
    while (q.next())
        m_typeCombo->addItem(q.value(0).toString());
}

void MaintenanceEditDialog::loadResponsible()
{
    dbu::fillCombo(m_responsibleCombo,
        QStringLiteral("SELECT id, name FROM responsible_persons ORDER BY name"),
        {}, QStringLiteral("- не указан -"));
}

void MaintenanceEditDialog::loadRecord()
{
    DbQuery q = dbu::select(
        QStringLiteral("SELECT equipment_id, date, type, work_description, "
                       "responsible_id, completion_date, cost, is_completed, notes "
                       "FROM maintenance WHERE id=?"),
        { m_maintenanceId });
    if (!q.next())
        return;

    int eqIdx = m_equipmentCombo->findData(q.value(0).toString());
    if (eqIdx >= 0)
        m_equipmentCombo->setCurrentIndex(eqIdx);

    QDate date = q.value(1).toDate();
    if (date.isValid())
        m_dateEdit->setDate(date);

    QString type = q.value(2).toString();
    if (!type.isEmpty()) {
        int tIdx = m_typeCombo->findText(type);
        if (tIdx >= 0)
            m_typeCombo->setCurrentIndex(tIdx);
        else
            m_typeCombo->setEditText(type);
    }

    m_workEdit->setPlainText(q.value(3).toString());

    int respIdx = m_responsibleCombo->findData(q.value(4).toString());
    if (respIdx >= 0)
        m_responsibleCombo->setCurrentIndex(respIdx);

    bool completed = q.value(7).toBool();
    m_completedCheck->setChecked(completed);
    QDate compDate = q.value(5).toDate();
    if (compDate.isValid())
        m_completionEdit->setDate(compDate);

    m_costSpin->setValue(q.value(6).toDouble());
    m_notesEdit->setPlainText(q.value(8).toString());
}

void MaintenanceEditDialog::onCompletedToggled(bool checked)
{
    m_completionEdit->setEnabled(checked);
    if (checked && !m_completionEdit->date().isValid())
        m_completionEdit->setDate(QDate::currentDate());
}

void MaintenanceEditDialog::onSave()
{
    // Проверка: оборудование обязательно
    if (m_equipmentCombo->currentData().toString().isEmpty()) {
        QMessageBox::warning(this, QStringLiteral("Проверка"),
                             QStringLiteral("Выберите оборудование."));
        m_equipmentCombo->setFocus();
        return;
    }

    // Проверка: дата обязательна
    if (!m_dateEdit->date().isValid()) {
        QMessageBox::warning(this, QStringLiteral("Проверка"),
                             QStringLiteral("Укажите корректную дату ТО."));
        m_dateEdit->setFocus();
        return;
    }

    const QString equipmentId   = m_equipmentCombo->currentData().toString();
    const QString dateIso       = m_dateEdit->date().toString(Qt::ISODate);
    const QString type          = m_typeCombo->currentText().trimmed();
    const QString work          = m_workEdit->toPlainText();
    const QString responsibleId = m_responsibleCombo->currentData().toString();
    const bool    completed     = m_completedCheck->isChecked();
    const QVariant completion  = completed
        ? QVariant(m_completionEdit->date().toString(Qt::ISODate))
        : QVariant();
    const double  cost          = m_costSpin->value();
    const QString notes         = m_notesEdit->toPlainText();

    bool ok = false;
    if (m_maintenanceId.isEmpty()) {
        // INSERT новой записи
        m_maintenanceId = dbu::uuid();
        ok = dbu::execute(
            QStringLiteral("INSERT INTO maintenance "
                           "(id, equipment_id, date, type, work_description, "
                           " responsible_id, completion_date, cost, is_completed, notes) "
                           "VALUES (?,?,?,?,?,?,?,?,?,?)"),
            { m_maintenanceId, equipmentId, dateIso, type, work,
              responsibleId.isEmpty() ? QVariant() : QVariant(responsibleId),
              completion, cost, completed ? 1 : 0, notes });
        if (ok)
            DatabaseManager::instance().logAction(
                QStringLiteral("create"), QStringLiteral("maintenance"),
                m_maintenanceId, QStringLiteral("ТО: %1").arg(type));
    } else {
        // UPDATE существующей записи
        ok = dbu::execute(
            QStringLiteral("UPDATE maintenance SET "
                           "equipment_id=?, date=?, type=?, work_description=?, "
                           "responsible_id=?, completion_date=?, cost=?, "
                           "is_completed=?, notes=? WHERE id=?"),
            { equipmentId, dateIso, type, work,
              responsibleId.isEmpty() ? QVariant() : QVariant(responsibleId),
              completion, cost, completed ? 1 : 0, notes, m_maintenanceId });
        if (ok)
            DatabaseManager::instance().logAction(
                QStringLiteral("update"), QStringLiteral("maintenance"),
                m_maintenanceId, QStringLiteral("ТО: %1").arg(type));
    }

    if (!ok) {
        dbu::showError(this, QStringLiteral("Не удалось сохранить запись ТО."));
        return;
    }

    accept();
}

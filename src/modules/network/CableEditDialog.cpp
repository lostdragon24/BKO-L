#include "CableEditDialog.h"
#include "EquipmentSelectDialog.h"

#include "database/db_utils.h"
#include "database/databasemanager.h"

#include <QCheckBox>
#include <QComboBox>
#include <QCompleter>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRegularExpression>
#include <QSpinBox>
#include <QSqlQuery>
#include <QStringList>
#include <QStringListModel>
#include <QVBoxLayout>
#include <QWidget>
#include "database/dbquery.h"

namespace {

// Запасные наборы значений СКС: используются как fallback, если
// универсальный справочник dictionaries (dict_type) пуст/не заполнен.
// Те же значения засеяны в seed_sqlite.sql/миграции 12 (этап 11Б).
const QStringList kCableTypes = {
    QStringLiteral("UTP"), QStringLiteral("FTP"), QStringLiteral("STP"),
    QStringLiteral("оптика"), QStringLiteral("витая пара"),
    QStringLiteral("телефонный")};

const QStringList kCableCategories = {
    QStringLiteral("Cat3"), QStringLiteral("Cat5e"), QStringLiteral("Cat6"),
    QStringLiteral("Cat6a"), QStringLiteral("оптика")};

const QStringList kPanelTypes = {
    QStringLiteral("патч-панель"), QStringLiteral("кросс"),
    QStringLiteral("розетка"), QStringLiteral("магистраль")};

// Заполнить комбо из универсального справочника dictionaries(dict_type=?):
// только неархивированные значения, упорядоченные по имени; при пустом
// справочнике - fallback-набор, чтобы выпадающий список никогда не был пуст.
void fillDictCombo(QComboBox *combo, const QString &dictType,
                   const QStringList &fallback)
{
    QStringList values;
    DbQuery q = dbu::select(
        QStringLiteral("SELECT name FROM dictionaries "
                       "WHERE dict_type = ? AND COALESCE(is_archived, 0) = 0 "
                       "ORDER BY name COLLATE NOCASE"),
        {dictType});
    while (q.next()) {
        const QString name = q.value(0).toString().trimmed();
        if (!name.isEmpty())
            values << name;
    }
    combo->clear();
    if (values.isEmpty())
        values = fallback;
    combo->addItems(values);
}

// Порт может быть числом (24) или обозначением интерфейса (Gi1/0/24).
bool isValidPort(const QString &value)
{
    if (value.isEmpty())
        return true;
    if (value.size() > 32)
        return false;

    static const QRegularExpression re(QStringLiteral("^[0-9A-Za-zА-Яа-яЁё/_.:\\-]+$"));
    return re.match(value).hasMatch();
}

// Отображаемое имя техники (этап 21 п.6): псевдоним/сетевое имя -
// как в BKO наименование узла; fallback - инв. номер модель.
QString equipmentTitle(const QString &id)
{
    if (id.isEmpty())
        return QString();

    const QVariant v = dbu::scalar(
        QStringLiteral("SELECT COALESCE(NULLIF(TRIM(alias), ''), "
                       "NULLIF(network_name, ''), "
                       "NULLIF(TRIM(COALESCE(inventory_number, '') || ' ' "
                       "|| COALESCE(model, '')), '')) "
                       "FROM equipment WHERE id = ?"),
        {id});
    return v.toString();
}

// Собрать строку формы с полем только для чтения и кнопками выбора/очистки.
QWidget* buildSelectorRow(QLineEdit *display, QPushButton *selectBtn,
                          QPushButton *clearBtn, QWidget *parent)
{
    auto *container = new QWidget(parent);
    auto *row = new QHBoxLayout(container);
    row->setContentsMargins(0, 0, 0, 0);
    row->setSpacing(4);

    display->setReadOnly(true);
    display->setPlaceholderText(QStringLiteral("(не задано)"));
    row->addWidget(display, 1);
    row->addWidget(selectBtn);
    row->addWidget(clearBtn);
    return container;
}

} // namespace

CableEditDialog::CableEditDialog(QWidget *parent, const QString &recordId)
    : QDialog(parent), m_recordId(recordId)
{
    setWindowTitle(m_recordId.isEmpty()
                       ? QStringLiteral("Добавление записи кабельного журнала")
                       : QStringLiteral("Редактирование записи кабельного журнала"));
    setMinimumWidth(600);

    setupUi();

    if (!m_recordId.isEmpty())
        loadRecord();
}

void CableEditDialog::setupUi()
{
    auto *layout = new QVBoxLayout(this);
    auto *form = new QFormLayout();
    form->setLabelAlignment(Qt::AlignRight);

    // Линия (идентификатор линии/розетки)
    m_lineId = new QLineEdit(this);
    m_lineId->setPlaceholderText(QStringLiteral("например: 1-101"));
    form->addRow(QStringLiteral("Линия:"), m_lineId);

    // Розетка
    m_socket = new QLineEdit(this);
    m_socket->setPlaceholderText(QStringLiteral("номер розетки"));
    form->addRow(QStringLiteral("Розетка:"), m_socket);

    // Рабочее место
    m_workplace = new QLineEdit(this);
    m_workplace->setPlaceholderText(QStringLiteral("кабинет / сотрудник"));
    form->addRow(QStringLiteral("Рабочее место:"), m_workplace);

    // Тип кабеля - справочник dictionaries(dict_type=cable), fallback -
    // исходный набор; комбо остаётся редактируемым.
    m_cableType = new QComboBox(this);
    m_cableType->setEditable(true);
    fillDictCombo(m_cableType, QStringLiteral("cable"), kCableTypes);
    form->addRow(QStringLiteral("Тип кабеля:"), m_cableType);

    // Категория кабеля (Cat5e / Cat6 и т.п.) - справочник cable_category.
    m_cableCategory = new QComboBox(this);
    m_cableCategory->setEditable(true);
    fillDictCombo(m_cableCategory, QStringLiteral("cable_category"),
                  kCableCategories);
    form->addRow(QStringLiteral("Категория:"), m_cableCategory);

    // Длина кабеля, м
    m_cableLength = new QSpinBox(this);
    m_cableLength->setRange(0, 100000);
    m_cableLength->setSuffix(QStringLiteral(" м"));
    form->addRow(QStringLiteral("Длина кабеля:"), m_cableLength);

    // Тип панели / линии - справочник cable_panel (fallback - исходный набор).
    m_panelType = new QComboBox(this);
    m_panelType->setEditable(true);
    fillDictCombo(m_panelType, QStringLiteral("cable_panel"), kPanelTypes);
    form->addRow(QStringLiteral("Тип панели:"), m_panelType);

    // СВТ - привязка к технике из equipment.
    m_equipmentDisplay = new QLineEdit(this);
    const QString selectText = QStringLiteral("Выбрать...");
    m_btnSelectEquip = new QPushButton(selectText, this);
    m_btnClearEquip = new QPushButton(QStringLiteral("Сброс"), this);
    m_btnClearEquip->setToolTip(QStringLiteral("Очистить выбранную технику"));
    form->addRow(QStringLiteral("СВТ:"),
                 buildSelectorRow(m_equipmentDisplay, m_btnSelectEquip, m_btnClearEquip, this));

    // Порт на стороне СВТ
    m_port = new QLineEdit(this);
    m_port->setPlaceholderText(QStringLiteral("например: Gi1/0/24"));
    form->addRow(QStringLiteral("Порт СВТ:"), m_port);

    // Примечание к СВТ
    m_equipmentNote = new QLineEdit(this);
    form->addRow(QStringLiteral("Прим. СВТ:"), m_equipmentNote);

    // Телефон
    m_phone = new QLineEdit(this);
    form->addRow(QStringLiteral("Телефон:"), m_phone);

    // Коммутатор - тоже строка equipment.
    m_commutatorDisplay = new QLineEdit(this);
    m_btnSelectComm = new QPushButton(selectText, this);
    m_btnClearComm = new QPushButton(QStringLiteral("Сброс"), this);
    m_btnClearComm->setToolTip(QStringLiteral("Очистить выбранный коммутатор"));
    form->addRow(QStringLiteral("Коммутатор:"),
                 buildSelectorRow(m_commutatorDisplay, m_btnSelectComm, m_btnClearComm, this));

    // Порт на коммутаторе
    m_commutatorPort = new QLineEdit(this);
    m_commutatorPort->setPlaceholderText(QStringLiteral("номер порта коммутатора"));
    form->addRow(QStringLiteral("Порт комм.:"), m_commutatorPort);

    // Примечание к коммутатору
    m_commutatorNote = new QLineEdit(this);
    form->addRow(QStringLiteral("Прим. комм.:"), m_commutatorNote);

    // Префикс принадлежности (G/O/K/ROOT)
    m_pref = new QLineEdit(this);
    m_pref->setPlaceholderText(QStringLiteral("G / O / K / ROOT"));
    form->addRow(QStringLiteral("Префикс:"), m_pref);

    // Идентификатор СКС
    m_sksId = new QSpinBox(this);
    m_sksId->setRange(0, 2147483647);
    form->addRow(QStringLiteral("ИД СКС:"), m_sksId);

    // Активность линии
    m_isActive = new QCheckBox(QStringLiteral("Линия активна (в эксплуатации)"), this);
    m_isActive->setChecked(true);
    form->addRow(QStringLiteral("Активна:"), m_isActive);

    // Примечание
    m_notes = new QPlainTextEdit(this);
    m_notes->setFixedHeight(72);
    form->addRow(QStringLiteral("Примечание:"), m_notes);

    layout->addLayout(form);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel, this);
    buttons->button(QDialogButtonBox::Save)->setText(QStringLiteral("Сохранить"));
    buttons->button(QDialogButtonBox::Cancel)->setText(QStringLiteral("Отмена"));
    connect(buttons, &QDialogButtonBox::accepted, this, &CableEditDialog::save);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    layout->addWidget(buttons);

    connect(m_btnSelectEquip, &QPushButton::clicked, this, &CableEditDialog::chooseEquipment);
    connect(m_btnClearEquip, &QPushButton::clicked, this, &CableEditDialog::clearEquipment);
    connect(m_btnSelectComm, &QPushButton::clicked, this, &CableEditDialog::chooseCommutator);
    connect(m_btnClearComm, &QPushButton::clicked, this, &CableEditDialog::clearCommutator);
}

void CableEditDialog::updateEquipmentDisplay()
{
    m_equipmentDisplay->setText(equipmentTitle(m_equipmentId));
    m_equipmentDisplay->setToolTip(m_equipmentId);
    refreshPortHints();
}

void CableEditDialog::updateCommutatorDisplay()
{
    m_commutatorDisplay->setText(equipmentTitle(m_commutatorId));
    m_commutatorDisplay->setToolTip(m_commutatorId);
    refreshPortHints();
}

/** Этап 21 п.6: порты устройства (network_ports) коррелируют с линиями
 *  кабельного журнала: подсказки в полях Порт СВТ/Порт комм. строятся
 *  из портов выбранного устройства + уже занятых линиями портов. */
void CableEditDialog::refreshPortHints()
{
    auto apply = [](QLineEdit *edit, const QStringList &ports,
                    const QStringList &busy, const QString &baseTip) {
        if (QCompleter *c = edit->completer()) {
            if (auto *m = qobject_cast<QStringListModel *>(c->model()))
                m->setStringList(ports);
        }
        QString tip = baseTip;
        if (!ports.isEmpty())
            tip += QStringLiteral("\nПорты устройства: %1").arg(ports.join(", "));
        if (!busy.isEmpty())
            tip += QStringLiteral("\nЗаняты линиями журнала: %1")
                       .arg(busy.join(", "));
        edit->setToolTip(tip);
    };

    // Порт на стороне СВТ
    QStringList svtPorts, svtBusy;
    if (!m_equipmentId.isEmpty()) {
        DbQuery q = dbu::select(QStringLiteral(
            "SELECT DISTINCT TRIM(port) FROM network_ports "
            "WHERE equipment_id = ? AND COALESCE(TRIM(port),'') <> '' "
            "ORDER BY 1"), {m_equipmentId});
        while (q.next())
            svtPorts << q.value(0).toString();
        DbQuery q2 = dbu::select(QStringLiteral(
            "SELECT DISTINCT TRIM(port) FROM cable_journal "
            "WHERE equipment_id = ? AND COALESCE(is_active,1) = 1 "
            "AND COALESCE(TRIM(port),'') <> '' AND id <> ? ORDER BY 1"),
            {m_equipmentId, m_recordId});
        while (q2.next())
            svtBusy << q2.value(0).toString();
    }
    apply(m_port, svtPorts, svtBusy,
          QStringLiteral("Порт на стороне СВТ (например: Gi1/0/24)"));

    // Порт коммутатора
    QStringList commPorts, commBusy;
    if (!m_commutatorId.isEmpty()) {
        DbQuery q = dbu::select(QStringLiteral(
            "SELECT DISTINCT TRIM(port) FROM network_ports "
            "WHERE equipment_id = ? AND COALESCE(TRIM(port),'') <> '' "
            "ORDER BY 1"), {m_commutatorId});
        while (q.next())
            commPorts << q.value(0).toString();
        DbQuery q2 = dbu::select(QStringLiteral(
            "SELECT DISTINCT TRIM(commutator_port) FROM cable_journal "
            "WHERE commutator_id = ? AND COALESCE(is_active,1) = 1 "
            "AND COALESCE(TRIM(commutator_port),'') <> '' AND id <> ? "
            "ORDER BY 1"), {m_commutatorId, m_recordId});
        while (q2.next())
            commBusy << q2.value(0).toString();
        // Порты из подсказок, занятые линиями, не дублируем в списке.
        for (const QString &b : commBusy)
            commPorts.removeAll(b);
        commPorts << commBusy;
    }
    apply(m_commutatorPort, commPorts, commBusy,
          QStringLiteral("Порт коммутатора (например: 24 или Gi1/0/24)"));
}

void CableEditDialog::chooseEquipment()
{
    const QString id = EquipmentSelectDialog::select(this, m_equipmentId);
    if (id.isEmpty())
        return; // отмена или пустой выбор
    m_equipmentId = id;
    updateEquipmentDisplay();
}

void CableEditDialog::clearEquipment()
{
    m_equipmentId.clear();
    updateEquipmentDisplay();
}

void CableEditDialog::chooseCommutator()
{
    const QString id = EquipmentSelectDialog::select(this, m_commutatorId);
    if (id.isEmpty())
        return;
    m_commutatorId = id;
    updateCommutatorDisplay();
}

void CableEditDialog::clearCommutator()
{
    m_commutatorId.clear();
    updateCommutatorDisplay();
}

void CableEditDialog::loadRecord()
{
    DbQuery q = dbu::select(
        QStringLiteral("SELECT line_id, cable_type, cable_length, panel_type, equipment_id, "
                       "port, phone, equipment_note, commutator_id, commutator_port, "
                       "commutator_note, pref, sks_id, socket, workplace, cable_category, "
                       "is_active, notes "
                       "FROM cable_journal WHERE id = ?"),
        {m_recordId});
    if (!q.next()) {
        dbu::showError(this, QStringLiteral("Запись кабельного журнала не найдена."));
        reject();
        return;
    }

    m_lineId->setText(q.value(0).toString());

    const QString cableType = q.value(1).toString();
    if (!cableType.isEmpty())
        m_cableType->setCurrentText(cableType);

    m_cableLength->setValue(q.value(2).toInt());

    const QString panelType = q.value(3).toString();
    if (!panelType.isEmpty())
        m_panelType->setCurrentText(panelType);

    m_equipmentId = q.value(4).toString();
    updateEquipmentDisplay();

    m_port->setText(q.value(5).toString());
    m_phone->setText(q.value(6).toString());
    m_equipmentNote->setText(q.value(7).toString());

    m_commutatorId = q.value(8).toString();
    updateCommutatorDisplay();

    m_commutatorPort->setText(q.value(9).toString());
    m_commutatorNote->setText(q.value(10).toString());
    m_pref->setText(q.value(11).toString());
    m_sksId->setValue(q.value(12).toInt());
    m_socket->setText(q.value(13).toString());
    m_workplace->setText(q.value(14).toString());

    const QString category = q.value(15).toString();
    if (!category.isEmpty())
        m_cableCategory->setCurrentText(category);

    const QVariant active = q.value(16);
    m_isActive->setChecked(active.isNull() ? true : active.toInt() != 0);

    m_notes->setPlainText(q.value(17).toString());
    refreshPortHints();
}

bool CableEditDialog::saveRecord()
{
    if (m_lineId->text().trimmed().isEmpty()) {
        dbu::showError(this, QStringLiteral("Укажите линию."));
        m_lineId->setFocus();
        return false;
    }

    const QString port = m_port->text().trimmed();
    if (!isValidPort(port)) {
        dbu::showError(this, QStringLiteral(
            "Недопустимое значение порта СВТ.\n"
            "Разрешены буквы, цифры и символы / _ . : -"));
        m_port->setFocus();
        return false;
    }

    const QString commPort = m_commutatorPort->text().trimmed();
    if (!isValidPort(commPort)) {
        dbu::showError(this, QStringLiteral(
            "Недопустимое значение порта коммутатора.\n"
            "Разрешены буквы, цифры и символы / _ . : -"));
        m_commutatorPort->setFocus();
        return false;
    }

    const QVariantList values = {
        m_lineId->text().trimmed(),
        m_cableType->currentText().trimmed(),
        m_cableLength->value(),
        m_panelType->currentText().trimmed(),
        m_equipmentId,
        port,
        m_phone->text().trimmed(),
        m_equipmentNote->text().trimmed(),
        m_commutatorId,
        commPort,
        m_commutatorNote->text().trimmed(),
        m_pref->text().trimmed(),
        m_sksId->value(),
        m_socket->text().trimmed(),
        m_workplace->text().trimmed(),
        m_cableCategory->currentText().trimmed(),
        m_isActive->isChecked() ? 1 : 0,
        m_notes->toPlainText().trimmed()};

    const bool isNew = m_recordId.isEmpty();
    bool ok = false;
    if (isNew) {
        // Новая запись - назначаем UUID.
        m_recordId = dbu::uuid();
        ok = dbu::execute(
            QStringLiteral("INSERT INTO cable_journal "
                           "(id, line_id, cable_type, cable_length, panel_type, equipment_id, "
                           "port, phone, equipment_note, commutator_id, commutator_port, "
                           "commutator_note, pref, sks_id, socket, workplace, cable_category, "
                           "is_active, notes) "
                           "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)"),
            QVariantList{m_recordId} + values);
    } else {
        ok = dbu::execute(
            QStringLiteral("UPDATE cable_journal SET "
                           "line_id = ?, cable_type = ?, cable_length = ?, panel_type = ?, "
                           "equipment_id = ?, port = ?, phone = ?, equipment_note = ?, "
                           "commutator_id = ?, commutator_port = ?, commutator_note = ?, "
                           "pref = ?, sks_id = ?, socket = ?, workplace = ?, cable_category = ?, "
                           "is_active = ?, notes = ?, updated_at = CURRENT_TIMESTAMP "
                           "WHERE id = ?"),
            values + QVariantList{m_recordId});
    }

    if (!ok) {
        dbu::showError(this, QStringLiteral("Не удалось сохранить запись кабельного журнала."));
        return false;
    }

    DatabaseManager::instance().logAction(
        isNew ? QStringLiteral("create") : QStringLiteral("update"),
        QStringLiteral("cable_line"), m_recordId,
        QStringLiteral("Линия %1").arg(values.value(0).toString()));
    return true;
}

void CableEditDialog::save()
{
    if (saveRecord())
        accept();
}

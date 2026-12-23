#include "cartridgemovementdialog.h"

#include "database/db_utils.h"
#include "database/databasemanager.h"

#include <QComboBox>
#include <QDateEdit>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QSqlDatabase>
#include <QTimeEdit>
#include <QVBoxLayout>
#include "database/dbquery.h"

namespace {

// Заполнить комбобокс локаций: имя в качества текста, id - в данных.
void fillLocations(QComboBox *combo)
{
    combo->clear();
    combo->addItem(QString(), QString());
    DbQuery q = dbu::select(QStringLiteral("SELECT id, name FROM locations ORDER BY name"));
    while (q.next())
        combo->addItem(q.value(1).toString(), q.value(0));
}

// Заполнить комбобокс техники (принтеры/МФУ/копиры), при отсутствии -
// всей техникой.
void fillEquipment(QComboBox *combo)
{
    const QString printerSql =
        QStringLiteral("SELECT e.id, "
                       "TRIM(COALESCE(e.inventory_number,'') || ' ' || COALESCE(e.model,'')) "
                       "FROM equipment e "
                       "LEFT JOIN equipment_types t ON t.id = e.type_id "
                       "WHERE e.category = 'printer' OR t.category = 'printer' "
                       "ORDER BY e.inventory_number, e.model");

    dbu::fillCombo(combo, printerSql, {}, QStringLiteral("- не выбрано -"));
    if (combo->count() <= 1) {
        dbu::fillCombo(combo,
                       QStringLiteral("SELECT id, "
                                      "TRIM(COALESCE(inventory_number,'') || ' ' || COALESCE(model,'')) "
                                      "FROM equipment ORDER BY inventory_number, model"),
                       {}, QStringLiteral("- не выбрано -"));
    }
}

} // namespace

CartridgeMovementDialog::CartridgeMovementDialog(QWidget *parent, const QString &movementId,
                                                 const QString &presetCartridgeId)
    : QDialog(parent)
    , m_id(movementId)
{
    setWindowTitle(m_id.isEmpty() ? QStringLiteral("Перемещение картриджа")
                                  : QStringLiteral("Редактирование перемещения"));
    resize(520, 520);

    buildUi();
    loadCombos();

    if (!m_id.isEmpty()) {
        loadData();
    } else if (!presetCartridgeId.isEmpty()) {
        const int idx = m_cartridge->findData(presetCartridgeId);
        if (idx >= 0)
            m_cartridge->setCurrentIndex(idx);
    }
}

void CartridgeMovementDialog::buildUi()
{
    auto *layout = new QVBoxLayout(this);
    auto *form = new QFormLayout();
    form->setLabelAlignment(Qt::AlignRight);

    m_cartridge = new QComboBox(this);
    m_cartridge->setMinimumWidth(320);

    // Локации - редактируемые списки, допускают свободный ввод.
    m_fromLocation = new QComboBox(this);
    m_fromLocation->setEditable(true);
    m_toLocation = new QComboBox(this);
    m_toLocation->setEditable(true);

    // Техника (принтеры) - выбор из списка.
    m_fromEquipment = new QComboBox(this);
    m_toEquipment = new QComboBox(this);

    m_status = new QComboBox(this);
    m_status->addItem(QStringLiteral("- авто -"), QString());
    m_status->addItem(QStringLiteral("В работе"), QStringLiteral("in_use"));
    m_status->addItem(QStringLiteral("На складе"), QStringLiteral("stock"));
    m_status->addItem(QStringLiteral("Заправлен"), QStringLiteral("refilled"));
    m_status->addItem(QStringLiteral("Списан"), QStringLiteral("written_off"));

    m_reason = new QLineEdit(this);
    m_reason->setPlaceholderText(QStringLiteral("Причина перемещения"));

    m_date = new QDateEdit(QDate::currentDate(), this);
    m_date->setCalendarPopup(true);
    m_date->setDisplayFormat(QStringLiteral("dd.MM.yyyy"));

    m_time = new QTimeEdit(QTime::currentTime(), this);
    m_time->setDisplayFormat(QStringLiteral("HH:mm"));

    auto *hint = new QLabel(
        QStringLiteral("Чтобы снять картридж с принтера, оставьте поля техники "
                       "пустыми и укажите локацию (или очистите обе цели)."),
        this);
    hint->setWordWrap(true);

    form->addRow(QStringLiteral("Картридж:"), m_cartridge);
    form->addRow(QStringLiteral("Откуда - локация:"), m_fromLocation);
    form->addRow(QStringLiteral("Откуда - техника:"), m_fromEquipment);
    form->addRow(QStringLiteral("Куда - локация:"), m_toLocation);
    form->addRow(QStringLiteral("Куда - техника:"), m_toEquipment);
    form->addRow(QStringLiteral("Статус:"), m_status);
    form->addRow(QStringLiteral("Причина:"), m_reason);
    form->addRow(QStringLiteral("Дата:"), m_date);
    form->addRow(QStringLiteral("Время:"), m_time);

    layout->addWidget(hint);
    layout->addLayout(form);
    layout->addStretch();

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel, this);
    buttons->button(QDialogButtonBox::Save)->setText(QStringLiteral("Сохранить"));
    buttons->button(QDialogButtonBox::Cancel)->setText(QStringLiteral("Отмена"));
    connect(buttons, &QDialogButtonBox::accepted, this, &CartridgeMovementDialog::save);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    layout->addWidget(buttons);
}

void CartridgeMovementDialog::loadCombos()
{
    dbu::fillCombo(m_cartridge,
                   QStringLiteral("SELECT id, "
                                  "COALESCE(NULLIF(model,''),'(без модели)') || "
                                  "CASE WHEN COALESCE(serial_number,'') <> '' "
                                  "     THEN ' [' || serial_number || ']' ELSE '' END "
                                  "FROM cartridges ORDER BY model"),
                   {}, QStringLiteral("- не выбран -"));

    fillLocations(m_fromLocation);
    fillLocations(m_toLocation);
    fillEquipment(m_fromEquipment);
    fillEquipment(m_toEquipment);
}

void CartridgeMovementDialog::loadData()
{
    DbQuery q = dbu::select(
        QStringLiteral("SELECT cartridge_id, from_location, to_location, reason, date, time "
                       "FROM cartridge_movements WHERE id = ?"),
        { m_id });
    if (!q.next())
        return;

    const int cartIdx = m_cartridge->findData(q.value(0).toString());
    if (cartIdx >= 0)
        m_cartridge->setCurrentIndex(cartIdx);

    // Восстанавливаем 'откуда'/'куда': сначала ищем локацию по имени,
    // затем технику по подписи.
    const QString from = q.value(1).toString();
    const QString to = q.value(2).toString();

    auto restore = [](const QString &text, QComboBox *location, QComboBox *equipment) {
        if (text.isEmpty())
            return;
        const int locIdx = location->findText(text);
        if (locIdx >= 0) {
            location->setCurrentIndex(locIdx);
            return;
        }
        const int eqIdx = equipment->findText(text);
        if (eqIdx >= 0) {
            equipment->setCurrentIndex(eqIdx);
            return;
        }
        location->setCurrentText(text);
    };

    restore(from, m_fromLocation, m_fromEquipment);
    restore(to, m_toLocation, m_toEquipment);

    m_reason->setText(q.value(3).toString());
    const QDate date = QDate::fromString(q.value(4).toString(), Qt::ISODate);
    if (date.isValid())
        m_date->setDate(date);
    const QTime time = QTime::fromString(q.value(5).toString(), QStringLiteral("HH:mm"));
    if (time.isValid())
        m_time->setTime(time);
}

void CartridgeMovementDialog::save()
{
    if (m_cartridge->currentData().toString().isEmpty()) {
        QMessageBox::warning(this, QStringLiteral("Проверка"),
                             QStringLiteral("Выберите картридж."));
        m_cartridge->setFocus();
        return;
    }

    const QString cartridgeId = m_cartridge->currentData().toString();

    const QString toLocationId = m_toLocation->currentData().toString();
    const QString toLocationText = m_toLocation->currentText().trimmed();
    const QString toEquipmentId = m_toEquipment->currentData().toString();
    const QString toEquipmentText = m_toEquipment->currentText().trimmed();

    const QString from = m_fromEquipment->currentData().toString().isEmpty()
                             ? m_fromLocation->currentText().trimmed()
                             : m_fromEquipment->currentText();
    const QString to = toEquipmentId.isEmpty() ? toLocationText : toEquipmentText;

    // Итоговое размещение картриджа.
    QString newEquipmentId;
    QString newLocationId;
    QString derivedStatus;
    if (!toEquipmentId.isEmpty()) {
        newEquipmentId = toEquipmentId;
        newLocationId = dbu::scalar(
            QStringLiteral("SELECT location_id FROM equipment WHERE id = ?"),
            { toEquipmentId }).toString();
        derivedStatus = QStringLiteral("in_use");
    } else if (!toLocationId.isEmpty()) {
        newLocationId = toLocationId;
        derivedStatus = QStringLiteral("stock");
    } else {
        derivedStatus = QStringLiteral("stock");
    }

    const QString explicitStatus = m_status->currentData().toString();
    const QString status = explicitStatus.isEmpty() ? derivedStatus : explicitStatus;

    QSqlDatabase db = DatabaseManager::instance().database();
    const bool inTransaction = db.transaction();

    bool ok = false;
    if (m_id.isEmpty()) {
        const QString id = dbu::uuid();
        ok = dbu::execute(
            QStringLiteral("INSERT INTO cartridge_movements "
                           "(id, cartridge_id, from_location, to_location, reason, date, time, created_at) "
                           "VALUES (?,?,?,?,?,?,?, CURRENT_TIMESTAMP)"),
            { id, cartridgeId, from, to, m_reason->text().trimmed(),
              m_date->date().toString(Qt::ISODate),
              m_time->time().toString(QStringLiteral("HH:mm")) });
        if (ok) {
            DatabaseManager::instance().logAction(
                QStringLiteral("create"), QStringLiteral("cartridge_movement"), id,
                QStringLiteral("Перемещение картриджа: ") + from + QStringLiteral(" -> ") + to);
        }
    } else {
        ok = dbu::execute(
            QStringLiteral("UPDATE cartridge_movements SET cartridge_id=?, from_location=?, "
                           "to_location=?, reason=?, date=?, time=? WHERE id=?"),
            { cartridgeId, from, to, m_reason->text().trimmed(),
              m_date->date().toString(Qt::ISODate),
              m_time->time().toString(QStringLiteral("HH:mm")), m_id });
        if (ok) {
            DatabaseManager::instance().logAction(
                QStringLiteral("update"), QStringLiteral("cartridge_movement"), m_id,
                QStringLiteral("Изменено перемещение картриджа: ") + from + QStringLiteral(" -> ") + to);
        }
    }

    // Обновляем текущее размещение и статус картриджа.
    if (ok) {
        ok = dbu::execute(
            QStringLiteral("UPDATE cartridges SET equipment_id=?, location_id=?, status=?, "
                           "updated_at=CURRENT_TIMESTAMP WHERE id=?"),
            { newEquipmentId.isEmpty() ? QVariant() : QVariant(newEquipmentId),
              newLocationId.isEmpty() ? QVariant() : QVariant(newLocationId),
              status,
              cartridgeId });
    }

    if (inTransaction) {
        if (ok)
            db.commit();
        else
            db.rollback();
    }

    if (!ok) {
        dbu::showError(this, QStringLiteral("Не удалось сохранить перемещение."));
        return;
    }
    accept();
}

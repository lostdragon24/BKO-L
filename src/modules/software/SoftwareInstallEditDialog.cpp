#include "SoftwareInstallEditDialog.h"
#include "database/db_utils.h"
#include "database/databasemanager.h"

#include <QFormLayout>
#include <QVBoxLayout>
#include <QLineEdit>
#include <QComboBox>
#include <QDateEdit>
#include <QPlainTextEdit>
#include <QDialogButtonBox>
#include <QPushButton>
#include <QMessageBox>
#include <QDate>
#include <QVariant>
#include "database/dbquery.h"

namespace {
// Специальная пустая дата: значение ниже реальных дат, выводится как не указана.
QDate emptyDateSentinel() { return QDate(1900, 1, 1); }

QDate dateFromVariant(const QVariant &v)
{
    const QDate d = QDate::fromString(v.toString(), Qt::ISODate);
    return d.isValid() ? d : emptyDateSentinel();
}
} // namespace

SoftwareInstallEditDialog::SoftwareInstallEditDialog(QWidget *parent, const QString &id)
    : QDialog(parent)
    , m_id(id)
{
    setupUi();
    loadEquipment();
    loadCatalog();
    if (!m_id.isEmpty())
        load();
}

void SoftwareInstallEditDialog::setupUi()
{
    setWindowTitle(m_id.isEmpty() ? QStringLiteral("Установка ПО")
                                  : QStringLiteral("Редактирование установки ПО"));
    resize(520, 480);

    m_equipment = new QComboBox(this);

    m_software = new QComboBox(this);
    m_softwareName = new QLineEdit(this);
    m_softwareName->setPlaceholderText(QStringLiteral("Название ПО (ручной ввод)"));

    m_licenseKey = new QLineEdit(this);

    m_licenseType = new QComboBox(this);
    m_licenseType->setEditable(true);
    m_licenseType->addItems({QStringLiteral("Бесплатная"), QStringLiteral("Платная"),
                             QStringLiteral("Подписка"), QStringLiteral("OEM")});

    m_installDate = new QDateEdit(this);
    m_installDate->setCalendarPopup(true);
    m_installDate->setDisplayFormat(QStringLiteral("dd.MM.yyyy"));
    m_installDate->setMinimumDate(emptyDateSentinel());
    m_installDate->setSpecialValueText(QStringLiteral("не указана"));
    m_installDate->setDate(emptyDateSentinel());

    m_expireDate = new QDateEdit(this);
    m_expireDate->setCalendarPopup(true);
    m_expireDate->setDisplayFormat(QStringLiteral("dd.MM.yyyy"));
    m_expireDate->setMinimumDate(emptyDateSentinel());
    m_expireDate->setSpecialValueText(QStringLiteral("не указана"));
    m_expireDate->setDate(emptyDateSentinel());

    m_publisher = new QLineEdit(this);
    m_notes = new QPlainTextEdit(this);

    auto *form = new QFormLayout;
    form->addRow(QStringLiteral("Оборудование:"), m_equipment);
    form->addRow(QStringLiteral("ПО из каталога:"), m_software);
    form->addRow(QStringLiteral("Название ПО:"), m_softwareName);
    form->addRow(QStringLiteral("Ключ лицензии:"), m_licenseKey);
    form->addRow(QStringLiteral("Тип лицензии:"), m_licenseType);
    form->addRow(QStringLiteral("Дата установки:"), m_installDate);
    form->addRow(QStringLiteral("Дата окончания:"), m_expireDate);
    form->addRow(QStringLiteral("Издатель:"), m_publisher);
    form->addRow(QStringLiteral("Заметки:"), m_notes);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel, this);
    buttons->button(QDialogButtonBox::Save)->setText(QStringLiteral("Сохранить"));
    buttons->button(QDialogButtonBox::Cancel)->setText(QStringLiteral("Отмена"));
    connect(buttons, &QDialogButtonBox::accepted, this, &SoftwareInstallEditDialog::save);
    connect(buttons, &QDialogButtonBox::rejected, this, &SoftwareInstallEditDialog::reject);

    connect(m_software, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &SoftwareInstallEditDialog::onSoftwareChanged);

    auto *layout = new QVBoxLayout(this);
    layout->addLayout(form);
    layout->addWidget(buttons);
}

void SoftwareInstallEditDialog::loadEquipment()
{
    // Первый пункт - не выбрано (equipment_id может быть пустым).
    dbu::fillCombo(m_equipment,
                   "SELECT id, COALESCE(NULLIF(network_name, ''), NULLIF(inventory_number, ''), "
                   "NULLIF(model, ''), '-') AS label "
                   "FROM equipment ORDER BY label COLLATE NOCASE",
                   {}, QStringLiteral("(не выбрано)"));
}

void SoftwareInstallEditDialog::loadCatalog()
{
    m_software->clear();
    m_software->addItem(QStringLiteral("- ручной ввод -"), QString());

    DbQuery q = dbu::select("SELECT id, name FROM software_catalog "
                              "ORDER BY name COLLATE NOCASE");
    while (q.next())
        m_software->addItem(q.value(1).toString(), q.value(0));
}

void SoftwareInstallEditDialog::onSoftwareChanged()
{
    const QString softwareId = m_software->currentData().toString();

    if (softwareId.isEmpty()) {
        // Ручной ввод - пользователь сам указывает название и издателя.
        m_softwareName->setEnabled(true);
        m_softwareName->setFocus();
        return;
    }

    DbQuery q = dbu::select("SELECT name, publisher, license_type FROM software_catalog WHERE id = ?",
                              {softwareId});
    if (q.next()) {
        m_softwareName->setText(q.value(0).toString());
        m_publisher->setText(q.value(1).toString());
        const QString licenseType = q.value(2).toString();
        if (!licenseType.isEmpty())
            m_licenseType->setCurrentText(licenseType);
    }
    // Название подставляется из каталога, ручное редактирование не требуется.
    m_softwareName->setEnabled(false);
}

void SoftwareInstallEditDialog::load()
{
    DbQuery q = dbu::select(
        "SELECT equipment_id, software_id, software_name, license_key, license_type, "
        "install_date, expire_date, publisher, notes "
        "FROM software_installations WHERE id = ?", {m_id});
    if (!q.next())
        return;

    const QString equipmentId = q.value(0).toString();
    const int eqIndex = m_equipment->findData(equipmentId);
    m_equipment->setCurrentIndex(eqIndex >= 0 ? eqIndex : 0);

    const QString softwareId = q.value(1).toString();
    const int swIndex = m_software->findData(softwareId);
    m_software->setCurrentIndex(swIndex >= 0 ? swIndex : 0);

    m_softwareName->setText(q.value(2).toString());
    m_licenseKey->setText(q.value(3).toString());
    m_licenseType->setCurrentText(q.value(4).toString());
    m_installDate->setDate(dateFromVariant(q.value(5)));
    m_expireDate->setDate(dateFromVariant(q.value(6)));
    m_publisher->setText(q.value(7).toString());
    m_notes->setPlainText(q.value(8).toString());

    // Если ПО выбрано из каталога - название защищено от ручной правки.
    if (!softwareId.isEmpty())
        m_softwareName->setEnabled(false);
}

void SoftwareInstallEditDialog::save()
{
    const QString softwareId = m_software->currentData().toString();
    QString softwareName = m_softwareName->text().trimmed();
    if (softwareName.isEmpty() && !softwareId.isEmpty())
        softwareName = m_software->currentText();

    if (softwareName.isEmpty()) {
        QMessageBox::warning(this, QStringLiteral("Проверка"),
                             QStringLiteral("Выберите ПО из каталога или укажите название вручную."));
        m_softwareName->setFocus();
        return;
    }

    const QVariant equipmentId = m_equipment->currentData().toString().isEmpty()
                                     ? QVariant()
                                     : m_equipment->currentData();
    const QVariant softwareIdVar = softwareId.isEmpty() ? QVariant() : QVariant(softwareId);
    const QString licenseKey = m_licenseKey->text().trimmed();
    const QString licenseType = m_licenseType->currentText().trimmed();
    const QVariant installDate = m_installDate->date() == emptyDateSentinel()
                                     ? QVariant()
                                     : m_installDate->date().toString(Qt::ISODate);
    const QVariant expireDate = m_expireDate->date() == emptyDateSentinel()
                                    ? QVariant()
                                    : m_expireDate->date().toString(Qt::ISODate);
    const QString publisher = m_publisher->text().trimmed();
    const QString notes = m_notes->toPlainText().trimmed();

    bool ok = false;
    if (m_id.isEmpty()) {
        m_id = dbu::uuid();
        ok = dbu::execute(
            "INSERT INTO software_installations (id, equipment_id, software_id, software_name, "
            "license_key, license_type, install_date, expire_date, publisher, notes) "
            "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?)",
            {m_id, equipmentId, softwareIdVar, softwareName, licenseKey, licenseType,
             installDate, expireDate, publisher, notes});
        if (ok)
            DatabaseManager::instance().logAction("create", "software_installations", m_id,
                                                  QStringLiteral("Установлено ПО: %1").arg(softwareName));
    } else {
        ok = dbu::execute(
            "UPDATE software_installations SET equipment_id = ?, software_id = ?, "
            "software_name = ?, license_key = ?, license_type = ?, install_date = ?, "
            "expire_date = ?, publisher = ?, notes = ? WHERE id = ?",
            {equipmentId, softwareIdVar, softwareName, licenseKey, licenseType,
             installDate, expireDate, publisher, notes, m_id});
        if (ok)
            DatabaseManager::instance().logAction("update", "software_installations", m_id,
                                                  QStringLiteral("Изменена установка ПО: %1").arg(softwareName));
    }

    if (!ok) {
        dbu::showError(this, QStringLiteral("Не удалось сохранить установку ПО."));
        return;
    }
    accept();
}

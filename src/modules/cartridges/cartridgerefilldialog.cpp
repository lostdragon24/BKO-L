#include "cartridgerefilldialog.h"

#include "database/db_utils.h"
#include "database/databasemanager.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDateEdit>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QSqlDatabase>
#include <QTextEdit>
#include <QVBoxLayout>
#include "database/dbquery.h"

CartridgeRefillDialog::CartridgeRefillDialog(QWidget *parent, const QString &refillId,
                                             const QString &presetCartridgeId)
    : QDialog(parent)
    , m_id(refillId)
{
    setWindowTitle(m_id.isEmpty() ? QStringLiteral("Добавление заправки")
                                  : QStringLiteral("Редактирование заправки"));
    resize(480, 460);

    buildUi();
    loadCartridges();
    if (!m_id.isEmpty())
        loadData();
    else if (!presetCartridgeId.isEmpty()) {
        const int idx = m_cartridge->findData(presetCartridgeId);
        if (idx >= 0)
            m_cartridge->setCurrentIndex(idx);
    }
}

void CartridgeRefillDialog::buildUi()
{
    auto *layout = new QVBoxLayout(this);
    auto *form = new QFormLayout();
    form->setLabelAlignment(Qt::AlignRight);

    m_cartridge = new QComboBox(this);
    m_cartridge->setMinimumWidth(320);

    m_date = new QDateEdit(QDate::currentDate(), this);
    m_date->setCalendarPopup(true);
    m_date->setDisplayFormat(QStringLiteral("dd.MM.yyyy"));

    m_number = new QLineEdit(this);
    m_number->setPlaceholderText(QStringLiteral("Номер заправки"));

    m_amount = new QDoubleSpinBox(this);
    m_amount->setRange(0, 100000000);
    m_amount->setDecimals(2);
    m_amount->setSuffix(QStringLiteral(" \u20BD"));

    m_act = new QLineEdit(this);
    m_act->setPlaceholderText(QStringLiteral("Номер акта"));

    m_cost = new QDoubleSpinBox(this);
    m_cost->setRange(0, 100000000);
    m_cost->setDecimals(2);
    m_cost->setSuffix(QStringLiteral(" \u20BD"));

    m_paper = new QLineEdit(this);

    m_restored = new QCheckBox(QStringLiteral("Восстановлен"), this);
    m_restored->setChecked(true);

    m_notes = new QTextEdit(this);
    m_notes->setFixedHeight(70);

    form->addRow(QStringLiteral("Картридж:"), m_cartridge);
    form->addRow(QStringLiteral("Дата заправки:"), m_date);
    form->addRow(QStringLiteral("Номер:"), m_number);
    form->addRow(QStringLiteral("Сумма:"), m_amount);
    form->addRow(QStringLiteral("Акт:"), m_act);
    form->addRow(QStringLiteral("Стоимость:"), m_cost);
    form->addRow(QStringLiteral("Бумага:"), m_paper);
    form->addRow(QString(), m_restored);
    form->addRow(QStringLiteral("Заметки:"), m_notes);

    layout->addLayout(form);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel, this);
    buttons->button(QDialogButtonBox::Save)->setText(QStringLiteral("Сохранить"));
    buttons->button(QDialogButtonBox::Cancel)->setText(QStringLiteral("Отмена"));
    connect(buttons, &QDialogButtonBox::accepted, this, &CartridgeRefillDialog::save);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    layout->addWidget(buttons);
}

void CartridgeRefillDialog::loadCartridges()
{
    dbu::fillCombo(m_cartridge,
                   QStringLiteral("SELECT id, "
                                  "COALESCE(NULLIF(model,''),'(без модели)') || "
                                  "CASE WHEN COALESCE(serial_number,'') <> '' "
                                  "     THEN ' [' || serial_number || ']' ELSE '' END "
                                  "FROM cartridges ORDER BY model"),
                   {}, QStringLiteral("- не выбран -"));
}

void CartridgeRefillDialog::loadData()
{
    DbQuery q = dbu::select(
        QStringLiteral("SELECT cartridge_id, date, number, amount, act_number, cost, "
                       "paper, restored, notes FROM cartridge_refills WHERE id = ?"),
        { m_id });
    if (!q.next())
        return;

    const int idx = m_cartridge->findData(q.value(0).toString());
    if (idx >= 0)
        m_cartridge->setCurrentIndex(idx);

    const QDate date = QDate::fromString(q.value(1).toString(), Qt::ISODate);
    if (date.isValid())
        m_date->setDate(date);

    m_number->setText(q.value(2).toString());
    m_amount->setValue(q.value(3).toDouble());
    m_act->setText(q.value(4).toString());
    m_cost->setValue(q.value(5).toDouble());
    m_paper->setText(q.value(6).toString());
    m_restored->setChecked(q.value(7).toBool());
    m_notes->setPlainText(q.value(8).toString());
}

void CartridgeRefillDialog::save()
{
    if (m_cartridge->currentData().toString().isEmpty()) {
        QMessageBox::warning(this, QStringLiteral("Проверка"),
                             QStringLiteral("Выберите картридж."));
        m_cartridge->setFocus();
        return;
    }

    const QString cartridgeId = m_cartridge->currentData().toString();
    const QVariantList values = {
        cartridgeId,
        m_date->date().toString(Qt::ISODate),
        m_number->text().trimmed(),
        m_amount->value(),
        m_act->text().trimmed(),
        m_cost->value(),
        m_paper->text().trimmed(),
        m_restored->isChecked() ? 1 : 0,
        m_notes->toPlainText().trimmed()
    };

    // При создании заправки увеличиваем счётчик заправок и напечатанные
    // страницы (на ресурс картриджа), переводя его в статус 'Заправлен'.
    const int yieldPages = dbu::scalar(
        QStringLiteral("SELECT COALESCE(yield_pages, 0) FROM cartridges WHERE id = ?"),
        { cartridgeId }).toInt();

    QSqlDatabase db = DatabaseManager::instance().database();
    const bool inTransaction = db.transaction();

    bool ok = false;
    if (m_id.isEmpty()) {
        const QString id = dbu::uuid();
        ok = dbu::execute(
            QStringLiteral("INSERT INTO cartridge_refills "
                           "(id, cartridge_id, date, number, amount, act_number, cost, "
                           "paper, restored, notes, created_at) "
                           "VALUES (?,?,?,?,?,?,?,?,?,?, CURRENT_TIMESTAMP)"),
            QVariantList{ id } + values);
        if (ok) {
            ok = dbu::execute(
                QStringLiteral("UPDATE cartridges SET "
                               "refill_count = COALESCE(refill_count, 0) + 1, "
                               "pages_printed = COALESCE(pages_printed, 0) + ?, "
                               "status = CASE WHEN status IN ('in_use','stock') "
                               "             THEN 'refilled' ELSE status END, "
                               "updated_at = CURRENT_TIMESTAMP "
                               "WHERE id = ?"),
                { yieldPages, cartridgeId });
            if (ok) {
                DatabaseManager::instance().logAction(
                    QStringLiteral("create"), QStringLiteral("cartridge_refill"), id,
                    QStringLiteral("Добавлена заправка картриджа; напечатано += %1")
                        .arg(yieldPages));
            }
        }
    } else {
        ok = dbu::execute(
            QStringLiteral("UPDATE cartridge_refills SET cartridge_id=?, date=?, number=?, "
                           "amount=?, act_number=?, cost=?, paper=?, restored=?, notes=? "
                           "WHERE id=?"),
            values + QVariantList{ m_id });
        if (ok) {
            DatabaseManager::instance().logAction(
                QStringLiteral("update"), QStringLiteral("cartridge_refill"), m_id,
                QStringLiteral("Изменена заправка картриджа"));
        }
    }

    if (inTransaction) {
        if (ok)
            db.commit();
        else
            db.rollback();
    }

    if (!ok) {
        dbu::showError(this, QStringLiteral("Не удалось сохранить заправку."));
        return;
    }
    accept();
}

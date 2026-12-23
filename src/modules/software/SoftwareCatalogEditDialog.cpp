#include "SoftwareCatalogEditDialog.h"
#include "database/db_utils.h"
#include "database/databasemanager.h"

#include <QFormLayout>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QLineEdit>
#include <QComboBox>
#include <QPlainTextEdit>
#include <QDialogButtonBox>
#include <QPushButton>
#include <QMessageBox>
#include "database/dbquery.h"

namespace {
const char *kSqlSelect =
    "SELECT name, publisher, version, license_type, notes "
    "FROM software_catalog WHERE id = ?";
}

SoftwareCatalogEditDialog::SoftwareCatalogEditDialog(QWidget *parent, const QString &id)
    : QDialog(parent)
    , m_id(id)
{
    setupUi();
    if (!m_id.isEmpty())
        load();
}

void SoftwareCatalogEditDialog::setupUi()
{
    setWindowTitle(m_id.isEmpty() ? QStringLiteral("Новое ПО в каталоге")
                                  : QStringLiteral("Редактирование ПО в каталоге"));
    resize(480, 360);

    m_name = new QLineEdit(this);
    m_publisher = new QLineEdit(this);
    m_version = new QLineEdit(this);

    m_licenseType = new QComboBox(this);
    m_licenseType->setEditable(true);
    m_licenseType->addItems({QStringLiteral("Бесплатная"), QStringLiteral("Платная"),
                             QStringLiteral("Подписка"), QStringLiteral("OEM")});

    m_notes = new QPlainTextEdit(this);

    auto *form = new QFormLayout;
    form->addRow(QStringLiteral("Название:"), m_name);
    form->addRow(QStringLiteral("Издатель:"), m_publisher);
    form->addRow(QStringLiteral("Версия:"), m_version);
    form->addRow(QStringLiteral("Тип лицензии:"), m_licenseType);
    form->addRow(QStringLiteral("Заметки:"), m_notes);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel, this);
    buttons->button(QDialogButtonBox::Save)->setText(QStringLiteral("Сохранить"));
    buttons->button(QDialogButtonBox::Cancel)->setText(QStringLiteral("Отмена"));
    connect(buttons, &QDialogButtonBox::accepted, this, &SoftwareCatalogEditDialog::save);
    connect(buttons, &QDialogButtonBox::rejected, this, &SoftwareCatalogEditDialog::reject);

    auto *layout = new QVBoxLayout(this);
    layout->addLayout(form);
    layout->addWidget(buttons);
}

void SoftwareCatalogEditDialog::load()
{
    DbQuery q = dbu::select(QString::fromLatin1(kSqlSelect), {m_id});
    if (q.next()) {
        m_name->setText(q.value(0).toString());
        m_publisher->setText(q.value(1).toString());
        m_version->setText(q.value(2).toString());
        m_licenseType->setCurrentText(q.value(3).toString());
        m_notes->setPlainText(q.value(4).toString());
    }
}

void SoftwareCatalogEditDialog::save()
{
    const QString name = m_name->text().trimmed();
    if (name.isEmpty()) {
        QMessageBox::warning(this, QStringLiteral("Проверка"),
                             QStringLiteral("Укажите название программного обеспечения."));
        m_name->setFocus();
        return;
    }

    const QString publisher = m_publisher->text().trimmed();
    const QString version = m_version->text().trimmed();
    const QString licenseType = m_licenseType->currentText().trimmed();
    const QString notes = m_notes->toPlainText().trimmed();

    bool ok = false;
    if (m_id.isEmpty()) {
        m_id = dbu::uuid();
        ok = dbu::execute(
            "INSERT INTO software_catalog (id, name, publisher, version, license_type, notes) "
            "VALUES (?, ?, ?, ?, ?, ?)",
            {m_id, name, publisher, version, licenseType, notes});
        if (ok)
            DatabaseManager::instance().logAction("create", "software_catalog", m_id,
                                                  QStringLiteral("Добавлено ПО: %1").arg(name));
    } else {
        ok = dbu::execute(
            "UPDATE software_catalog SET name = ?, publisher = ?, version = ?, "
            "license_type = ?, notes = ? WHERE id = ?",
            {name, publisher, version, licenseType, notes, m_id});
        if (ok)
            DatabaseManager::instance().logAction("update", "software_catalog", m_id,
                                                  QStringLiteral("Изменено ПО: %1").arg(name));
    }

    if (!ok) {
        dbu::showError(this, QStringLiteral("Не удалось сохранить запись каталога."));
        return;
    }
    accept();
}

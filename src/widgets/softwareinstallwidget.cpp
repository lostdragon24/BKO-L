#include "softwareinstallwidget.h"

#include "database/db_utils.h"
#include "database/databasemanager.h"

#include <QCheckBox>
#include <QColor>
#include <QComboBox>
#include <QDate>
#include <QDateEdit>
#include <QDialogButtonBox>
#include <QFont>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QStringList>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QVBoxLayout>
#include <QVariant>
#include "database/dbquery.h"

namespace {

QDate emptyDate() { return QDate(1900, 1, 1); }

QDate dateFromVariant(const QVariant &value)
{
    if (!value.isValid() || value.isNull())
        return emptyDate();
    const QDate date = QDate::fromString(value.toString(), Qt::ISODate);
    return date.isValid() ? date : emptyDate();
}

QString displayDate(const QVariant &value)
{
    const QDate date = dateFromVariant(value);
    return date == emptyDate() ? QString() : date.toString(QStringLiteral("dd.MM.yyyy"));
}

class SoftwareInstallDialog : public QDialog
{
public:
    SoftwareInstallDialog(const QString &equipmentId,
                          const QString &installationId = QString(),
                          QWidget *parent = nullptr)
        : QDialog(parent)
        , m_equipmentId(equipmentId)
        , m_id(installationId)
    {
        setupUi();
        loadCatalog();
        loadLicenseTypes();
        if (!m_id.isEmpty())
            loadData();
    }

    QString savedId() const { return m_id; }

private:
    void setupUi()
    {
        setWindowTitle(m_id.isEmpty() ? QStringLiteral("Установка ПО")
                                      : QStringLiteral("Редактирование установки ПО"));
        resize(540, 480);

        m_software = new QComboBox(this);
        m_software->setEditable(true);
        m_software->setInsertPolicy(QComboBox::NoInsert);
        m_software->setMinimumWidth(300);

        m_name = new QLineEdit(this);
        m_name->setPlaceholderText(QStringLiteral("Название ПО"));
        m_licenseKey = new QLineEdit(this);

        m_licenseType = new QComboBox(this);
        m_licenseType->setEditable(true);

        m_installDate = new QDateEdit(this);
        m_installDate->setCalendarPopup(true);
        m_installDate->setDisplayFormat(QStringLiteral("dd.MM.yyyy"));
        m_installDate->setMinimumDate(emptyDate());
        m_installDate->setSpecialValueText(QStringLiteral("не указана"));
        m_installDate->setDate(QDate::currentDate());

        m_expireDate = new QDateEdit(this);
        m_expireDate->setCalendarPopup(true);
        m_expireDate->setDisplayFormat(QStringLiteral("dd.MM.yyyy"));
        m_expireDate->setMinimumDate(emptyDate());
        m_expireDate->setSpecialValueText(QStringLiteral("не указана"));
        m_expireDate->setDate(emptyDate());

        m_publisher = new QLineEdit(this);
        m_notes = new QPlainTextEdit(this);
        m_notes->setFixedHeight(70);

        auto *form = new QFormLayout;
        form->setLabelAlignment(Qt::AlignRight);
        form->addRow(QStringLiteral("ПО из каталога:"), m_software);
        form->addRow(QStringLiteral("Название ПО:"), m_name);
        form->addRow(QStringLiteral("Ключ лицензии:"), m_licenseKey);
        form->addRow(QStringLiteral("Тип лицензии:"), m_licenseType);
        form->addRow(QStringLiteral("Дата установки:"), m_installDate);
        form->addRow(QStringLiteral("Действует до:"), m_expireDate);
        form->addRow(QStringLiteral("Издатель:"), m_publisher);
        form->addRow(QStringLiteral("Примечания:"), m_notes);

        auto *buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel,
                                             this);
        buttons->button(QDialogButtonBox::Save)->setText(QStringLiteral("Сохранить"));
        buttons->button(QDialogButtonBox::Cancel)->setText(QStringLiteral("Отмена"));
        connect(buttons, &QDialogButtonBox::accepted, this, &SoftwareInstallDialog::save);
        connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
        connect(m_software, QOverload<int>::of(&QComboBox::currentIndexChanged),
                this, &SoftwareInstallDialog::onSoftwareChanged);

        auto *layout = new QVBoxLayout(this);
        layout->addLayout(form);
        layout->addStretch();
        layout->addWidget(buttons);
    }

    void loadCatalog()
    {
        m_software->clear();
        m_software->addItem(QStringLiteral("- ручной ввод -"), QString());
        DbQuery q = dbu::select(
            "SELECT id, name FROM software_catalog ORDER BY name COLLATE NOCASE");
        while (q.next())
            m_software->addItem(q.value(1).toString(), q.value(0));
    }

    void loadLicenseTypes()
    {
        QStringList types;
        DbQuery q = dbu::select(
            "SELECT name FROM dictionaries WHERE dict_type = 'license_type' "
            "AND COALESCE(is_archived, 0) = 0 ORDER BY name COLLATE NOCASE");
        while (q.next())
            types.append(q.value(0).toString());

        if (types.isEmpty())
            types = { QStringLiteral("Бессрочная"), QStringLiteral("Подписка"),
                      QStringLiteral("OEM"), QStringLiteral("Freeware") };
        m_licenseType->addItems(types);
    }

    void onSoftwareChanged()
    {
        const QString softwareId = m_software->currentData().toString();
        if (softwareId.isEmpty())
            return;

        DbQuery q = dbu::select(
            "SELECT name, publisher, version FROM software_catalog WHERE id = ?",
            {softwareId});
        if (!q.next())
            return;

        m_name->setText(q.value(0).toString());
        m_publisher->setText(q.value(1).toString());
    }

    void loadData()
    {
        DbQuery q = dbu::select(
            "SELECT software_id, software_name, license_key, license_type, install_date, "
            "expire_date, publisher, notes FROM software_installations WHERE id = ?",
            {m_id});
        if (!q.next())
            return;

        const QString softwareId = q.value(0).toString();
        const int softwareIndex = m_software->findData(softwareId);
        if (softwareIndex >= 0) {
            m_software->setCurrentIndex(softwareIndex);
        } else {
            m_software->setCurrentIndex(0);
        }

        m_name->setText(q.value(1).toString());
        m_licenseKey->setText(q.value(2).toString());
        m_licenseType->setCurrentText(q.value(3).toString());
        m_installDate->setDate(dateFromVariant(q.value(4)));
        m_expireDate->setDate(dateFromVariant(q.value(5)));
        m_publisher->setText(q.value(6).toString());
        m_notes->setPlainText(q.value(7).toString());
    }

    void save()
    {
        if (m_equipmentId.isEmpty()) {
            QMessageBox::warning(this, QStringLiteral("Проверка"),
                                 QStringLiteral("Не выбрано оборудование."));
            return;
        }

        const QString name = m_name->text().trimmed();
        if (name.isEmpty()) {
            QMessageBox::warning(this, QStringLiteral("Проверка"),
                                 QStringLiteral("Укажите название ПО."));
            m_name->setFocus();
            return;
        }

        const QString softwareId = m_software->currentData().toString();
        const QVariant softwareVar = softwareId.isEmpty() ? QVariant()
                                                          : QVariant(softwareId);
        const QVariant installDate = m_installDate->date() == emptyDate()
                                         ? QVariant()
                                         : m_installDate->date().toString(Qt::ISODate);
        const QVariant expireDate = m_expireDate->date() == emptyDate()
                                        ? QVariant()
                                        : m_expireDate->date().toString(Qt::ISODate);

        const QVariantList values = {
            m_equipmentId, softwareVar, name, m_licenseKey->text().trimmed(),
            m_licenseType->currentText().trimmed(), installDate, expireDate,
            m_publisher->text().trimmed(), m_notes->toPlainText().trimmed()
        };

        bool ok = false;
        if (m_id.isEmpty()) {
            m_id = dbu::uuid();
            ok = dbu::execute(
                "INSERT INTO software_installations "
                "(id, equipment_id, software_id, software_name, license_key, license_type, "
                "install_date, expire_date, publisher, notes, created_at) "
                "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, CURRENT_TIMESTAMP)",
                QVariantList{ m_id } + values);
            if (ok) {
                DatabaseManager::instance().logAction(
                    QStringLiteral("create"), QStringLiteral("software_installation"), m_id,
                    QStringLiteral("Установлено ПО: %1").arg(name));
            }
        } else {
            ok = dbu::execute(
                "UPDATE software_installations SET equipment_id = ?, software_id = ?, "
                "software_name = ?, license_key = ?, license_type = ?, install_date = ?, "
                "expire_date = ?, publisher = ?, notes = ? WHERE id = ?",
                values + QVariantList{ m_id });
            if (ok) {
                DatabaseManager::instance().logAction(
                    QStringLiteral("update"), QStringLiteral("software_installation"), m_id,
                    QStringLiteral("Изменена установка ПО: %1").arg(name));
            }
        }

        if (!ok) {
            dbu::showError(this, QStringLiteral("Не удалось сохранить установку ПО."));
            return;
        }
        accept();
    }

    QString m_equipmentId;
    QString m_id;

    QComboBox      *m_software = nullptr;
    QLineEdit      *m_name = nullptr;
    QLineEdit      *m_licenseKey = nullptr;
    QComboBox      *m_licenseType = nullptr;
    QDateEdit      *m_installDate = nullptr;
    QDateEdit      *m_expireDate = nullptr;
    QLineEdit      *m_publisher = nullptr;
    QPlainTextEdit *m_notes = nullptr;
};

} // namespace

SoftwareInstallWidget::SoftwareInstallWidget(QWidget *parent)
    : QWidget(parent)
{
    setupUi();
    updateButtons();
}

void SoftwareInstallWidget::setupUi()
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(4, 4, 4, 4);

    m_contextLabel = new QLabel(QStringLiteral("Установленное ПО"), this);
    QFont titleFont = m_contextLabel->font();
    titleFont.setBold(true);
    m_contextLabel->setFont(titleFont);

    m_addButton = new QPushButton(QStringLiteral("Добавить"), this);
    m_editButton = new QPushButton(QStringLiteral("Изменить"), this);
    m_deleteButton = new QPushButton(QStringLiteral("Удалить"), this);

    // §14.2: обновления (NOT LIKE update/Обновление/Исправление)
    // по умолчанию скрыты, как в legacy LOAD_SOFT.
    m_showUpdatesCheck = new QCheckBox(QStringLiteral("Показывать обновления"), this);
    m_showUpdatesCheck->setToolTip(
        QStringLiteral("Отображать записи-обновления ПО "
                       "(…update, Обновление…, Исправление…)"));

    auto *headerLayout = new QHBoxLayout;
    headerLayout->addWidget(m_contextLabel);
    headerLayout->addStretch();
    headerLayout->addWidget(m_showUpdatesCheck);
    headerLayout->addWidget(m_addButton);
    headerLayout->addWidget(m_editButton);
    headerLayout->addWidget(m_deleteButton);
    layout->addLayout(headerLayout);

    m_table = new QTableWidget(this);
    m_table->setColumnCount(7);
    m_table->setHorizontalHeaderLabels({
        QStringLiteral("ПО"), QStringLiteral("Версия/издатель"), QStringLiteral("Ключ"),
        QStringLiteral("Тип лицензии"), QStringLiteral("Установлено"), QStringLiteral("До"),
        QStringLiteral("Просрочено")
    });
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::SingleSelection);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->setAlternatingRowColors(true);
    m_table->verticalHeader()->setVisible(false);
    m_table->horizontalHeader()->setStretchLastSection(true);
    m_table->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    layout->addWidget(m_table, 1);

    m_emptyLabel = new QLabel(this);
    m_emptyLabel->setAlignment(Qt::AlignCenter);
    m_emptyLabel->setStyleSheet(QStringLiteral("color: #777; padding: 8px;"));
    layout->addWidget(m_emptyLabel);

    connect(m_addButton, &QPushButton::clicked,
            this, &SoftwareInstallWidget::addInstallation);
    connect(m_editButton, &QPushButton::clicked,
            this, &SoftwareInstallWidget::editInstallation);
    connect(m_deleteButton, &QPushButton::clicked,
            this, &SoftwareInstallWidget::removeInstallation);
    connect(m_showUpdatesCheck, &QCheckBox::toggled,
            this, &SoftwareInstallWidget::loadData);
    connect(m_table, &QTableWidget::itemSelectionChanged,
            this, &SoftwareInstallWidget::updateButtons);
    connect(m_table, &QTableWidget::itemDoubleClicked,
            this, [this](QTableWidgetItem *) { editInstallation(); });
}

void SoftwareInstallWidget::setEquipmentId(const QString &id)
{
    m_equipmentId = id;
    updateButtons();
}

QString SoftwareInstallWidget::selectedId() const
{
    const QList<QTableWidgetItem *> selected = m_table->selectedItems();
    if (selected.isEmpty())
        return QString();
    const QTableWidgetItem *item = m_table->item(selected.first()->row(), 0);
    return item ? item->data(Qt::UserRole).toString() : QString();
}

void SoftwareInstallWidget::updateButtons()
{
    refreshActionButtons();
}

// ---------------------------------------------------------------------
// Права доступа (аналог uLevelPOAdd/uLevelPODel из спецификации §28):
//   установка (add/save) -> software или фрагмент software_add;
//   удаление (delete)     -> software или фрагмент software_del;
//   редактирование        -> software.
// Право модуля software и запись admin остаются полными (пермиссивные
// фрагменты - запасной канал для гранулярных ролей).
// ---------------------------------------------------------------------
void SoftwareInstallWidget::refreshActionButtons()
{
    DatabaseManager &db = DatabaseManager::instance();
    const bool hasEquipment = !m_equipmentId.isEmpty();
    const bool hasSelection = !selectedId().isEmpty();
    const bool canAdd = db.hasPermission(QStringLiteral("software"))
                     || db.hasPermission(QStringLiteral("software_add"));
    const bool canDel = db.hasPermission(QStringLiteral("software"))
                     || db.hasPermission(QStringLiteral("software_del"));
    const bool canEdit = db.hasPermission(QStringLiteral("software"));
    m_addButton->setEnabled(hasEquipment && canAdd);
    m_editButton->setEnabled(hasEquipment && hasSelection && canEdit);
    m_deleteButton->setEnabled(hasEquipment && hasSelection && canDel);
}

bool SoftwareInstallWidget::hasPermission(const QString &key)
{
    DatabaseManager &db = DatabaseManager::instance();
    if (db.hasPermission(key))
        return true;

    db.logAction(QStringLiteral("access_denied"), QStringLiteral("permission"),
                 key, QStringLiteral("Отказано в доступе: %1 (SoftwareInstallWidget)").arg(key));
    QMessageBox::warning(this, QStringLiteral("Доступ запрещён"),
                         QStringLiteral(
                             "Недостаточно прав для выполнения этого действия.\n\n"
                             "Обратитесь к администратору."));
    return false;
}

bool SoftwareInstallWidget::hasAnyPermission(const QStringList &keys,
                                             const QString &denyKey)
{
    DatabaseManager &db = DatabaseManager::instance();
    for (const QString &key : keys) {
        if (db.hasPermission(key))
            return true;
    }

    db.logAction(QStringLiteral("access_denied"), QStringLiteral("permission"),
                 denyKey, QStringLiteral("Отказано в доступе: %1 (SoftwareInstallWidget)")
                              .arg(keys.join(QStringLiteral(", "))));
    QMessageBox::warning(this, QStringLiteral("Доступ запрещён"),
                         QStringLiteral(
                             "Недостаточно прав для выполнения этого действия.\n\n"
                             "Обратитесь к администратору."));
    return false;
}

void SoftwareInstallWidget::loadData()
{
    m_table->setRowCount(0);

    if (m_equipmentId.isEmpty()) {
        m_contextLabel->setText(QStringLiteral("Установленное ПО: оборудование не выбрано"));
        m_emptyLabel->setText(QStringLiteral("Оборудование не выбрано."));
        m_emptyLabel->setVisible(true);
        updateButtons();
        return;
    }

    const QVariant name = dbu::scalar(
        "SELECT COALESCE(NULLIF(inventory_number, ''), NULLIF(network_name, ''), "
        "NULLIF(model, ''), id) FROM equipment WHERE id = ?", {m_equipmentId});
    m_contextLabel->setText(
        QStringLiteral("Установленное ПО: %1")
            .arg(name.isValid() ? name.toString() : m_equipmentId));

    // --- Фильтр обновлений (spec §14.2) -------------------------------
    // Legacy LOAD_SOFT: `Soft NOT LIKE %update% AND Soft NOT LIKE
    // Обновление% AND Soft NOT LIKE Исправление%. lower() в SQLite
    // понижает только ASCII, поэтому для кириллических шаблонов
    // (Обновление…, Исправление…) сравнение идёт в обоих регистрах
    // первой буквы; update - через lower() (ASCII у LIKE нечувствителен
    // к регистру сам, но не для смешанных Update).
    QString updateFilter;
    if (!m_showUpdatesCheck->isChecked())
        updateFilter = QStringLiteral(
            " AND si.software_name NOT LIKE 'Обновление%' "
            "  AND si.software_name NOT LIKE 'обновление%' "
            "  AND si.software_name NOT LIKE 'Исправление%' "
            "  AND si.software_name NOT LIKE 'исправление%' "
            "  AND lower(si.software_name) NOT LIKE '%update%' ");

    DbQuery q = dbu::select(
        QStringLiteral(
            "SELECT si.id, si.software_name, COALESCE(sc.version, ''), "
            "COALESCE(NULLIF(si.publisher, ''), sc.publisher, ''), si.license_key, "
            "si.license_type, si.install_date, si.expire_date "
            "FROM software_installations si "
            "LEFT JOIN software_catalog sc ON sc.id = si.software_id "
            "WHERE si.equipment_id = ?%1 "
            "ORDER BY si.software_name COLLATE NOCASE").arg(updateFilter),
        {m_equipmentId});
    while (q.next()) {
        const int row = m_table->rowCount();
        m_table->insertRow(row);

        auto *nameItem = new QTableWidgetItem(q.value(1).toString());
        nameItem->setData(Qt::UserRole, q.value(0).toString());
        m_table->setItem(row, 0, nameItem);

        const QString version = q.value(2).toString();
        const QString publisher = q.value(3).toString();
        QString versionPublisher;
        if (!version.isEmpty())
            versionPublisher = version;
        if (!publisher.isEmpty()) {
            if (!versionPublisher.isEmpty())
                versionPublisher += QStringLiteral(" · ");
            versionPublisher += publisher;
        }
        m_table->setItem(row, 1, new QTableWidgetItem(versionPublisher));
        m_table->setItem(row, 2, new QTableWidgetItem(q.value(4).toString()));
        m_table->setItem(row, 3, new QTableWidgetItem(q.value(5).toString()));
        m_table->setItem(row, 4, new QTableWidgetItem(displayDate(q.value(6))));
        m_table->setItem(row, 5, new QTableWidgetItem(displayDate(q.value(7))));

        auto *expiredItem = new QTableWidgetItem;
        expiredItem->setTextAlignment(Qt::AlignCenter);
        const QDate expire = dateFromVariant(q.value(7));
        if (expire != emptyDate()) {
            const bool expired = expire < QDate::currentDate();
            expiredItem->setText(expired ? QStringLiteral("Да") : QStringLiteral("Нет"));
            if (expired)
                expiredItem->setForeground(QColor(QStringLiteral("#c62828")));
        } else {
            expiredItem->setText(QStringLiteral("-"));
        }
        m_table->setItem(row, 6, expiredItem);
    }

    m_emptyLabel->setText(QStringLiteral("Установленное ПО не добавлено."));
    m_emptyLabel->setVisible(m_table->rowCount() == 0);
    updateButtons();
}

void SoftwareInstallWidget::addInstallation()
{
    if (m_equipmentId.isEmpty())
        return;
    // uLevelPOAdd (§28): установка ПО - 'software' либо 'software_add'.
    if (!hasAnyPermission({QStringLiteral("software"), QStringLiteral("software_add")},
                          QStringLiteral("software_add")))
        return;
    SoftwareInstallDialog dialog(m_equipmentId, QString(), this);
    if (dialog.exec() == QDialog::Accepted)
        loadData();
}

void SoftwareInstallWidget::editInstallation()
{
    const QString id = selectedId();
    if (id.isEmpty())
        return;
    // Редактирование установки - по праву модуля software.
    if (!hasPermission(QStringLiteral("software")))
        return;
    SoftwareInstallDialog dialog(m_equipmentId, id, this);
    if (dialog.exec() == QDialog::Accepted)
        loadData();
}

void SoftwareInstallWidget::removeInstallation()
{
    const QString id = selectedId();
    if (id.isEmpty())
        return;
    // uLevelPODel (§28): удаление установки - software либо software_del.
    if (!hasAnyPermission({QStringLiteral("software"), QStringLiteral("software_del")},
                          QStringLiteral("software_del")))
        return;

    const auto answer = QMessageBox::question(
        this, QStringLiteral("Удаление установки ПО"),
        QStringLiteral("Удалить выбранную запись об установленном ПО?"),
        QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
    if (answer != QMessageBox::Yes)
        return;

    if (!dbu::execute("DELETE FROM software_installations WHERE id = ?", {id})) {
        dbu::showError(this, QStringLiteral("Не удалось удалить установку ПО."));
        return;
    }
    DatabaseManager::instance().logAction(
        QStringLiteral("delete"), QStringLiteral("software_installation"), id,
        QStringLiteral("Удалена установка ПО"));
    loadData();
}

void SoftwareInstallWidget::saveData()
{
    // Изменения сохраняются в диалогах.
}

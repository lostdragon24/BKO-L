#include "equipmentuserswidget.h"
#include "xorcipher.h"

#include "database/db_utils.h"
#include "database/databasemanager.h"

#include <QCheckBox>
#include <QColor>
#include <QDate>
#include <QDateEdit>
#include <QDialogButtonBox>
#include <QFont>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QToolButton>
#include <QVBoxLayout>
#include <QVariant>
#include <QVector>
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

// Колонки списка (спецификация §15.1: id, FIO, USERNAME, EMAIL, …).
// Обратная связь: колонки ICQ/Jabber убраны - корпоративные
// мессенджеры привязываются по логину/почте; данные в колонках
// equipment_users.icq/jabber сохраняются (импорт BKO), но в UI не
// показываются и из карточки не правятся.
enum Column {
    ColFio = 0,
    ColLogin,
    ColEmail,
    ColNotes,
    ColActive,
    ColCount
};

/**
 * Показ пароля в редакторе: XOR-расшифровка; если расшифрованная
 * строка содержит управляющие символы (пароль хранился открытым
 * текстом - так делал legacy) - показать как есть.
 */
QString passwordForDisplay(const QString &stored)
{
    if (stored.isEmpty())
        return stored;
    const QString decoded = xorcipher::xorCrypt(stored);
    return xorcipher::isSaneDecoded(decoded) ? decoded : stored;
}

class EquipmentUserDialog : public QDialog
{
public:
    EquipmentUserDialog(const QString &equipmentId,
                        const QString &userId = QString(),
                        QWidget *parent = nullptr)
        : QDialog(parent)
        , m_equipmentId(equipmentId)
        , m_id(userId)
    {
        setupUi();
        if (!m_id.isEmpty())
            loadData();
    }

    QString savedId() const { return m_id; }

private:
    void setupUi()
    {
        setWindowTitle(m_id.isEmpty() ? QStringLiteral("Добавление пользователя")
                                      : QStringLiteral("Редактирование пользователя"));
        resize(560, 620);

        m_name = new QLineEdit(this);
        m_position = new QLineEdit(this);
        m_department = new QLineEdit(this);
        m_phone = new QLineEdit(this);
        m_email = new QLineEdit(this);

        m_pickButton = new QPushButton(QStringLiteral("Выбрать из ответственных"), this);
        auto *nameRow = new QHBoxLayout;
        nameRow->addWidget(m_name, 1);
        nameRow->addWidget(m_pickButton);

        // --- Учётные данные (спецификация §15.2: USER_COMP) ------------
        m_login = new QLineEdit(this);
        m_login->setPlaceholderText(QStringLiteral("USERNAME"));

        m_password = new QLineEdit(this);
        m_password->setEchoMode(QLineEdit::Password);
        m_password->setPlaceholderText(QStringLiteral("Пароль"));

        m_emailPassword = new QLineEdit(this);
        m_emailPassword->setEchoMode(QLineEdit::Password);
        m_emailPassword->setPlaceholderText(QStringLiteral("Пароль e-mail"));

        m_showPasswordButton = new QToolButton(this);
        m_showPasswordButton->setText(QStringLiteral("👁"));
        m_showPasswordButton->setCheckable(true);
        m_showPasswordButton->setToolTip(
            QStringLiteral("Показать/скрыть пароли"));

        m_encryptPasswordButton = new QToolButton(this);
        m_encryptPasswordButton->setText(QStringLiteral("🔒"));
        m_encryptPasswordButton->setCheckable(true);
        m_encryptPasswordButton->setChecked(true);
        m_encryptPasswordButton->setToolTip(
            QStringLiteral("Шифровать при сохранении (XOR <b>1234567890</b>)\n"
                           "Legacy-совместимость: если пароль уже хранится "
                           "открытым текстом - снимите флажок, чтобы не "
                           "шифровать его при сохранении."));

        connect(m_showPasswordButton, &QToolButton::toggled, this, [this](bool shown) {
            const QLineEdit::EchoMode mode = shown ? QLineEdit::Normal
                                                   : QLineEdit::Password;
            m_password->setEchoMode(mode);
            m_emailPassword->setEchoMode(mode);
            m_showPasswordButton->setText(shown ? QStringLiteral("🔓") : QStringLiteral("👁"));
        });

        QGridLayout *passwordGrid = new QGridLayout;
        passwordGrid->setContentsMargins(0, 0, 0, 0);
        passwordGrid->addWidget(m_password, 0, 0);
        passwordGrid->addWidget(m_showPasswordButton, 0, 1);
        passwordGrid->addWidget(m_encryptPasswordButton, 0, 2);
        passwordGrid->addWidget(m_emailPassword, 1, 0);

        m_pdc = new QCheckBox(QStringLiteral("PDC (администратор домена)"), this);

        m_memo = new QLineEdit(this);
        m_memo->setPlaceholderText(QStringLiteral("MEMO (legacy txtUMEMO)"));

        m_assigned = new QDateEdit(this);
        m_assigned->setCalendarPopup(true);
        m_assigned->setDisplayFormat(QStringLiteral("dd.MM.yyyy"));
        m_assigned->setMinimumDate(emptyDate());
        m_assigned->setSpecialValueText(QStringLiteral("не указана"));
        m_assigned->setDate(QDate::currentDate());

        m_returned = new QDateEdit(this);
        m_returned->setCalendarPopup(true);
        m_returned->setDisplayFormat(QStringLiteral("dd.MM.yyyy"));
        m_returned->setMinimumDate(emptyDate());
        m_returned->setSpecialValueText(QStringLiteral("не указана"));
        m_returned->setDate(emptyDate());

        m_active = new QCheckBox(QStringLiteral("Активен"), this);
        m_active->setChecked(true);

        m_notes = new QPlainTextEdit(this);
        m_notes->setFixedHeight(70);

        auto *form = new QFormLayout;
        form->setLabelAlignment(Qt::AlignRight);
        form->addRow(QStringLiteral("ФИО:"), nameRow);
        form->addRow(QStringLiteral("Логин:"), m_login);
        form->addRow(QStringLiteral("Пароли:"), passwordGrid);
        form->addRow(QString(), m_pdc);
        form->addRow(QStringLiteral("MEMO:"), m_memo);
        form->addRow(QStringLiteral("Отдел:"), m_department);
        form->addRow(QStringLiteral("Должность:"), m_position);
        form->addRow(QStringLiteral("Телефон:"), m_phone);
        form->addRow(QStringLiteral("E-mail:"), m_email);
        form->addRow(QStringLiteral("Закреплено:"), m_assigned);
        form->addRow(QStringLiteral("Возвращено:"), m_returned);
        form->addRow(QString(), m_active);
        form->addRow(QStringLiteral("Примечания:"), m_notes);

        auto *buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel,
                                             this);
        buttons->button(QDialogButtonBox::Save)->setText(QStringLiteral("Сохранить"));
        buttons->button(QDialogButtonBox::Cancel)->setText(QStringLiteral("Отмена"));
        connect(buttons, &QDialogButtonBox::accepted, this, &EquipmentUserDialog::save);
        connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
        connect(m_pickButton, &QPushButton::clicked,
                this, &EquipmentUserDialog::pickResponsible);

        auto *layout = new QVBoxLayout(this);
        layout->addLayout(form);
        layout->addStretch();
        layout->addWidget(buttons);
    }

    void pickResponsible()
    {
        QStringList names;
        QVector<QString> ids;
        DbQuery q = dbu::select(
            "SELECT id, name FROM responsible_persons ORDER BY name COLLATE NOCASE");
        while (q.next()) {
            ids.append(q.value(0).toString());
            names.append(q.value(1).toString());
        }
        if (names.isEmpty()) {
            QMessageBox::information(this, QStringLiteral("Ответственные"),
                                     QStringLiteral("Справочник ответственных пуст."));
            return;
        }

        bool ok = false;
        const QString selected = QInputDialog::getItem(
            this, QStringLiteral("Выбор ответственного"),
            QStringLiteral("Ответственный:"), names, 0, false, &ok);
        if (!ok)
            return;

        const int index = names.indexOf(selected);
        if (index < 0)
            return;

        DbQuery person = dbu::select(
            "SELECT name, position, department, phone FROM responsible_persons WHERE id = ?",
            {ids.at(index)});
        if (!person.next())
            return;

        m_name->setText(person.value(0).toString());
        m_position->setText(person.value(1).toString());
        m_department->setText(person.value(2).toString());
        m_phone->setText(person.value(3).toString());
    }

    void loadData()
    {
        // ICQ/Jabber не читаются: поля убраны из UI (данные в БД
        // сохраняются, но не правятся из карточки).
        DbQuery q = dbu::select(
            "SELECT name, position, department, phone, email, assigned_at, returned_at, "
            "is_active, notes, login, password_hash, email_password, pdc, memo "
            "FROM equipment_users WHERE id = ?", {m_id});
        if (!q.next())
            return;

        m_name->setText(q.value(0).toString());
        m_position->setText(q.value(1).toString());
        m_department->setText(q.value(2).toString());
        m_phone->setText(q.value(3).toString());
        m_email->setText(q.value(4).toString());
        m_assigned->setDate(dateFromVariant(q.value(5)));
        m_returned->setDate(dateFromVariant(q.value(6)));
        m_active->setChecked(q.value(7).toBool());
        m_notes->setPlainText(q.value(8).toString());
        m_login->setText(q.value(9).toString());
        // Пароли: показ расшифрованного (XOR); нерасшифровываемое - как есть.
        m_password->setText(passwordForDisplay(q.value(10).toString()));
        m_emailPassword->setText(passwordForDisplay(q.value(11).toString()));
        m_pdc->setChecked(q.value(12).toInt() != 0);
        m_memo->setText(q.value(13).toString());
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
                                 QStringLiteral("Укажите ФИО пользователя."));
            m_name->setFocus();
            return;
        }

        // Пароли: по умолчанию шифруются (XOR '1234567890', как
        // cmdUserPassEncript в legacy). Флажок 🔒 снимает шифрование
        // для открытых legacy-паролей (реверс-совместимость).
        const QString storedPassword = m_encryptPasswordButton->isChecked()
            ? xorcipher::xorCrypt(m_password->text())
            : m_password->text();
        const QString storedEmailPassword = m_encryptPasswordButton->isChecked()
            ? xorcipher::xorCrypt(m_emailPassword->text())
            : m_emailPassword->text();

        const QVariant assigned = m_assigned->date() == emptyDate()
                                      ? QVariant()
                                      : m_assigned->date().toString(Qt::ISODate);
        const QVariant returned = m_returned->date() == emptyDate()
                                      ? QVariant()
                                      : m_returned->date().toString(Qt::ISODate);

        const QVariantList values = {
            name, m_position->text().trimmed(), m_department->text().trimmed(),
            m_phone->text().trimmed(), m_email->text().trimmed(),
            assigned, returned, m_active->isChecked() ? 1 : 0,
            m_notes->toPlainText().trimmed(),
            m_login->text().trimmed(),                    // login
            storedPassword,                               // password_hash
            storedEmailPassword,                          // email_password
            m_pdc->isChecked() ? 1 : 0,                   // pdc
            m_memo->text().trimmed()                      // memo (txtUMEMO)
        };

        bool ok = false;
        if (m_id.isEmpty()) {
            m_id = dbu::uuid();
            ok = dbu::execute(
                "INSERT INTO equipment_users "
                "(id, equipment_id, name, position, department, phone, email, assigned_at, "
                "returned_at, is_active, notes, login, password_hash, email_password, "
                "pdc, memo, created_at) "
                "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, CURRENT_TIMESTAMP)",
                QVariantList{ m_id, m_equipmentId } + values);
            if (ok) {
                DatabaseManager::instance().logAction(
                    QStringLiteral("create"), QStringLiteral("equipment_user"), m_id,
                    QStringLiteral("Закреплён пользователь: %1").arg(name));
            }
        } else {
            // ICQ/Jabber из UPDATE исключены: поля убраны из UI, legacy-
            // значения колонок не перетираются при редактировании карточки.
            ok = dbu::execute(
                "UPDATE equipment_users SET name = ?, position = ?, department = ?, "
                "phone = ?, email = ?, assigned_at = ?, returned_at = ?, is_active = ?, "
                "notes = ?, login = ?, password_hash = ?, email_password = ?, "
                "pdc = ?, memo = ? WHERE id = ?",
                values + QVariantList{ m_id });
            if (ok) {
                DatabaseManager::instance().logAction(
                    QStringLiteral("update"), QStringLiteral("equipment_user"), m_id,
                    QStringLiteral("Изменён пользователь: %1").arg(name));
            }
        }

        if (!ok) {
            dbu::showError(this, QStringLiteral("Не удалось сохранить пользователя."));
            return;
        }
        accept();
    }

    QString m_equipmentId;
    QString m_id;

    QLineEdit      *m_name = nullptr;
    QLineEdit      *m_position = nullptr;
    QLineEdit      *m_department = nullptr;
    QLineEdit      *m_phone = nullptr;
    QLineEdit      *m_email = nullptr;
    QPushButton    *m_pickButton = nullptr;
    QDateEdit      *m_assigned = nullptr;
    QDateEdit      *m_returned = nullptr;
    QCheckBox      *m_active = nullptr;
    QPlainTextEdit *m_notes = nullptr;

    // Учётные данные (спецификация §15.2)
    QLineEdit   *m_login = nullptr;
    QLineEdit   *m_password = nullptr;
    QLineEdit   *m_emailPassword = nullptr;
    QToolButton *m_showPasswordButton = nullptr;
    QToolButton *m_encryptPasswordButton = nullptr;
    QCheckBox   *m_pdc = nullptr;
    QLineEdit   *m_memo = nullptr;
};

} // namespace

EquipmentUsersWidget::EquipmentUsersWidget(QWidget *parent)
    : QWidget(parent)
{
    setupUi();
    updateButtons();
}

void EquipmentUsersWidget::setupUi()
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(4, 4, 4, 4);

    m_contextLabel = new QLabel(QStringLiteral("Пользователи оборудования"), this);
    QFont titleFont = m_contextLabel->font();
    titleFont.setBold(true);
    m_contextLabel->setFont(titleFont);

    m_addButton = new QPushButton(QStringLiteral("Добавить"), this);
    m_editButton = new QPushButton(QStringLiteral("Изменить"), this);
    m_deleteButton = new QPushButton(QStringLiteral("Удалить"), this);

    auto *headerLayout = new QHBoxLayout;
    headerLayout->addWidget(m_contextLabel);
    headerLayout->addStretch();
    headerLayout->addWidget(m_addButton);
    headerLayout->addWidget(m_editButton);
    headerLayout->addWidget(m_deleteButton);
    layout->addLayout(headerLayout);

    m_table = new QTableWidget(this);
    m_table->setColumnCount(ColCount);
    m_table->setHorizontalHeaderLabels({
        QStringLiteral("ФИО"), QStringLiteral("Логин"), QStringLiteral("E-mail"),
        QStringLiteral("Примечание"),
        QStringLiteral("Активен")
    });
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::SingleSelection);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->setAlternatingRowColors(true);
    m_table->verticalHeader()->setVisible(false);
    m_table->horizontalHeader()->setStretchLastSection(true);
    m_table->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setSectionResizeMode(ColFio, QHeaderView::Stretch);
    layout->addWidget(m_table, 1);

    m_emptyLabel = new QLabel(this);
    m_emptyLabel->setAlignment(Qt::AlignCenter);
    m_emptyLabel->setStyleSheet(QStringLiteral("color: #777; padding: 8px;"));
    layout->addWidget(m_emptyLabel);

    connect(m_addButton, &QPushButton::clicked, this, &EquipmentUsersWidget::addUser);
    connect(m_editButton, &QPushButton::clicked, this, &EquipmentUsersWidget::editUser);
    connect(m_deleteButton, &QPushButton::clicked, this, &EquipmentUsersWidget::removeUser);
    connect(m_table, &QTableWidget::itemSelectionChanged,
            this, &EquipmentUsersWidget::updateButtons);
    connect(m_table, &QTableWidget::itemDoubleClicked,
            this, [this](QTableWidgetItem *) { editUser(); });
}

void EquipmentUsersWidget::setEquipmentId(const QString &id)
{
    m_equipmentId = id;
    updateButtons();
}

QString EquipmentUsersWidget::selectedId() const
{
    const QList<QTableWidgetItem *> selected = m_table->selectedItems();
    if (selected.isEmpty())
        return QString();
    const QTableWidgetItem *item = m_table->item(selected.first()->row(), 0);
    return item ? item->data(Qt::UserRole).toString() : QString();
}

bool EquipmentUsersWidget::requirePermission(const QString &key)
{
    DatabaseManager &db = DatabaseManager::instance();
    if (db.hasPermission(key))
        return true;

    db.logAction(QStringLiteral("access_denied"), QStringLiteral("permission"), key,
                 QStringLiteral("Отказано в доступе: %1 (EquipmentUsersWidget)").arg(key));
    QMessageBox::warning(this, QStringLiteral("Доступ запрещён"),
        QStringLiteral("Недостаточно прав для выполнения этого действия.\n\n"
                       "Обратитесь к администратору."));
    return false;
}

void EquipmentUsersWidget::updateButtons()
{
    DatabaseManager &db = DatabaseManager::instance();
    const bool hasEquipment = !m_equipmentId.isEmpty();
    const bool hasSelection = !selectedId().isEmpty();
    const bool canEdit = db.hasPermission(QStringLiteral("equipment_edit"));
    const bool canDelete = db.hasPermission(QStringLiteral("equipment_delete"));
    m_addButton->setEnabled(hasEquipment && canEdit);
    m_editButton->setEnabled(hasEquipment && hasSelection && canEdit);
    m_deleteButton->setEnabled(hasEquipment && hasSelection && canDelete);
}

void EquipmentUsersWidget::loadData()
{
    m_table->setRowCount(0);

    if (m_equipmentId.isEmpty()) {
        m_contextLabel->setText(QStringLiteral("Пользователи: оборудование не выбрано"));
        m_emptyLabel->setText(QStringLiteral("Оборудование не выбрано."));
        m_emptyLabel->setVisible(true);
        updateButtons();
        return;
    }

    const QVariant name = dbu::scalar(
        "SELECT COALESCE(NULLIF(inventory_number, ''), NULLIF(network_name, ''), "
        "NULLIF(model, ''), id) FROM equipment WHERE id = ?", {m_equipmentId});
    m_contextLabel->setText(
        QStringLiteral("Пользователи: %1")
            .arg(name.isValid() ? name.toString() : m_equipmentId));

    DbQuery q = dbu::select(
        "SELECT id, name, login, email, notes, is_active "
        "FROM equipment_users WHERE equipment_id = ? "
        "ORDER BY COALESCE(NULLIF(login, ''), name) COLLATE NOCASE",
        {m_equipmentId});
    while (q.next()) {
        const int row = m_table->rowCount();
        m_table->insertRow(row);

        auto *fioItem = new QTableWidgetItem(q.value(1).toString());
        fioItem->setData(Qt::UserRole, q.value(0).toString());
        m_table->setItem(row, ColFio, fioItem);
        m_table->setItem(row, ColLogin, new QTableWidgetItem(q.value(2).toString()));
        m_table->setItem(row, ColEmail, new QTableWidgetItem(q.value(3).toString()));
        m_table->setItem(row, ColNotes, new QTableWidgetItem(q.value(4).toString()));

        const bool active = q.value(5).toBool();
        auto *activeItem = new QTableWidgetItem(active ? QStringLiteral("Да")
                                                       : QStringLiteral("Нет"));
        activeItem->setTextAlignment(Qt::AlignCenter);
        activeItem->setForeground(active ? QColor(QStringLiteral("#1b7a1b"))
                                         : QColor(QStringLiteral("#888888")));
        m_table->setItem(row, ColActive, activeItem);
    }

    m_emptyLabel->setText(QStringLiteral("Пользователи не добавлены."));
    m_emptyLabel->setVisible(m_table->rowCount() == 0);
    updateButtons();
}

void EquipmentUsersWidget::addUser()
{
    if (m_equipmentId.isEmpty())
        return;
    if (!requirePermission(QStringLiteral("equipment_edit")))
        return;
    EquipmentUserDialog dialog(m_equipmentId, QString(), this);
    if (dialog.exec() == QDialog::Accepted)
        loadData();
}

void EquipmentUsersWidget::editUser()
{
    const QString id = selectedId();
    if (id.isEmpty())
        return;
    if (!requirePermission(QStringLiteral("equipment_edit")))
        return;
    EquipmentUserDialog dialog(m_equipmentId, id, this);
    if (dialog.exec() == QDialog::Accepted)
        loadData();
}

void EquipmentUsersWidget::removeUser()
{
    const QString id = selectedId();
    if (id.isEmpty())
        return;
    if (!requirePermission(QStringLiteral("equipment_delete")))
        return;

    const auto answer = QMessageBox::question(
        this, QStringLiteral("Удаление пользователя"),
        QStringLiteral("Удалить выбранного пользователя?"),
        QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
    if (answer != QMessageBox::Yes)
        return;

    if (!dbu::execute("DELETE FROM equipment_users WHERE id = ?", {id})) {
        dbu::showError(this, QStringLiteral("Не удалось удалить пользователя."));
        return;
    }
    DatabaseManager::instance().logAction(
        QStringLiteral("delete"), QStringLiteral("equipment_user"), id,
        QStringLiteral("Удалён пользователь оборудования"));
    loadData();
}

void EquipmentUsersWidget::saveData()
{
    // Изменения сохраняются в диалогах.
}

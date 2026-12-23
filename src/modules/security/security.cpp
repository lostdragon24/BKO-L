#include "security.h"
#include "permissions.h"
#include "usereditdialog.h"
#include "database/db_utils.h"
#include "database/databasemanager.h"

#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QGridLayout>
#include <QTabWidget>
#include <QTableWidget>
#include <QHeaderView>
#include <QPushButton>
#include <QComboBox>
#include <QLineEdit>
#include <QCheckBox>
#include <QDateEdit>
#include <QListWidget>
#include <QLabel>
#include <QDialogButtonBox>
#include <QMessageBox>
#include <QFileDialog>
#include <QFile>
#include <QTextStream>
#include <QSqlQuery>
#include <QDebug>
#include "database/dbquery.h"

UsersDialog::UsersDialog(QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle("Пользователи, права и журнал действий");
    resize(980, 640);
    setupUi();
    loadUsers();
    onUserSelectionChanged();
    loadAuditLog();
}

QStringList UsersDialog::knownPermissions() const
{
    QStringList keys;
    for (const security::PermissionInfo &info : security::knownPermissions())
        keys << info.key;
    return keys;
}

void UsersDialog::setupUi()
{
    auto* main = new QVBoxLayout(this);
    m_tabs = new QTabWidget();
    m_tabs->addTab(createUsersTab(), "Пользователи");
    m_tabs->addTab(createPermissionsTab(), "Права");
    m_tabs->addTab(createAuditTab(), "Журнал действий");
    m_tabs->addTab(createSettingsTab(), "Настройки");
    main->addWidget(m_tabs, 1);

    auto* closeBtns = new QDialogButtonBox(QDialogButtonBox::Close);
    connect(closeBtns, &QDialogButtonBox::rejected, this, &QDialog::accept);
    main->addWidget(closeBtns);
}

QWidget* UsersDialog::createUsersTab()
{
    auto* page = new QWidget();
    auto* layout = new QVBoxLayout(page);

    auto* buttons = new QHBoxLayout();
    auto* addBtn = new QPushButton("Добавить");
    auto* editBtn = new QPushButton("Редактировать");
    auto* delBtn = new QPushButton("Удалить");
    auto* refreshBtn = new QPushButton("Обновить");
    buttons->addWidget(addBtn);
    buttons->addWidget(editBtn);
    buttons->addWidget(delBtn);
    buttons->addWidget(refreshBtn);
    buttons->addStretch(1);
    layout->addLayout(buttons);

    m_usersTable = new QTableWidget();
    m_usersTable->setColumnCount(5);
    m_usersTable->setHorizontalHeaderLabels({"Логин", "ФИО", "Администратор", "Активен", "Создан"});
    m_usersTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_usersTable->setSelectionMode(QAbstractItemView::SingleSelection);
    m_usersTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_usersTable->horizontalHeader()->setStretchLastSection(true);
    m_usersTable->verticalHeader()->setVisible(false);
    layout->addWidget(m_usersTable, 1);

    connect(addBtn, &QPushButton::clicked, this, &UsersDialog::addUser);
    connect(editBtn, &QPushButton::clicked, this, &UsersDialog::editUser);
    connect(delBtn, &QPushButton::clicked, this, &UsersDialog::deleteUser);
    connect(refreshBtn, &QPushButton::clicked, this, &UsersDialog::loadUsers);
    connect(m_usersTable, &QTableWidget::cellDoubleClicked, this, [this](int, int) { editUser(); });
    connect(m_usersTable, &QTableWidget::itemSelectionChanged,
            this, &UsersDialog::onUserSelectionChanged);

    return page;
}

QWidget* UsersDialog::createPermissionsTab()
{
    auto* page = new QWidget();
    auto* layout = new QVBoxLayout(page);

    auto* top = new QHBoxLayout();
    top->addWidget(new QLabel("Пользователь:"));
    m_permUserCombo = new QComboBox();
    m_permUserCombo->setMinimumWidth(250);
    top->addWidget(m_permUserCombo);
    top->addStretch(1);
    auto* saveBtn = new QPushButton("Сохранить права");
    top->addWidget(saveBtn);
    layout->addLayout(top);

    m_permList = new QListWidget();
    for (const security::PermissionInfo& info : security::knownPermissions()) {
        auto* item = new QListWidgetItem(info.title);
        item->setData(Qt::UserRole, info.key);
        item->setToolTip(info.key);
        item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
        item->setCheckState(Qt::Unchecked);
        m_permList->addItem(item);
    }
    layout->addWidget(m_permList, 1);

    layout->addWidget(new QLabel(
        "Администратор имеет все права независимо от списка. "
        "Изменения вступают в силу при следующем открытии модуля."));

    connect(saveBtn, &QPushButton::clicked, this, &UsersDialog::savePermissions);
    connect(m_permUserCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &UsersDialog::onUserSelectionChanged);

    return page;
}

QWidget* UsersDialog::createAuditTab()
{
    auto* page = new QWidget();
    auto* layout = new QVBoxLayout(page);

    auto* filters = new QHBoxLayout();
    filters->addWidget(new QLabel("Пользователь:"));
    m_logUserCombo = new QComboBox();
    m_logUserCombo->addItem("Все", QString());
    filters->addWidget(m_logUserCombo);
    filters->addWidget(new QLabel("Поиск:"));
    m_logSearch = new QLineEdit();
    m_logSearch->setPlaceholderText("Действие, объект, подробности...");
    filters->addWidget(m_logSearch, 1);
    filters->addWidget(new QLabel("Период:"));
    m_logPeriod = new QCheckBox("с");
    filters->addWidget(m_logPeriod);
    m_logFrom = new QDateEdit(QDate::currentDate().addDays(-30));
    m_logFrom->setCalendarPopup(true);
    filters->addWidget(m_logFrom);
    filters->addWidget(new QLabel("по"));
    m_logTo = new QDateEdit(QDate::currentDate());
    m_logTo->setCalendarPopup(true);
    filters->addWidget(m_logTo);
    layout->addLayout(filters);

    auto* buttons = new QHBoxLayout();
    auto* refreshBtn = new QPushButton("Обновить");
    auto* exportBtn = new QPushButton("Экспорт в CSV");
    auto* clearBtn = new QPushButton("Очистить журнал");
    buttons->addWidget(refreshBtn);
    buttons->addWidget(exportBtn);
    buttons->addWidget(clearBtn);
    buttons->addStretch(1);
    layout->addLayout(buttons);

    m_logTable = new QTableWidget();
    m_logTable->setColumnCount(6);
    m_logTable->setHorizontalHeaderLabels({"Время", "Пользователь", "Действие",
                                           "Тип объекта", "ID объекта", "Подробности"});
    m_logTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_logTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_logTable->horizontalHeader()->setStretchLastSection(true);
    m_logTable->verticalHeader()->setVisible(false);
    layout->addWidget(m_logTable, 1);

    connect(refreshBtn, &QPushButton::clicked, this, &UsersDialog::loadAuditLog);
    connect(exportBtn, &QPushButton::clicked, this, &UsersDialog::exportAuditLog);
    connect(clearBtn, &QPushButton::clicked, this, &UsersDialog::clearAuditLog);
    connect(m_logSearch, &QLineEdit::returnPressed, this, &UsersDialog::loadAuditLog);
    connect(m_logUserCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &UsersDialog::loadAuditLog);
    connect(m_logPeriod, &QCheckBox::toggled, this, &UsersDialog::loadAuditLog);
    connect(m_logFrom, &QDateEdit::dateChanged, this, &UsersDialog::loadAuditLog);
    connect(m_logTo, &QDateEdit::dateChanged, this, &UsersDialog::loadAuditLog);

    return page;
}

QWidget* UsersDialog::createSettingsTab()
{
    auto* page = new QWidget();
    auto* layout = new QVBoxLayout(page);

    m_settingsTable = new QTableWidget();
    m_settingsTable->setColumnCount(2);
    m_settingsTable->setHorizontalHeaderLabels({"Ключ", "Значение"});
    m_settingsTable->horizontalHeader()->setStretchLastSection(true);
    m_settingsTable->verticalHeader()->setVisible(false);
    layout->addWidget(m_settingsTable, 1);

    auto* buttons = new QHBoxLayout();
    auto* saveBtn = new QPushButton("Сохранить настройки");
    auto* reloadBtn = new QPushButton("Обновить");
    buttons->addWidget(saveBtn);
    buttons->addWidget(reloadBtn);
    buttons->addStretch(1);
    layout->addLayout(buttons);

    auto reload = [this]() {
        m_settingsTable->setRowCount(0);
        DbQuery q = dbu::select("SELECT `key`, value FROM app_config ORDER BY `key`");
        int row = 0;
        while (q.next()) {
            m_settingsTable->insertRow(row);
            auto* keyItem = new QTableWidgetItem(q.value(0).toString());
            keyItem->setFlags(keyItem->flags() & ~Qt::ItemIsEditable);
            m_settingsTable->setItem(row, 0, keyItem);
            m_settingsTable->setItem(row, 1, new QTableWidgetItem(q.value(1).toString()));
            ++row;
        }
    };

    connect(saveBtn, &QPushButton::clicked, this, &UsersDialog::saveSettings);
    connect(reloadBtn, &QPushButton::clicked, this, reload);
    reload();

    return page;
}

QString UsersDialog::selectedUserId() const
{
    const int row = m_usersTable ? m_usersTable->currentRow() : -1;
    if (row < 0)
        return QString();
    QTableWidgetItem* item = m_usersTable->item(row, 0);
    return item ? item->data(Qt::UserRole).toString() : QString();
}

void UsersDialog::loadUsers()
{
    m_usersTable->setRowCount(0);
    m_permUserCombo->blockSignals(true);
    const QString prevPerm = m_permUserCombo->currentData().toString();
    m_permUserCombo->clear();

    m_logUserCombo->blockSignals(true);
    const QString prevLog = m_logUserCombo->currentData().toString();
    m_logUserCombo->clear();
    m_logUserCombo->addItem("Все", QString());

    DbQuery q = dbu::select("SELECT id, login, full_name, is_admin, is_active, created_at "
                              "FROM users ORDER BY login");
    int row = 0;
    while (q.next()) {
        const QString id = q.value(0).toString();
        const QString login = q.value(1).toString();

        m_usersTable->insertRow(row);
        auto* loginItem = new QTableWidgetItem(login);
        loginItem->setData(Qt::UserRole, id);
        m_usersTable->setItem(row, 0, loginItem);
        m_usersTable->setItem(row, 1, new QTableWidgetItem(q.value(2).toString()));
        m_usersTable->setItem(row, 2, new QTableWidgetItem(q.value(3).toBool() ? "Да" : "Нет"));
        m_usersTable->setItem(row, 3, new QTableWidgetItem(q.value(4).toBool() ? "Да" : "Нет"));
        m_usersTable->setItem(row, 4, new QTableWidgetItem(q.value(5).toString()));

        m_permUserCombo->addItem(QString("%1 (%2)").arg(login, q.value(2).toString()), id);
        m_logUserCombo->addItem(login, login);
        ++row;
    }
    m_usersTable->resizeColumnsToContents();

    const int permIdx = m_permUserCombo->findData(prevPerm);
    if (permIdx >= 0) m_permUserCombo->setCurrentIndex(permIdx);
    m_permUserCombo->blockSignals(false);

    const int logIdx = m_logUserCombo->findData(prevLog);
    if (logIdx >= 0) m_logUserCombo->setCurrentIndex(logIdx);
    m_logUserCombo->blockSignals(false);
}

void UsersDialog::addUser()
{
    UserEditDialog dlg(this);
    if (dlg.exec() != QDialog::Accepted)
        return;

    const QString id = dbu::uuid();
    const QString hash = DatabaseManager::hashPassword(dlg.password());
    const bool ok = dbu::execute(
        "INSERT INTO users(id, login, password_hash, full_name, is_admin, is_active) "
        "VALUES (?, ?, ?, ?, ?, ?)",
        { id, dlg.login(), hash, dlg.fullName(), dlg.isAdmin() ? 1 : 0, dlg.isActive() ? 1 : 0 });
    if (!ok) {
        dbu::showError(this, "Не удалось создать пользователя (возможно, логин уже занят).");
        return;
    }
    DatabaseManager::instance().logAction("create", "users", id, dlg.login());
    loadUsers();
}

void UsersDialog::editUser()
{
    const QString id = selectedUserId();
    if (id.isEmpty()) {
        dbu::showError(this, "Выберите пользователя.");
        return;
    }

    DbQuery q = dbu::select(
        "SELECT id, login, full_name, is_admin, is_active FROM users WHERE id = ?",
        {id});
    if (!q.next()) {
        dbu::showError(this, "Пользователь не найден.");
        return;
    }
    QVariantMap user;
    user.insert(QStringLiteral("id"), q.value(0).toString());
    user.insert(QStringLiteral("login"), q.value(1).toString());
    user.insert(QStringLiteral("full_name"), q.value(2).toString());
    user.insert(QStringLiteral("is_admin"), q.value(3).toBool());
    user.insert(QStringLiteral("is_active"), q.value(4).toBool());

    UserEditDialog dlg(user, this);
    const int activeAdmins = dbu::scalar(
        "SELECT COUNT(*) FROM users WHERE is_admin = 1 AND is_active = 1").toInt();
    dlg.setLockedAsLastAdmin(user.value(QStringLiteral("is_admin")).toBool()
                             && user.value(QStringLiteral("is_active")).toBool()
                             && activeAdmins <= 1);
    if (dlg.exec() != QDialog::Accepted)
        return;

    bool ok = false;
    if (dlg.password().isEmpty()) {
        ok = dbu::execute("UPDATE users SET login = ?, full_name = ?, is_admin = ?, "
                          "is_active = ?, updated_at = CURRENT_TIMESTAMP WHERE id = ?",
                          { dlg.login(), dlg.fullName(), dlg.isAdmin() ? 1 : 0,
                            dlg.isActive() ? 1 : 0, id });
    } else {
        ok = dbu::execute("UPDATE users SET login = ?, full_name = ?, password_hash = ?, "
                          "is_admin = ?, is_active = ?, updated_at = CURRENT_TIMESTAMP WHERE id = ?",
                          { dlg.login(), dlg.fullName(),
                            DatabaseManager::hashPassword(dlg.password()),
                            dlg.isAdmin() ? 1 : 0, dlg.isActive() ? 1 : 0, id });
    }
    if (!ok) {
        dbu::showError(this, "Не удалось сохранить пользователя.");
        return;
    }
    DatabaseManager::instance().logAction("update", "users", id, dlg.login());
    loadUsers();
}

void UsersDialog::deleteUser()
{
    const QString id = selectedUserId();
    if (id.isEmpty()) {
        dbu::showError(this, "Выберите пользователя.");
        return;
    }

    DbQuery q = dbu::select("SELECT login, is_admin FROM users WHERE id = ?", {id});
    if (!q.next()) return;
    const QString login = q.value(0).toString();
    const bool isAdmin = q.value(1).toBool();

    if (login == "admin") {
        dbu::showError(this, "Удаление встроенного пользователя admin запрещено.");
        return;
    }
    if (isAdmin) {
        const int admins = dbu::scalar("SELECT COUNT(*) FROM users WHERE is_admin = 1 AND is_active = 1").toInt();
        if (admins <= 1) {
            dbu::showError(this, "Нельзя удалить последнего администратора.");
            return;
        }
    }

    if (QMessageBox::question(this, "Подтверждение",
            QString("Удалить пользователя <b>%1</b>?").arg(login),
            QMessageBox::Yes | QMessageBox::No) != QMessageBox::Yes)
        return;

    dbu::execute("DELETE FROM users WHERE id = ?", {id});
    DatabaseManager::instance().logAction("delete", "users", id, login);
    loadUsers();
}

void UsersDialog::onUserSelectionChanged()
{
    const QString id = m_permUserCombo->currentData().toString();
    if (id.isEmpty()) {
        for (int i = 0; i < m_permList->count(); ++i)
            m_permList->item(i)->setCheckState(Qt::Unchecked);
        return;
    }

    const bool isAdmin = dbu::scalar("SELECT is_admin FROM users WHERE id = ?", {id}).toBool();
    QStringList granted;
    DbQuery q = dbu::select("SELECT permission_key FROM user_permissions WHERE user_id = ?", {id});
    while (q.next())
        granted << q.value(0).toString();

    for (int i = 0; i < m_permList->count(); ++i) {
        QListWidgetItem* item = m_permList->item(i);
        const bool on = isAdmin || granted.contains(item->data(Qt::UserRole).toString());
        item->setCheckState(on ? Qt::Checked : Qt::Unchecked);
        item->setFlags(isAdmin
            ? (item->flags() & ~Qt::ItemIsEnabled)
            : (item->flags() | Qt::ItemIsEnabled));
    }
}

void UsersDialog::savePermissions()
{
    const QString id = m_permUserCombo->currentData().toString();
    if (id.isEmpty()) {
        dbu::showError(this, "Выберите пользователя.");
        return;
    }
    const bool isAdmin = dbu::scalar("SELECT is_admin FROM users WHERE id = ?", {id}).toBool();
    if (isAdmin) {
        QMessageBox::information(this, "Права", "Администратор имеет все права.");
        return;
    }

    dbu::execute("DELETE FROM user_permissions WHERE user_id = ?", {id});
    for (int i = 0; i < m_permList->count(); ++i) {
        QListWidgetItem* item = m_permList->item(i);
        if (item->checkState() == Qt::Checked) {
            dbu::execute("INSERT INTO user_permissions(user_id, permission_key) VALUES (?, ?)",
                         { id, item->data(Qt::UserRole).toString() });
        }
    }
    DatabaseManager::instance().logAction("update_permissions", "users", id, QString());
    // Права текущего пользователя могли измениться в этом же сеансе.
    DatabaseManager::instance().invalidatePermissionCache();
    QMessageBox::information(this, "Права", "Права сохранены.");
}

void UsersDialog::loadAuditLog()
{
    QString sql = "SELECT ts, user_login, action, entity_type, entity_id, details "
                  "FROM action_log WHERE 1 = 1";
    QVariantList binds;

    const QString user = m_logUserCombo->currentData().toString();
    if (!user.isEmpty()) {
        sql += " AND user_login = ?";
        binds << user;
    }

    const QString search = m_logSearch->text().trimmed();
    if (!search.isEmpty()) {
        sql += " AND (action LIKE ? OR entity_type LIKE ? OR entity_id LIKE ? OR details LIKE ?)";
        const QString like = "%" + search + "%";
        for (int i = 0; i < 4; ++i) binds << like;
    }

    if (m_logPeriod->isChecked()) {
        sql += " AND date(ts) BETWEEN date(?) AND date(?)";
        binds << m_logFrom->date().toString(Qt::ISODate)
              << m_logTo->date().toString(Qt::ISODate);
    }

    sql += " ORDER BY ts DESC LIMIT 5000";

    DbQuery q = dbu::select(sql, binds);
    m_logTable->setRowCount(0);
    int row = 0;
    while (q.next()) {
        m_logTable->insertRow(row);
        for (int col = 0; col < 6; ++col)
            m_logTable->setItem(row, col, new QTableWidgetItem(q.value(col).toString()));
        ++row;
    }
    m_logTable->resizeColumnsToContents();
}

void UsersDialog::clearAuditLog()
{
    if (QMessageBox::question(this, "Очистка журнала",
            "Удалить все записи журнала действий? Это действие необратимо.",
            QMessageBox::Yes | QMessageBox::No) != QMessageBox::Yes)
        return;

    dbu::execute("DELETE FROM action_log");
    DatabaseManager::instance().logAction("clear", "action_log", QString(), QString());
    loadAuditLog();
}

void UsersDialog::exportAuditLog()
{
    const QString path = QFileDialog::getSaveFileName(this, "Экспорт журнала",
        "action_log.csv", "CSV (*.csv)");
    if (path.isEmpty()) return;

    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        dbu::showError(this, "Не удалось открыть файл: " + file.errorString());
        return;
    }
    QTextStream out(&file);
    out.setEncoding(QStringConverter::Utf8);
    out << "\xEF\xBB\xBF";
    for (int col = 0; col < m_logTable->columnCount(); ++col) {
        if (col) out << ';';
        out << m_logTable->horizontalHeaderItem(col)->text();
    }
    out << '\n';

    for (int row = 0; row < m_logTable->rowCount(); ++row) {
        for (int col = 0; col < m_logTable->columnCount(); ++col) {
            if (col) out << ';';
            QString text = m_logTable->item(row, col) ? m_logTable->item(row, col)->text() : QString();
            text.replace(';', ',');
            text.replace('\n', ' ');
            out << text;
        }
        out << '\n';
    }
    file.close();
    DatabaseManager::instance().logAction("export", "action_log", QString(), path);
}

void UsersDialog::saveSettings()
{
    for (int row = 0; row < m_settingsTable->rowCount(); ++row) {
        QTableWidgetItem* keyItem = m_settingsTable->item(row, 0);
        QTableWidgetItem* valueItem = m_settingsTable->item(row, 1);
        if (!keyItem)
            continue;
        DatabaseManager::instance().setConfigValue(keyItem->text(),
            valueItem ? valueItem->text() : QString());
    }
    DatabaseManager::instance().logAction("update", "app_config", QString(), QString());
    QMessageBox::information(this, "Настройки", "Настройки сохранены.");
}

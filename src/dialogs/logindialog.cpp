#include "logindialog.h"
#include "ui_logindialog.h"
#include <QMessageBox>
#include <QFileDialog>
#include <QFile>
#include <QSqlError>
#include <QSqlQuery>
#include <QDebug>
#include <QDateTime>
#include <QDir>
#include <QFileInfoList>
#include <QSettings>
#include "database/dbquery.h"
#include "database/secretstore.h"

LoginDialog::LoginDialog(QWidget *parent)
    : QDialog(parent)
    , ui(new Ui::LoginDialog)
{
    ui->setupUi(this);

    // SQLite остаётся локальным вариантом; MySQL - сетевым для
    // совместной работы нескольких пользователей.
    ui->dbSettingsStack->setCurrentIndex(0);
    loadMySqlSettings();

    // Настройка валидации (этап 21, доработка: логин - редактируемый
    // комбобокс существующих пользователей; typed имя тоже работает).
    connect(ui->userCombo, &QComboBox::currentTextChanged,
            this, &LoginDialog::validateInputs);
    // Этап 18 (user п.6): путь к БД - редактируемый комбобокс со списком
    // файлов баз каталога; смена текста валидирует форму.
    connect(ui->sqliteDbPath, &QComboBox::currentTextChanged,
            this, &LoginDialog::validateInputs);
    connect(ui->passwordEdit, &QLineEdit::textChanged, this, &LoginDialog::validateInputs);
    connect(ui->pgHost, &QLineEdit::textChanged, this, &LoginDialog::validateInputs);
    connect(ui->pgDbName, &QLineEdit::textChanged, this, &LoginDialog::validateInputs);
    connect(ui->pgUsername, &QLineEdit::textChanged, this, &LoginDialog::validateInputs);
    connect(ui->pgPassword, &QLineEdit::textChanged, this, &LoginDialog::validateInputs);
    connect(ui->pgPort, QOverload<int>::of(&QSpinBox::valueChanged),
            this, &LoginDialog::validateInputs);
    
    // Сигналы от UI
    connect(ui->dbTypeCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &LoginDialog::onDbTypeChanged);
    connect(ui->testButton, &QPushButton::clicked, this, &LoginDialog::onTestConnection);
    connect(ui->browseButton, &QPushButton::clicked, this, &LoginDialog::onBrowseClicked);
    connect(ui->loginButton, &QPushButton::clicked, this, &LoginDialog::accept);
    connect(ui->cancelButton, &QPushButton::clicked, this, &LoginDialog::reject);
    
    // Список пользователей приложения из MySQL подтягиваем, когда
    // введены параметры подключения (после ввода пароля/смены полей)
    // и после успешного теста подключения.
    connect(ui->pgPassword, &QLineEdit::editingFinished,
            this, [this] { loadMySqlUsers(); });
    connect(ui->pgHost, &QLineEdit::editingFinished,
            this, [this] { loadMySqlUsers(); });
    connect(ui->pgDbName, &QLineEdit::editingFinished,
            this, [this] { loadMySqlUsers(); });
    connect(ui->pgUsername, &QLineEdit::editingFinished,
            this, [this] { loadMySqlUsers(); });
    connect(ui->pgPort, &QSpinBox::editingFinished,
            this, [this] { loadMySqlUsers(); });

    // Начальная валидация
    validateInputs();
    if (getDbType() == QLatin1String("MySQL")) {
        loadMySqlPassword();
        loadMySqlUsers();
    }
}

LoginDialog::~LoginDialog()
{
    delete ui;
}

void LoginDialog::setDefaultDatabasePath(const QString &path)
{
    fillDbFilesCombo(path);
    // Этап 21 (доработка п.2): если база уже существует - читаем список
    // пользователей и последнего вошедшего прямо из файла (без
    // инициализации: она выполняется в main() после подключения).
    //loadUsersFromDb(path);
    if (getDbType() == QLatin1String("MySQL")) {
        // Список пользователей MySQL недоступен до подключения;
        // логин можно ввести вручную. Подставляем последнего вошедшего,
        // чтобы не начинать каждый раз с admin.
        if (ui->userCombo->currentText().trimmed().isEmpty()) {
            const QString lastUser = QSettings()
                .value(QStringLiteral("login/lastUser")).toString().trimmed();
            ui->userCombo->setCurrentText(
                lastUser.isEmpty() ? QStringLiteral("admin") : lastUser);
        }
    } else {
        const QString activeDbPath = ui->sqliteDbPath->currentText().trimmed();
        loadUsersFromDb(activeDbPath);
    }
}

// ---------------------------------------------------------------------
// Этап 18 (user п.6): комбобокс файлов БД каталога + настройки QSettings
// ---------------------------------------------------------------------
// Каталог программной базы сканируется на *.db/*.sqlite, вместе с
// каталогом последнего использования (конфигурационный файл);
// последний выбранный файл предлагается при старте.
void LoginDialog::fillDbFilesCombo(const QString &defaultPath)
{
    QSettings s;
    const QString lastDir = s.value(QStringLiteral("db/lastDir")).toString();
    const QString lastPath = s.value(QStringLiteral("db/lastPath")).toString();


    QStringList candidates;
    auto addDir = [&candidates](const QString &dirPath) {
        if (dirPath.trimmed().isEmpty())
            return;
        QDir dir(dirPath);
        if (!dir.exists())
            return;
        const QFileInfoList files = dir.entryInfoList(
            QStringList{ QStringLiteral("*.db"), QStringLiteral("*.sqlite") },
            QDir::Files, QDir::Name | QDir::IgnoreCase);
        for (const QFileInfo &fi : files) {
            const QString abs = fi.absoluteFilePath();
            if (!candidates.contains(abs))
                candidates << abs;
        }
    };

    if (!defaultPath.trimmed().isEmpty()) {
        // Каталог программной БД (<program>/database) - первым.
        addDir(QFileInfo(defaultPath).absolutePath());
        const QString defAbs = QFileInfo(defaultPath).absoluteFilePath();
        candidates.removeAll(defAbs);
        candidates.prepend(defAbs);
    }
    addDir(lastDir);

    ui->sqliteDbPath->clear();
    ui->sqliteDbPath->addItems(candidates);
    if (!lastPath.trimmed().isEmpty() && QFile::exists(lastPath))
        ui->sqliteDbPath->setCurrentText(lastPath);   // прошлый выбор
    else
        ui->sqliteDbPath->setCurrentText(defaultPath); // умолчание
}

void LoginDialog::accept()
{
    // Этап 18 (user п.6): последний файл/каталог БД и пользователь -
    // в конфигурационный файл (QSettings: Squee&Dragon/basecomp.conf).
    // Пароль БД в QSettings не попадает: только в системное хранилище.
    QSettings s;
    const QString dbType = ui->dbTypeCombo->currentText();
    s.setValue(QStringLiteral("db/type"), dbType);

    if (dbType == QLatin1String("SQLite")) {
        const QString dbPath = ui->sqliteDbPath->currentText().trimmed();
        s.setValue(QStringLiteral("db/lastPath"), dbPath);
        s.setValue(QStringLiteral("db/lastDir"),
                   QFileInfo(dbPath).absolutePath());
    } else {
        saveMySqlSettings();

        const QString key = SecretStore::connectionKey(
            ui->pgHost->text(), ui->pgPort->value(),
            ui->pgDbName->text(), ui->pgUsername->text());
        if (ui->rememberPasswordCheck->isChecked()) {
            if (!ui->pgPassword->text().isEmpty()) {
                QString err;
                if (!SecretStore::write(key, ui->pgPassword->text(), &err)) {
                    QMessageBox::warning(this,
                        QStringLiteral("Системное хранилище паролей"),
                        QStringLiteral("Пароль не сохранён: %1\n\n"
                                       "Он будет запрошен при следующем входе.")
                            .arg(err));
                }
            }
        } else {
            SecretStore::remove(key, nullptr);
        }
    }

    s.setValue(QStringLiteral("login/lastUser"),
               ui->userCombo->currentText().trimmed());
    QDialog::accept();
}

void LoginDialog::loadUsersFromDb(const QString &dbPath)
{
    ui->userCombo->clear();
    if (ui->userCombo->lineEdit())
        ui->userCombo->lineEdit()->clear();

    // 1. Базы нет -> ставим "admin" по умолчанию и выходим
    if (dbPath.trimmed().isEmpty() || !QFile::exists(dbPath)) {
        ui->userCombo->setCurrentText(QStringLiteral("admin"));
        validateInputs();
        return;
    }

    // 2. База есть -> загружаем активных пользователей из таблицы users
    const QString conn = QStringLiteral("login_users_%1")
                             .arg(QDateTime::currentMSecsSinceEpoch());
    QStringList logins;
    {
        QSqlDatabase tdb = QSqlDatabase::addDatabase("QSQLITE", conn);
        tdb.setDatabaseName(dbPath);
        if (tdb.open()) {
            DbQuery t(tdb);
            // Проверяем наличие только таблицы users
            if (t.exec("SELECT COUNT(*) FROM sqlite_master "
                       "WHERE type='table' AND name='users'")
                && t.next() && t.value(0).toInt() > 0) {
                DbQuery u(tdb);
                if (u.exec("SELECT login FROM users "
                           "WHERE COALESCE(is_active, 0) = 1 ORDER BY login")) {
                    while (u.next())
                        logins << u.value(0).toString();
                }
            }
            tdb.close();
        }
    }
    if (QSqlDatabase::contains(conn))
        QSqlDatabase::removeDatabase(conn);

    // Заполняем комбобокс найденными пользователями (если они есть)
    if (!logins.isEmpty()) {
        ui->userCombo->addItems(logins);
    }

    // 3. Проверяем конфигурационный файл на наличие последнего пользователя
    const QSettings s;
    const QString lastUser = s.value(QStringLiteral("login/lastUser")).toString().trimmed();

    // Определяем, кого подставить в поле: последнего из конфига или "admin"
    const QString targetUser = !lastUser.isEmpty() ? lastUser : QStringLiteral("admin");

    const int idx = ui->userCombo->findText(targetUser, Qt::MatchExactly);
    if (idx >= 0) {
        ui->userCombo->setCurrentIndex(idx);
    } else {
        // Если пользователя нет в списке (например, база пустая или он отключён)
        ui->userCombo->setCurrentText(targetUser);
    }

    validateInputs();
}

void LoginDialog::applyUserLogins(const QStringList &logins)
{
    if (logins.isEmpty())
        return;

    const QString current = ui->userCombo->currentText().trimmed();
    ui->userCombo->blockSignals(true);
    ui->userCombo->clear();
    ui->userCombo->addItems(logins);

    QString target = current;
    if (target.isEmpty()) {
        target = QSettings()
            .value(QStringLiteral("login/lastUser")).toString().trimmed();
        if (target.isEmpty())
            target = QStringLiteral("admin");
    }
    const int idx = ui->userCombo->findText(target, Qt::MatchExactly);
    if (idx >= 0)
        ui->userCombo->setCurrentIndex(idx);
    else
        ui->userCombo->setCurrentText(target); // разрешён ручной ввод

    ui->userCombo->blockSignals(false);
    validateInputs();
}

void LoginDialog::loadMySqlUsers()
{
    if (getDbType() != QLatin1String("MySQL"))
        return;
    const QString host = ui->pgHost->text().trimmed();
    const QString dbName = ui->pgDbName->text().trimmed();
    const QString user = ui->pgUsername->text().trimmed();
    const QString password = ui->pgPassword->text();
    if (host.isEmpty() || dbName.isEmpty() || user.isEmpty()
        || password.isEmpty())
        return;

    const QString conn = QStringLiteral("login_mysql_users_%1")
                             .arg(QDateTime::currentMSecsSinceEpoch());
    QStringList logins;
    {
        QSqlDatabase tdb = QSqlDatabase::addDatabase(
            QStringLiteral("QMYSQL"), conn);
        tdb.setHostName(host);
        tdb.setPort(ui->pgPort->value());
        tdb.setDatabaseName(dbName);
        tdb.setUserName(user);
        tdb.setPassword(password);
        tdb.setConnectOptions(
            DatabaseManager::mysqlConnectOptions(getTlsMode(), 4, 15));
        if (tdb.open()) {
            QSqlQuery q(tdb);
            if (q.exec(QStringLiteral(
                    "SELECT login FROM users "
                    "WHERE COALESCE(is_active, 0) = 1 ORDER BY login"))) {
                while (q.next())
                    logins << q.value(0).toString();
            }
            tdb.close();
        }
    }
    if (QSqlDatabase::contains(conn))
        QSqlDatabase::removeDatabase(conn);

    applyUserLogins(logins);
}

void LoginDialog::onDbTypeChanged(int index)
{
    ui->dbSettingsStack->setCurrentIndex(index);
    if (ui->dbTypeCombo->itemText(index) == QLatin1String("MySQL")) {
        loadMySqlPassword();
        loadMySqlUsers();
    }
    validateInputs();
}

void LoginDialog::onBrowseClicked()
{
    QString fileName = QFileDialog::getSaveFileName(this,
        "Выберите файл базы данных",
        ui->sqliteDbPath->currentText(),
        "SQLite Database (*.db *.sqlite)");
    
    if (!fileName.isEmpty()) {
        ui->sqliteDbPath->setCurrentText(fileName);
    }
}

void LoginDialog::onTestConnection()
{
    QString dbType = ui->dbTypeCombo->currentText();
    QSqlDatabase testDb;
    QString connectionName = "test_connection_" + QString::number(QDateTime::currentMSecsSinceEpoch());

    // Первый запуск: тест подключения тоже готовит базу, иначе для ещё
    // не созданной базы он всегда показывал бы "Unknown database".
    bool created = false;
    if (dbType == "MySQL" && shouldInitSchema()) {
        QString dbError;
        if (!DatabaseManager::instance().ensureMySQLDatabase(
                ui->pgHost->text(), ui->pgPort->value(), ui->pgDbName->text(),
                ui->pgUsername->text(), ui->pgPassword->text(), getTlsMode(),
                &dbError, &created)) {
            QMessageBox::critical(this, "Тест подключения",
                "❌ Не удалось подготовить базу данных:\n\n" + dbError);
            return;
        }
    }
    
    if (dbType == "SQLite") {
        testDb = QSqlDatabase::addDatabase("QSQLITE", connectionName);
        testDb.setDatabaseName(ui->sqliteDbPath->currentText());
    } else {
        testDb = QSqlDatabase::addDatabase("QMYSQL", connectionName);
        testDb.setHostName(ui->pgHost->text());
        testDb.setPort(ui->pgPort->value());
        testDb.setDatabaseName(ui->pgDbName->text());
        testDb.setUserName(ui->pgUsername->text());
        testDb.setPassword(ui->pgPassword->text());
        testDb.setConnectOptions(
            DatabaseManager::mysqlConnectOptions(getTlsMode()));
    }
    
    if (testDb.open()) {
        if (dbType == "MySQL") {
            QStringList logins;
            QSqlQuery q(testDb);
            if (q.exec(QStringLiteral(
                    "SELECT login FROM users "
                    "WHERE COALESCE(is_active, 0) = 1 ORDER BY login"))) {
                while (q.next())
                    logins << q.value(0).toString();
            }
            applyUserLogins(logins);
        }
        if (created) {
            QMessageBox::information(this, "Тест подключения",
                QStringLiteral("✅ База данных %1 создана.\n"
                               "Подключение успешно установлено!")
                    .arg(ui->pgDbName->text()));
        } else {
            QMessageBox::information(this, "Тест подключения",
                                     "✅ Подключение успешно установлено!");
        }
        testDb.close();
    } else {
        QMessageBox::critical(this, "Тест подключения",
                              "❌ Ошибка подключения:\n" + testDb.lastError().text());
    }
    
    testDb = QSqlDatabase();
    QSqlDatabase::removeDatabase(connectionName);
}

void LoginDialog::validateInputs()
{
    bool valid = !ui->userCombo->currentText().trimmed().isEmpty() &&
                 !ui->passwordEdit->text().isEmpty();
    
    if (ui->dbTypeCombo->currentIndex() == 0) { // SQLite
        valid = valid && !ui->sqliteDbPath->currentText().trimmed().isEmpty();
    } else { // MySQL
        valid = valid && 
                !ui->pgHost->text().trimmed().isEmpty() &&
                !ui->pgDbName->text().trimmed().isEmpty() &&
                !ui->pgUsername->text().trimmed().isEmpty();
    }
    
    ui->loginButton->setEnabled(valid);
}

QString LoginDialog::getDbType() const
{
    return ui->dbTypeCombo->currentText();
}

QString LoginDialog::getHost() const
{
    return ui->pgHost->text();
}

int LoginDialog::getPort() const
{
    return ui->pgPort->value();
}

QString LoginDialog::getDatabaseName() const
{
    if (ui->dbTypeCombo->currentIndex() == 0) {
        return ui->sqliteDbPath->currentText().trimmed();
    } else {
        return ui->pgDbName->text();
    }
}

QString LoginDialog::getUsername() const
{
    return ui->pgUsername->text();
}

QString LoginDialog::getUserPassword() const
{
    return ui->pgPassword->text();
}

DatabaseManager::TlsMode LoginDialog::getTlsMode() const
{
    // Порядок элементов в logindialog.ui: Предпочтительно, Обязательно,
    // Проверить сертификат, Проверить хост, Отключён.
    switch (ui->pgSslCombo->currentIndex()) {
    case 1: return DatabaseManager::TlsMode::Required;
    case 2: return DatabaseManager::TlsMode::VerifyCa;
    case 3: return DatabaseManager::TlsMode::VerifyIdentity;
    case 4: return DatabaseManager::TlsMode::Disabled;
    case 0:
    default: return DatabaseManager::TlsMode::Preferred;
    }
}

bool LoginDialog::shouldInitSchema() const
{
    return ui->dbTypeCombo->currentText() == QLatin1String("MySQL")
           && ui->initSchemaCheck->isChecked();
}

bool LoginDialog::shouldRememberPassword() const
{
    return ui->rememberPasswordCheck->isChecked();
}

void LoginDialog::loadMySqlSettings()
{
    QSettings s;
    ui->pgHost->setText(s.value(QStringLiteral("mysql/host"),
                                QStringLiteral("localhost")).toString());
    ui->pgPort->setValue(s.value(QStringLiteral("mysql/port"), 3306).toInt());
    ui->pgDbName->setText(s.value(QStringLiteral("mysql/db"),
                                  QStringLiteral("bko")).toString());
    ui->pgUsername->setText(s.value(QStringLiteral("mysql/user"),
                                    QStringLiteral("bko_app")).toString());
    const int tls = s.value(QStringLiteral("mysql/tls"), 0).toInt();
    ui->pgSslCombo->setCurrentIndex(
        qBound(0, tls, ui->pgSslCombo->count() - 1));
    ui->rememberPasswordCheck->setChecked(
        s.value(QStringLiteral("mysql/remember"), true).toBool());

    const QString lastType = s.value(QStringLiteral("db/type"),
                                     QStringLiteral("SQLite")).toString();
    const int typeIndex = ui->dbTypeCombo->findText(lastType);
    if (typeIndex > 0) {
        ui->dbTypeCombo->setCurrentIndex(typeIndex);
        ui->dbSettingsStack->setCurrentIndex(typeIndex);
    }
}

void LoginDialog::saveMySqlSettings()
{
    QSettings s;
    s.setValue(QStringLiteral("mysql/host"), ui->pgHost->text().trimmed());
    s.setValue(QStringLiteral("mysql/port"), ui->pgPort->value());
    s.setValue(QStringLiteral("mysql/db"), ui->pgDbName->text().trimmed());
    s.setValue(QStringLiteral("mysql/user"), ui->pgUsername->text().trimmed());
    s.setValue(QStringLiteral("mysql/tls"), ui->pgSslCombo->currentIndex());
    s.setValue(QStringLiteral("mysql/remember"),
               ui->rememberPasswordCheck->isChecked());
}

void LoginDialog::loadMySqlPassword()
{
    if (!ui->rememberPasswordCheck->isChecked() || !ui->pgPassword->text().isEmpty())
        return;
    const QString key = SecretStore::connectionKey(
        ui->pgHost->text(), ui->pgPort->value(),
        ui->pgDbName->text(), ui->pgUsername->text());
    QString value;
    if (SecretStore::read(key, &value, nullptr) && !value.isEmpty())
        ui->pgPassword->setText(value);
}

QString LoginDialog::getLogin() const
{
    return ui->userCombo->currentText().trimmed();
}

QString LoginDialog::getAuthPassword() const
{
    return ui->passwordEdit->text();
}

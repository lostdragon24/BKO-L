#include "dbmaintenancedialog.h"

#include "database/databasemanager.h"
#include "database/mysqlbackup.h"

#include <QApplication>
#include <QDate>
#include <QDateTime>
#include <QDialogButtonBox>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QGroupBox>
#include <QHeaderView>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QStandardPaths>
#include <QTableWidget>
#include <QVBoxLayout>
#include "database/dbquery.h"

namespace {

// Человекочитаемый размер файла.
QString humanSize(qint64 bytes)
{
    if (bytes < 1024)
        return QStringLiteral("%1 Б").arg(bytes);
    if (bytes < 1024 * 1024)
        return QStringLiteral("%1 КБ").arg(QString::number(bytes / 1024.0, 'f', 1));
    if (bytes < 1024 * 1024 * 1024)
        return QStringLiteral("%1 МБ")
            .arg(QString::number(bytes / 1048576.0, 'f', 2));
    return QStringLiteral("%1 ГБ")
        .arg(QString::number(bytes / 1073741824.0, 'f', 2));
}

} // namespace

DbMaintenanceDialog::DbMaintenanceDialog(QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(QStringLiteral("Обслуживание базы данных"));
    setMinimumWidth(580);

    auto *main = new QVBoxLayout(this);

    // --- Информация о базе ---------------------------------------------
    auto *infoGroup = new QGroupBox(QStringLiteral("ℹ️ Информация о базе      "), this);
    auto *infoForm  = new QFormLayout(infoGroup);

    m_pathCaption = new QLabel(QStringLiteral("Файл базы:"), infoGroup);
    m_pathCaption->setObjectName(QStringLiteral("dbPathCaption"));
    m_pathLabel = new QLabel(infoGroup);
    m_pathLabel->setObjectName(QStringLiteral("dbPathValue"));
    m_pathLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    infoForm->addRow(m_pathCaption, m_pathLabel);

    m_sizeCaption = new QLabel(QStringLiteral("Размер файла:"), infoGroup);
    m_sizeCaption->setObjectName(QStringLiteral("dbSizeCaption"));
    m_sizeLabel = new QLabel(infoGroup);
    m_sizeLabel->setObjectName(QStringLiteral("dbSizeValue"));
    infoForm->addRow(m_sizeCaption, m_sizeLabel);

    // Счётчики записей (одним UNION-запросом).
    m_countsTable = new QTableWidget(0, 2, infoGroup);
    m_countsTable->setObjectName(QStringLiteral("dbCountsTable"));
    m_countsTable->setHorizontalHeaderLabels(
        {QStringLiteral("Таблица"), QStringLiteral("Записей")});
    m_countsTable->verticalHeader()->setVisible(false);
    m_countsTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_countsTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_countsTable->setSelectionMode(QAbstractItemView::NoSelection);
    m_countsTable->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_countsTable->setFixedHeight(4 * 22 + 30);
    infoForm->addRow(QStringLiteral("Записей в таблицах:"), m_countsTable);

    main->addWidget(infoGroup);

    // --- Операции --------------------------------------------------------
    auto *opsGroup = new QGroupBox(QStringLiteral("🧰 Операции      "), this);
    auto *ops = new QVBoxLayout(opsGroup);

    m_vacuumBtn = new QPushButton(QStringLiteral("🧹 VACUUM (сжатие базы)"), opsGroup);
    m_vacuumBtn->setObjectName(QStringLiteral("vacuumButton"));
    m_vacuumBtn->setToolTip(
        QStringLiteral("Пересобирает файл базы, освобождая неиспользуемые страницы. "
                       "Может занять заметное время на больших базах."));
    ops->addWidget(m_vacuumBtn);

    m_checkBtn = new QPushButton(QStringLiteral("✅ Проверка целостности"), opsGroup);
    m_checkBtn->setObjectName(QStringLiteral("integrityCheckButton"));
    m_checkBtn->setToolTip(QStringLiteral(
        "PRAGMA integrity_check - полная проверка внутренней структуры базы."));
    ops->addWidget(m_checkBtn);

    m_backupBtn = new QPushButton(QStringLiteral("💾 Резервная копия…"), opsGroup);
    m_backupBtn->setObjectName(QStringLiteral("backupButton"));
    m_backupBtn->setToolTip(QStringLiteral(
        "Сохранит согласованную копию базы через VACUUM INTO - "
        "не блокирует работу даже при активном WAL."));
    ops->addWidget(m_backupBtn);

    main->addWidget(opsGroup);

    // --- Кнопка Закрыть -------------------------------------------------
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
    buttons->button(QDialogButtonBox::Close)->setText(QStringLiteral("Закрыть"));
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    main->addWidget(buttons);

    connect(m_vacuumBtn, &QPushButton::clicked, this, &DbMaintenanceDialog::runVacuum);
    connect(m_checkBtn,  &QPushButton::clicked, this, &DbMaintenanceDialog::runIntegrityCheck);
    connect(m_backupBtn, &QPushButton::clicked, this, &DbMaintenanceDialog::makeBackup);

    // VACUUM/integrity_check - только SQLite; резервная копия работает и
    // для SQLite (VACUUM INTO), и для MySQL (data-only SQL-дамп).
    const QString driver = DatabaseManager::instance().database().driverName();
    const bool sqlite = driver == QLatin1String("QSQLITE");
    const bool mysql = driver == QLatin1String("QMYSQL");
    m_vacuumBtn->setEnabled(sqlite);
    m_checkBtn->setEnabled(sqlite);
    m_backupBtn->setEnabled(sqlite || mysql);
    if (!sqlite) {
        m_vacuumBtn->setToolTip(QStringLiteral(
            "Недоступно: база подключена не через SQLite."));
        m_checkBtn->setToolTip(m_vacuumBtn->toolTip());
    }
    if (mysql) {
        m_backupBtn->setText(QStringLiteral("💾 Резервная копия MySQL (данные)"));
        m_backupBtn->setToolTip(QStringLiteral(
            "Data-only SQL-дамп всех базовых таблиц (DELETE + INSERT, без "
            "представлений, триггеров и DDL). Файл сохраняется в папку "
            "backups рядом с программой."));
    } else if (!sqlite) {
        m_backupBtn->setToolTip(QStringLiteral(
            "Недоступно: поддерживаются SQLite и MySQL."));
    }

    refreshInfo();
}

void DbMaintenanceDialog::refreshInfo()
{
    const QSqlDatabase db = DatabaseManager::instance().database();

    if (db.driverName() == QLatin1String("QMYSQL")) {
        m_pathCaption->setText(QStringLiteral("Сервер MySQL:"));
        m_pathLabel->setText(QStringLiteral("%1:%2 / %3")
                                 .arg(db.hostName())
                                 .arg(db.port())
                                 .arg(db.databaseName()));
        m_sizeCaption->setText(QStringLiteral("Файл базы:"));
        m_sizeLabel->setText(QStringLiteral("не используется (сетевая БД MySQL)"));
    } else {
        // Путь файла БД - штатный databaseName() подключения (для SQLite это путь).
        const QString path = db.databaseName();
        m_pathCaption->setText(QStringLiteral("Файл базы:"));
        m_pathLabel->setText(path);
        m_sizeCaption->setText(QStringLiteral("Размер файла:"));
        const QFileInfo fi(path);
        m_sizeLabel->setText(fi.exists() ? humanSize(fi.size())
                                         : QStringLiteral("файл не найден"));
    }

    // Счётчики записей основных таблиц одним UNION-запросом.
    DbQuery q = DatabaseManager::instance().exec(QStringLiteral(
        "SELECT 'equipment' AS tbl, COUNT(*) FROM equipment "
        "UNION ALL SELECT 'notes',      COUNT(*) FROM notes "
        "UNION ALL SELECT 'repairs',    COUNT(*) FROM repairs "
        "UNION ALL SELECT 'action_log', COUNT(*) FROM action_log"));

    static const QStringList titles = {
        QStringLiteral("equipment (техника)"),
        QStringLiteral("notes (заметки)"),
        QStringLiteral("repairs (заявки)"),
        QStringLiteral("action_log (журнал действий)")};

    m_countsTable->setRowCount(titles.size());
    for (int row = 0; row < titles.size(); ++row) {
        auto *nameItem = new QTableWidgetItem(titles.at(row));
        nameItem->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
        m_countsTable->setItem(row, 0, nameItem);

        // При недоступной таблице - прочерк, не падаем.
        QString value = QStringLiteral("-");
        if (!q.lastError().isValid())
            value = q.next()
                ? QString::number(q.value(1).toLongLong())
                : QStringLiteral("-");
        auto *countItem = new QTableWidgetItem(value);
        countItem->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
        countItem->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
        m_countsTable->setItem(row, 1, countItem);
    }
}

bool DbMaintenanceDialog::ensureSqlite()
{
    const QSqlDatabase db = DatabaseManager::instance().database();
    if (!db.isValid() || !db.isOpen()) {
        QMessageBox::warning(this, QStringLiteral("Обслуживание базы"),
                             QStringLiteral("База данных не подключена."));
        return false;
    }
    if (db.driverName() != QLatin1String("QSQLITE")) {
        DatabaseManager::instance().logAction(
            QStringLiteral("maintenance"), QStringLiteral("database"), QString(),
            QStringLiteral("Операция недоступна для драйвера %1").arg(db.driverName()));
        QMessageBox::warning(this, QStringLiteral("Обслуживание базы"),
            QStringLiteral("VACUUM / integrity_check / VACUUM INTO доступны "
                           "только для SQLite.\nТекущий драйвер: %1.")
                .arg(db.driverName()));
        return false;
    }
    return true;
}

void DbMaintenanceDialog::runVacuum()
{
    if (!ensureSqlite())
        return;

    // VACUUM пересобирает всё содержимое - может занять время.
    QApplication::setOverrideCursor(Qt::WaitCursor);
    DbQuery q(DatabaseManager::instance().database());
    const bool ok = q.exec(QStringLiteral("VACUUM"));
    const QString err = q.lastError().text();
    QApplication::restoreOverrideCursor();

    if (ok) {
        DatabaseManager::instance().logAction(
            QStringLiteral("maintenance"), QStringLiteral("database"), QString(),
            QStringLiteral("VACUUM выполнен"));
        QMessageBox::information(this, QStringLiteral("Обслуживание базы"),
                                 QStringLiteral("VACUUM выполнен успешно."));
    } else {
        DatabaseManager::instance().logAction(
            QStringLiteral("maintenance"), QStringLiteral("database"), QString(),
            QStringLiteral("Ошибка VACUUM: %1").arg(err.trimmed()));
        QMessageBox::warning(this, QStringLiteral("Обслуживание базы"),
            QStringLiteral("Не удалось выполнить VACUUM:\n%1").arg(err.trimmed()));
    }
    refreshInfo();
}

void DbMaintenanceDialog::runIntegrityCheck()
{
    if (!ensureSqlite())
        return;

    QApplication::setOverrideCursor(Qt::WaitCursor);
    DbQuery q(DatabaseManager::instance().database());
    const bool ok = q.exec(QStringLiteral("PRAGMA integrity_check"));
    QStringList problems;
    while (q.next()) {
        const QString line = q.value(0).toString().trimmed();
        if (!line.isEmpty() && line.compare(QStringLiteral("ok"),
                                            Qt::CaseInsensitive) != 0)
            problems << line;
    }
    const QString err = q.lastError().text();
    QApplication::restoreOverrideCursor();

    if (!ok) {
        DatabaseManager::instance().logAction(
            QStringLiteral("maintenance"), QStringLiteral("database"), QString(),
            QStringLiteral("Ошибка integrity_check: %1").arg(err.trimmed()));
        QMessageBox::warning(this, QStringLiteral("Обслуживание базы"),
            QStringLiteral("Не удалось выполнить проверку:\n%1").arg(err.trimmed()));
        return;
    }

    if (problems.isEmpty()) {
        DatabaseManager::instance().logAction(
            QStringLiteral("maintenance"), QStringLiteral("database"), QString(),
            QStringLiteral("Проверка целостности: OK"));
        QMessageBox::information(this, QStringLiteral("Обслуживание базы"),
                                 QStringLiteral("Проверка целостности: OK.\n"
                                                "База данных не содержит ошибок."));
    } else {
        DatabaseManager::instance().logAction(
            QStringLiteral("maintenance"), QStringLiteral("database"), QString(),
            QStringLiteral("Проверка целостности: %1 проблем")
                .arg(problems.size()));
        // Показываем не более 20 строк, чтобы диалог не разрастался.
        int shown = problems.size();
        if (shown > 20) {
            problems = problems.mid(0, 20) << QStringLiteral("… и ещё %1 записей")
                .arg(shown - 20);
        }
        QMessageBox::warning(this, QStringLiteral("Обслуживание базы"),
            QStringLiteral("Обнаружены проблемы целостности:\n%1")
                .arg(problems.join(QStringLiteral("\n"))));
    }
}

void DbMaintenanceDialog::makeBackup()
{
    const QString driver = DatabaseManager::instance().database().driverName();
    if (driver == QLatin1String("QMYSQL")) {
        makeMySqlBackup();
        return;
    }
    makeSqliteBackup();
}

void DbMaintenanceDialog::makeMySqlBackup()
{
    DatabaseManager& db = DatabaseManager::instance();
    if (!db.isMySQL()) {
        QMessageBox::warning(this, QStringLiteral("Резервная копия MySQL"),
            QStringLiteral("База данных MySQL не подключена."));
        return;
    }

    QString backupDir = MySqlDataBackup::defaultDirectory();
    auto directoryReady = [](const QString& path) {
        return QDir().mkpath(path) && QFileInfo(path).isDir()
               && QFileInfo(path).isWritable();
    };

    QString dirError;
    if (!directoryReady(backupDir)) {
        // Установленная программа может лежать в каталоге только для чтения
        // (например, /opt/basekomp2). Тогда используем штатный каталог данных.
        const QString fallback =
            QDir(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation))
                .filePath(QStringLiteral("backups"));
        if (directoryReady(fallback)) {
            backupDir = fallback;
        } else {
            dirError = backupDir;
        }
    }

    if (!dirError.isEmpty()) {
        const QString message =
            QStringLiteral("Не удалось создать папку для резервной копии:\n%1")
                .arg(dirError);
        db.logAction(QStringLiteral("backup"), QStringLiteral("database"), QString(),
                     QStringLiteral("Ошибка резервной копии данных MySQL: %1")
                         .arg(message));
        QMessageBox::warning(this, QStringLiteral("Резервная копия MySQL"), message);
        return;
    }

    const QString databaseName = db.database().databaseName();
    const QString baseName = MySqlDataBackup::suggestedFileName(databaseName);
    QString targetPath = QDir(backupDir).filePath(baseName);
    if (QFileInfo::exists(targetPath)) {
        const QString suffix = QStringLiteral("_data.sql");
        const QString stem = baseName.endsWith(suffix)
            ? baseName.left(baseName.size() - suffix.size()) : baseName;
        for (int n = 2; QFileInfo::exists(targetPath); ++n) {
            targetPath = QDir(backupDir).filePath(
                QStringLiteral("%1_%2_data.sql").arg(stem).arg(n));
        }
    }

    QApplication::setOverrideCursor(Qt::WaitCursor);
    const MySqlDataBackup::Result res =
        MySqlDataBackup::create(db.database(), targetPath);
    QApplication::restoreOverrideCursor();

    if (res.ok) {
        db.logAction(
            QStringLiteral("backup"), QStringLiteral("database"), QString(),
            QStringLiteral("Резервная копия данных MySQL: %1 "
                           "(таблиц: %2, записей: %3)")
                .arg(res.filePath)
                .arg(res.tableCount)
                .arg(res.rowCount));
        QMessageBox::information(
            this, QStringLiteral("Резервная копия MySQL"),
            QStringLiteral("Резервная копия данных MySQL создана:\n%1\n\n"
                           "Таблиц: %2\nЗаписей: %3\nРазмер: %4")
                .arg(res.filePath)
                .arg(res.tableCount)
                .arg(res.rowCount)
                .arg(humanSize(res.sizeBytes)));
    } else {
        db.logAction(
            QStringLiteral("backup"), QStringLiteral("database"), QString(),
            QStringLiteral("Ошибка резервной копии данных MySQL: %1")
                .arg(res.error));
        QMessageBox::warning(
            this, QStringLiteral("Резервная копия MySQL"),
            QStringLiteral("Не удалось создать резервную копию данных MySQL:\n%1")
                .arg(res.error));
    }
}

void DbMaintenanceDialog::makeSqliteBackup()
{
    if (!ensureSqlite())
        return;

    const QString sourcePath =
        DatabaseManager::instance().database().databaseName();
    const QString defaultName = QFileInfo(sourcePath).absoluteFilePath() +
        QStringLiteral(".") + QDate::currentDate().toString(Qt::ISODate) +
        QStringLiteral(".backup.sqlite");
    const QString target = QFileDialog::getSaveFileName(
        this, QStringLiteral("Резервная копия базы данных"), defaultName,
        QStringLiteral("Базы SQLite (*.sqlite *.db);;Все файлы (*)"));
    if (target.isEmpty())
        return;

    // VACUUM INTO требует НЕ существующий файл: если пользователь подтвердил
    // перезапись в диалоге выбора - удаляем старый файл.
    QFile backupFile(target);
    if (backupFile.exists() && !backupFile.remove()) {
        QMessageBox::warning(this, QStringLiteral("Резервная копия"),
            QStringLiteral("Не удалось перезаписать существующий файл:\n%1")
                .arg(target));
        return;
    }

    QApplication::setOverrideCursor(Qt::WaitCursor);
    DbQuery q(DatabaseManager::instance().database());
    // Имя файла через bind - без ручного экранирования кавычек.
    q.prepare(QStringLiteral("VACUUM INTO ?"));
    q.addBindValue(target);
    const bool ok = q.exec();
    const QString err = q.lastError().text();
    QApplication::restoreOverrideCursor();

    if (ok) {
        DatabaseManager::instance().logAction(
            QStringLiteral("backup"), QStringLiteral("database"), QString(),
            QStringLiteral("Резервная копия базы: %1").arg(target));
        QMessageBox::information(this, QStringLiteral("Резервная копия"),
            QStringLiteral("Резервная копия создана:\n%1").arg(target));
    } else {
        DatabaseManager::instance().logAction(
            QStringLiteral("backup"), QStringLiteral("database"), QString(),
            QStringLiteral("Ошибка резервной копии: %1").arg(err.trimmed()));
        QMessageBox::warning(this, QStringLiteral("Резервная копия"),
            QStringLiteral("Не удалось создать резервную копию:\n%1")
                .arg(err.trimmed()));
    }
}

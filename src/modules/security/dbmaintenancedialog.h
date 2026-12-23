#ifndef DBMAINTENANCEDIALOG_H
#define DBMAINTENANCEDIALOG_H

// ---------------------------------------------------------------------
// Этап 11Б: диалог Обслуживание базы данных (аналог штатного
// обслуживания БД):
//   • путь/сервер БД, размер файла, счётчики equipment/notes/repairs/action_log;
//   • VACUUM - дефрагментация/экспорт свободных страниц (SQLite);
//   • PRAGMA integrity_check - проверка целостности (SQLite);
//   • Резервная копия… - VACUUM INTO (SQLite) либо data-only
//     SQL-дамп базовых таблиц MySQL через QSqlQuery в backups рядом
//     с программой.
// Все операции журналируются logAction. VACUUM/integrity_check доступны
// только для драйвера QSQLITE (право на открытие - users_admin в меню).
// ---------------------------------------------------------------------

#include <QDialog>

class QLabel;
class QPushButton;
class QTableWidget;

class DbMaintenanceDialog : public QDialog
{
    Q_OBJECT

public:
    explicit DbMaintenanceDialog(QWidget *parent = nullptr);

private slots:
    void runVacuum();          // VACUUM
    void runIntegrityCheck();  // PRAGMA integrity_check
    void makeBackup();         // SQLite: VACUUM INTO; MySQL: data-only дамп

private:
    void makeSqliteBackup();
    void makeMySqlBackup();
    void refreshInfo();
    /** Диалог обслуживает только SQLite: guard для кнопок операций. */
    bool ensureSqlite();

    QLabel *m_pathCaption  = nullptr;
    QLabel *m_pathLabel    = nullptr;
    QLabel *m_sizeCaption  = nullptr;
    QLabel *m_sizeLabel    = nullptr;
    QTableWidget *m_countsTable = nullptr;
    QPushButton *m_vacuumBtn = nullptr;
    QPushButton *m_checkBtn  = nullptr;
    QPushButton *m_backupBtn = nullptr;
};

#endif // DBMAINTENANCEDIALOG_H

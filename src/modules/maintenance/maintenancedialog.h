#ifndef MAINTENANCEDIALOG_H
#define MAINTENANCEDIALOG_H

// Глобальный реестр технического обслуживания (ТО/ППР).
// Воссоздаёт функциональность legacy-форм frmPPR.vb (план ППР),
// frmSheduler.vb (напоминания) и части frmGarCPL.vb (учёт ТО).

#include <QDialog>
#include <QString>

class QCheckBox;
class QComboBox;
class QDateEdit;
class QLineEdit;
class QTabWidget;
class QTableWidget;

class MaintenanceDialog : public QDialog
{
    Q_OBJECT

public:
    explicit MaintenanceDialog(QWidget* parent = nullptr);

private slots:
    // Вкладка Обслуживание
    void refreshMaintenance();
    void onApplyFilters();
    void onAddMaintenance();
    void onEditMaintenance();
    void onDeleteMaintenance();
    void onMaintenanceDoubleClicked(int row, int column);
    void exportActiveTableToCsv();

    // Вкладка План ППР
    void refreshPlan();
    void onAddPlan();
    void onDeletePlan();
    void onPlanGraph();      // этап 14А: График ППР на год - печать

    // Вкладка Напоминания
    void refreshReminders();
    void onAddReminder();
    void onDeleteReminder();
    void onToggleReminderDone();

private:
    void setupUi();

    QWidget* buildMaintenanceTab();
    QWidget* buildPlanTab();
    QWidget* buildRemindersTab();

    void showError(const QString& message);

    // --- Виджеты ---
    QTabWidget*   m_tabs          = nullptr;

    // Вкладка обслуживания
    QLineEdit*    m_searchEdit    = nullptr;
    QComboBox*    m_equipmentFilter = nullptr;
    QCheckBox*    m_onlyOpenCheck = nullptr;
    QCheckBox*    m_periodCheck   = nullptr;
    QDateEdit*    m_dateFrom      = nullptr;
    QDateEdit*    m_dateTo        = nullptr;
    QTableWidget* m_maintenanceTable = nullptr;

    // Вкладка плана ППР
    QTableWidget* m_planTable     = nullptr;
    QComboBox*    m_planYearCombo = nullptr;   // фильтр по году (этап 14А)
    QCheckBox*    m_planAllYears  = nullptr;   // все годы

    // Вкладка напоминаний
    QTableWidget* m_remindersTable = nullptr;
};

#endif // MAINTENANCEDIALOG_H

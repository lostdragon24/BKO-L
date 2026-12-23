#ifndef REPORTSDIALOG_H
#define REPORTSDIALOG_H

// Модуль отчётов (аналог legacy frmReports.vb).
// Содержит вкладки с таблицами на QSqlQueryModel и экспортом в CSV.
// Вкладка Ремонты имеет фильтры в паритет Rem_clk (frmReports):
// мастер, уровень узла (prefix), выполнение, период, только незакрытые.

#include <QDialog>
#include <QString>
#include <QVariantList>
#include <QVector>

class QTabWidget;
class QTableView;
class QSqlQueryModel;
class QComboBox;
class QCheckBox;
class QDateEdit;
class QPushButton;

class ReportsDialog : public QDialog
{
    Q_OBJECT

public:
    /** Фильтры ремонтного отчёта (легаси:.cmbRemont/cmbUr/cmbVip/
     *  chkFltr+DTP/DTPD/chkNZ в frmReports.Rem_clk). */
    struct RepairsFilters {
        bool    allMasters = true;     // Все - иначе SQL r.master = ?
        QString master;                // имя мастера (словарь master)
        bool    allUroven = true;      // Все - иначе r.prefix = ?
        QString uroven;                // C,G,O,K,OT…
        int     vipMode = 0;           // 0=все, 1=выполнены, 2=не выполнены
        bool    usePeriod = false;     // chkFltr - период по дате заявки
        QString dateFrom;              // D1 (ISO)
        QString dateTo;                // D2 (ISO)
        bool    notClosedOnly = false; // chkNZ - только незакрытые заявки
    };

    /** Сборка SQL и параметров вкладки Ремонты по фильтрам.
     *  Публичная и статическая: используется и смок-тестом 19. */
    static QString repairsSql(const RepairsFilters& filters, QVariantList* binds);

    /** SQL вкладки Комплектующие по отделам (для проверок и повторного
     *  использования). В колонке Подразделение - полный путь локации. */
    static QString componentsByDepartmentSql();

    explicit ReportsDialog(QWidget* parent = nullptr);

private slots:
    /** Обновить данные отчёта при переключении вкладки. */
    void onCurrentTabChanged(int index);

    /** Экспортировать текущий отчёт в CSV. */
    void onExportCurrentTab();

    /** Перечитать вкладку Ремонты по текущим фильтрам. */
    void onRepairsFilterChanged();

private:
    struct ReportTab {
        QSqlQueryModel* model = nullptr;
        QTableView*     view  = nullptr;
        QString         sql;
        QString         csvName;
        int             sqlKey = 0; // 0 - фиксированный SQL, 1 - ремонты с фильтрами
    };

    void setupUi();
    void addReportTab(const QString& title, const QString& sql, const QString& csvName,
                      int sqlKey = 0);
    void addRepairsFilterBar(QWidget* page);
    RepairsFilters repairsFiltersFromUi() const;
    void refreshTab(int index);

    QTabWidget*        m_tabs = nullptr;
    QVector<ReportTab> m_reports;

    // Фильтры вкладки Ремонты (индекс 1).
    QComboBox* m_repMasterCombo = nullptr;
    QComboBox* m_repUrovenCombo = nullptr;
    QComboBox* m_repVipCombo    = nullptr;
    QCheckBox* m_repPeriodCheck = nullptr;
    QDateEdit* m_repFromEdit    = nullptr;
    QDateEdit* m_repToEdit      = nullptr;
    QCheckBox* m_repNzCheck     = nullptr;
    QPushButton* m_repRefresh   = nullptr;
};

#endif // REPORTSDIALOG_H

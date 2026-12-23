#ifndef ZIPSTOREDIALOG_H
#define ZIPSTOREDIALOG_H

// ---------------------------------------------------------------------
// Этап 20 (пп. 2): диалог универсального склада (порт главного окна
// программы ZIP на QDialog EquipmentAccounting).
//   • вкладка 'Склад': таблица единиц + поиск по любому полю + фильтр
//     статуса ('Все' / 'В наличии' / 'Списанные');
//   • добавление/правка/удаление позиций (справочники пополняются
//     редактируемыми комбо - как в ZIP);
//   • выдача: привязка к объекту учёта (equipment) ЛИБО свободное
//     списание с указанием получателя (задача пп. 2 от пользователя);
//   • возврат в наличие, история выдач и история устройств; удаление
//     позиций (в т.ч. связанных с карточкой - с предупреждением);
//     экспорт CSV;
//   • вкладка 'Картриджи' (20Б): модели картриджей (цвет/ресурс),
//     совместимость 'модель из справочника печатающих устройств
//     (printer/mfu/kopir) -> картриджи' (жёсткая привязка), журнал
//     движений приход/расход/заправка;
//   • вкладка 'Отчёты П/Р/З': по каждой модели картриджа за месяц /
//     квартал / год (Приход\Расход\Заправка - пп. 2 пользователя).
// ---------------------------------------------------------------------

#include <QDialog>
#include <QVariantMap>

class QComboBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;
class QSpinBox;
class QTableWidget;
class QTabWidget;

class ZipStoreDialog : public QDialog
{
    Q_OBJECT

public:
    explicit ZipStoreDialog(QWidget *parent = nullptr);

private slots:
    // ---- склад (по ZIP) ----------------------------------------------
    void onAddItem();
    void onEditItem();
    void onDeleteItem();
    void onIssueItem();
    void onReturnItem();
    void onShowHistory();
    void onExportCsv();
    void onFilterChanged();
    void onContextMenu(const QPoint &pos);

    // ---- картриджи (20Б) ----------------------------------------------
    void onAddCartridgeModel();
    void onEditCartridgeModel();
    void onDeleteCartridgeModel();
    void onCartridgeSelectionChanged();
    void onAddCompat();
    void onRemoveCompat();
    void onLedgerReceipt();     // приход картриджей
    void onLedgerIssue();       // расход: установка в устройство учёта
    void onLedgerReturn();      // возврат выданного картриджа на склад
    void onLedgerRefill();      // заправка
    void onLedgerShowAll();
    void onReportGenerate();
    void onReportCsv();

private:
    void buildUi();
    void buildStorePage(QWidget *page);
    void buildCartridgePage(QWidget *page);
    void buildReportPage(QWidget *page);

    void loadTypes();
    void reloadTable();
    void updateHeaderLabel();
    void updateStoreButtons();
    void styleWrittenOffRow(int row);
    void returnDeviceToAccounting(int itemId, const QVariantMap &item);
    void showDeviceHistory(int itemId, const QVariantMap &item);
    int  currentItemId() const;

    void reloadCartridgeTable();
    void reloadCompatList();
    void reloadLedgerTable();
    void reloadReportModelCombo();
    int  selectedCartridgeId() const;

    QTabWidget   *m_tabs = nullptr;

    // ---- склад --------------------------------------------------------
    QTableWidget *m_table = nullptr;
    QLineEdit    *m_searchEdit = nullptr;
    QComboBox    *m_statusCombo = nullptr;
    QComboBox    *m_kindCombo = nullptr;
    QLabel       *m_headerLabel = nullptr;
    QPushButton  *m_editBtn = nullptr;
    QPushButton  *m_deleteBtn = nullptr;
    QPushButton  *m_issueBtn = nullptr;
    QPushButton  *m_returnBtn = nullptr;
    QPushButton  *m_historyBtn = nullptr;

    // ---- картриджи (20Б) ----------------------------------------------
    QTableWidget *m_cartridgeTable = nullptr;
    QListWidget  *m_compatList = nullptr;
    QTableWidget *m_ledgerTable = nullptr;
    QComboBox    *m_compatPrinterCombo = nullptr;
    QPushButton  *m_ledgerIssueBtn = nullptr;
    QPushButton  *m_ledgerReturnBtn = nullptr;
    QPushButton  *m_cartridgeEditBtn = nullptr;
    QPushButton  *m_cartridgeDeleteBtn = nullptr;

    // ---- отчёты П/Р/З (20Б) -------------------------------------------
    QComboBox    *m_reportModelCombo = nullptr;
    QComboBox    *m_reportPeriodCombo = nullptr;   // месяц/квартал/год
    QComboBox    *m_reportMonthCombo = nullptr;
    QComboBox    *m_reportQuarterCombo = nullptr;
    QSpinBox     *m_reportYearSpin = nullptr;
    QTableWidget *m_reportTable = nullptr;
    QLabel       *m_reportTotalLabel = nullptr;
    bool          m_ledgerAllModel = false;        // журнал: весь склад
};

#endif // ZIPSTOREDIALOG_H

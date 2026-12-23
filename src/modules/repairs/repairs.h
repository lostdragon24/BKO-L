#ifndef REPAIRS_H
#define REPAIRS_H

#include <QDialog>

class QTableWidget;
class QLineEdit;
class QComboBox;
class QCheckBox;
class QDateEdit;
class QLabel;
class QPushButton;

/**
 * Диалог учёта заявок и ремонтов оборудования.
 *
 * Список заявок читается из таблицы repairs с JOIN на equipment и
 * responsible_persons. Поддерживает фильтрацию по тексту, статусу,
 * признаку только открытые и периоду даты заявки, цветовую индикацию
 * статуса и просроченных заявок, экспорт списка в CSV, а также
 * добавление/правку/удаление заявок и ведение запчастей.
 */
class RepairsDialog : public QDialog
{
    Q_OBJECT

public:
    explicit RepairsDialog(QWidget *parent = nullptr);
    ~RepairsDialog() override;

private slots:
    void loadRepairs();
    void onAdd();
    void onEdit();
    void onDelete();
    void onAnswer();
    void onParts();
    void onRefresh();
    void onExportCsv();
    void onSelectionChanged();
    // Этап 10А: печать документов ремонта (SRASP / SRASP2, §25)
    void onContextMenu(const QPoint &pos);
    void onPrintReceipt();
    void onPrintOrder();
    void onPrintPass();

private:
    // Колонки таблицы заявок
    enum Column {
        ColNumber = 0,
        ColDate,
        ColEquipment,
        ColDescription,
        ColLevel,
        ColTip,
        ColCritical,
        ColMaster,
        ColStatus,
        ColWorks,
        ColResponsible,
        ColDeadline,
        ColCloseDate,
        ColParts,
        ColCost,
        ColCount
    };

    void setupUi();
    QString selectedRepairId() const;

    /** Русская подпись статуса по коду БД. */
    static QString statusText(const QString &status);

    /** Иконка статуса (§17.4): открытая / в работе / закрыта / отклонена. */
    static QString statusGlyph(const QString &status);

    /** Раскрасить строку в зависимости от статуса и срока. */
    void applyRowStyle(int row, const QString &status, bool closed,
                       const QString &deadline);

    /** Критичная заявка (этап 9Б): крит_rem заполнена и не Обычная….
     *  Значения legacy - свободный текст; комбо критичности пишет порт. */
    static bool critValueCritical(const QString &value);

    /** uLevelRepAdd (§28): право модуля repairs либо фрагмент repairs_add. */
    static bool canAddRepairs();

    /** uLevelRepDel (§28): право модуля repairs либо фрагмент repairs_del. */
    static bool canDeleteRepairs();

    /** Печать документов ремонта (SRASP/SRASP2, §25): право reports. */
    static bool canPrintReports();

    /** Предупреждение + access_denied при отсутствии права reports. */
    void warnNoReportsPermission();

    /** Открыть диалог печати (PrintPreviewDialog) или показать ошибку. */
    void openPrintPreview(const QString &title, const QString &html,
                          const QString &generateError);

    QLineEdit    *m_searchEdit       = nullptr;
    QComboBox    *m_statusCombo      = nullptr;
    QComboBox    *m_prefixCombo      = nullptr;
    QCheckBox    *m_onlyOpenCheck    = nullptr;
    QCheckBox    *m_onlyCriticalCheck = nullptr;
    QCheckBox    *m_onlyPlaceCheck   = nullptr;
    QCheckBox    *m_periodCheck      = nullptr;
    QDateEdit    *m_dateFrom         = nullptr;
    QDateEdit    *m_dateTo           = nullptr;
    QTableWidget *m_table            = nullptr;
    QLabel       *m_statusLabel      = nullptr;
    QPushButton  *m_editButton       = nullptr;
    QPushButton  *m_deleteButton     = nullptr;
    QPushButton  *m_answerButton     = nullptr;
    QPushButton  *m_partsButton      = nullptr;
};

#endif // REPAIRS_H

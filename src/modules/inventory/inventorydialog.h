#ifndef INVENTORYDIALOG_H
#define INVENTORYDIALOG_H

// Этап 13: инвентаризация (spec: модуль INVENT legacy-BKO).
//
// InventoryDialog   - список сессий inventory_sessions
//                     (имя/статус/период/локация/ответственный/прогресс);
//                     создание (scope = локация с вложенными или вся база),
//                     удаление (open/cancelled), закрытие с обновлением
//                     last_inventory_date, печать Ведомости.
// EditSessionDialog - окно сессии: строки ожидания по технике scope
//                     (создаются при открытии, presence='unknown'),
//                     скан-поле (barcode/инв.№/SN/сетевое имя) с
//                     отметкой present + лишняя техника, отметки
//                     есть/нет/снять, фильтры, экспорт CSV.

#include <QDialog>

class QTableWidget;
class QLineEdit;
class QComboBox;
class QCheckBox;
class QDateEdit;
class QLabel;
class QPushButton;
class QTableWidgetItem;

/** Список сессий инвентаризации. */
class InventoryDialog : public QDialog
{
    Q_OBJECT

public:
    explicit InventoryDialog(QWidget *parent = nullptr);
    ~InventoryDialog() override;

    /** Русская подпись статуса сессии. */
    static QString statusText(const QString &status);

private slots:
    void loadSessions();
    void onNew();       // ➕ Новая сессия
    void onOpen();      // ✏ Открыть (EditSessionDialog)
    void onClose();     // 🏁 Закрыть (status=closed + last_inventory_date)
    void onDelete();    // 🗑 Удалить (только open/cancelled)
    void onSheet();     // 🖨 Ведомость (DocumentGenerator::inventorySheet)

private:
    enum Column {
        ColName = 0,
        ColStatus,
        ColPeriod,
        ColLocation,
        ColResponsible,
        ColProgress,
        ColCount
    };

    void setupUi();
    /** id выбранной сессии. */
    QString selectedSessionId() const;
    /** status выбранной сессии ('' если ничего не выбрано). */
    QString selectedStatus() const;

    QTableWidget   *m_table          = nullptr;
    QPushButton    *m_openButton     = nullptr;
    QPushButton    *m_closeButton    = nullptr;
    QPushButton    *m_deleteButton   = nullptr;
    QPushButton    *m_sheetButton    = nullptr;
};

/** Окно сессии инвентаризации: строки, скан, отметки. */
class EditSessionDialog : public QDialog
{
    Q_OBJECT

public:
    explicit EditSessionDialog(const QString &sessionId,
                               QWidget *parent = nullptr);
    ~EditSessionDialog() override;

private slots:
    void onScan();        // Enter в скан-поле
    void onMarkPresent(); // Отметить как есть
    void onMarkAbsent();  // Отметить отсутствующей
    void onClearMark();   // Снять отметку
    void onExportCsv();   // экспорт CSV (UTF-8 BOM, ;)
    void onItemChanged(int row, int column); // правка примечания строки

private:
    enum Column {
        ColEquipment = 0,  // имя (сетевое/alias) + тип
        ColInventory,      // инв.№
        ColSerial,         // серийный
        ColExpected,       // ожидаемое место
        ColPresence,       // есть / нет / - не проверено
        ColActual,         // фактическое место
        ColNotes,          // примечание
        ColCount
    };

    void setupUi();
    /** Метаданные сессии из inventory_sessions (шапка, scope, отв.). */
    bool loadSession();
    /** Создать отсутствующие строки ожидания по scope (presence=unknown). */
    bool ensureLines();
    /** Перезаполнить таблицу строками сессии (+ цвет/фильтры/счётчики). */
    void loadLines();
    /** Раскрасить строку по состоянию (лишняя/расхождение/absent). */
    void applyRowStyle(int row);
    /** Обновить счётчики Всего/Проверено/есть/нет/лишние. */
    void updateCounters();
    /** Пометить строку: presence/actual/checked_at (+ подсветка/скролл). */
    void markSelectedRow(const QString &presence);
    /** Найти технику по barcode/инв.№/SN/сетевому имени (exact-match OR). */
    QString findEquipment(const QString &code, QString *placeName) const;
    /** Проверка строка с расхождением: absent / место не совпало / лишняя. */
    bool rowMismatch(int row) const;

    QString m_sessionId;   // id сессии
    QString m_scopeLocationId; // scope-локация ('' = вся база)
    QString m_scopeLabel;  // подпись scope для шапки

    // Индексация строк таблицы (пересобирается в loadLines()).
    QStringList m_lineIds;      // id строки сессии
    QStringList m_eqIds;        // id техники
    QStringList m_expectedIds;  // expected_location_id ('' = лишняя)
    QStringList m_actualIds;    // actual_location_id
    QStringList m_presenceList; // present/absent/unknown

    QLineEdit   *m_scanEdit     = nullptr;
    QTableWidget *m_table       = nullptr;
    QLabel      *m_headerLabel  = nullptr;
    QLabel      *m_countersLabel = nullptr;
    QLabel      *m_messageLabel = nullptr;
    QCheckBox   *m_onlyUnchecked = nullptr;
    QCheckBox   *m_onlyMismatch = nullptr;
};

#endif // INVENTORYDIALOG_H

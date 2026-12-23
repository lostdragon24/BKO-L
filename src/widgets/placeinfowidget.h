#ifndef PLACEINFOWIDGET_H
#define PLACEINFOWIDGET_H

#include <QString>
#include <QStringList>
#include <QWidget>

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QGroupBox;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QPushButton;
class QSpinBox;
class QTableWidget;

/**
 * Страница Объект правой панели (аналог вкладки sSTAB5 legacy-формы
 * frmComputers, спека §11/§13).
 *
 * Показывается при выборе в дереве узла-места: building/floor/room/
 * department/warehouse. Редактирует одну строку таблицы locations
 * (UPDATE ... WHERE id = ?), показывает статистику места, заявки по
 * технике места (repairs) и заметки объекта (notes.location_id).
 *
 * Статистика считается по месту и всем вложенным локациям
 * (WITH RECURSIVE по locations.parent_id, спека §24).
 */
class PlaceInfoWidget : public QWidget
{
    Q_OBJECT

public:
    /** Счётчики места (спека §24: Balans=-1 -> не на балансе, Spisan=-1 -> списано). */
    struct PlaceStats {
        int total = 0;        // всего техники на месте
        int offBalance = 0;   // не на балансе (equipment.is_off_balance)
        int writtenOff = 0;   // списано (equipment.is_written_off)
        int openRepairs = 0;  // открытые заявки по технике места
    };

    explicit PlaceInfoWidget(QWidget *parent = nullptr);

    /** Выбранная локация; пустая строка сбрасывает страницу. */
    void setLocationId(const QString &id);
    QString locationId() const { return m_locationId; }

    /** Полная перечитка (данные + статистика + таблицы заявок/заметок). */
    void refresh();

    /** Есть ли несохранённые изменения в свойствах объекта. */
    bool hasUnsavedChanges() const;
    /** Сохранить свойства объекта (валидация + UPDATE + сообщения).
     *  Возвращает true только при успешной записи в БД. */
    bool saveChanges();

    /** Счётчики по локации со всеми вложенными локациями. */
    static PlaceStats statsForLocation(const QString &locationId);

signals:
    /** Двойной клик по заявке -> модуль ремонтов (право repairs проверяет MainWindow). */
    void openRepairsRequested();
    /** Свойства объекта сохранены; MainWindow может обновить дерево. */
    void locationSaved(const QString &locationId);
    /** 🖨 Бланк объекта (спека §11 btnOfficeSend): MainWindow открывает
     *  диалог печати бланка (DocumentGenerator::placeBlanc -> PrintPreview). */
    void printBlancRequested(const QString &locationId);

private slots:
    void save();            // сохранить свойства объекта
    void undoChanges();     // вернуть значения из БД
    void addNote();         // заметка объекта
    void removeNote();      // выбранная заметка объекта
    void updateNoteButtons();

private:
    void setupUi();
    void clearForm();
    QStringList formStateSnapshot() const;
    void capturePlaceBaseline();
    void loadStats();
    void loadRepairs();
    void loadNotes();
    void reloadResponsibleCombo();

    /** Полный путь местности: здание -> этаж -> кабинет (по locations.parent_id). */
    QString buildLocationPath(const QString &locationId) const;

    QString selectedNoteId() const;

    /** Проверка права доступа; при отказе - сообщение и запись в журнал. */
    bool requirePermission(const QString &key);

    QString m_locationId;
    QStringList m_baseline;
    bool m_baselineValid = false;

    // Заголовок страницы
    QLabel *m_titleLabel = nullptr;

    // Общие свойства
    QLineEdit *m_nameEdit          = nullptr;
    QComboBox *m_typeCombo         = nullptr;  // только отображение (тип не редактируется)
    QLabel    *m_pathLabel         = nullptr;
    QLineEdit *m_addressEdit       = nullptr;
    QLineEdit *m_phoneEdit         = nullptr;
    QComboBox *m_responsibleCombo  = nullptr;

    // Инвентарный номер локации
    QLineEdit *m_inventoryEdit = nullptr;

    // Свойства ППР (спека §11)
    QDoubleSpinBox *m_areaSpin       = nullptr;
    QDoubleSpinBox *m_heightSpin     = nullptr;
    QSpinBox       *m_workplacesSpin = nullptr;
    QCheckBox      *m_sewerCheck     = nullptr;   // has_sewer
    QCheckBox      *m_waterCheck     = nullptr;   // has_water_supply
    QCheckBox      *m_powerCheck     = nullptr;   // has_power_protection
    QCheckBox      *m_ventCheck      = nullptr;   // has_ventilation
    QCheckBox      *m_acCheck        = nullptr;   // has_air_conditioning
    QLineEdit      *m_fireClassEdit  = nullptr;   // fire_hazard_class
    QCheckBox      *m_fireSuppCheck  = nullptr;   // has_fire_suppression
    QPlainTextEdit *m_finishEdit     = nullptr;   // finish_notes (отделка)
    QPlainTextEdit *m_furnitureEdit  = nullptr;   // furniture_notes (мебель)
    QPlainTextEdit *m_notesEdit      = nullptr;   // locations.notes (txtBRMemo)

    // Статистика объекта
    QLabel *m_statTotalLabel       = nullptr;
    QLabel *m_statOffBalanceLabel  = nullptr;
    QLabel *m_statWrittenOffLabel  = nullptr;
    QLabel *m_statOpenRepairsLabel = nullptr;

    // Заявки по объекту
    QTableWidget *m_repairsTable      = nullptr;
    QLabel       *m_repairsCountLabel = nullptr;

    // Заметки объекта
    QTableWidget   *m_notesTable   = nullptr;
    QPlainTextEdit *m_newNoteEdit  = nullptr;
    QPushButton    *m_addNoteButton    = nullptr;
    QPushButton    *m_removeNoteButton = nullptr;

    // Этап 6: кнопка 🖨 Бланк объекта (спека §11 btnOfficeSend);
    // печать выполняет MainWindow (signal printBlancRequested).
    QPushButton    *m_printBlancButton = nullptr;
};

#endif // PLACEINFOWIDGET_H

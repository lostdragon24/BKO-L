#ifndef REPAIREDITDIALOG_H
#define REPAIREDITDIALOG_H

#include <QDialog>

class QComboBox;
class QDateEdit;
class QDoubleSpinBox;
class QLineEdit;
class QPlainTextEdit;
class QCheckBox;
class QLabel;

/**
 * Диалог добавления/редактирования заявки на ремонт (таблица repairs).
 *
 * Поля: оборудование, номер, дата заявки, описание, уровень, критичность
 * (crit_rem, §17.2), мастер, статус, ответственный, источник, телефон,
 * срок, стоимость, ответное решение и памятка (PAMIATKA -> repairs.notes).
 * Уровень узла repairs.prefix задаётся извне (спецификация §17.1):
 * C - техника (+ выбор оборудования), G/O/K/OT - заявка по
 * объекту (equipment_id хранит id локации, как Id_Comp в legacy).
 */
class RepairEditDialog : public QDialog
{
    Q_OBJECT

public:
    explicit RepairEditDialog(QWidget *parent = nullptr);
    ~RepairEditDialog() override;

    /** Подготовить диалог для создания новой заявки. */
    void setNew();

    /** Загрузить существующую заявку по id. */
    void load(const QString &repairId);

    /** Тип заявки (tip, §17.2) - текущее значение комбо. */
    QString tip() const;

    /** Задать тип заявки (свободный текст, комбо редактируемое). */
    void setTip(const QString &tip);

    /** Уровень узла (PREF) для новой заявки: C,G,O,K,OT (§17.1). */
    void setPrefix(const QString &prefix) { m_prefix = prefix.trimmed(); }

    /** Преднастроить заявку на технику (addRem): выбрать оборудование. */
    void setEquipment(const QString &equipmentId);

    /** Преднастроить заявку по объекту (RepAddBr): id локации - самой
     *  заявке (equipment_id), заголовок и памятке места. */
    void setPlace(const QString &locationId);

    QString repairId() const { return m_repairId; }

private slots:
    void save();

private:
    void setupUi();
    void fillCombos();
    void fillTipCombo();
    /** Блокировка полей закрытой заявки (обратная связь): у статусов
     *  Закрыта/Отклонена все поля, кроме самого статуса, недоступны;
     *  переключение на Открыта/В работе разблокирует форму. */
    void updateClosedLock();
    QString suggestNumber() const;
    /** Тип заявки отсутствует в справочнике - автодобавление (как cmbTip в VB). */
    void ensureTipInDictionary(const QString &tip);
    static void selectComboText(QComboBox *combo, const QString &text);

    QString m_repairId;
    bool    m_isNew = true;

    QComboBox       *m_equipmentCombo   = nullptr;
    QLineEdit       *m_numberEdit       = nullptr;
    QDateEdit       *m_requestDateEdit  = nullptr;
    QPlainTextEdit  *m_descriptionEdit  = nullptr;
    QComboBox       *m_levelCombo       = nullptr;
    QComboBox       *m_criticalCombo    = nullptr;
    QComboBox       *m_tipCombo         = nullptr;   // тип заявки (spr_tip_z, §17.2)
    QComboBox       *m_masterCombo      = nullptr;
    QComboBox       *m_statusCombo      = nullptr;
    QComboBox       *m_responsibleCombo = nullptr;
    QLineEdit       *m_sourceEdit       = nullptr;
    QLineEdit       *m_phoneEdit        = nullptr;
    QCheckBox       *m_deadlineCheck    = nullptr;
    QDateEdit       *m_deadlineEdit     = nullptr;
    QDoubleSpinBox  *m_costSpin         = nullptr;
    QPlainTextEdit  *m_answerEdit       = nullptr;
    QPlainTextEdit  *m_notesEdit        = nullptr;
    QString          m_prefix;        // repairs.prefix (узловой уровень, §17.1)
    QString          m_placeId;       // id локации для заявки по объекту
    QString          m_placeName;     // имя объекта (repairs.comp_name)
    QString          m_placeText;     // путь объекта (repairs.place_text)
    QString          m_loadedEquipmentId; // исходный объект заявки при правке

    // Обратная связь: закрытая заявка открывается только для просмотра
    // (поля заблокированы, активен статус); дата закрытия при простом
    // пересохранении не перезаписывается сегодняшней.
    bool    m_loadedClosed = false;
    QString m_loadedCloseDate;
    QLabel *m_closedHint = nullptr;
};

#endif // REPAIREDITDIALOG_H

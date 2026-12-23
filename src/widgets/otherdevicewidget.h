#ifndef OTHERDEVICEWIDGET_H
#define OTHERDEVICEWIDGET_H

// Этап 3б: вкладка Состав ТС для прочего оборудования (аналог sSTAB3
// legacy-карточки, spec frmComputers §9) - типы MONITOR/USB/IBP/SOUND/KEYB/
// MOUSE/SCANER/PHOTO/FAX/PHONE/ZIP/FS/OT.
// Модель редактируется здесь: выпадающий список из справочника класса
// (dictmodels, БКО-словари SPR_MONITOR/SPR_IBP/SPR_MOUSE/…) с
// автодополнением; новая модель добавляется в справочник при сохранении
// (addEXISTTEH_). Производитель/серийник/инв.№ и флаг не работает
// редактируются на вкладке Информация. Содержание: привязка к ПК
// (parent_equipment_id, legacy PCL) и блок SNMP (chkSNMP/txtSNMP).

#include <QString>
#include <QStringList>
#include <QWidget>

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QPushButton;
class UpsMonitorWidget;

class OtherDeviceWidget : public QWidget
{
    Q_OBJECT

public:
    explicit OtherDeviceWidget(QWidget *parent = nullptr);

    void setEquipmentId(const QString &id);
    void loadData();

    /** Источник моделей (коды справочника dictionaries) - для новой
     *  карточки, когда тип выбран в форме добавления. Пустой список -
     *  ручной ввод без подсказок. */
    void setModelDictTypes(const QStringList &codes);

    /** Показать/скрыть блок мониторинга ИБП. MainWindow вызывает метод
     *  при каждом открытии карточки: тип мог смениться. */
    void setUpsMode(bool ups);

signals:
    /** Изменился parent_equipment_id - дерево (PCL-иерархия) надо перечитать. */
    void structureChanged();

private slots:
    void attachToPc();      // 🔗 Подключить к ПК…
    void detachFromPc();    // ⏏ Отключить
    // Модель и SNMP сохраняются ГЛОБАЛЬНОЙ кнопкой Сохранить (тулбар,
    // saveEquipmentData читает currentModelText()/snmp* активной карточки).

public:
    /** 🏷 Модель - текущее значение комбо (глобальное сохранение). */
    QString currentModelText() const;
    /** Коды справочников моделей активной карточки (для ensureEntry). */
    QStringList modelDictTypes() const { return m_modelDictTypes; }

    // SNMP-поля - тоже сохраняются глобальной кнопкой.
    bool snmpEnabled() const;
    QString snmpCommunity() const;

    /** Обновить зависимые блоки после успешного глобального сохранения. */
    void refreshAfterSave();

private:
    void setupUi();
    void loadDeviceInfo();       // контекст + идентификация + источник моделей
    void loadParentInfo();       // Подключено к ПК
    void loadNotWorkingStatus(); // Состояние (read-only подсказка)
    void updateButtons();
    void applyUpsMode(bool ups); // видимость блока мониторинга ИБП

    /** Проверка права equipment_edit (как requirePermission в MainWindow). */
    bool hasEditPermission();

    QString m_equipmentId;
    QString m_typeName;
    QStringList m_modelDictTypes;
    bool m_forcedUps = false;    // тип ИБП известен из формы (в т.ч. новая карточка)
    bool m_isUps = false;        // фактический режим карточки

    // Модель (справочник класса)
    QComboBox   *m_modelCombo      = nullptr;

    // Контекст + идентификация
    QLabel      *m_contextLabel    = nullptr;
    QLabel      *m_identityHint    = nullptr;

    // Подключение к ПК
    QLabel      *m_parentLabel     = nullptr;
    QPushButton *m_btnAttach       = nullptr;
    QPushButton *m_btnDetach       = nullptr;

    // Состояние
    QLabel      *m_stateLabel      = nullptr;

    // SNMP: IP-адреса берутся из network_interfaces (вкладка Сеть).
    QCheckBox   *m_snmpEnabled     = nullptr;
    QLineEdit   *m_snmpCommunity   = nullptr;

    // Мониторинг ИБП (UPS MIB, RFC 1628)
    UpsMonitorWidget *m_upsMonitor = nullptr;
};

#endif // OTHERDEVICEWIDGET_H

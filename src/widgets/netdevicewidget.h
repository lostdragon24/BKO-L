#ifndef NETDEVICEWIDGET_H
#define NETDEVICEWIDGET_H

// Этап 3б: вкладка Состав ТС для сетевого оборудования (NET).
// Аналог sSTAB4 legacy-карточки (spec frmComputers §10): порты устройства
// (network_ports, аналог net_port) + линии кабельного журнала (аналог
// TBL_NET_MAG) + блок SNMP.
// Модель редактируется здесь: выпадающий список из справочника класса
// (dictmodels; БКО-словари SPR_DEV_NET/SPR_NET_DEV/SPR_NET - модели
// коммутаторов и сетевых устройств) с автодополнением; новая модель
// добавляется в справочник при сохранении (addEXISTTEH_).
// IP/MAC редактируются на вкладке Информация - там не дублируем.

#include "modules/switchstatus/switchsnmp.h"
#include "modules/switchstatus/switchjournal.h"

#include <QFutureWatcher>
#include <QString>
#include <QStringList>
#include <QWidget>

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QShowEvent;
class QTableWidget;

class NetDeviceWidget : public QWidget
{
    Q_OBJECT

public:
    explicit NetDeviceWidget(QWidget *parent = nullptr);

    void setEquipmentId(const QString &id);
    void loadData();

    /** Источник моделей (коды справочника dictionaries) - для новой
     *  карточки, когда тип выбран в форме добавления. */
    void setModelDictTypes(const QStringList &codes);

    /** Только для смоков/диагностики: доступ к таблицам вкладки. */
    QTableWidget *portTableForDump() const { return m_portTable; }
    QTableWidget *lineTableForDump() const { return m_lineTable; }
    /** Только для смоков: mock-агент слушает непривилегированный порт. */
    void setSnmpPortForDump(quint16 port) { m_snmpPort = port; }

    // SNMP-поля - сохраняются глобальной кнопкой тулбара.
    bool snmpEnabled() const;
    QString snmpCommunity() const;

    /** Обновить зависимые блоки после успешного глобального сохранения. */
    void refreshAfterSave();

protected:
    void showEvent(QShowEvent *event) override;

private slots:
    void addPort();                       // ➕ порт
    void editPort();                      // ✏️ порт
    void removePort();                    // ➖ порт
    void openCableJournal();              // журнал СКС (право network)
    void openPortMap();                   // карта портов коммутатора
    void editCableLine(int row, int col); // dblclick линии -> CableEditDialog
    void saveJournalLines();              // 💾 линии из SNMP -> cable_journal
    void pollSnmp();                      // 📡 порты/статусы/MAC по SNMP
    void onSnmpPolled();                  // завершение фонового опроса
    // Модель сохраняется ГЛОБАЛЬНОЙ кнопкой 💾 Сохранить (тулбар,
    // saveEquipmentData читает currentModelText() активной карточки).

public:
    /** 🏷 Модель - текущее значение комбо (глобальное сохранение). */
    QString currentModelText() const;
    /** Коды справочников моделей активной карточки (для ensureEntry). */
    QStringList modelDictTypes() const { return m_modelDictTypes; }

private:
    void setupUi();
    void loadDeviceInfo();
    void loadPorts();
    void applySnmpPorts();
    void loadCableLines();
    void updateButtons();
    void rebuildJournalOffer();
    void clearJournalOffer();
    void startSnmpPoll(const QStringList &ips, const QString &community);
    void setPollInfo(const QString &text, bool error = false);

    QString selectedPortId() const;
    QString selectedLineId() const;

    /** Проверка прав (как requirePermission в MainWindow):
     *  equipment_edit - правка портов/SNMP, network - журнал СКС. */
    bool hasEditPermission();
    bool openJournalAllowed();
    QString equipmentName() const;

    QString m_equipmentId;
    QString m_typeName;
    QStringList m_modelDictTypes;

    // Модель (справочник класса: net + net_dev + dev_net)
    QComboBox      *m_modelCombo      = nullptr;

    // Подсказка идентификации: сетевое имя / IP / MAC (см. вкладку Информация)
    QLabel         *m_contextLabel = nullptr;
    QLabel         *m_identityHint = nullptr;

    // Порты устройства
    QTableWidget   *m_portTable       = nullptr;
    QPushButton    *m_btnAddPort      = nullptr;
    QPushButton    *m_btnEditPort     = nullptr;
    QPushButton    *m_btnRemovePort   = nullptr;
    QPushButton    *m_btnSnmpPoll     = nullptr;
    QLabel         *m_snmpPollInfo    = nullptr;

    // Фоновый опрос портов (IF-MIB + BRIDGE-MIB)
    QFutureWatcher<SwitchPollResult> *m_pollWatcher = nullptr;
    QString         m_pollEquipmentId;
    bool            m_polling = false;
    quint16         m_snmpPort = 161;
    SwitchPollResult m_switchPoll;
    QString         m_switchPollEquipmentId;

    // Линии кабельного журнала
    QTableWidget   *m_lineTable       = nullptr;
    QPushButton    *m_btnJournal      = nullptr;
    QPushButton    *m_btnPortMap      = nullptr;
    QPushButton    *m_btnSaveJournal  = nullptr;
    QLabel         *m_journalHint     = nullptr;

    // План сохранения линий по последнему успешному опросу.
    SwitchJournalPlan m_journalPlan;
    QString           m_journalPlanEquipmentId;

    // SNMP
    QCheckBox      *m_snmpEnabled     = nullptr;
    QLineEdit      *m_snmpCommunity   = nullptr;
};

#endif // NETDEVICEWIDGET_H

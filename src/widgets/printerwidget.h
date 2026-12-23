#ifndef PRINTERWIDGET_H
#define PRINTERWIDGET_H

#include "modules/printerstatus/printersnmp.h"

#include <QFutureWatcher>
#include <QString>
#include <QWidget>

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QPushButton;
class QSpinBox;
class QTableWidget;

/**
 * Карточка принтера/МФУ: параметры устройства и установленные картриджи
 * (только чтение). Этап 21 п.7: учёт картриджей ведётся универсальным
 * складом ЗИП (zi_cartridge_models/zi_cartridge_ledger), поэтому
 * операции с картриджами (приход, расход, заправка, привязка) выполняются
 * в модуле Склад ЗИП, а здесь выводятся установленные картриджи.
 */
class PrinterWidget : public QWidget
{
    Q_OBJECT

public:
    explicit PrinterWidget(QWidget *parent = nullptr);

    void setEquipmentId(const QString &id);
    void loadData();
    void saveData();

    /** Перечитать только установленные картриджи (журнал Склад ЗИП),
     *  не трогая несохранённые поля карточки. */
    void refreshInstalledCartridges();

    /** Источник моделей (коды справочника dictionaries): printer / mfu /
     *  kopir (dictmodels::codeForTypeName). По умолчанию - принтеры. */
    void setModelDictTypes(const QStringList &codes);

    /** 🏷 Модель - текущее значение комбо (глобальное сохранение). */
    QString currentModelText() const;
    /** Коды справочников моделей карточки (для ensureEntry). */
    QStringList modelDictTypes() const { return m_modelDictTypes; }

    // Поля карточки - сохраняются ГЛОБАЛЬНОЙ кнопкой Сохранить
    // (MainWindow::saveEquipmentData читает их, когда карточка активна).
    // IP-адреса берутся из network_interfaces (вкладка Сеть).
    QString networkNameText() const;
    int     pageCounterValue() const;
    int     pagesPrintedValue() const;
    QString notesText() const;
    bool    snmpEnabled() const;
    QString snmpCommunity() const;

    /** Обновить состояние расходников после глобального сохранения. */
    void refreshAfterSave();

private slots:
    void savePrinter();
    void updateButtons();
    void pollSupplies();
    void onSuppliesPolled();
    void openOidProfile();

private:
    void setupUi();
    void loadModels(const QString &preselect = QString());
    void loadPrinterData();
    void loadCartridgeData();
    void loadSupplyData(bool allowAutoPoll = true);
    void updateOidInfo();
    void startSupplyPoll();
    void populateSupplyTable(const QVector<PrinterSupply> &supplies,
                             const QString &lastPoll);
    void updateSupplyInfo(const QString &lastPoll, const QString &lastError);
    void setPollingUi(bool polling);

    QString m_equipmentId;
    QStringList m_modelDictTypes { QStringLiteral("printer") };

    QLabel         *m_contextLabel = nullptr;
    QComboBox      *m_model = nullptr;
    QLineEdit      *m_networkName = nullptr;
    QSpinBox       *m_pageCounter = nullptr;
    QSpinBox       *m_pagesPrinted = nullptr;
    QPlainTextEdit *m_notes = nullptr;
    QCheckBox      *m_snmpEnabled = nullptr;
    QLineEdit      *m_snmpCommunity = nullptr;

    QLabel       *m_emptyLabel = nullptr;
    QLabel       *m_cartridgeSummary = nullptr;
    QTableWidget *m_cartridgeTable = nullptr;

    QTableWidget *m_supplyTable = nullptr;
    QLabel       *m_supplyInfo = nullptr;
    QLabel       *m_oidInfo = nullptr;
    QPushButton  *m_pollButton = nullptr;
    QPushButton  *m_oidButton = nullptr;
    QFutureWatcher<PrinterPollResult> *m_pollWatcher = nullptr;
    QString       m_pollEquipmentId;
    bool          m_polling = false;
};

#endif // PRINTERWIDGET_H

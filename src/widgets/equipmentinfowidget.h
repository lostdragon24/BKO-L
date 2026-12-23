#ifndef EQUIPMENTINFOWIDGET_H
#define EQUIPMENTINFOWIDGET_H

#include <QHash>
#include <QString>
#include <QStringList>
#include <QWidget>

class QCheckBox;
class QComboBox;
class QDateEdit;
class QDoubleSpinBox;
class QFormLayout;
class QGroupBox;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QSpinBox;

/**
 * Вкладка Информация карточки техники.
 *
 * Объединяет legacy-вкладки TabPage6 (ПК), TabPage9 (принтер/МФУ/копир),
 * TabPage11 (прочая техника) и TabPage13 (сетевое оборудование).
 * Видимость групп/полей зависит от категории, вычисляемой по тегу типа.
 */
class EquipmentInfoWidget : public QWidget
{
    Q_OBJECT

public:
    explicit EquipmentInfoWidget(QWidget *parent = nullptr);

    void setEquipmentId(const QString &id);   // пусто = новая карточка
    QString equipmentId() const { return m_equipmentId; }

    void setLegacyType(const QString &tag);   // PC/Printer/MFU/KOpir/NET/.../CNT
    QString legacyType() const;
    QString category() const;                 // pc/printer/monitor/network/ups/scanner/other

    void load();                              // загрузить данные по equipmentId
    bool save(QString *errorOut = nullptr);    // INSERT/UPDATE в одной транзакции
    bool isDirty() const { return m_dirty; }
    bool validate(QStringList *errors) const;

signals:
    void saved(const QString &equipmentId);
    void dirtyChanged(bool dirty);
    void legacyTypeChanged(const QString &tag, const QString &category);

private slots:
    void onBuildingChanged();
    void onFloorChanged();
    void onRoomChanged();
    void onLegacyTypeChanged();
    void onTypeChanged();

private:
    void setupUi();
    QGroupBox *createObjectGroup();
    QGroupBox *createLocationGroup();
    QGroupBox *createResponsibleGroup();
    QGroupBox *createAccountingGroup();
    QGroupBox *createSystemGroup();
    QGroupBox *createDimensionsGroup();

    void fillStaticCombos();
    void connectDirtyTracking();

    void reloadBuildings(const QString &selectedId);
    void reloadFloors(const QString &buildingId, const QString &selectedId);
    void reloadRooms(const QString &floorId, const QString &selectedId);
    void reloadContainers(const QString &selectedId);
    void reloadParentEquipment(const QString &selectedId);

    void applyCategoryVisibility();
    void resetForm();
    void setLegacyTypeValue(const QString &tag);

    void markDirty();
    void setDirty(bool dirty);

    QString currentLocationId() const;
    QString ensureManufacturer(const QString &name);
    QString selectedManufacturerName() const;

    QString m_equipmentId;
    QString m_loadedLocationId;
    QString m_loadedContainerId;
    // Локация, которую нельзя представить каскадом здание/этаж/кабинет
    // (например, legacy-уровень department/warehouse). Сохраняется без потерь.
    QString m_unmappedLocationId;
    bool m_dirty = false;
    bool m_loading = false;

    QHash<QString, QString> m_typeCategories;

    QLabel       *m_idLabel = nullptr;

    QComboBox    *m_typeCombo = nullptr;
    QComboBox    *m_legacyTypeCombo = nullptr;
    QLineEdit    *m_inventoryEdit = nullptr;
    QLineEdit    *m_nomenclatureEdit = nullptr;
    QLineEdit    *m_modelEdit = nullptr;
    QComboBox    *m_manufacturerCombo = nullptr;
    QLineEdit    *m_serialEdit = nullptr;
    QLineEdit    *m_partNumberEdit = nullptr;
    QLineEdit    *m_networkNameEdit = nullptr;
    QLineEdit    *m_aliasEdit = nullptr;
    QComboBox    *m_purposeCombo = nullptr;
    QLineEdit    *m_barcodeEdit = nullptr;
    QLineEdit    *m_sealEdit = nullptr;
    QCheckBox    *m_sealDateCheck = nullptr;
    QDateEdit    *m_sealDateEdit = nullptr;
    QCheckBox    *m_notWorkingCheck = nullptr;

    QComboBox    *m_buildingCombo = nullptr;
    QComboBox    *m_floorCombo = nullptr;
    QComboBox    *m_roomCombo = nullptr;
    QComboBox    *m_containerCombo = nullptr;
    QComboBox    *m_parentEquipmentCombo = nullptr;
    QLineEdit    *m_socketEdit = nullptr;

    QComboBox    *m_responsibleCombo = nullptr;
    QComboBox    *m_matResponsibleCombo = nullptr;
    QLineEdit    *m_telephoneEdit = nullptr;

    QComboBox    *m_statusCombo = nullptr;
    QComboBox    *m_conditionCombo = nullptr;
    QComboBox    *m_osCombo = nullptr;
    QLineEdit    *m_antivirusEdit = nullptr;
    QDoubleSpinBox *m_priceSpin = nullptr;
    QDoubleSpinBox *m_bookValueSpin = nullptr;
    QComboBox    *m_ndsCombo = nullptr;
    QDateEdit    *m_arrivalDateEdit = nullptr;
    QLineEdit    *m_invoiceNumberEdit = nullptr;
    QDateEdit    *m_invoiceDateEdit = nullptr;
    QLineEdit    *m_requestRefEdit = nullptr;
    QComboBox    *m_supplierCombo = nullptr;
    QCheckBox    *m_warrantyCheck = nullptr;
    QDateEdit    *m_warrantyDateEdit = nullptr;
    QComboBox    *m_warrantyScopeCombo = nullptr;
    QCheckBox    *m_writtenOffCheck = nullptr;
    QCheckBox    *m_writeOffDateCheck = nullptr;
    QDateEdit    *m_writeOffDateEdit = nullptr;
    QCheckBox    *m_offBalanceCheck = nullptr;
    QDateEdit    *m_offBalanceDateEdit = nullptr;
    QCheckBox    *m_lastInventoryCheck = nullptr;
    QDateEdit    *m_lastInventoryDateEdit = nullptr;
    QSpinBox     *m_pageCounterSpin = nullptr;
    QSpinBox     *m_pagesPrintedSpin = nullptr;
    QPlainTextEdit *m_notesEdit = nullptr;

    QLineEdit    *m_systemModelEdit = nullptr;
    QLineEdit    *m_systemManufacturerEdit = nullptr;
    QLineEdit    *m_biosVersionEdit = nullptr;
    QCheckBox    *m_biosDateCheck = nullptr;
    QDateEdit    *m_biosDateEdit = nullptr;

    // Габариты и монтаж (нестандартное оборудование: DIN-рейка и т.п.)
    QSpinBox     *m_widthMmSpin = nullptr;
    QSpinBox     *m_heightMmSpin = nullptr;
    QSpinBox     *m_depthMmSpin = nullptr;
    QComboBox    *m_mountTypeCombo = nullptr;

    QGroupBox    *m_systemGroup = nullptr;
    QFormLayout  *m_objectForm = nullptr;
    QFormLayout  *m_locationForm = nullptr;
    QFormLayout  *m_accountingForm = nullptr;
};

#endif // EQUIPMENTINFOWIDGET_H

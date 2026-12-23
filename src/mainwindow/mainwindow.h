#ifndef MAINWINDOW_H
#define MAINWINDOW_H
#include <QMainWindow>
#include <QHash>
#include <QStandardItemModel>
#include <QSqlQueryModel>
#include <QModelIndex>
#include <QSet>
#include <QStackedWidget>
#include <QStringList>

// Forward declaration
class EquipmentTreeModel;
class EquipmentFilterProxyModel;
class QLabel;
class PCComponentsWidget;
class PrinterWidget;
class NetDeviceWidget;
class OtherDeviceWidget;
class PeripheralsWidget;
class NetworkInterfacesWidget;
class SoftwareInstallWidget;
class EquipmentUsersWidget;
class ServiceHistoryWidget;
class GuaranteeWidget;
class NotesWidget;
class PlaceInfoWidget;
class ContainerRackWidget;
class QSortFilterProxyModel;
class QGroupBox;class QComboBox;
class QLineEdit;
class QDoubleSpinBox;
class QSpinBox;
class QDateEdit;
class QCheckBox;
class QPlainTextEdit;
class QTableWidget;
class QPushButton;

QT_BEGIN_NAMESPACE
namespace Ui { class MainWindow; }
QT_END_NAMESPACE

class MainWindow : public QMainWindow
{
    Q_OBJECT

public:
    MainWindow(QWidget *parent = nullptr);
    ~MainWindow();

protected:
    /** Этап 18 (user п.6): последний узел дерева - в QSettings при выходе. */
    void closeEvent(QCloseEvent *event) override;

private slots:
    // Действия тулбара
    void onActionAddTriggered();
    void onActionDeleteTriggered();
    void onActionSaveTriggered();
    void onActionDictionariesTriggered();
    void onActionMaintenanceTriggered();

    // Дерево
    void onTreeViewClicked(const QModelIndex &index);
    void onSearchTextChanged(const QString &text);

    /** Этап 16: телефон ответственного подтягивается
     *  из справочника при выборе (ручной ввод не затирается). */
    void onResponsibleComboChanged(int index);

    // Сохранение раскрытия узлов и выбора дерева
    // при любой перезагрузке модели (reloadStarted/reloadFinished);
    // полный expandAll() остаётся только при старте и смене группировки.
    void captureTreeExpandState();
    void restoreTreeExpandState();

    // Редактор техники
    void onSaveEquipment();
    void onTypeChanged(int index);
    void onAddMaintenance();
    void onEditMaintenance();
    void onDeleteMaintenance();
    void onSelectContainer();

    void onActionContainersTriggered();
    void onTreeContextMenu(const QPoint &pos);

    // Этап 9Б (spec §17.1/§20): заявки по уровням узлов.
    void openNewEquipmentRepair(const QString &equipmentId);
    void openEquipmentRepair(const QString &repairId);   // правка заявки с вкладки Сервис
    void openNewPlaceRepair(const QString &locationId);
    /** Перезагрузка карточки/дерева/страницы Объект после изменения заявок. */
    void refreshAfterRepairChange();

    // Модули (этапы 2-6)
    void onActionSearchTriggered();
    void onActionMaintenanceRegisterTriggered();
    void onActionMovementsTriggered();
    void onActionNetworkTriggered();
    void onActionNetworkScanTriggered();
    void onActionRepairsTriggered();
    void onActionSoftwareTriggered();
    /** Этап 20 (пп. 2): универсальный склад ЗИП (порт программы ZIP). */
    void onActionZipStoreTriggered();
    void onActionInventoryTriggered(); // Этап 13: инвентаризация
    void onActionReportsTriggered();
    void onActionUsersTriggered();
    void onActionChangePasswordTriggered();
    void onActionAppSettingsTriggered(); // Этап 11А: настройки приложения
    void onActionDbMaintenanceTriggered(); // Этап 11Б: обслуживание базы
    void onActionAboutTriggered();

private:
    // Инициализация
    void createMenus();
    void setupConnections();
    void updateStatusBar();
    void setupExtendedInfoGroup();
    void setupEquipmentTabs();
    void setupLegacyInfoGroups();

    // Этап 3а: legacy-тег TipTehn
    void setLegacyTypeValue(const QString &tag);
    void maybeAutoFillLegacyTag();
    /** Обработка опциональной даты (чекбокс указана + QDateEdit). */
    void setOptionalDate(QCheckBox *check, QDateEdit *edit, const QDate &date);

    // Работа с техникой
    void loadEquipmentComboBoxes();
    void loadEquipmentData(const QString &equipmentId);
    void saveEquipmentData();
    void clearEquipmentForm();
    void loadMaintenanceData(const QString &equipmentId);

    /** Этап 22: карточка устройства На складе доступна только для
     *  просмотра. Все поля блокируются, кроме состояния: выбор другого
     *  состояния разблокирует карточку и при сохранении закрывает её
     *  складскую позицию. */
    void applyStorageLock(bool locked);
    void onStorageStatusChanged(int index);

    /** Каскадная смена ответственного (spec §7 п.2): UPDATE детям-периферии
     *  (PCL->parent_equipment_id) + заметка Смена ответственного с … на …
     *  + запись в журнал действий. Вызывается внутри транзакции сохранения.
     *  МОЛ (mat_responsible_id) в оригинале каскада не имеет. */
    bool cascadeResponsibleChange(const QString &equipmentId,
                                  const QString &oldResponsibleId,
                                  const QString &newResponsibleId,
                                  QString *errorOut);

    // Дополнительные вкладки карточки техники
    void loadEquipmentTabs(const QString &equipmentId);
    void clearEquipmentTabs();
    void loadMovementsData(const QString &equipmentId);
    void clearMovementsData();
    void openRepairsModule();

    // Справочники
    void onLocationEditorRequested();
    void onDictionaryEditorRequested();

    // Этап 4: массовые операции периферии (cmBmenu: MassRazdelPerf /
    // MassObedPerf) по всем ПК места, включая вложенные локации.
    void massSplitPeriphery(const QString &locationId, const QStringList &pcIds);
    void massMergePeriphery(const QString &locationId, const QStringList &pcIds);

    // Этап 5: операции на записи техники (spec §20/§22):
    // Копия техники (CopyToolStripMenuItem), Полное удаление
    // (REMOVE_TEHN), массовое удаление по месту (mnuDeltoBranch),
    // удаление пустого места (DeleteBranche).
    void cloneEquipmentUi(const QString &equipmentId);
    void deleteEquipmentFully(const QString &equipmentId);
    void massDeleteEquipment(const QString &locationId, const QStringList &ids);
    void deleteLocationBranch(const QString &locationId);

    // Этап 12Б: обновить одну карточку из ini-отчёта AIDA/Everest
    // (контекстное меню узла техники; право equipment_edit).
    void updateEquipmentFromAidaIni(const QString &equipmentId);

    // Этап 20В (пп. 3): отправка устройства на склад ЗИП
    // (контекстное меню узла техники; право warehouse). Позиция
    // zi_items + статус карточки storage (см. zipstore/dispatchdialog).
    void dispatchEquipmentToStoreUi(const QString &equipmentId);
    /** Выделить узел техники в дереве после перезагрузки модели. */
    bool selectTreeEquipmentById(const QString &equipmentId);
    /** Этап 18 (user п.6): восстановление последнего узла дерева из
     *  QSettings (СВТ, отдел, кабинет, этаж, здание - любой тип узла). */
    bool selectTreeAnyNodeById(const QString &nodeId);
    void restoreLastTreeSelection();

    // Этап 6: печать (аналог MOD_OPENOFFICE, spec §25) - открытие
    // диалога PrintPreviewDialog над HTML-документами DocumentGenerator.
    // Право доступа - reports. Данные при ошибке генерации показываются
    // сообщением; пустой HTML не открывается.
    void printEquipmentPassport(const QString &equipmentId);
    void printEquipmentSoftware(const QString &equipmentId);
    void printLocationBlanc(const QString &locationId);
    void printLocationPassports(const QString &locationId);
    void printLocationSoftwareList(const QString &locationId);
    /** Общий запуск диалога печати; при ошибке генерации - сообщение. */
    void openPrintPreview(const QString &title, const QString &html,
                          const QString &generateError = QString());

    // Валидация
    QString getCurrentEquipmentId();
    void showError(const QString &message);
    // Этап 14В (заметки 4/5/10): видимость блоков и вкладок карточки
    // по категории выбранного типа техники.
    void updateCardVisibility();
    bool validateEquipmentInputs();

    /** Этап 19 (пп. 1): проверка уникальности серийных/инвентарных номеров
     *  при сохранении (app_config.serial_unique / inventory_unique, аналог
     *  настройки BKO). false - есть конфликты, сохранение отменено. */
    bool checkUniqueNumbersOnSave();

    /** Этап 16: Операционная система и Антивирус -
     *  только у АРМ/сервер/ноутбук (категория pc или server). */
    void updateOsAntivirusVisibility(bool show);

    /** Проверка права доступа; при отказе показывает сообщение. */
    bool requirePermission(const QString &key);

    /** Обновление всего блока Статистика: всего / в здании /
     *  в кабинете / не на балансе / списано (спека §24).
     *  Пустой id - по всей БД; для узла-места - по локации со вложенными. */
    void updateStatsCounters(const QString &locationId);

    /** Счётчики страниц видны только у печатающих устройств
     *  (принтер/МФУ/копир/факс). */
    void updatePageCountersVisibility(bool printing);

    /** Поля главной формы, дублирующие класс-карточку PrinterWidget
     *  (вкладка Состав ТС): Сетевое имя, Счётчик страниц,
     *  Напечатано страниц, Примечания. У PrinterWidget-карточек
     *  глобальное сохранение берёт значения из класс-карточки - поля
     *  главной формы скрываются; у прочих типов (включая факс -
     *  счётчики без класс-карточки) работают и остаются. */
    void updatePrinterOnlyFieldsVisibility(bool usePrinterWidget);

    /** Активна ли класс-карточка принтера (PrinterWidget на Составе
     *  ТС) для текущей техники. */
    bool currentCardIsPrinter() const;

    /** Снимок полей карточки для отслеживания несохранённых изменений.
     *  Включает все поля, которые записывает глобальная кнопка Сохранить,
     *  и поля активной класс-карточки (принтер/сеть/прочее). */
    QStringList cardStateSnapshot() const;
    /** Запомнить текущее состояние формы как сохранённое. */
    void captureCardBaseline();
    /** Есть ли в карточке изменения относительно сохранённого состояния. */
    bool hasUnsavedChanges() const;
    /** Спросить о несохранённых изменениях перед переходом к другому
     *  объекту учёта. true - переход разрешён (изменений нет, сохранены
     *  или пользователь выбрал Не сохранять); false - Отмена или
     *  сохранение не удалось. */
    bool confirmLeaveCurrentCard();
    /** Открыта ли страница свойств объекта структуры (PlaceInfoWidget). */
    bool isPlacePageActive() const;
    bool isContainerPageActive() const;
    /** Открыта ли карточка техники (страница карточки, не placeholder) -
     *  независимо от того, какая вкладка (Информация/Состав ТС/...) активна. */
    bool isEquipmentCardActive() const;
    /** Скрыть лишние вкладки карточки для контейнеров/стоек. */
    void setContainerMode(bool enabled);
    /** Найти узел дерева по id (в прокси-модели, с догрузкой ветки). */
    QModelIndex findTreeIndexById(const QString &nodeId);
    /** Выделить узел дерева по id, не вызывая обработчик клика. */
    void selectTreeNodeById(const QString &nodeId);

private:
    Ui::MainWindow *ui;
    EquipmentTreeModel *m_treeModel;
    EquipmentFilterProxyModel *m_treeProxy;
    QString m_currentEquipmentId;
    bool m_isLoading;
    bool m_storageLocked = false;
    QHash<QWidget *, bool> m_storageLockStates;
    PCComponentsWidget *m_pcComponentsWidget;
    PrinterWidget *m_printerWidget;
    // Этап 3б: вкладки Состав ТС для сети (NET) и прочего оборудования
    NetDeviceWidget *m_netDeviceWidget = nullptr;
    OtherDeviceWidget *m_otherDeviceWidget = nullptr;
    QWidget *m_currentComponentsWidget;
    QStackedWidget *componentsStack;

    // Группа Учёт и эксплуатация
    QGroupBox      *m_usageGroup = nullptr;
    QComboBox      *m_categoryCombo = nullptr;
    QLineEdit      *m_purposeEdit = nullptr;
    QComboBox      *m_conditionCombo = nullptr;
    QDoubleSpinBox *m_priceSpin = nullptr;
    QDoubleSpinBox *m_bookValueSpin = nullptr;
    QComboBox      *m_osCombo = nullptr;
    QLineEdit      *m_antivirusEdit = nullptr;
    QCheckBox      *m_warrantyCheck = nullptr;
    QDateEdit      *m_warrantyDateEdit = nullptr;
    QLineEdit      *m_barcodeEdit = nullptr;
    QLineEdit      *m_partNumberEdit = nullptr;
    QSpinBox       *m_pageCounterSpin = nullptr;
    QLabel         *m_pageCounterLabel = nullptr;
    QSpinBox       *m_pagesPrintedSpin = nullptr;
    QLabel         *m_pagesPrintedLabel = nullptr;
    QPlainTextEdit *m_notesEdit = nullptr;
    QLabel         *m_notesLabel = nullptr;
    QCheckBox      *m_lastInventoryCheck = nullptr;
    QDateEdit      *m_lastInventoryDateEdit = nullptr;

    // Этап 3а: legacy-поля карточки (spec frmComputers §7/§12)
    // Общие сведения: PSEVDONIM + TipTehn (тег не на карточке -
    // выводится из имени типа техники, см. maybeAutoFillLegacyTag).
    QLineEdit      *m_aliasEdit = nullptr;
    QString         m_legacyTypeTag;
    // Ответственные лица: TELEPHONE.
    QLineEdit      *m_telephoneEdit = nullptr;
    // Продажа и списание (SFAktNo/dataSF/Zaiavk/BNDS..Dvadcat/data_sp/date_nb).
    QGroupBox      *m_salesGroup = nullptr;
    QCheckBox      *m_invoiceDateCheck = nullptr;
    QDateEdit      *m_invoiceDateEdit = nullptr;
    QLineEdit      *m_requestRefEdit = nullptr;
    QComboBox      *m_ndsCombo = nullptr;
    QCheckBox      *m_writeOffDateCheck = nullptr;
    QDateEdit      *m_writeOffDateEdit = nullptr;
    QCheckBox      *m_offBalanceDateCheck = nullptr;
    QDateEdit      *m_offBalanceDateEdit = nullptr;
    // Состояние и гарантия (Balans/notwork/Garantia_Sist/bios).
    QGroupBox      *m_stateGroup = nullptr;
    QCheckBox      *m_offBalanceCheck = nullptr;
    QCheckBox      *m_notWorkingCheck = nullptr;
    QComboBox      *m_warrantyScopeCombo = nullptr;
    QLineEdit      *m_biosVersionEdit = nullptr;
    QCheckBox      *m_biosDateCheck = nullptr;
    QDateEdit      *m_biosDateEdit = nullptr;
    // Этап 14В: видимость по категории техники (BIOS/СБ - только компьютеры).
    QLabel         *m_biosVersionLabel = nullptr;
    QLabel         *m_biosDateLabel = nullptr;
    QWidget        *m_biosDateRow = nullptr;
    // Этап 16: подписи строк ОС/антивируса для скрытия
    // у не-компьютерной техники.
    QLabel         *m_osLabel = nullptr;
    QLabel         *m_antivirusLabel = nullptr;
    // Системный блок (PATH/SYS_PR/CPUSocket1/фото).
    QGroupBox      *m_systemGroup = nullptr;
    QLineEdit      *m_socketEdit = nullptr;
    QLineEdit      *m_systemModelEdit = nullptr;
    QLineEdit      *m_systemManufacturerEdit = nullptr;
    QLineEdit      *m_photoPathEdit = nullptr;
    QPushButton    *m_photoBrowseButton = nullptr;

    // Габариты и монтаж (нестандартное оборудование: DIN-рейка, полки и т.п.).
    QGroupBox      *m_dimensionsGroup = nullptr;
    QSpinBox       *m_widthMmSpin = nullptr;
    QSpinBox       *m_heightMmSpin = nullptr;
    QSpinBox       *m_depthMmSpin = nullptr;
    QComboBox      *m_mountTypeCombo = nullptr;

    // Дополнительные вкладки
    PeripheralsWidget      *m_peripheralsWidget = nullptr;
    NetworkInterfacesWidget *m_networkWidget = nullptr;
    SoftwareInstallWidget  *m_softwareWidget = nullptr;
    EquipmentUsersWidget   *m_usersWidget = nullptr;
    ServiceHistoryWidget   *m_serviceWidget = nullptr;
    GuaranteeWidget        *m_guaranteeWidget = nullptr;
    NotesWidget            *m_notesWidget = nullptr;
    QTableWidget           *m_movementsTable = nullptr;

    // Этап 2: страница Объект правой панели (аналог sSTAB5).
    // Страница 0 QStackedWidget rightPagesStack - карточка (tabWidget),
    // страница 1 - PlaceInfoWidget.
    PlaceInfoWidget *m_placeInfoWidget = nullptr;
    QString          m_currentLocationId;   // место, открытое на странице Объект

    // Страница 2 rightPagesStack - визуальная схема юнитов контейнера/стойки.
    ContainerRackWidget *m_containerRackWidget = nullptr;
    QString              m_currentContainerId; // контейнер на странице стойки
    bool                 m_containerMode = false;

    // Состояние дерева между перезагрузками модели
    // (id раскрытых узлов по IdRole + текущий выбранный узел).
    QSet<QString> m_treeExpandedIds;
    QString       m_treeCurrentId;

    // Этап 16: признак восстанавливаем сохранённую
    // карточку - авто-выбор категории по типу отключён; телефон
    // предыдущего авто-выбора ответственного (защита ручного ввода).
    bool    m_cardRestoreActive = false;
    QString m_lastAutoPhone;

    // Контроль несохранённых изменений карточки: снимок полей после
    // загрузки/очистки/сохранения и последний принятый узел дерева
    // (для возврата выделения при отмене перехода).
    QStringList m_cardBaseline;
    bool        m_cardBaselineValid = false;
    QString     m_lastAcceptedTreeNodeId;
};

#endif // MAINWINDOW_H

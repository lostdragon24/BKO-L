#include "mainwindow.h"
#include "ui_mainwindow.h"
#include "database/databasemanager.h"
#include "database/db_utils.h"
#include "modules/equipmentops/dictmodels.h"
#include "models/equipmenttreemodel.h"
#include "models/equipmentfilterproxymodel.h"
#include "models/treeexpandstate.h"
#include "dialogs/locationeditor.h"
#include "dialogs/dictionaryeditor.h"
#include <QApplication>
#include <QMessageBox>
#include <QMenu>
#include <QMenuBar>
#include <QActionGroup>
#include <QFileDialog>
#include <QCursor>
#include <QSqlQuery>
#include <QSqlError>
#include <QDebug>
#include <QSet>
#include <QSettings>
#include <QCloseEvent>
#include <QSortFilterProxyModel>
#include <QInputDialog>
#include <QProgressDialog>
#include <QDir>
#include <QFileInfo>
#include <QAbstractItemView>
#include <QAbstractSpinBox>
#include <QItemSelectionModel>
#include <QCheckBox>
#include <QComboBox>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRadioButton>
#include <QTextEdit>
#include <QStandardItemModel>
#include "widgets/pccomponentswidget.h"
#include "widgets/printerwidget.h"
#include "widgets/netdevicewidget.h"
#include "widgets/otherdevicewidget.h"
#include "widgets/peripheralswidget.h"
#include "widgets/networkinterfaceswidget.h"
#include "widgets/softwareinstallwidget.h"
#include "widgets/equipmentuserswidget.h"
#include "widgets/servicehistorywidget.h"
#include "widgets/guaranteewidget.h"
#include "widgets/noteswidget.h"
#include "widgets/placeinfowidget.h"
#include "widgets/containerrackwidget.h"
#include "dialogs/containerselectordialog.h"
#include "modules/maintenance/maintenancedialog.h"
#include "modules/maintenance/maintenanceeditdialog.h"
#include "modules/maintenance/pprplandialog.h"  // Этап 14А: ТО (ППР) из карточки
#include "modules/import/bkoimportdialog.h"
#include "modules/periphery/peripheryops.h"   // Этап 4: массовые операции
#include "modules/equipmentops/equipmentops.h" // Этап 5: Копия/REMOVE_TEHN/места
#include "modules/equipmentops/uniquechecks.h" // Этап 19: уникальность номеров
#include "modules/movements/movements.h"
#include "modules/network/NetworkJournalDialog.h"
#include "modules/netscan/networkscandialog.h"
#include "modules/repairs/repairs.h"
#include "modules/repairs/repaireditdialog.h"
#include "modules/software/SoftwareDialog.h"
#include "modules/zipstore/zipstoredialog.h" // Этап 20: универсальный склад ЗИП
#include "modules/zipstore/zipstore.h"       // Этап 20В: defaults карточки
#include "modules/zipstore/dispatchdialog.h" // Этап 20В: отправка на склад
#include "modules/inventory/inventorydialog.h"  // Этап 13: инвентаризация
#include "modules/reports/reportsdialog.h"
#include "modules/security/security.h"
#include "modules/security/passwordchangedialog.h"
#include "modules/security/appsettingsdialog.h" // Этап 11А: настройки приложения
#include "modules/security/dbmaintenancedialog.h" // Этап 11Б: обслуживание базы
#include "modules/aidaini/aidainiimportdialog.h"  // Этап 12Б: импорт из AIDA/Everest
#include "modules/search/searchdialog.h"
#include "modules/printing/documenttemplates.h" // Этап 6: генерация HTML
#include "modules/printing/printpreview.h"     // Этап 6: диалог печати

#include <QGroupBox>
#include <QComboBox>
#include <QDialog>
#include "database/dbquery.h"
#include "database/sqldialect.h"
#include <QDialogButtonBox>
#include <QLineEdit>
#include <QDoubleSpinBox>
#include <QSpinBox>
#include <QDateEdit>
#include <QCheckBox>
#include <QPlainTextEdit>
#include <QLabel>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QGridLayout>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QHeaderView>
#include <QTimer>

#include <functional>


MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent)
    , ui(new Ui::MainWindow)
    , m_treeModel(nullptr)
    , m_isLoading(false)
    , m_pcComponentsWidget(nullptr)
    , m_printerWidget(nullptr)
    , m_currentComponentsWidget(nullptr)
{
    ui->setupUi(this);

    // Устанавливаем соотношение 30% : 70%
    ui->mainSplitter->setStretchFactor(0, 4); // левая панель - 3 части
    ui->mainSplitter->setStretchFactor(1, 6); // правая панель - 7 частей

    // Устанавливаем разумные границы
    ui->leftPanel->setMinimumWidth(200);
    ui->leftPanel->setMaximumWidth(600);



    // Запрещаем схлопывание панелей
    ui->mainSplitter->setChildrenCollapsible(false);

    // Настройка размера componentsStack
    ui->componentsStack->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);

       // Добавляем отступы в заголовки
    QString wideSpace = "          "; // Три EM SPACE
    ui->basicInfoGroup->setTitle("📦 Общие сведения" + wideSpace);
    ui->locationGroup->setTitle("📍 Размещение" + wideSpace);
    ui->responsibleGroup->setTitle("👤 Ответственные лица" + wideSpace);
    ui->idsGroup->setTitle("🔢 Идентификационные номера" + wideSpace);
    ui->procurementGroup->setTitle("💰 Приобретение" + wideSpace);
    ui->accountingGroup->setTitle("📊 Учёт" + wideSpace);
  //  ui->maintenanceGroup->setTitle("🔧 Техническое обслуживание" + wideSpace);

    // Программно создаём группу Учёт и эксплуатация в области информации
    setupExtendedInfoGroup();

    // Этап 3а: расширение карточки legacy-полями оригинала (spec §7/§12):
    // псевдоним/тип BKO, телефон, Продажа и списание, Состояние, СБ.
    setupLegacyInfoGroups();

    // Этап 14В: пункты комбо Состояние заданы в .ui БЕЗ itemData.
    // Назначаем данные всем четырём существующим пунктам (working/
    // repair/storage/broken). Раньше broken добавлялся отдельным
    // пятым пунктом-дублем, а выбор дубля Неисправно без данных
    // молча сохранял status=working - Состояние не сохраняется.
    if (ui->statusCombo->findData("working") < 0
        && ui->statusCombo->findData("broken") < 0) {
        ui->statusCombo->setItemData(0, "working");
        ui->statusCombo->setItemData(1, "repair");
        ui->statusCombo->setItemData(2, "storage");
        if (ui->statusCombo->count() >= 4)
            ui->statusCombo->setItemData(3, "broken");
        else
            ui->statusCombo->addItem("❌ Неисправно", "broken");
    }

    // Этап 22: На складе - не ручной статус, а следствие складской
    // операции. Пункт остаётся видимым (для карточек на складе), но
    // выбрать его вручную нельзя: отправить устройство на склад нужно
    // действием Отправить на склад….
    {
        const int storageIndex = ui->statusCombo->findData("storage");
        if (storageIndex >= 0) {
            if (auto *model =
                    qobject_cast<QStandardItemModel *>(ui->statusCombo->model())) {
                if (QStandardItem *item = model->item(storageIndex))
                    item->setEnabled(false);
            }
            ui->statusCombo->setItemData(
                storageIndex,
                QStringLiteral("Устройство на складе: поля карточки "
                               "заблокированы до возврата в учёт"),
                Qt::ToolTipRole);
        }
    }

    // Создаем модель дерева
    m_treeModel = new EquipmentTreeModel(this);

    // Прокси для поиска/фильтрации с сохранением иерархии
    m_treeProxy = new EquipmentFilterProxyModel(this);
    m_treeProxy->setSourceModel(m_treeModel);
    ui->treeView->setModel(m_treeProxy);

    // Drag-n-Drop: перемещение техники
    ui->treeView->setDragEnabled(true);
    ui->treeView->setAcceptDrops(true);
    ui->treeView->setDropIndicatorShown(true);
    ui->treeView->setDragDropMode(QAbstractItemView::InternalMove);
    ui->treeView->setDefaultDropAction(Qt::MoveAction);

    // любое обновление модели дерева сохраняет раскрытие
    // узлов и выбор пользователя. Ветви загружаются лениво, поэтому при
    // восстановлении догружаются только те, которые были раскрыты.
    connect(m_treeModel, &EquipmentTreeModel::reloadStarted,
            this, &MainWindow::captureTreeExpandState);
    connect(m_treeModel, &EquipmentTreeModel::reloadFinished,
            this, &MainWindow::restoreTreeExpandState);

    // Ленивая загрузка: раскрытие узла пользователем догружает его детей.
    // (QTreeView сам fetchMore() при раскрытии не вызывает.)
    connect(ui->treeView, &QTreeView::expanded, this,
            [this](const QModelIndex &proxyIndex) {
        if (!m_treeModel || !m_treeProxy || !proxyIndex.isValid())
            return;
        const QModelIndex src = m_treeProxy->mapToSource(proxyIndex);
        if (src.isValid() && m_treeModel->canFetchMore(src))
            m_treeModel->fetchMore(src);
    });

    // Загружаем данные
    m_treeModel->loadFromDatabase();

    createMenus();
    setupConnections();
    loadEquipmentComboBoxes();
    updateStatusBar();

    // Этап 18 (user п.6): после первого наполнения дерева курсор встаёт на
    // узел, выбранный перед прошлым выходом (СВТ/отдел/кабинет/этаж/
    // здание); узлов больше нет - просто остаётся верх дерева.
    // Дерево не разворачивается целиком: грузится и раскрывается только
    // ветка к восстановленному узлу (на базах 2000+ единиц это важно).
    restoreLastTreeSelection();

    // Начальное состояние - показываем placeholder, скрываем редактор
    ui->infoPlaceholder->setVisible(true);
    ui->scrollArea->setVisible(false);
    ui->infoPlaceholder->setText("Выберите элемент в дереве");

    // Дополнительные вкладки карточки техники
    setupEquipmentTabs();

    // Этап 2: страница Объект правой панели (аналог sSTAB5, spec §11/§13).
    // Страница 0 rightPagesStack - существующий tabWidget (карточка),
    // страница 1 - PlaceInfoWidget (свойства места, счётчики, заявки, заметки).
    m_placeInfoWidget = new PlaceInfoWidget(this);
    ui->rightPagesStack->addWidget(m_placeInfoWidget); // становится страницей 1
    connect(m_placeInfoWidget, &PlaceInfoWidget::openRepairsRequested,
            this, &MainWindow::openRepairsModule);
    connect(m_placeInfoWidget, &PlaceInfoWidget::printBlancRequested,
            this, &MainWindow::printLocationBlanc); // Этап 6: бланк объекта
    connect(m_placeInfoWidget, &PlaceInfoWidget::locationSaved, this,
            [this](const QString &) {
        // Имя/адрес объекта могли измениться - перезагружаем дерево.
        m_treeModel->loadFromDatabase();
    });

    // Страница 2 rightPagesStack - визуальная схема юнитов контейнера/стойки.
    m_containerRackWidget = new ContainerRackWidget(this);
    ui->rightPagesStack->addWidget(m_containerRackWidget); // страница 2
    connect(m_containerRackWidget, &ContainerRackWidget::openEquipmentRequested,
            this, [this](const QString &equipmentId) {
        if (equipmentId.isEmpty())
            return;
        if (!confirmLeaveCurrentCard())
            return;
        m_currentLocationId.clear();
        setContainerMode(false);
        if (ui->rightPagesStack)
            ui->rightPagesStack->setCurrentIndex(0);
        selectTreeNodeById(equipmentId);
        m_lastAcceptedTreeNodeId = equipmentId;
        loadEquipmentData(equipmentId);
        ui->infoPlaceholder->setVisible(false);
        ui->scrollArea->setVisible(true);
        ui->tabWidget->setCurrentWidget(ui->infoTab);
    });
    connect(m_containerRackWidget, &ContainerRackWidget::editContainerRequested,
            this, [this](const QString &containerId) {
        if (containerId.isEmpty())
            return;
        DictionaryEditor editor(this);
        QTimer::singleShot(0, &editor, [&editor, containerId]() {
            editor.editContainerById(containerId);
        });
        editor.exec();
        loadEquipmentComboBoxes();
        m_treeModel->loadFromDatabase();
        if (isContainerPageActive() && m_containerRackWidget
            && m_currentContainerId == containerId) {
            m_containerRackWidget->refresh();
        }
    });
    connect(m_treeModel, &EquipmentTreeModel::reloadFinished, this, [this]() {
        if (isContainerPageActive() && m_containerRackWidget
            && !m_currentContainerId.isEmpty())
            m_containerRackWidget->refresh();
    });

    // Обратная связь: курсор дерева при запуске встаёт на последний
    // выбранный узел, но обработчик загрузки висит на clicked/activated
    // (события мыши) - программное setCurrentIndex его не запускает,
    // и карточка оставалась пустой до ручного клика. Прогоняем
    // клик-обработчик по восстановленному узлу: техника -> загрузка
    // карточки, узел-место -> страница Объект (PlaceInfoWidget).
    const QModelIndex restoredNode = ui->treeView->currentIndex();
    if (restoredNode.isValid())
        onTreeViewClicked(restoredNode);
    captureCardBaseline();

    qDebug() << "MainWindow initialized";
}

MainWindow::~MainWindow()
{
    delete ui;
}

// ---------------------------------------------------------------------
// Программное расширение карточки техники
// ---------------------------------------------------------------------
void MainWindow::setupExtendedInfoGroup()
{
    m_usageGroup = new QGroupBox("📈 Учёт и эксплуатация        ", ui->scrollAreaWidgetContents);
    auto *grid = new QGridLayout(m_usageGroup);

    const auto makeLabel = [this](const QString &text) {
        return new QLabel(text, m_usageGroup);
    };

    // Строка 0: Категория | Применение
    grid->addWidget(makeLabel("Категория:"), 0, 0);
    m_categoryCombo = new QComboBox(m_usageGroup);
    m_categoryCombo->addItem("💻 ПК / АРМ", "pc");
    m_categoryCombo->addItem("🖥️ Сервер", "server");
    m_categoryCombo->addItem("🖨️ Принтер / МФУ", "printer");
    m_categoryCombo->addItem("🌐 Сетевое оборудование", "network");
    m_categoryCombo->addItem("🔋 ИБП", "ups");
    m_categoryCombo->addItem("🖥 Монитор", "monitor");
    m_categoryCombo->addItem("📷 Сканер", "scaner");
    m_categoryCombo->addItem("🔌 Периферия", "peripheral");
    m_categoryCombo->addItem("📦 Прочее", "other");
    grid->addWidget(m_categoryCombo, 0, 1);

    grid->addWidget(makeLabel("Применение:"), 0, 2);
    m_purposeEdit = new QLineEdit(m_usageGroup);
    m_purposeEdit->setPlaceholderText("назначение, место эксплуатации...");
    grid->addWidget(m_purposeEdit, 0, 3);

    // Строка 1: Состояние | ОС
    grid->addWidget(makeLabel("Состояние:"), 1, 0);
    m_conditionCombo = new QComboBox(m_usageGroup);
    m_conditionCombo->setEditable(true);
    m_conditionCombo->addItem("✅ Рабочее", "working");
    m_conditionCombo->addItem("🔧 Требует ремонта", "repair");
    m_conditionCombo->addItem("📦 На хранении", "storage");
    m_conditionCombo->addItem("❌ Неисправно", "broken");
    grid->addWidget(m_conditionCombo, 1, 1);

    {
        // Этап 16: подпись нужна для скрытия строки ОС
        // у не-компьютерной техники.
        m_osLabel = makeLabel("Операционная система:");
        grid->addWidget(m_osLabel, 1, 2);
    }
    m_osCombo = new QComboBox(m_usageGroup);
    m_osCombo->setEditable(true);
    grid->addWidget(m_osCombo, 1, 3);

    // Строка 2: Цена | Балансовая стоимость
    grid->addWidget(makeLabel("Цена, руб.:"), 2, 0);
    m_priceSpin = new QDoubleSpinBox(m_usageGroup);
    m_priceSpin->setRange(0.0, 1e9);
    m_priceSpin->setDecimals(2);
    grid->addWidget(m_priceSpin, 2, 1);

    grid->addWidget(makeLabel("Балансовая стоимость, руб.:"), 2, 2);
    m_bookValueSpin = new QDoubleSpinBox(m_usageGroup);
    m_bookValueSpin->setRange(0.0, 1e9);
    m_bookValueSpin->setDecimals(2);
    grid->addWidget(m_bookValueSpin, 2, 3);

    // Строка 3: Антивирус | Гарантия до
    // Этап 16: подпись тоже скрывается вместе с полем.
    m_antivirusLabel = makeLabel("Антивирус:");
    grid->addWidget(m_antivirusLabel, 3, 0);
    m_antivirusEdit = new QLineEdit(m_usageGroup);
    grid->addWidget(m_antivirusEdit, 3, 1);

    grid->addWidget(makeLabel("Гарантия до:"), 3, 2);
    {
        auto *row = new QWidget(m_usageGroup);
        auto *h = new QHBoxLayout(row);
        h->setContentsMargins(0, 0, 0, 0);
        m_warrantyCheck = new QCheckBox("указана", row);
        m_warrantyDateEdit = new QDateEdit(row);
        m_warrantyDateEdit->setCalendarPopup(true);
        m_warrantyDateEdit->setDate(QDate::currentDate());
        m_warrantyDateEdit->setEnabled(false);
        connect(m_warrantyCheck, &QCheckBox::toggled,
                m_warrantyDateEdit, &QDateEdit::setEnabled);
        h->addWidget(m_warrantyCheck);
        h->addWidget(m_warrantyDateEdit, 1);
        grid->addWidget(row, 3, 3);
    }

    // Строка 4: Штрихкод | Артикул/партия
    grid->addWidget(makeLabel("Штрихкод/QR:"), 4, 0);
    m_barcodeEdit = new QLineEdit(m_usageGroup);
    grid->addWidget(m_barcodeEdit, 4, 1);

    grid->addWidget(makeLabel("Артикул/партия:"), 4, 2);
    m_partNumberEdit = new QLineEdit(m_usageGroup);
    grid->addWidget(m_partNumberEdit, 4, 3);

    // Строка 5: Счётчик страниц | Напечатано страниц
    // (видны только у печатающих устройств - принтер/МФУ/копир/факс)
    m_pageCounterLabel = makeLabel("Счётчик страниц:");
    m_pageCounterLabel->setObjectName(QStringLiteral("pageCounterLabel"));
    grid->addWidget(m_pageCounterLabel, 5, 0);
    m_pageCounterSpin = new QSpinBox(m_usageGroup);
    m_pageCounterSpin->setRange(0, 1000000000);
    m_pageCounterSpin->setObjectName(QStringLiteral("pageCounterSpin"));
    grid->addWidget(m_pageCounterSpin, 5, 1);

    m_pagesPrintedLabel = makeLabel("Напечатано страниц:");
    m_pagesPrintedLabel->setObjectName(QStringLiteral("pagesPrintedLabel"));
    grid->addWidget(m_pagesPrintedLabel, 5, 2);
    m_pagesPrintedSpin = new QSpinBox(m_usageGroup);
    m_pagesPrintedSpin->setRange(0, 1000000000);
    m_pagesPrintedSpin->setObjectName(QStringLiteral("pagesPrintedSpin"));
    grid->addWidget(m_pagesPrintedSpin, 5, 3);
    updatePageCountersVisibility(false);

    // Строка 6: Дата последней инвентаризации
    grid->addWidget(makeLabel("Дата последней инвентаризации:"), 6, 0);
    {
        auto *row = new QWidget(m_usageGroup);
        auto *h = new QHBoxLayout(row);
        h->setContentsMargins(0, 0, 0, 0);
        m_lastInventoryCheck = new QCheckBox("указана", row);
        m_lastInventoryDateEdit = new QDateEdit(row);
        m_lastInventoryDateEdit->setCalendarPopup(true);
        m_lastInventoryDateEdit->setDate(QDate::currentDate());
        m_lastInventoryDateEdit->setEnabled(false);
        connect(m_lastInventoryCheck, &QCheckBox::toggled,
                m_lastInventoryDateEdit, &QDateEdit::setEnabled);
        h->addWidget(m_lastInventoryCheck);
        h->addWidget(m_lastInventoryDateEdit, 1);
        grid->addWidget(row, 6, 3);
    }

    // Строка 7: Примечания
    m_notesLabel = makeLabel("Примечания:");
    m_notesLabel->setObjectName(QStringLiteral("usageNotesLabel"));
    grid->addWidget(m_notesLabel, 7, 0);
    m_notesEdit = new QPlainTextEdit(m_usageGroup);
    m_notesEdit->setObjectName(QStringLiteral("usageNotesEdit"));
    m_notesEdit->setMaximumHeight(70);
    grid->addWidget(m_notesEdit, 7, 1, 1, 3);
    updatePrinterOnlyFieldsVisibility(false);

    // Вставляем группу сразу после accountingGroup в verticalLayout_5
    int pos = ui->verticalLayout_5->indexOf(ui->accountingGroup);
    if (pos < 0)
        ui->verticalLayout_5->addWidget(m_usageGroup);
    else
        ui->verticalLayout_5->insertWidget(pos + 1, m_usageGroup);
}

// ---------------------------------------------------------------------
// Этап 3а: legacy-поля карточки, отсутствовавшие в промышленном UI
// (перенос frmComputers spec §7 tblПоля sSTAB1 + §12 Продажа/списание).
// Отражённые поля (price/book_value/invoice_number/arrival_date - в
// Учёт и эксплуатация/Приобретение) НИЧЕГО не дублируют.
// ---------------------------------------------------------------------
namespace {

/** Легальные значения legacy-тега TipTehn: seed equipment_types (19 шт.). */
QStringList legacyTypeTags()
{
    static const QStringList tags = {
        "PC", "Printer", "MFU", "KOpir", "MONITOR", "NET", "OT", "PHOTO",
        "FAX", "PHONE", "ZIP", "SCANER", "USB", "SOUND", "IBP", "FS",
        "KEYB", "MOUSE", "CNT"
    };
    return tags;
}

/** Строка чекбокс указана + дата - NULL-семантика опциональной даты. */
QWidget *createOptionalDateRow(QCheckBox **checkOut, QDateEdit **editOut,
                               QWidget *parent)
{
    auto *check = new QCheckBox(QStringLiteral("указана"), parent);
    auto *edit = new QDateEdit(parent);
    edit->setCalendarPopup(true);
    edit->setDisplayFormat(QStringLiteral("dd.MM.yyyy"));
    edit->setDate(QDate::currentDate());
    edit->setEnabled(false);
    QObject::connect(check, &QCheckBox::toggled, edit, &QWidget::setEnabled);
    *checkOut = check;
    *editOut = edit;

    auto *row = new QWidget(parent);
    auto *h = new QHBoxLayout(row);
    h->setContentsMargins(0, 0, 0, 0);
    h->addWidget(check);
    h->addWidget(edit, 1);
    return row;
}

} // namespace

void MainWindow::setupLegacyInfoGroups()
{
    // --- Общие сведения: псевдоним (PSEVDONIM) ------------------------
    // Сетевое имя уже есть в этой группе; alias - вторая половина имени
    // узла дерева (режимы меню Вид->Имя узла техники, spec §4 п.3).
    // Legacy-тег TipTehn выводится из имени типа техники автоматически
    // (maybeAutoFillLegacyTag) и на карточке не показывается: тип и
    // категория техники уже описывают её принадлежность.
    {
        auto *aliasLabel = new QLabel(QStringLiteral("Псевдоним:"),
                                      ui->basicInfoGroup);
        m_aliasEdit = new QLineEdit(ui->basicInfoGroup);
        m_aliasEdit->setPlaceholderText(
            QStringLiteral("имя в дереве; если пусто - 'NoName'"));

        auto *grid = qobject_cast<QGridLayout *>(ui->basicInfoGroup->layout());
        if (grid) {
            const int row = grid->rowCount();
            grid->addWidget(aliasLabel, row, 0);
            grid->addWidget(m_aliasEdit, row, 1, 1, 3);
        }
    }

    // --- Ответственные лица: телефон (TELEPHONE) ----------------------
    {
        m_telephoneEdit = new QLineEdit(ui->responsibleGroup);
        m_telephoneEdit->setPlaceholderText(
            QStringLiteral("служебный, мобильный..."));
        ui->formLayout_3->addRow(QStringLiteral("Телефон:"), m_telephoneEdit);
    }

    // --- Продажа и списание (spec §12) --------------------------------
    // Накладная (invoice_number/SFAktNo) - в Приобретении, цена/балансовая
    // - в Учёт и эксплуатации: дубли не заводим.
    m_salesGroup = new QGroupBox(QStringLiteral("🧾 Продажа и списание      "),
                                 ui->scrollAreaWidgetContents);
    auto *salesGrid = new QGridLayout(m_salesGroup);
    const auto salesLabel = [this](const QString &text) {
        return new QLabel(text, m_salesGroup);
    };

    salesGrid->addWidget(salesLabel(QStringLiteral("Дата счёта:")), 0, 0);
    salesGrid->addWidget(createOptionalDateRow(&m_invoiceDateCheck,
                                               &m_invoiceDateEdit, m_salesGroup), 0, 1);

    salesGrid->addWidget(salesLabel(QStringLiteral("Заявка №:")), 0, 2);
    m_requestRefEdit = new QLineEdit(m_salesGroup);
    m_requestRefEdit->setPlaceholderText(
        QStringLiteral("№ заявки / счёта-основания..."));
    salesGrid->addWidget(m_requestRefEdit, 0, 3);

    salesGrid->addWidget(salesLabel(QStringLiteral("Ставка НДС, %:")), 1, 0);
    m_ndsCombo = new QComboBox(m_salesGroup);
    m_ndsCombo->setEditable(true);
    m_ndsCombo->setInsertPolicy(QComboBox::NoInsert);
    m_ndsCombo->setToolTip(
        QStringLiteral("Аналог legacy-галочек без НДС / 10% / 18% / 20%:\n"
                       "одно поле nds_rate вместо четырёх флагов BNDS/Desiat/Vosemn/Dvadcat."));
    for (int rate : { 0, 10, 18, 20 })
        m_ndsCombo->addItem(QString::number(rate), rate);
    salesGrid->addWidget(m_ndsCombo, 1, 1);

    salesGrid->addWidget(salesLabel(QStringLiteral("Дата списания:")), 1, 2);
    salesGrid->addWidget(createOptionalDateRow(&m_writeOffDateCheck,
                                               &m_writeOffDateEdit, m_salesGroup), 1, 3);

    salesGrid->addWidget(salesLabel(QStringLiteral("Дата снятия с баланса:")), 2, 0);
    salesGrid->addWidget(createOptionalDateRow(&m_offBalanceDateCheck,
                                               &m_offBalanceDateEdit, m_salesGroup), 2, 1);

    int pos = ui->verticalLayout_5->indexOf(ui->procurementGroup);
    if (pos < 0)
        ui->verticalLayout_5->addWidget(m_salesGroup);
    else
        ui->verticalLayout_5->insertWidget(pos + 1, m_salesGroup);

    // --- Состояние и гарантия (Balans/notwork/Garantia_Sist/bios) -----
    m_stateGroup = new QGroupBox(QStringLiteral("🔌 Состояние и гарантия      "),
                                 ui->scrollAreaWidgetContents);
    auto *stateGrid = new QGridLayout(m_stateGroup);
    const auto stateLabel = [this](const QString &text) {
        return new QLabel(text, m_stateGroup);
    };

    m_offBalanceCheck = new QCheckBox(QStringLiteral("Не на балансе"),
                                      m_stateGroup);
    m_offBalanceCheck->setToolTip(
        QStringLiteral("Учитывается в счётчиках 'Не на балансе' (spec §24)."));
    stateGrid->addWidget(m_offBalanceCheck, 0, 0, 1, 2);

    m_notWorkingCheck = new QCheckBox(QStringLiteral("Не работает"),
                                      m_stateGroup);
    m_notWorkingCheck->setToolTip(
        QStringLiteral("Статус equipment не меняется; узел техники в дереве\n"
                       "подсвечивается тёмно-красным (NotWorkRole)."));
    stateGrid->addWidget(m_notWorkingCheck, 0, 2, 1, 2);

    stateGrid->addWidget(stateLabel(QStringLiteral("Гарантия на:")), 1, 0);
    m_warrantyScopeCombo = new QComboBox(m_stateGroup);
    m_warrantyScopeCombo->setToolTip(
        QStringLiteral("Legacy Garantia_Sist: гарантийные обязательства по\n"
                       "системному блоку либо по комплектующим."));
    m_warrantyScopeCombo->addItem(QStringLiteral("Не указана"), QString());
    m_warrantyScopeCombo->addItem(QStringLiteral("Системный блок"),
                                  QStringLiteral("system"));
    m_warrantyScopeCombo->addItem(QStringLiteral("Компоненты"),
                                  QStringLiteral("components"));
    stateGrid->addWidget(m_warrantyScopeCombo, 1, 1);

    stateGrid->addWidget(stateLabel(QStringLiteral("BIOS версия:")), 1, 2);
    m_biosVersionEdit = new QLineEdit(m_stateGroup);
    stateGrid->addWidget(m_biosVersionEdit, 1, 3);
    m_biosVersionLabel =
        qobject_cast<QLabel *>(stateGrid->itemAtPosition(1, 2)->widget());

    stateGrid->addWidget(stateLabel(QStringLiteral("Дата BIOS:")), 2, 0);
    m_biosDateLabel =
        qobject_cast<QLabel *>(stateGrid->itemAtPosition(2, 0)->widget());
    m_biosDateRow = createOptionalDateRow(&m_biosDateCheck, &m_biosDateEdit,
                                          m_stateGroup);
    stateGrid->addWidget(m_biosDateRow, 2, 1);

    pos = ui->verticalLayout_5->indexOf(m_usageGroup);
    if (pos < 0)
        ui->verticalLayout_5->addWidget(m_stateGroup);
    else
        ui->verticalLayout_5->insertWidget(pos + 1, m_stateGroup);

    // --- Системный блок: PATH / SYS_PR / CPUSocket1 / фото ------------
    m_systemGroup = new QGroupBox(QStringLiteral("🖥 Системный блок      "),
                                  ui->scrollAreaWidgetContents);
    auto *sysGrid = new QGridLayout(m_systemGroup);
    const auto sysLabel = [this](const QString &text) {
        return new QLabel(text, m_systemGroup);
    };

    sysGrid->addWidget(sysLabel(QStringLiteral("Модель СБ:")), 0, 0);
    m_systemModelEdit = new QLineEdit(m_systemGroup);
    sysGrid->addWidget(m_systemModelEdit, 0, 1);

    sysGrid->addWidget(sysLabel(QStringLiteral("Производитель СБ:")), 0, 2);
    m_systemManufacturerEdit = new QLineEdit(m_systemGroup);
    sysGrid->addWidget(m_systemManufacturerEdit, 0, 3);

    sysGrid->addWidget(sysLabel(QStringLiteral("Сокет CPU:")), 1, 0);
    m_socketEdit = new QLineEdit(m_systemGroup);
    m_socketEdit->setPlaceholderText(QStringLiteral("LGA1700, AM4..."));
    sysGrid->addWidget(m_socketEdit, 1, 1);

    sysGrid->addWidget(sysLabel(QStringLiteral("Фото:")), 1, 2);
    {
        auto *photoRow = new QWidget(m_systemGroup);
        auto *photoLay = new QHBoxLayout(photoRow);
        photoLay->setContentsMargins(0, 0, 0, 0);
        m_photoPathEdit = new QLineEdit(photoRow);
        m_photoPathEdit->setPlaceholderText(QStringLiteral("путь к файлу..."));
        m_photoBrowseButton = new QPushButton(QStringLiteral("…"), photoRow);
        m_photoBrowseButton->setMaximumWidth(30);
        m_photoBrowseButton->setToolTip(QStringLiteral("Выбрать файл изображения"));
        photoLay->addWidget(m_photoPathEdit, 1);
        photoLay->addWidget(m_photoBrowseButton);
        sysGrid->addWidget(photoRow, 1, 3);

        connect(m_photoBrowseButton, &QPushButton::clicked, this, [this]() {
            const QString path = QFileDialog::getOpenFileName(
                this, QStringLiteral("Фото техники"), QString(),
                QStringLiteral("Изображения (*.png *.jpg *.jpeg *.bmp *.gif);;Все файлы (*.*)"));
            if (!path.isEmpty())
                m_photoPathEdit->setText(QDir::toNativeSeparators(path));
        });
    }

    pos = ui->verticalLayout_5->indexOf(m_stateGroup);
    if (pos < 0)
        ui->verticalLayout_5->addWidget(m_systemGroup);
    else
        ui->verticalLayout_5->insertWidget(pos + 1, m_systemGroup);

    // --- Габариты и монтаж -------------------------------------------
    // Нестандартное оборудование (промышленные коммутаторы на DIN-рейке,
    // небольшие блоки и т.п.) размещается в шкафу по физическим размерам,
    // а не только по числу юнитов 19" стойки.
    m_dimensionsGroup = new QGroupBox(QStringLiteral("📐 Габариты и монтаж      "),
                                      ui->scrollAreaWidgetContents);
    m_dimensionsGroup->setObjectName(QStringLiteral("dimensionsGroup"));
    auto *dimsGrid = new QGridLayout(m_dimensionsGroup);
    const auto dimsLabel = [this](const QString &text) {
        return new QLabel(text, m_dimensionsGroup);
    };
    const auto makeMmSpin = [this](const QString &objectName,
                                   const QString &tooltip) {
        auto *spin = new QSpinBox(m_dimensionsGroup);
        spin->setObjectName(objectName);
        spin->setRange(0, 5000);
        spin->setSuffix(QStringLiteral(" мм"));
        spin->setSpecialValueText(QStringLiteral("не задана"));
        spin->setToolTip(tooltip);
        return spin;
    };

    dimsGrid->addWidget(dimsLabel(QStringLiteral("Ширина:")), 0, 0);
    m_widthMmSpin = makeMmSpin(
        QStringLiteral("rackWidthMmSpin"),
        QStringLiteral("Ширина оборудования, мм. Для DIN-рейки, например, "
                       "35–160 мм; 0 — размер не задан."));
    dimsGrid->addWidget(m_widthMmSpin, 0, 1);

    dimsGrid->addWidget(dimsLabel(QStringLiteral("Высота:")), 0, 2);
    m_heightMmSpin = makeMmSpin(
        QStringLiteral("rackHeightMmSpin"),
        QStringLiteral("Высота оборудования, мм (1U = 44,45 мм). "
                       "По ней вычисляется занимаемая высота в шкафу."));
    dimsGrid->addWidget(m_heightMmSpin, 0, 3);

    dimsGrid->addWidget(dimsLabel(QStringLiteral("Глубина:")), 1, 0);
    m_depthMmSpin = makeMmSpin(
        QStringLiteral("rackDepthMmSpin"),
        QStringLiteral("Глубина оборудования, мм. Неглубокие устройства "
                       "(до 250 мм) могут делить юниты с обратной стороной."));
    dimsGrid->addWidget(m_depthMmSpin, 1, 1);

    dimsGrid->addWidget(dimsLabel(QStringLiteral("Монтаж:")), 1, 2);
    m_mountTypeCombo = new QComboBox(m_dimensionsGroup);
    m_mountTypeCombo->setObjectName(QStringLiteral("rackMountTypeCombo"));
    m_mountTypeCombo->setToolTip(QStringLiteral(
        "Способ установки оборудования: 19\" стойка, DIN-рейка, полка и т.д."));
    m_mountTypeCombo->addItem(QStringLiteral("Не указан"), QString());
    m_mountTypeCombo->addItem(QStringLiteral("19\" стойка (стандарт)"),
                              QStringLiteral("rack19"));
    m_mountTypeCombo->addItem(QStringLiteral("DIN-рейка"), QStringLiteral("din"));
    m_mountTypeCombo->addItem(QStringLiteral("Полка / горизонтально"),
                              QStringLiteral("shelf"));
    m_mountTypeCombo->addItem(QStringLiteral("Вертикально"),
                              QStringLiteral("vertical"));
    m_mountTypeCombo->addItem(QStringLiteral("Прочее"), QStringLiteral("other"));
    dimsGrid->addWidget(m_mountTypeCombo, 1, 3);

    pos = ui->verticalLayout_5->indexOf(m_systemGroup);
    if (pos < 0)
        ui->verticalLayout_5->addWidget(m_dimensionsGroup);
    else
        ui->verticalLayout_5->insertWidget(pos + 1, m_dimensionsGroup);
}

// ---------------------------------------------------------------------
// Этап 3а: вспомогательные методы legacy-полей
// ---------------------------------------------------------------------
void MainWindow::setLegacyTypeValue(const QString &tag)
{
    m_legacyTypeTag = tag.trimmed();
}

void MainWindow::maybeAutoFillLegacyTag()
{
    const QString typeId = ui->typeCombo->currentData().toString();
    if (typeId.isEmpty())
        return;

    // Имя типа из equipment_types; автозаполнение ТОЛЬКО когда оно
    // совпадает с легальным тегом TipTehn (seed equipment_types).
    const QString typeName = dbu::scalar(
        "SELECT name FROM equipment_types WHERE id = ?", {typeId}).toString().trimmed();
    if (typeName.isEmpty() || !legacyTypeTags().contains(typeName))
        return;

    // Уже есть значение (из БД или автозаполнения) - не перетираем.
    if (!m_legacyTypeTag.isEmpty())
        return;

    setLegacyTypeValue(typeName);
}

void MainWindow::setOptionalDate(QCheckBox *check, QDateEdit *edit, const QDate &date)
{
    if (!check || !edit)
        return;

    const bool valid = date.isValid();
    check->setChecked(valid);
    edit->setEnabled(valid);
    if (valid)
        edit->setDate(date);
    else
        edit->setDate(QDate::currentDate());
}

void MainWindow::setupEquipmentTabs()
{
    // --- Перемещения: заменяем placeholder реальной таблицей ---
    if (ui->movementsPlaceholder) {
        ui->movementsPlaceholder->setVisible(false);
        if (QLayout *lay = ui->movementsTab->layout())
            lay->removeWidget(ui->movementsPlaceholder);
    }
    m_movementsTable = new QTableWidget(ui->movementsTab);
    m_movementsTable->setColumnCount(5);
    m_movementsTable->setHorizontalHeaderLabels(
        {"Дата", "Откуда", "Куда", "Причина", "Пользователь"});
    m_movementsTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_movementsTable->setSelectionMode(QAbstractItemView::SingleSelection);
    m_movementsTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_movementsTable->setAlternatingRowColors(true);
    m_movementsTable->verticalHeader()->setVisible(false);
    m_movementsTable->horizontalHeader()->setStretchLastSection(true);
    m_movementsTable->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    m_movementsTable->horizontalHeader()->setSectionResizeMode(3, QHeaderView::Stretch);
    if (auto *lay = qobject_cast<QVBoxLayout *>(ui->movementsTab->layout()))
        lay->addWidget(m_movementsTable);
    else if (QLayout *lay = ui->movementsTab->layout())
        lay->addWidget(m_movementsTable);

    // --- Дополнительные вкладки ---
    m_peripheralsWidget = new PeripheralsWidget(ui->tabWidget);
    ui->tabWidget->addTab(m_peripheralsWidget, "🔧 Периферия");
    // Этап 4: операции периферии меняют PCL-иерархию - дерево перечитать;
    // Открыть из списка подключённых устройств - загрузить карточку.
    connect(m_peripheralsWidget, &PeripheralsWidget::structureChanged,
            this, [this]() {
                if (m_treeModel) {
                    m_treeModel->loadFromDatabase();
                }
            });
    connect(m_peripheralsWidget, &PeripheralsWidget::requestOpenEquipment,
            this, [this](const QString &equipmentId) {
                if (equipmentId.isEmpty())
                    return;
                if (!confirmLeaveCurrentCard())
                    return;
                loadEquipmentData(equipmentId);
                ui->infoPlaceholder->setVisible(false);
                ui->scrollArea->setVisible(true);
                ui->tabWidget->setCurrentIndex(0);
            });

    m_networkWidget = new NetworkInterfacesWidget(ui->tabWidget);
    ui->tabWidget->addTab(m_networkWidget, "🌐 Сеть");

    m_softwareWidget = new SoftwareInstallWidget(ui->tabWidget);
    ui->tabWidget->addTab(m_softwareWidget, "💿 ПО");

    m_usersWidget = new EquipmentUsersWidget(ui->tabWidget);
    ui->tabWidget->addTab(m_usersWidget, "👥 Пользователи");

    m_serviceWidget = new ServiceHistoryWidget(ui->tabWidget);
    ui->tabWidget->addTab(m_serviceWidget, "🛠 Сервис");
    // Этап 9Б (addRem, §20/§28): Добавить заявку на вкладке Сервис -
    // сразу RepairEditDialog с выбранной техникой и prefix=C.
    connect(m_serviceWidget, &ServiceHistoryWidget::addRepairRequested,
            this, &MainWindow::openNewEquipmentRepair);
    connect(m_serviceWidget, &ServiceHistoryWidget::openRepairRequested,
            this, &MainWindow::openEquipmentRepair);

    m_guaranteeWidget = new GuaranteeWidget(ui->tabWidget);
    ui->tabWidget->addTab(m_guaranteeWidget, "🛡 Гарантия");

    m_notesWidget = new NotesWidget(ui->tabWidget);
    ui->tabWidget->addTab(m_notesWidget, "📝 Заметки");

    // Этап 14В (заметки 4/5/10): видимость блоков и вкладок карточки
    // по категории выбранного типа техники. Смена типа - подключена
    // выше (после заполнения typeCombo); начальное состояние - сейчас.
    connect(ui->typeCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &MainWindow::updateCardVisibility);
    updateCardVisibility();
}

void MainWindow::loadEquipmentTabs(const QString &equipmentId)
{
    if (m_peripheralsWidget) { m_peripheralsWidget->setEquipmentId(equipmentId); m_peripheralsWidget->loadData(); }
    if (m_networkWidget)     { m_networkWidget->setEquipmentId(equipmentId);     m_networkWidget->loadData(); }
    if (m_softwareWidget)    { m_softwareWidget->setEquipmentId(equipmentId);    m_softwareWidget->loadData(); }
    if (m_usersWidget)       { m_usersWidget->setEquipmentId(equipmentId);       m_usersWidget->loadData(); }
    if (m_serviceWidget)     { m_serviceWidget->setEquipmentId(equipmentId);     m_serviceWidget->loadData(); }
    if (m_guaranteeWidget)   { m_guaranteeWidget->setEquipmentId(equipmentId);   m_guaranteeWidget->loadData(); }
    if (m_notesWidget)       { m_notesWidget->setEquipmentId(equipmentId);       m_notesWidget->loadData(); }

    // Обновляем текущий специализированный виджет состава ТС
    if (m_pcComponentsWidget && m_currentComponentsWidget == m_pcComponentsWidget) {
        m_pcComponentsWidget->setEquipmentId(equipmentId);
        m_pcComponentsWidget->loadData();
    }
    if (m_printerWidget && m_currentComponentsWidget == m_printerWidget) {
        m_printerWidget->setEquipmentId(equipmentId);
        m_printerWidget->loadData();
    }
    // Этап 3б: сеть и прочее оборудование обновляются по той же схеме
    if (m_netDeviceWidget && m_currentComponentsWidget == m_netDeviceWidget) {
        m_netDeviceWidget->setEquipmentId(equipmentId);
        m_netDeviceWidget->loadData();
    }
    if (m_otherDeviceWidget && m_currentComponentsWidget == m_otherDeviceWidget) {
        m_otherDeviceWidget->setEquipmentId(equipmentId);
        m_otherDeviceWidget->loadData();
    }

    loadMovementsData(equipmentId);
}

void MainWindow::clearEquipmentTabs()
{
    const QString empty;
    if (m_peripheralsWidget) { m_peripheralsWidget->setEquipmentId(empty); m_peripheralsWidget->loadData(); }
    if (m_networkWidget)     { m_networkWidget->setEquipmentId(empty);     m_networkWidget->loadData(); }
    if (m_softwareWidget)    { m_softwareWidget->setEquipmentId(empty);    m_softwareWidget->loadData(); }
    if (m_usersWidget)       { m_usersWidget->setEquipmentId(empty);       m_usersWidget->loadData(); }
    if (m_serviceWidget)     { m_serviceWidget->setEquipmentId(empty);     m_serviceWidget->loadData(); }
    if (m_guaranteeWidget)   { m_guaranteeWidget->setEquipmentId(empty);   m_guaranteeWidget->loadData(); }
    if (m_notesWidget)       { m_notesWidget->setEquipmentId(empty);       m_notesWidget->loadData(); }

    // Дополнительные вкладки
    if (m_pcComponentsWidget) { m_pcComponentsWidget->setEquipmentId(empty); m_pcComponentsWidget->loadData(); }
    if (m_printerWidget) { m_printerWidget->setEquipmentId(empty); m_printerWidget->loadData(); }
    if (m_netDeviceWidget) { m_netDeviceWidget->setEquipmentId(empty); m_netDeviceWidget->loadData(); }
    if (m_otherDeviceWidget) { m_otherDeviceWidget->setEquipmentId(empty); m_otherDeviceWidget->loadData(); }

    clearMovementsData();
}

void MainWindow::loadMovementsData(const QString &equipmentId)
{
    if (!m_movementsTable)
        return;

    m_movementsTable->setRowCount(0);
    if (equipmentId.isEmpty())
        return;

    DbQuery q = dbu::select(
        "SELECT m.date, "
        "       COALESCE(fl.name, fc.name, '') AS from_name, "
        "       COALESCE(tl.name, tc.name, '') AS to_name, "
        "       COALESCE(m.reason, ''), COALESCE(m.user_login, '') "
        "FROM movements m "
        "LEFT JOIN locations fl ON m.from_location_id = fl.id "
        "LEFT JOIN locations tl ON m.to_location_id = tl.id "
        "LEFT JOIN containers fc ON m.from_container_id = fc.id "
        "LEFT JOIN containers tc ON m.to_container_id = tc.id "
        "WHERE m.equipment_id = ? "
        "ORDER BY m.date DESC", {equipmentId});

    while (q.next()) {
        const int row = m_movementsTable->rowCount();
        m_movementsTable->insertRow(row);
        for (int col = 0; col < 5; ++col) {
            auto *item = new QTableWidgetItem(q.value(col).toString());
            if (col == 0) {
                const QDate date = QDate::fromString(q.value(col).toString(), Qt::ISODate);
                if (date.isValid())
                    item->setText(date.toString("dd.MM.yyyy"));
            }
            m_movementsTable->setItem(row, col, item);
        }
    }
}

void MainWindow::clearMovementsData()
{
    if (m_movementsTable)
        m_movementsTable->setRowCount(0);
}

void MainWindow::openRepairsModule()
{
    if (!requirePermission("repairs"))
        return;

    RepairsDialog dlg(this);
    dlg.exec();

    refreshAfterRepairChange();
}

// ---------------------------------------------------------------------
// Этап 9Б: перезагрузка связанных данных после изменения заявок
// (модуль заявок / новая заявка на технику / заявка по объекту)
// ---------------------------------------------------------------------
void MainWindow::refreshAfterRepairChange()
{
    // После закрытия модуля обновляем данные карточки.
    if (!m_currentEquipmentId.isEmpty()) {
        loadEquipmentTabs(m_currentEquipmentId);
        loadMaintenanceData(m_currentEquipmentId);
    }
    m_treeModel->loadFromDatabase();

    // Страница Объект: число/список открытых заявок мог измениться.
    if (m_placeInfoWidget && !m_currentLocationId.isEmpty()) {
        m_placeInfoWidget->refresh();
        updateStatsCounters(m_currentLocationId);
    }
}

// ---------------------------------------------------------------------
// Этап 9Б (addRem, spec §20/§28): новая заявка на технику.
// RepairEditDialog преднастроен: выбранное оборудование + prefix=C
// (sPREF техники узла, §17.1). Право: repairs или repairs_add.
// ---------------------------------------------------------------------
void MainWindow::openNewEquipmentRepair(const QString &equipmentId)
{
    DatabaseManager &db = DatabaseManager::instance();
    const bool canRepairsAdd = db.hasPermission(QStringLiteral("repairs"));
    if (!canRepairsAdd && !requirePermission(QStringLiteral("repairs_add")))
        return;
    if (equipmentId.isEmpty())
        return;

    RepairEditDialog dialog(this);
    dialog.setNew();
    dialog.setPrefix(QStringLiteral("C"));
    dialog.setEquipment(equipmentId);
    if (dialog.exec() == QDialog::Accepted)
        refreshAfterRepairChange();
}

/** Обратная связь: двойной клик по заявке на вкладке Сервис (и кнопка
 *  Редактировать заявку) открывает ФОРМУ этой заявки, а не общий модуль
 *  Учёт заявок и ремонтов - в базе могут быть тысячи заявок, искать
 *  нужную в общем списке невозможно. Закрытая заявка открывается с
 *  заблокированными полями, активен только статус Открыта/Закрыта
 *  (переключение на Открыта разблокирует форму - см. RepairEditDialog). */
void MainWindow::openEquipmentRepair(const QString &repairId)
{
    if (repairId.isEmpty())
        return;
    DatabaseManager &db = DatabaseManager::instance();
    if (!db.hasPermission(QStringLiteral("repairs"))
        && !requirePermission(QStringLiteral("repairs_add")))
        return;

    // Заявку могли удалить в другом окне - форма не должна открываться
    // на пустой записи (UPDATE несуществующей строки).
    if (!dbu::scalar(QStringLiteral("SELECT 1 FROM repairs WHERE id = ?"),
                     {repairId}).isValid()) {
        QMessageBox::warning(this, QStringLiteral("Заявка"),
                             QStringLiteral("Заявка не найдена (возможно, удалена)."));
        if (m_serviceWidget)
            m_serviceWidget->loadData();
        return;
    }

    RepairEditDialog dialog(this);
    dialog.load(repairId);
    if (dialog.exec() == QDialog::Accepted)
        refreshAfterRepairChange();
}

// ---------------------------------------------------------------------
// Этап 9Б (RepAddBr, spec §20/§28): новая заявка по объекту.
// RepairEditDialog преднастроен на уровень места: id локации в
// equipment_id (как Id_Comp узла в legacy) и prefix по типу узла:
// territory/building->G, department/floor->O, room->K, warehouse->OT.
// ---------------------------------------------------------------------
namespace {

QString placePrefixForType(const QString &type)
{
    if (type == QLatin1String("territory"))  return QStringLiteral("G");
    if (type == QLatin1String("building"))   return QStringLiteral("G");
    if (type == QLatin1String("department")) return QStringLiteral("O");
    // Этаж - промежуточный узел внутри филиала, как отдел.
    if (type == QLatin1String("floor"))      return QStringLiteral("O");
    if (type == QLatin1String("warehouse"))  return QStringLiteral("OT");
    return QStringLiteral("K");   // room (кабинет) и прочие типы
}

} // namespace

void MainWindow::openNewPlaceRepair(const QString &locationId)
{
    DatabaseManager &db = DatabaseManager::instance();
    const bool canRepairsAdd = db.hasPermission(QStringLiteral("repairs"));
    if (!canRepairsAdd && !requirePermission(QStringLiteral("repairs_add")))
        return;
    if (locationId.isEmpty())
        return;

    const QString type = dbu::scalar(
        "SELECT type FROM locations WHERE id = ?", {locationId}).toString();

    RepairEditDialog dialog(this);
    dialog.setNew();
    dialog.setPrefix(placePrefixForType(type));
    dialog.setPlace(locationId);
    if (dialog.exec() == QDialog::Accepted)
        refreshAfterRepairChange();
}

void MainWindow::createMenus()
{
    QMenu* fileMenu = menuBar()->addMenu("Файл");
    QAction* importAct = fileMenu->addAction("Импорт из BKO (SQL-дамп)...");
    // Этап 12Б: пакетный импорт отчётов AIDA/Everest (*.ini).
    QAction* aidaImportAct = fileMenu->addAction("📂 Импорт из AIDA/Everest (.ini)...");
    QAction* exportAct = fileMenu->addAction("Экспорт техники в CSV...");
    fileMenu->addSeparator();
    QAction* changePasswordAct = fileMenu->addAction("Сменить пароль...");
    changePasswordAct->setObjectName(QStringLiteral("changePasswordAction"));
    fileMenu->addSeparator();
    QAction* exitAct = fileMenu->addAction("Выход");

    QMenu* accountingMenu = menuBar()->addMenu("Учёт");
    QAction* equipmentAct = accountingMenu->addAction("Оргтехника");
    QAction* maintenanceAct = accountingMenu->addAction("Техническое обслуживание");
    QAction* movementsAct = accountingMenu->addAction("История перемещений");
    accountingMenu->addSeparator();
    QAction* networkAct = accountingMenu->addAction("Кабельный журнал");
    QAction* repairsAct = accountingMenu->addAction("Заявки и ремонты");
    QAction* softwareAct = accountingMenu->addAction("Программное обеспечение");
    // Этап 20Г/21 п.7: старые Склад и акты и Картриджи заменены
    // универсальным складом ЗИП (миграция 17 перенесла данные и удалила
    // легаси-таблицы).
    QAction* zipStoreAct = accountingMenu->addAction("📦 Склад ЗИП");
    QAction* inventoryAct = accountingMenu->addAction("📦 Инвентаризация...");
    QAction* networkScanAct = accountingMenu->addAction("🔎 Опрос сети...");

    QMenu* reportsMenu = menuBar()->addMenu("Отчёты");
    QAction* reportsAct = reportsMenu->addAction("Отчёты...");

    QMenu* adminMenu = menuBar()->addMenu("Администрирование");
    QAction* usersAct = adminMenu->addAction("Пользователи и права");
    // Этап 11А: диалог Настройки приложения (app_config).
    QAction* appSettingsAct = adminMenu->addAction("⚙️ Настройки приложения...");
    // Этап 11Б: VACUUM / целостность / резервная копия (SQLite).
    QAction* dbMaintAct = adminMenu->addAction("🧰 Обслуживание базы...");
    QAction* dictionariesAct = adminMenu->addAction("Справочники");
    QAction* locationsAct = adminMenu->addAction("Здания и кабинеты");
    adminMenu->addSeparator();
    adminMenu->addAction(importAct);
    adminMenu->addAction(aidaImportAct);   // Этап 12Б

    // --- Меню Вид: параметры дерева (spec frmComputers §4) ----------
    QMenu* viewMenu = menuBar()->addMenu("Вид");

    // Показывать списанную технику -> setShowWrittenOff.
    QAction* showWrittenOffAct = viewMenu->addAction("Показывать списанную технику");
    showWrittenOffAct->setCheckable(true);
    showWrittenOffAct->setChecked(m_treeModel->showWrittenOff());

    // Режим имени узла (tree_naming_mode).
    QMenu* namingMenu = viewMenu->addMenu("Имя узла техники");
    QActionGroup* namingGroup = new QActionGroup(namingMenu);
    namingGroup->setExclusive(true);
    const QList<QPair<QString, EquipmentTreeModel::NamingMode>> namingItems = {
        { "Сетевое имя (псевдоним)",  EquipmentTreeModel::NetAndAlias },
        { "Только сетевое имя",       EquipmentTreeModel::NetOnly },
        { "Только псевдоним",         EquipmentTreeModel::AliasOnly }
    };
    for (const auto &item : namingItems) {
        QAction *act = namingMenu->addAction(item.first);
        act->setCheckable(true);
        act->setData(static_cast<int>(item.second));
        act->setChecked(m_treeModel->namingMode() == item.second);
        namingGroup->addAction(act);
    }
    // Обратная связь: подпись узла была громоздкой - имя (псевдоним)
    // (инв№) - модель независимо от выбранного режима. Дополнения
    // теперь опциональны (по умолчанию выключены).
    namingMenu->addSeparator();
    QAction* showInvAct = namingMenu->addAction("Дополнять инвентарным номером");
    showInvAct->setCheckable(true);
    showInvAct->setChecked(m_treeModel->showInventory());
    QAction* showModelAct = namingMenu->addAction("Дополнять моделью");
    showModelAct->setCheckable(true);
    showModelAct->setChecked(m_treeModel->showModel());

    // Группировка дерева (setGroupMode).
    QMenu* groupMenu = viewMenu->addMenu("Группировка дерева");
    QActionGroup* groupGroup = new QActionGroup(groupMenu);
    groupGroup->setExclusive(true);
    const QList<QPair<QString, EquipmentTreeModel::GroupMode>> groupItems = {
        { "По местам",        EquipmentTreeModel::ByLocation },
        { "Плоский список",   EquipmentTreeModel::Flat },
        { "По типам",         EquipmentTreeModel::ByType },
        { "По ответственным", EquipmentTreeModel::ByResponsible },
        { "По статусам",      EquipmentTreeModel::ByStatus },
        { "По категориям",    EquipmentTreeModel::ByCategory }
    };
    for (const auto &item : groupItems) {
        QAction *act = groupMenu->addAction(item.first);
        act->setCheckable(true);
        act->setData(static_cast<int>(item.second));
        act->setChecked(m_treeModel->groupMode() == item.second);
        groupGroup->addAction(act);
    }

    // Сортировка периферии под ПК (tree_children_sort, Tree_S).
    QMenu* sortMenu = viewMenu->addMenu("Сортировка периферии");
    QActionGroup* sortGroup = new QActionGroup(sortMenu);
    sortGroup->setExclusive(true);
    const QList<QPair<QString, EquipmentTreeModel::ChildrenSort>> sortItems = {
        { "Псевдоним, тип", EquipmentTreeModel::AliasFirst },
        { "Тип, псевдоним", EquipmentTreeModel::TypeFirst }
    };
    for (const auto &item : sortItems) {
        QAction *act = sortMenu->addAction(item.first);
        act->setCheckable(true);
        act->setData(static_cast<int>(item.second));
        act->setChecked(m_treeModel->childrenSort() == item.second);
        sortGroup->addAction(act);
    }

    QMenu* helpMenu = menuBar()->addMenu("Справка");
    QAction* searchAct = helpMenu->addAction("Поиск");
    QAction* aboutAct = helpMenu->addAction("О программе");

    connect(equipmentAct, &QAction::triggered, this, [this]() {
        ui->tabWidget->setCurrentWidget(ui->infoTab);
    });
    connect(maintenanceAct, &QAction::triggered, this, &MainWindow::onActionMaintenanceRegisterTriggered);
    connect(movementsAct, &QAction::triggered, this, &MainWindow::onActionMovementsTriggered);
    connect(networkAct, &QAction::triggered, this, &MainWindow::onActionNetworkTriggered);
    connect(networkScanAct, &QAction::triggered, this, &MainWindow::onActionNetworkScanTriggered);
    connect(repairsAct, &QAction::triggered, this, &MainWindow::onActionRepairsTriggered);
    connect(softwareAct, &QAction::triggered, this, &MainWindow::onActionSoftwareTriggered);
    connect(zipStoreAct, &QAction::triggered, this, &MainWindow::onActionZipStoreTriggered);
    connect(inventoryAct, &QAction::triggered, this, &MainWindow::onActionInventoryTriggered);
    connect(reportsAct, &QAction::triggered, this, &MainWindow::onActionReportsTriggered);
    connect(usersAct, &QAction::triggered, this, &MainWindow::onActionUsersTriggered);
    connect(changePasswordAct, &QAction::triggered,
            this, &MainWindow::onActionChangePasswordTriggered);
    connect(appSettingsAct, &QAction::triggered, this, &MainWindow::onActionAppSettingsTriggered);
    connect(dbMaintAct, &QAction::triggered, this, &MainWindow::onActionDbMaintenanceTriggered);
    connect(dictionariesAct, &QAction::triggered, this, &MainWindow::onActionDictionariesTriggered);
    connect(locationsAct, &QAction::triggered, this, &MainWindow::onLocationEditorRequested);
    connect(searchAct, &QAction::triggered, this, &MainWindow::onActionSearchTriggered);
    connect(aboutAct, &QAction::triggered, this, &MainWindow::onActionAboutTriggered);
    connect(exitAct, &QAction::triggered, this, &QWidget::close);

    // Подключения меню Вид --------------------------------------------
    connect(showWrittenOffAct, &QAction::toggled, m_treeModel,
            [this](bool checked) { m_treeModel->setShowWrittenOff(checked); });

    connect(namingMenu, &QMenu::triggered, this, [this](QAction *act) {
        if (!act->data().isValid())
            return;   // пункты-дополнения (инв№/модель) - свои connectы
        const auto mode = static_cast<EquipmentTreeModel::NamingMode>(
            act->data().toInt());
        m_treeModel->setNamingMode(mode);
        // Явное развернуть всё - только по команде пользователя.
        m_treeModel->ensureAllLoaded();
        ui->treeView->expandAll();
    });
    connect(showInvAct, &QAction::toggled, m_treeModel, [this](bool on) {
        m_treeModel->setShowInventory(on);
    });
    connect(showModelAct, &QAction::toggled, m_treeModel, [this](bool on) {
        m_treeModel->setShowModel(on);
    });
    connect(groupMenu, &QMenu::triggered, this, [this](QAction *act) {
        const auto mode = static_cast<EquipmentTreeModel::GroupMode>(
            act->data().toInt());
        m_treeModel->setGroupMode(mode);
        m_treeModel->ensureAllLoaded();
        ui->treeView->expandAll();
    });
    connect(sortMenu, &QMenu::triggered, this, [this](QAction *act) {
        const auto sort = static_cast<EquipmentTreeModel::ChildrenSort>(
            act->data().toInt());
        m_treeModel->setChildrenSort(sort);
        m_treeModel->ensureAllLoaded();
        ui->treeView->expandAll();
    });
    connect(exportAct, &QAction::triggered, this, [this]() {
        const QString path = QFileDialog::getSaveFileName(this, "Экспорт техники в CSV",
            "equipment.csv", "CSV (*.csv)");
        if (path.isEmpty()) return;
        QFile file(path);
        if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
            showError("Не удалось открыть файл: " + file.errorString());
            return;
        }
        QTextStream out(&file);
        out.setEncoding(QStringConverter::Utf8);
        out << "\xEF\xBB\xBF";
        out << "Тип;Модель;Инв.№;Серийный№;Сетевое имя;IP;Ответственный;Размещение;Статус\n";
        DbQuery q = dbu::select(
            "SELECT COALESCE(et.name,''), COALESCE(e.model,''), COALESCE(e.inventory_number,''), "
            "       COALESCE(e.serial_number,''), COALESCE(e.network_name,''), COALESCE(e.ip_address,''), "
            "       COALESCE(p.name,''), COALESCE(l.name,''), COALESCE(e.status,'') "
            "FROM equipment e LEFT JOIN equipment_types et ON e.type_id=et.id "
            "LEFT JOIN responsible_persons p ON e.responsible_id=p.id "
            "LEFT JOIN locations l ON e.location_id=l.id ORDER BY et.name, e.model");
        while (q.next()) {
            QStringList cols;
            for (int i = 0; i < 9; ++i) {
                QString v = q.value(i).toString();
                v.replace(';', ',');
                v.replace('\n', ' ');
                cols << v;
            }
            out << cols.join(';') << '\n';
        }
        file.close();
        DatabaseManager::instance().logAction("export", "equipment", QString(), path);
        QMessageBox::information(this, "Экспорт", "Данные сохранены в CSV.");
    });
    connect(importAct, &QAction::triggered, this, [this]() {
        if (!requirePermission("import_bko"))
            return;
        BkoImportDialog dlg(this);
        dlg.exec();
        if (dlg.importPerformed()) {
            m_treeModel->loadFromDatabase();
            updateStatusBar();
        }
    });
    // Этап 12Б: пакетный импорт отчётов AIDA/Everest. Право checking
    // import_bko - как у импорта BKO; права на создание/обновление
    // дополнительно проверяются в диалоге по выбранному режиму.
    connect(aidaImportAct, &QAction::triggered, this, [this]() {
        if (!requirePermission("import_bko"))
            return;
        AidaImportDialog dlg(this);
        dlg.exec();
        if (dlg.importPerformed()) {
            m_treeModel->loadFromDatabase();
            updateStatusBar();
        }
    });
}

void MainWindow::setupConnections()
{
    // Действия из тулбара
    connect(ui->actionAdd, &QAction::triggered, this, &MainWindow::onActionAddTriggered);
    connect(ui->actionDelete, &QAction::triggered, this, &MainWindow::onActionDeleteTriggered);
    connect(ui->actionSave, &QAction::triggered, this, &MainWindow::onActionSaveTriggered);

    connect(ui->actionDictionaries, &QAction::triggered, this, &MainWindow::onActionDictionariesTriggered);
    connect(ui->actionMaintenance, &QAction::triggered, this, &MainWindow::onActionMaintenanceTriggered);
    connect(ui->actionContainers, &QAction::triggered, this, &MainWindow::onActionContainersTriggered);
    
    // Дерево
    connect(ui->treeView, &QTreeView::clicked, this, &MainWindow::onTreeViewClicked);
    connect(ui->treeView, &QTreeView::activated, this, &MainWindow::onTreeViewClicked);
    
    // Поиск
    connect(ui->searchEdit, &QLineEdit::textChanged, this, &MainWindow::onSearchTextChanged);
    
    // Редактор техники
    connect(ui->typeCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &MainWindow::onTypeChanged);
    connect(ui->statusCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &MainWindow::onStorageStatusChanged);

    // Этап 16: телефон ответственного из справочника.
    connect(ui->responsibleCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &MainWindow::onResponsibleComboChanged);
    
    // ТО
    connect(ui->addMaintenanceButton, &QPushButton::clicked, this, &MainWindow::onAddMaintenance);
    connect(ui->editMaintenanceButton, &QPushButton::clicked, this, &MainWindow::onEditMaintenance);
    connect(ui->deleteMaintenanceButton, &QPushButton::clicked, this, &MainWindow::onDeleteMaintenance);

    connect(ui->selectContainerButton, &QPushButton::clicked, this, &MainWindow::onSelectContainer);

    ui->treeView->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(ui->treeView, &QTreeView::customContextMenuRequested, this, &MainWindow::onTreeContextMenu);
    connect(ui->actionContainers, &QAction::triggered, this, &MainWindow::onActionContainersTriggered);


    if (ui->actionContainers) {
        connect(ui->actionContainers, &QAction::triggered,
                this, &MainWindow::onActionContainersTriggered);
    } else {
        qDebug() << "Warning: actionContainers not found in UI";
    }

}

void MainWindow::onTreeContextMenu(const QPoint &pos)
{
    QModelIndex index = ui->treeView->indexAt(pos);
    if (!index.isValid()) return;

    QString itemType = index.data(Qt::UserRole + 1).toString();
    QString itemId = index.data(Qt::UserRole).toString();
    QString itemName = index.data(Qt::DisplayRole).toString();
    const bool storageDevice =
        itemType == QLatin1String("equipment")
        && index.data(EquipmentTreeModel::StatusRole).toString()
               == QLatin1String("storage");

    DatabaseManager &db = DatabaseManager::instance();

    QMenu menu(this);

    if (itemType == "container") {
        QAction *editAction = menu.addAction("✏️ Редактировать контейнер");
        QAction *deleteAction = menu.addAction("➖ Удалить контейнер");
        menu.addSeparator();
        QAction *addEquipmentAction = menu.addAction("➕ Добавить технику в контейнер");

        QAction *selected = menu.exec(ui->treeView->viewport()->mapToGlobal(pos));

        if (selected == editAction) {
            // Открыть редактор контейнера сразу на выбранной записи.
            DictionaryEditor editor(this);
            editor.editContainerById(itemId);
            editor.exec();
            loadEquipmentComboBoxes();
            m_treeModel->loadFromDatabase();
            if (isContainerPageActive() && m_containerRackWidget
                && m_currentContainerId == itemId) {
                m_containerRackWidget->refresh();
            }
        } else if (selected == deleteAction) {
            QMessageBox::StandardButton reply = QMessageBox::question(this, "Подтверждение",
                QString("Удалить контейнер <b>%1</b>?\nВсе вложенные элементы также будут удалены.")
                .arg(itemName),
                QMessageBox::Yes | QMessageBox::No);

            if (reply == QMessageBox::Yes) {
                DbQuery query;
                query.prepare("DELETE FROM containers WHERE id = ?");
                query.addBindValue(itemId);
                if (query.exec()) {
                    m_treeModel->loadFromDatabase();
                    QMessageBox::information(this, "Успех", "Контейнер удалён");
                } else {
                    showError("Ошибка при удалении:\n" + query.lastError().text());
                }
            }
        } else if (selected == addEquipmentAction) {
            onActionAddTriggered();
            // Установить containerId в форму
            int idx = ui->containerCombo->findData(itemId);
            if (idx >= 0) {
                ui->containerCombo->setCurrentIndex(idx);
            }
        }
    } else if (itemType == "equipment") {
        QAction *editAction = menu.addAction("✏️ Редактировать");
        QAction *copyAction = menu.addAction("📋 Копия техники");
        QAction *deleteAction = menu.addAction("🏳 Списать (пометить)");
        QAction *removeFullyAction = menu.addAction("🗑 Полное удаление техники");
        QAction *moveToContainerAction = menu.addAction("📦 Переместить в контейнер");
        menu.addSeparator();

        // Права (spec §28): копия - uLevelTehAdd -> equipment_add,
        // REMOVE_TEHN - uLevelTehDel -> equipment_delete.
        copyAction->setEnabled(db.hasPermission("equipment_add")
                               && !storageDevice);
        removeFullyAction->setEnabled(db.hasPermission("equipment_delete")
                                      && !storageDevice);
        deleteAction->setEnabled(!storageDevice);
        moveToContainerAction->setEnabled(!storageDevice);

        // Этап 20В (пп. 3): отправка устройства на универсальный склад
        // ЗИП - то же право warehouse, что и у окна склада.
        QAction *dispatchStoreAction = menu.addAction("📦 Отправить на склад…");
        dispatchStoreAction->setEnabled(db.hasPermission("warehouse"));

        // Этап 9Б (addRemToolStripMenuItem, spec §20/§28): заявка на
        // технику - RepairEditDialog с PREF=C; право uLevelRepAdd.
        QAction *addRepairAction = menu.addAction("➕ Заявка на технику…");
        addRepairAction->setEnabled(db.hasPermission("repairs")
                                    || db.hasPermission("repairs_add"));

        // Этап 6: печать (spec §25) - паспорт записи (ПК или оргтехники),
        // для ПК - также список установленного ПО. Право reports.
        QAction *passportAction = menu.addAction("🖨 Паспорт…");
        QAction *softListAction = nullptr;
        if (DocumentGenerator::isPc(itemId))
            softListAction = menu.addAction("🖨 Список ПО…");
        const bool canPrint = db.hasPermission("reports");
        passportAction->setEnabled(canPrint);
        if (softListAction)
            softListAction->setEnabled(canPrint);

        // Этап 12Б: обновить карточку из одиночного ini-отчёта AIDA/Everest.
        QAction *aidaUpdateAction = menu.addAction("🔄 Обновить из AIDA.ini...");
        aidaUpdateAction->setEnabled(db.hasPermission("equipment_edit")
                                     && !storageDevice);

        // Этап 14А (frmComputers: контекстное меню ТО1..ТО6 -> frmPPR):
        // строка плана ППР из карточки. Право maintenance (uLevelTo).
        QMenu *pprMenu = menu.addMenu("🔧 ТО (ППР)...");
        for (int i = 1; i <= 6; ++i)
            pprMenu->addAction(QStringLiteral("TO%1").arg(i));

        QAction *selected = menu.exec(ui->treeView->viewport()->mapToGlobal(pos));

        if (selected == editAction) {
            const bool sameOpen = !m_currentEquipmentId.isEmpty()
                && itemId == m_currentEquipmentId
                && isEquipmentCardActive();
            if (sameOpen && hasUnsavedChanges()) {
                // Уже открытая карточка с правками: не перезагружаем её.
                if (ui->rightPagesStack)
                    ui->rightPagesStack->setCurrentIndex(0);
                ui->infoPlaceholder->setVisible(false);
                ui->scrollArea->setVisible(true);
                ui->tabWidget->setCurrentWidget(ui->infoTab);
                selectTreeNodeById(itemId);
                m_lastAcceptedTreeNodeId = itemId;
            } else if (confirmLeaveCurrentCard()) {
                loadEquipmentData(itemId);
                ui->tabWidget->setCurrentWidget(ui->infoTab);
                selectTreeNodeById(itemId);
                m_lastAcceptedTreeNodeId = itemId;
            } else if (!m_lastAcceptedTreeNodeId.isEmpty()) {
                selectTreeNodeById(m_lastAcceptedTreeNodeId);
            }
        } else if (selected == copyAction) {
            cloneEquipmentUi(itemId);
        } else if (selected == addRepairAction) {
            openNewEquipmentRepair(itemId);   // этап 9Б: заявка на технику
        } else if (selected == deleteAction) {
            // Мягкое списание (Spisan = -1 в legacy) - Удалить renamed.
            onActionDeleteTriggered();
        } else if (selected == removeFullyAction) {
            deleteEquipmentFully(itemId);   // REMOVE_TEHN
        } else if (selected == passportAction) {
            printEquipmentPassport(itemId); // Этап 6 (§25)
        } else if (softListAction && selected == softListAction) {
            printEquipmentSoftware(itemId); // Этап 6 (§25 SoftInstall)
        } else if (selected == aidaUpdateAction) {
            updateEquipmentFromAidaIni(itemId);   // Этап 12Б
        } else if (selected && pprMenu->actions().contains(selected)) {
            // Этап 14А: пункт ТО1..ТО6 -> AddPPRDialog (дубли-проверка
            // + INSERT maintenance_plan), право maintenance.
            if (requirePermission("maintenance")) {
                AddPPRDialog dlg(itemId, selected->text(), this);
                if (dlg.exec() == QDialog::Accepted)
                    statusBar()->showMessage(
                        QStringLiteral("Строка плана ППР добавлена (%1)").arg(selected->text()));
            }
        } else if (selected == dispatchStoreAction) {
            dispatchEquipmentToStoreUi(itemId);   // этап 20В
        } else if (selected == moveToContainerAction) {
            // Выбрать контейнер
            ContainerSelectorDialog dialog(this);
            if (dialog.exec() == QDialog::Accepted) {
                QString containerId = dialog.selectedContainerId();

                DbQuery query;
                query.prepare("UPDATE equipment SET container_id = ? WHERE id = ?");
                query.addBindValue(containerId);
                query.addBindValue(itemId);

                if (query.exec()) {
                    m_treeModel->loadFromDatabase();
                    QMessageBox::information(this, "Успех", "Техника перемещена в контейнер");
                } else {
                    showError("Ошибка при перемещении:\n" + query.lastError().text());
                }
            }
        }
    } else if (itemType == "territory" || itemType == "building" ||
               itemType == "floor" || itemType == "room" ||
               itemType == "department" || itemType == "warehouse") {
        // Этап 4: массовые операции разделения/объединения периферии
        // (cmBmenu: MassRazdelPerf / MassObedPerf, spec §23) - по всем
        // ПК места, включая вложенные локации.
        QString locationError;
        const QStringList pcIds =
            PeripheryOps::pcIdsForLocation(itemId, &locationError);

        QAction *massSplit = menu.addAction("✂️ Отделить периферию у всех ПК");
        QAction *massMerge = menu.addAction("🧲 Объединить периферию у всех ПК");
        massSplit->setEnabled(!pcIds.isEmpty());
        massMerge->setEnabled(!pcIds.isEmpty());
        if (!locationError.isEmpty()) {
            massSplit->setStatusTip(tr("Ошибка выборки ПК: %1").arg(locationError));
            massMerge->setStatusTip(massSplit->statusTip());
        }

        menu.addSeparator();

        // Этап 5 (cmBmenu): mnuDeltoBranch - массовое удаление техники
        // места (spec §20 п.3); DeleteBranche - удаление пустого места
        // (RemoveBrainch/RemoveDepartment/RemoveOffice).
        QAction *massDelete = menu.addAction("🗑 Удалить всю технику места…");
        QAction *deleteBranch = menu.addAction("🏙️ Удалить место…");
        massDelete->setEnabled(db.hasPermission("equipment_delete"));
        deleteBranch->setEnabled(db.hasPermission("dictionaries_admin"));

        // Этап 9Б (RepAddBrToolStripMenuItem, spec §20/§28): заявка по
        // объекту - RepairEditDialog с PREFIX уровня места; uLevelRepAdd.
        QAction *placeRepairAction = menu.addAction("➕ Заявка по объекту…");
        placeRepairAction->setEnabled(db.hasPermission("repairs")
                                      || db.hasPermission("repairs_add"));

        // Этап 6: печать бланка объекта (blanks_my_o, btnOfficeSend §11),
        // пачка паспортов ПК места (ПаспортКомпьютераToolStripMenuItem §25)
        // и списка ПО места (SoftInstall §18/§25). Право reports.
        menu.addSeparator();
        QAction *printBlancAction = menu.addAction("🖨 Бланк объекта…");
        QAction *printPassportsAction = menu.addAction("🖨 Паспорта всех ПК места…");
        QAction *printSoftListAction = menu.addAction("🖨 Список ПО места…");
        const bool canPrint = db.hasPermission("reports");
        printBlancAction->setEnabled(canPrint);
        printPassportsAction->setEnabled(canPrint && !pcIds.isEmpty());
        printSoftListAction->setEnabled(canPrint && !pcIds.isEmpty());

        QAction *selected = menu.exec(ui->treeView->viewport()->mapToGlobal(pos));
        if (selected == massSplit)
            massSplitPeriphery(itemId, pcIds);
        else if (selected == massMerge)
            massMergePeriphery(itemId, pcIds);
        else if (selected == placeRepairAction)
            openNewPlaceRepair(itemId);      // этап 9Б: заявка по объекту
        else if (selected == printBlancAction)
            printLocationBlanc(itemId);
        else if (selected == printPassportsAction)
            printLocationPassports(itemId);
        else if (selected == printSoftListAction)
            printLocationSoftwareList(itemId);
        else if (selected == massDelete) {
            QString idsError;
            const QStringList allIds =
                EquipmentOps::equipmentIdsForLocation(itemId, &idsError);
            if (!idsError.isEmpty()) {
                showError(tr("Не удалось собрать список техники места:\n%1")
                              .arg(idsError));
                return;
            }
            massDeleteEquipment(itemId, allIds);
        } else if (selected == deleteBranch) {
            deleteLocationBranch(itemId);
        }
    }
}

// ---------------------------------------------------------------------
// Этап 4: массовое отделение периферии у всех ПК места
// (аналог MassRazdelPerf / Re_PRN в цикле)
// ---------------------------------------------------------------------
void MainWindow::massSplitPeriphery(const QString &locationId,
                                    const QStringList &pcIds)
{
    // Разделение создаёт записи -> право equipment_add (аналог uLevelTehAdd).
    if (!requirePermission("equipment_add"))
        return;
    if (pcIds.isEmpty())
        return;

    // RAZDEL=0 в оригинале - отделяем всё перечисленное.
    const QStringList types = { "monitor", "printer", "scanner", "ups",
                                "keyboard", "mouse", "other" };

    const QString placeName = dbu::scalar(
        "SELECT name FROM locations WHERE id = ?", { locationId }).toString();
    const QMessageBox::StandardButton answer = QMessageBox::question(
        this, QStringLiteral("Отделение периферии (массово)"),
        QStringLiteral("Будет обработано ПК: %1.\n"
                       "Отделить периферию у всех ПК места <b>%2</b>\n"
                       "(включая вложенные локации)?")
            .arg(pcIds.size())
            .arg(placeName.isEmpty() ? locationId : placeName));
    if (answer != QMessageBox::Yes)
        return;

    QProgressDialog progress(QStringLiteral("Отделение периферии…"),
                             QStringLiteral("Отменить"),
                             0, pcIds.size(), this);
    progress.setWindowModality(Qt::WindowModal);
    progress.setMinimumDuration(0);
    progress.setWindowTitle(QStringLiteral("Массовое отделение периферии"));

    int created = 0;
    int skipped = 0;
    QStringList errors;
    for (int i = 0; i < pcIds.size(); ++i) {
        progress.setLabelText(QStringLiteral(
            "ПК %1 из %2…").arg(i + 1).arg(pcIds.size()));
        progress.setValue(i);
        if (progress.wasCanceled())
            break;

        const PeripheryOps::SplitResult r = PeripheryOps::split(pcIds.at(i), types);
        if (!r.ok) {
            errors << QStringLiteral("ПК %1: %2")
                .arg(pcIds.at(i), r.errors.join(QStringLiteral("; ")));
        } else {
            created += r.created;
            skipped += r.skipped;
        }
    }
    progress.setValue(pcIds.size());

    QString report = QStringLiteral(
        "Обработано ПК: %1.\nСоздано записей периферии: %2.\n"
        "Пропущено пустых строк: %3.")
        .arg(pcIds.size()).arg(created).arg(skipped);
    if (!errors.isEmpty())
        report += QStringLiteral("\n\nОшибки:\n%1").arg(errors.join(QStringLiteral("\n")));
    if (errors.isEmpty())
        QMessageBox::information(this, QStringLiteral("Отделение периферии"), report);
    else
        dbu::showError(this, report);

    m_treeModel->loadFromDatabase();
}

// ---------------------------------------------------------------------
// Этап 4: массовое объединение периферии у всех ПК места
// (аналог MassObedPerf / under_prn в цикле)
// ---------------------------------------------------------------------
void MainWindow::massMergePeriphery(const QString &locationId,
                                    const QStringList &pcIds)
{
    // Объединение удаляет записи-дети -> право equipment_delete (аналог
    // uLevelTehDel).
    if (!requirePermission("equipment_delete"))
        return;
    if (pcIds.isEmpty())
        return;

    const QString placeName = dbu::scalar(
        "SELECT name FROM locations WHERE id = ?", { locationId }).toString();
    const QMessageBox::StandardButton answer = QMessageBox::question(
        this, QStringLiteral("Объединение периферии (массово)"),
        QStringLiteral("Будет обработано ПК: %1.\n"
                       "Вернуть периферию всех ПК места <b>%2</b>\n"
                       "(включая вложенные локации) в комплектующие?")
            .arg(pcIds.size())
            .arg(placeName.isEmpty() ? locationId : placeName));
    if (answer != QMessageBox::Yes)
        return;

    QProgressDialog progress(QStringLiteral("Объединение периферии…"),
                             QStringLiteral("Отменить"),
                             0, pcIds.size(), this);
    progress.setWindowModality(Qt::WindowModal);
    progress.setMinimumDuration(0);
    progress.setWindowTitle(QStringLiteral("Массовое объединение периферии"));

    int merged = 0;
    int repairsMoved = 0;
    int notesMoved = 0;
    QStringList errors;
    for (int i = 0; i < pcIds.size(); ++i) {
        progress.setLabelText(QStringLiteral(
            "ПК %1 из %2…").arg(i + 1).arg(pcIds.size()));
        progress.setValue(i);
        if (progress.wasCanceled())
            break;

        const PeripheryOps::MergeResult r = PeripheryOps::merge(pcIds.at(i));
        if (!r.ok) {
            // Периферии нет в массовой операции - не ошибка.
            if (r.errors.size() == 1 &&
                r.errors.first().contains(QStringLiteral("Подключённой периферии нет")))
                continue;
            errors << QStringLiteral("ПК %1: %2")
                .arg(pcIds.at(i), r.errors.join(QStringLiteral("; ")));
        } else {
            merged += r.merged;
            repairsMoved += r.repairsMoved;
            notesMoved += r.notesMoved;
        }
    }
    progress.setValue(pcIds.size());

    QString report = QStringLiteral(
        "Обработано ПК: %1.\nВозвращено устройств: %2.\n"
        "Перепривязано ремонтов: %3, заметок: %4.")
        .arg(pcIds.size()).arg(merged).arg(repairsMoved).arg(notesMoved);
    if (!errors.isEmpty())
        report += QStringLiteral("\n\nОшибки:\n%1").arg(errors.join(QStringLiteral("\n")));
    if (errors.isEmpty())
        QMessageBox::information(this, QStringLiteral("Объединение периферии"), report);
    else
        dbu::showError(this, report);

    m_treeModel->loadFromDatabase();
}

// ---------------------------------------------------------------------
// Этап 5: Копия техники (CopyToolStripMenuItem, spec §22)
// ---------------------------------------------------------------------
void MainWindow::cloneEquipmentUi(const QString &equipmentId)
{
    // Копия создаёт новую запись -> право equipment_add (аналог uLevelTehAdd).
    if (!requirePermission("equipment_add"))
        return;
    if (equipmentId.isEmpty())
        return;

    // Имя источника для диалога: как в дереве - NET_NAME или PSEVDONIM.
    const QString srcName = dbu::scalar(QStringLiteral(
        "SELECT COALESCE(NULLIF(TRIM(network_name), ''), "
        "                NULLIF(TRIM(alias), ''), model) "
        "FROM equipment WHERE id = ?"), { equipmentId }).toString();

    // Спека §22: пустой клон - серийники/лицензии/№№ пломб/чеки очищаются;
    // инвентарный № (INV_NO_SYSTEM, инвентарь по необходимости) в legacy
    // НЕ очищался -> по умолчанию чекбокс выключен.
    QDialog dlg(this);
    dlg.setWindowTitle(QStringLiteral("📋 Копия техники"));
    QVBoxLayout *lay = new QVBoxLayout(&dlg);
    QLabel *title = new QLabel(
        QStringLiteral("Создать копию <b>%1</b>?\nКопия появится в том же месте,"
                       " без связи с оригиналом (PCL = NULL).")
            .arg(srcName.isEmpty() ? equipmentId : srcName), &dlg);
    title->setWordWrap(true);
    lay->addWidget(title);

    QCheckBox *clearSerials = new QCheckBox(
        QStringLiteral("Очистить серийные/лицензионные №№ (запись и комплектующие)"),
        &dlg);
    clearSerials->setChecked(true);
    lay->addWidget(clearSerials);

    QCheckBox *clearInventory = new QCheckBox(
        QStringLiteral("Очистить инвентарный №"), &dlg);
    lay->addWidget(clearInventory);

    QCheckBox *cloneComponents = new QCheckBox(
        QStringLiteral("Клонировать комплектующие"), &dlg);
    cloneComponents->setChecked(true);
    lay->addWidget(cloneComponents);

    QLabel *note = new QLabel(tr(
        "№№ пломб, даты пломбировки и №№ счетов/чеков очищаются всегда (как в legacy).\n"
        "ПО, ремонты, движения, заметки, гарантии, пользователи и сетевые настройки\n"
        "не копируются."), &dlg);
    note->setWordWrap(true);
    QFont italic = note->font();
    italic.setItalic(true);
    note->setFont(italic);
    lay->addWidget(note);

    QDialogButtonBox *bb = new QDialogButtonBox(
        QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
    connect(bb, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(bb, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    lay->addWidget(bb);

    if (dlg.exec() != QDialog::Accepted)
        return;

    // Копия открывается в новой карточке - не теряем правки текущей.
    if (!confirmLeaveCurrentCard())
        return;

    EquipmentOps::CloneOptions opts;
    opts.clearSerials    = clearSerials->isChecked();
    opts.clearInventory  = clearInventory->isChecked();
    opts.cloneComponents = cloneComponents->isChecked();

    const EquipmentOps::CloneResult r = EquipmentOps::cloneEquipment(equipmentId, opts);
    if (!r.ok) {
        dbu::showError(this, r.report());
        return;
    }

    // TREE_REFRESH: перезагрузка дерева и открытие карточки клона.
    m_treeModel->loadFromDatabase();
    selectTreeEquipmentById(r.newId);
    loadEquipmentData(r.newId);
    ui->infoPlaceholder->setVisible(false);
    ui->scrollArea->setVisible(true);
    ui->tabWidget->setCurrentWidget(ui->infoTab);
    updateStatsCounters(m_currentLocationId);

    QMessageBox::information(this, QStringLiteral("Копия техники"), r.report());
}

// ---------------------------------------------------------------------
// Этап 5: Полное удаление техники (DELETE -> REMOVE_TEHN, spec §20)
// ---------------------------------------------------------------------
void MainWindow::deleteEquipmentFully(const QString &equipmentId)
{
    if (!requirePermission("equipment_delete"))  // uLevelTehDel
        return;
    if (equipmentId.isEmpty())
        return;

    QString countError;
    const EquipmentOps::DeepDeleteCounts c =
        EquipmentOps::countRefs(equipmentId, &countError);
    if (!countError.isEmpty()) {
        showError(tr("Не удалось подсчитать связи техники:\n%1").arg(countError));
        return;
    }

    // Реквизиты записи (шапка диалога).
    DbQuery head = dbu::select(QStringLiteral(
        "SELECT COALESCE(NULLIF(TRIM(network_name), ''), "
        "                NULLIF(TRIM(alias), ''), model), model "
        "FROM equipment WHERE id = ?"), { equipmentId });
    QString equipName = equipmentId;
    if (head.next() && !head.value(0).toString().isEmpty())
        equipName = head.value(0).toString();

    QString text = QStringLiteral(
        "<b>%1</b>\n\nБудут удалены ВСЕ связанные данные:\n"
        "• комплектующих: %2\n"
        "• сетевых: интерфейсов %3, портов %4, PCI-устройств %5\n"
        "• записей ПО: %6, пользователей: %7\n"
        "• заметок: %8, ремонтов: %9 (запчастей %10, событий %11)\n"
        "• движений: %12, гарантий: %13, записей ТО: %14\n"
        "• планов ППР: %15, напоминаний: %16, вложений: %17\n"
        "Документы останутся, связь с техникой будет потеряна (NULL):\n"
        "строк инвентаризаций: %18, линий кабельного журнала: %19\n"
        "Всего связей: %20")
        .arg(equipName)
        .arg(c.components).arg(c.networkInterfaces).arg(c.networkPorts)
        .arg(c.equipmentPci).arg(c.software).arg(c.users)
        .arg(c.notes).arg(c.repairs).arg(c.repairParts).arg(c.repairEvents)
        .arg(c.movements).arg(c.guarantees).arg(c.maintenance)
        .arg(c.maintenancePlan).arg(c.reminders).arg(c.attachments)
        .arg(c.inventoryLines)
        .arg(c.cableLines).arg(c.total());

    QMessageBox box(QMessageBox::Warning, QStringLiteral("🗑 Полное удаление техники"),
                    text, QMessageBox::NoButton, this);
    box.setInformativeText(tr("Действие необратимо. Удалить запись полностью?"));
    box.setStandardButtons(QMessageBox::Yes | QMessageBox::Cancel);
    box.setDefaultButton(QMessageBox::Cancel);

    if (c.children > 0) {
        // Дети-периферия: дефолт - НЕ удалять, а оставить на месте
        // (отвязка, VB REMOVE_TEHN периферию не трогал).
        QCheckBox *alsoChildren = new QCheckBox(
            tr("Также удалить подключённую периферию (%1 шт.)")
                .arg(c.children));
        alsoChildren->setChecked(false);
        box.setCheckBox(alsoChildren);
    }

    if (box.exec() != QMessageBox::Yes)
        return;

    EquipmentOps::DeepDeleteOptions opts;
    if (box.checkBox())
        opts.deleteChildren = box.checkBox()->isChecked();

    const EquipmentOps::DeepDeleteResult r =
        EquipmentOps::deepDelete(equipmentId, opts);

    // Обновляем интерфейс в любом случае (запись может исчезнуть из БД).
    m_treeModel->loadFromDatabase();
    updateStatsCounters(m_currentLocationId);
    if (m_currentEquipmentId == equipmentId)
        clearEquipmentForm();

    if (r.ok)
        QMessageBox::information(this, QStringLiteral("Полное удаление техники"),
                                 r.report());
    else
        dbu::showError(this, r.report());
}

// ---------------------------------------------------------------------
// Этап 5: массовое удаление техники по месту (mnuDeltoBranch, spec §20)
// ---------------------------------------------------------------------
void MainWindow::massDeleteEquipment(const QString &locationId,
                                     const QStringList &ids)
{
    if (!requirePermission("equipment_delete"))  // uLevelTehDel
        return;
    if (ids.isEmpty()) {
        QMessageBox::information(this, QStringLiteral("Массовое удаление"),
            QStringLiteral("Техники на месте нет."));
        return;
    }

    const QString placeName = dbu::scalar(
        "SELECT name FROM locations WHERE id = ?", { locationId }).toString();
    const QMessageBox::StandardButton answer = QMessageBox::question(
        this, QStringLiteral("Массовое удаление техники"),
        QStringLiteral("Будет ПОЛНОСТЬЮ удалена техника места <b>%1</b>:\n"
                       "%2 шт. (рекурсивно по локациям и контейнерам,\n"
                       "включая списанную и подключённую периферию).\n\n"
                       "Действие необратимо. Продолжить?")
            .arg(placeName.isEmpty() ? locationId : placeName,
                 ids.size()));
    if (answer != QMessageBox::Yes)
        return;

    QProgressDialog progress(QStringLiteral("Удаление техники…"),
                             QStringLiteral("Отменить"),
                             0, ids.size(), this);
    progress.setWindowModality(Qt::WindowModal);
    progress.setMinimumDuration(0);
    progress.setWindowTitle(QStringLiteral("Массовое удаление техники"));

    int deleted = 0;
    int goneAlready = 0;
    QStringList errors;
    for (int i = 0; i < ids.size(); ++i) {
        progress.setLabelText(QStringLiteral(
            "Удаление %1 из %2…").arg(i + 1).arg(ids.size()));
        progress.setValue(i);
        if (progress.wasCanceled())
            break;

        // Дети-периферия удаляются вместе с хозяином (массовая зачистка).
        EquipmentOps::DeepDeleteOptions opts;
        opts.deleteChildren = true;
        const EquipmentOps::DeepDeleteResult r =
            EquipmentOps::deepDelete(ids.at(i), opts);
        if (r.ok) {
            if (r.alreadyGone)
                ++goneAlready;
            else
                ++deleted;
        } else {
            errors << QStringLiteral("id %1: %2")
                .arg(ids.at(i), r.errors.join(QStringLiteral("; ")));
        }
    }
    progress.setValue(ids.size());

    QString report = QStringLiteral(
        "Удалено записей техники: %1.\nПропущено (уже удалены): %2.")
        .arg(deleted).arg(goneAlready);
    if (!errors.isEmpty())
        report += QStringLiteral("\n\nОшибки:\n%1").arg(errors.join(QStringLiteral("\n")));
    if (errors.isEmpty())
        QMessageBox::information(this, QStringLiteral("Массовое удаление техники"), report);
    else
        dbu::showError(this, report);

    m_treeModel->loadFromDatabase();
    updateStatsCounters(locationId);
}

// ---------------------------------------------------------------------
// Этап 5: удаление пустого места (DeleteBranche -> RemoveBrainch/
// RemoveDepartment/RemoveOffice, spec §20 п.5)
// ---------------------------------------------------------------------
void MainWindow::deleteLocationBranch(const QString &locationId)
{
    if (!requirePermission("dictionaries_admin"))
        return;

    // Сначала проверяем существование самой локации: пустой лист (без
    // вложенных мест и контейнеров) - нормальный кандидат на удаление.
    DbQuery locQuery = dbu::select(
        QStringLiteral("SELECT name FROM locations WHERE id = ?"), { locationId });
    if (locQuery.lastError().isValid()) {
        showError(tr("Не удалось прочитать место:\n%1")
                      .arg(locQuery.lastError().text()));
        return;
    }
    if (!locQuery.next()) {
        QMessageBox::warning(this, QStringLiteral("Удаление места"),
            QStringLiteral("Место <b>%1</b> не найдено.").arg(locationId));
        return;
    }

    QString contentError;
    const EquipmentOps::LocationContent c =
        EquipmentOps::countLocationContent(locationId, &contentError);
    if (!contentError.isEmpty()) {
        showError(tr("Не удалось оценить содержимое места:\n%1").arg(contentError));
        return;
    }

    const QString placeName = locQuery.value(0).toString();
    const QString displayName = placeName.isEmpty() ? locationId : placeName;

    // Требование DeleteBranche: в узле и в СЕЙ поддереве нет техники.
    if (c.equipment > 0) {
        QMessageBox::warning(this, QStringLiteral("Удаление места"),
            QStringLiteral("Нельзя удалить место <b>%1</b>:\n"
                           "в нём и во вложенных местах находится техника (%2 шт., "
                           "включая лежащую в контейнерах).\n"
                           "Сначала переместите или удалите её.")
                .arg(displayName).arg(c.equipment));
        return;
    }

    // Полочки/этажи: пустые вложенные места удаляются вместе с узлом.
    // Одиночное пустое место (лист) тоже можно удалить - спрашиваем без
    // строки про вложенные места/контейнеры.
    const QString questionText =
        (c.subLocations == 0 && c.containers == 0)
            ? QStringLiteral("Удалить место <b>%1</b>?")
                  .arg(displayName)
            : QStringLiteral("Удалить место <b>%1</b>?\n\n"
                             "Будут удалены: вложенных пустых мест - %2, контейнеров - %3.")
                  .arg(displayName).arg(c.subLocations).arg(c.containers);
    const QMessageBox::StandardButton answer = QMessageBox::question(
        this, QStringLiteral("Удаление места"), questionText,
        QMessageBox::Yes | QMessageBox::No);
    if (answer != QMessageBox::Yes)
        return;

    QString error;
    int deletedLocations = 0;
    if (!EquipmentOps::deleteEmptyLocation(locationId, &error, &deletedLocations)) {
        dbu::showError(this, QStringLiteral("Не удалось удалить место:\n%1").arg(error));
        return;
    }

    m_treeModel->loadFromDatabase();
    loadEquipmentComboBoxes();
    updateStatsCounters(m_currentLocationId);
    if (m_currentLocationId == locationId) {
        m_currentLocationId.clear();
        if (m_placeInfoWidget)
            m_placeInfoWidget->setLocationId(QString());
    }
    QMessageBox::information(this, QStringLiteral("Удаление места"),
        QStringLiteral("Удалено локаций: %1.").arg(deletedLocations));
}

// ---------------------------------------------------------------------
// Этап 12Б: обновить одиночную карточку из ini-отчёта AIDA/Everest
// (контекстное меню узла техники: Обновить из AIDA.ini...).
// Право equipment_edit проверено вызывающим кодом (пунк меню).
// Стартовый каталог диалога - app_config aida_path (этап 11А).
// ---------------------------------------------------------------------
void MainWindow::updateEquipmentFromAidaIni(const QString &equipmentId)
{
    if (equipmentId.isEmpty())
        return;

    QString startDir = DatabaseManager::instance()
                           .configValue(QStringLiteral("aida_path"));
    if (startDir.isEmpty())
        startDir = QDir::homePath();

    const QString path = QFileDialog::getOpenFileName(
        this, QStringLiteral("Отчёт AIDA/Everest (.ini)"), startDir,
        QStringLiteral("Отчёты AIDA (*.ini);;Все файлы (*.*)"));
    if (path.isEmpty())
        return;

    QString parseError;
    const AidaImport::Snapshot snap = AidaImport::parse(path, parseError);
    if (!parseError.isEmpty()) {
        showError(QStringLiteral("Не удалось разобрать отчёт:\n%1").arg(parseError));
        return;
    }

    // После применения изменений карточка перезагружается из БД -
    // сначала выясняем судьбу несохранённых правок текущей карточки.
    if (!confirmLeaveCurrentCard())
        return;

    const AidaImport::ApplyResult r = AidaImport::apply(snap, equipmentId);
    if (!r.ok) {
        showError(QStringLiteral("Ошибка обновления:\n%1").arg(r.error));
        return;
    }

    if (r.changed) {
        // Обновить карточку и дерево.
        m_treeModel->loadFromDatabase();
        loadEquipmentData(equipmentId);
        ui->tabWidget->setCurrentWidget(ui->infoTab);
        QMessageBox::information(
            this, QStringLiteral("Импорт из AIDA"),
            QStringLiteral("Карточка обновлена из отчёта %1\n\n"
                           "Обновлено полей: %2, компонентов добавлено: %3 "
                           "(без изменений: %4)")
                .arg(QFileInfo(path).fileName())
                .arg(r.updated).arg(r.inserted).arg(r.skipped));
    } else {
        QMessageBox::information(
            this, QStringLiteral("Импорт из AIDA"),
            QStringLiteral("Изменений нет (%1).")
                .arg(QFileInfo(path).fileName()));
    }
}

// ---------------------------------------------------------------------
// Этап 5: выделение узла техники в дереве (после Копии техники)
// ---------------------------------------------------------------------
bool MainWindow::selectTreeEquipmentById(const QString &equipmentId)
{
    if (equipmentId.isEmpty() || !ui || !ui->treeView || !m_treeProxy)
        return false;

    // Поиск в прокси-модели (порядок/фильтр отображаются именно из неё).
    std::function<bool(const QModelIndex &)> walk =
        [&](const QModelIndex &parent) -> bool {
        const int rows = m_treeProxy->rowCount(parent);
        for (int i = 0; i < rows; ++i) {
            const QModelIndex idx = m_treeProxy->index(i, 0, parent);
            if (idx.data(Qt::UserRole).toString() == equipmentId &&
                idx.data(Qt::UserRole + 1).toString() == QStringLiteral("equipment")) {
                // предки идут до узла - раскрываем цепочку,
                // иначе выбор невидим внутри свёрнутых уровней.
                for (QModelIndex p = idx.parent(); p.isValid(); p = p.parent())
                    ui->treeView->expand(p);
                ui->treeView->setCurrentIndex(idx);
                ui->treeView->scrollTo(idx, QAbstractItemView::EnsureVisible);
                return true;
            }
            if (walk(idx))
                return true;
        }
        return false;
    };
    const bool found = walk(QModelIndex());
    if (found) {
        m_lastAcceptedTreeNodeId = equipmentId;
        ui->treeView->expand(ui->treeView->currentIndex());
    }
    return found;
}

// ---------------------------------------------------------------------
// Этап 18 (user п.6): при выходе - последний узел дерева в QSettings
// (конфигурационный файл Squee&Dragon/basecomp.conf), при входе -
// курсор автоматически возврат на него (СВТ/отдел/этаж/здание...).
// ---------------------------------------------------------------------
void MainWindow::closeEvent(QCloseEvent *event)
{
    if (!confirmLeaveCurrentCard()) {
        event->ignore();
        return;
    }
    if (ui && ui->treeView) {
        const QModelIndex cur = ui->treeView->currentIndex();
        const QString nodeId =
            cur.data(Qt::UserRole).toString().trimmed();
        QSettings().setValue(QStringLiteral("tree/lastNodeId"), nodeId);
    }
    QMainWindow::closeEvent(event);
}

bool MainWindow::selectTreeAnyNodeById(const QString &nodeId)
{
    if (nodeId.isEmpty() || !ui || !ui->treeView || !m_treeProxy)
        return false;

    // Ленивая загрузка: догружаем только цепочку предков выбранного узла
    // (одну ветку), а не всё дерево.
    QModelIndex idx;
    if (m_treeModel) {
        const QModelIndex src = m_treeModel->ensureItemLoaded(nodeId);
        if (src.isValid())
            idx = m_treeProxy->mapFromSource(src);
    }

    // Запасной путь: узел уже был загружен, но прокси его скрывает/иначе
    // сопоставляет - ищем обходом (как раньше).
    if (!idx.isValid()) {
        std::function<bool(const QModelIndex &)> walk =
            [&](const QModelIndex &parent) -> bool {
            const int rows = m_treeProxy->rowCount(parent);
            for (int i = 0; i < rows; ++i) {
                const QModelIndex child = m_treeProxy->index(i, 0, parent);
                if (child.data(Qt::UserRole).toString() == nodeId) {
                    idx = child;
                    return true;
                }
                if (walk(child))
                    return true;
            }
            return false;
        };
        walk(QModelIndex());
    }

    if (!idx.isValid())
        return false;

    for (QModelIndex p = idx.parent(); p.isValid(); p = p.parent())
        ui->treeView->expand(p);
    ui->treeView->setCurrentIndex(idx);
    ui->treeView->scrollTo(idx, QAbstractItemView::EnsureVisible);
    // Показываем содержимое выбранного узла (его ветку), как и раньше.
    ui->treeView->expand(idx);
    ui->treeView->scrollTo(idx, QAbstractItemView::EnsureVisible);
    m_lastAcceptedTreeNodeId = nodeId;
    return true;
}

void MainWindow::restoreLastTreeSelection()
{
    if (!ui || !ui->treeView)
        return;
    const QString nodeId = QSettings()
        .value(QStringLiteral("tree/lastNodeId")).toString().trimmed();
    if (nodeId.isEmpty())
        return;
    selectTreeAnyNodeById(nodeId);
}

// ---------------------------------------------------------------------
// Сохранение состояния дерева при перезагрузках.
// beginResetModel() сбрасывает раскрытие узлов и выбор; модель сообщает
// о перезагрузке сигналами reloadStarted/reloadFinished, а дерево между
// ними запоминает и восстанавливает раскрытые узлы (по IdRole) и выбор.
// ---------------------------------------------------------------------
void MainWindow::captureTreeExpandState()
{
    if (ui && ui->treeView)
        m_treeExpandedIds = TreeExpandState::captureExpanded(ui->treeView,
                                                            &m_treeCurrentId);
}

void MainWindow::restoreTreeExpandState()
{
    if (!ui || !ui->treeView)
        return;
    const QString wantId = m_treeCurrentId;
    m_treeCurrentId.clear();

    // После перезагрузки ветви снова отложены. Догружаем только те, что
    // были раскрыты (плюс путь к текущему узлу), затем восстанавливаем вид.
    if (m_treeModel) {
        for (const QString &id : m_treeExpandedIds) {
            if (!id.isEmpty())
                m_treeModel->ensureItemLoaded(id);
        }
        if (!wantId.isEmpty())
            m_treeModel->ensureItemLoaded(wantId);
    }

    TreeExpandState::restore(ui->treeView, m_treeExpandedIds, wantId);
}

void MainWindow::onResponsibleComboChanged(int index)
{
    // Этап 16: телефон выбранного ответственного
    // подтягивается из справочника. Ручной ввод не затирается:
    // заменяем пустое поле либо значение, авто-подтянутое для
    // ПРЕДЫДУЩЕГО ответственного.
    if (!ui || !ui->responsibleCombo || m_isLoading || m_cardRestoreActive
        || index <= 0 || !m_telephoneEdit)
        return;
    const QVariant phoneData =
        ui->responsibleCombo->itemData(index, Qt::UserRole + 1);
    const QString phone = phoneData.isValid()
                              ? phoneData.toString().trimmed()
                              : QString();
    if (phone.isEmpty()) {
        m_lastAutoPhone.clear();
        return;
    }
    const QString current = m_telephoneEdit->text().trimmed();
    if (current.isEmpty() || current == m_lastAutoPhone) {
        m_telephoneEdit->setText(phone);
        m_lastAutoPhone = phone;
    }
}

void MainWindow::updateOsAntivirusVisibility(bool show)
{
    // Этап 16: ОС и антивирус - только у АРМ/сервер/
    // ноутбук (категория pc покрывает АРМ и ноутбуки, server - серверы).
    if (m_osLabel)
        m_osLabel->setVisible(show);
    if (m_osCombo)
        m_osCombo->setVisible(show);
    if (m_antivirusLabel)
        m_antivirusLabel->setVisible(show);
    if (m_antivirusEdit)
        m_antivirusEdit->setVisible(show);
}

// ---------------------------------------------------------------------
// Контроль несохранённых изменений карточки техники.
// Сравниваем снимок всех полей, которые сохраняет глобальная кнопка
// Сохранить (включая поля активной класс-карточки), со снимком,
// сделанным после загрузки/очистки/успешного сохранения. Это не требует
// подключения к десяткам сигналов и ловит любые изменения, в том числе
// вставку из буфера и выбор из выпадающих списков.
// ---------------------------------------------------------------------
QStringList MainWindow::cardStateSnapshot() const
{
    QStringList state;
    if (!ui)
        return state;

    const auto add = [&state](const char *key, const QString &value) {
        state << QString::fromLatin1(key) << value;
    };
    const auto addInt = [&add](const char *key, int value) {
        add(key, QString::number(value));
    };
    const auto addBool = [&add](const char *key, bool value) {
        add(key, value ? QStringLiteral("1") : QStringLiteral("0"));
    };
    const auto addDouble = [&add](const char *key, double value) {
        add(key, QString::number(value, 'g', 17));
    };
    const auto addDate = [&add](const char *key, const QDateEdit *edit) {
        add(key, edit ? edit->date().toString(Qt::ISODate) : QString());
    };
    const auto addOptionalDate = [&addBool, &addDate](
                                     const char *key,
                                     const QCheckBox *check,
                                     const QDateEdit *edit) {
        const bool checked = check && check->isChecked();
        addBool(key, checked);
        if (checked)
            addDate(key, edit);
    };

    // Основные поля формы
    add("type.id", ui->typeCombo->currentData().toString());
    add("type.text", ui->typeCombo->currentText());
    add("status.id", ui->statusCombo->currentData().toString());
    add("status.text", ui->statusCombo->currentText());
    add("network_name", ui->networkNameEdit->text());
    add("location", ui->locationCombo->currentData().toString());
    add("container", ui->containerCombo->currentData().toString());
    add("responsible", ui->responsibleCombo->currentData().toString());
    add("mat_responsible", ui->matResponsibleCombo->currentData().toString());
    add("serial_number", ui->serialEdit->text());
    add("inventory_number", ui->inventoryEdit->text());
    add("nomenclature_number", ui->nomenclatureEdit->text());
    add("seal_number", ui->sealEdit->text());
    addDate("seal_date", ui->sealDateEdit);
    addDate("arrival_date", ui->arrivalDateEdit);
    add("invoice_number", ui->invoiceEdit->text());
    addDate("purchase_date", ui->purchaseDateEdit);
    add("supplier", ui->supplierCombo->currentData().toString());
    addBool("is_written_off", ui->writtenOffCheck->isChecked());

    // Учёт и эксплуатация
    if (m_categoryCombo)
        add("category", m_categoryCombo->currentData().toString());
    if (m_purposeEdit)
        add("purpose", m_purposeEdit->text());
    if (m_conditionCombo) {
        add("condition.data", m_conditionCombo->currentData().isValid()
                                 ? m_conditionCombo->currentData().toString()
                                 : QString());
        add("condition.text", m_conditionCombo->currentText());
    }
    if (m_priceSpin)
        addDouble("price", m_priceSpin->value());
    if (m_bookValueSpin)
        addDouble("book_value", m_bookValueSpin->value());
    if (m_osCombo)
        add("os", m_osCombo->currentText().trimmed());
    if (m_antivirusEdit)
        add("antivirus", m_antivirusEdit->text());
    addOptionalDate("warranty_until", m_warrantyCheck, m_warrantyDateEdit);
    if (m_barcodeEdit)
        add("barcode", m_barcodeEdit->text());
    if (m_partNumberEdit)
        add("part_number", m_partNumberEdit->text());
    if (m_pageCounterSpin)
        addInt("page_counter", m_pageCounterSpin->value());
    if (m_pagesPrintedSpin)
        addInt("pages_printed", m_pagesPrintedSpin->value());
    if (m_notesEdit)
        add("notes", m_notesEdit->toPlainText());
    addOptionalDate("last_inventory_date", m_lastInventoryCheck,
                    m_lastInventoryDateEdit);

    // Legacy-поля (этап 3а)
    if (m_aliasEdit)
        add("alias", m_aliasEdit->text());
    add("legacy_type_tag", m_legacyTypeTag);
    if (m_telephoneEdit)
        add("telephone", m_telephoneEdit->text());
    addOptionalDate("invoice_date", m_invoiceDateCheck, m_invoiceDateEdit);
    if (m_requestRefEdit)
        add("request_ref", m_requestRefEdit->text());
    if (m_ndsCombo)
        add("nds_rate", m_ndsCombo->currentText().trimmed());
    addOptionalDate("write_off_date", m_writeOffDateCheck,
                    m_writeOffDateEdit);
    addOptionalDate("off_balance_date", m_offBalanceDateCheck,
                    m_offBalanceDateEdit);
    if (m_offBalanceCheck)
        addBool("is_off_balance", m_offBalanceCheck->isChecked());
    if (m_notWorkingCheck)
        addBool("is_not_working", m_notWorkingCheck->isChecked());
    if (m_warrantyScopeCombo)
        add("warranty_scope", m_warrantyScopeCombo->currentData().toString());
    if (m_biosVersionEdit)
        add("bios_version", m_biosVersionEdit->text());
    addOptionalDate("bios_date", m_biosDateCheck, m_biosDateEdit);
    if (m_socketEdit)
        add("socket", m_socketEdit->text());
    if (m_systemModelEdit)
        add("system_model", m_systemModelEdit->text());
    if (m_systemManufacturerEdit)
        add("system_manufacturer", m_systemManufacturerEdit->text());
    if (m_photoPathEdit)
        add("photo_path", m_photoPathEdit->text());
    if (m_widthMmSpin)
        addInt("width_mm", m_widthMmSpin->value());
    if (m_heightMmSpin)
        addInt("height_mm", m_heightMmSpin->value());
    if (m_depthMmSpin)
        addInt("depth_mm", m_depthMmSpin->value());
    if (m_mountTypeCombo)
        add("mount_type", m_mountTypeCombo->currentData().toString());

    // Поля активной класс-карточки, сохраняемые глобальной кнопкой.
    if (m_currentComponentsWidget == m_printerWidget && m_printerWidget) {
        add("card", QStringLiteral("printer"));
        add("card.model", m_printerWidget->currentModelText());
        add("card.network_name", m_printerWidget->networkNameText());
        addInt("card.page_counter", m_printerWidget->pageCounterValue());
        addInt("card.pages_printed", m_printerWidget->pagesPrintedValue());
        add("card.notes", m_printerWidget->notesText());
        addBool("card.snmp_enabled", m_printerWidget->snmpEnabled());
        add("card.snmp_community", m_printerWidget->snmpCommunity());
    } else if (m_currentComponentsWidget == m_netDeviceWidget
               && m_netDeviceWidget) {
        add("card", QStringLiteral("net"));
        add("card.model", m_netDeviceWidget->currentModelText());
        addBool("card.snmp_enabled", m_netDeviceWidget->snmpEnabled());
        add("card.snmp_community", m_netDeviceWidget->snmpCommunity());
    } else if (m_currentComponentsWidget == m_otherDeviceWidget
               && m_otherDeviceWidget) {
        add("card", QStringLiteral("other"));
        add("card.model", m_otherDeviceWidget->currentModelText());
        addBool("card.snmp_enabled", m_otherDeviceWidget->snmpEnabled());
        add("card.snmp_community", m_otherDeviceWidget->snmpCommunity());
    } else {
        add("card", QStringLiteral("none"));
    }

    return state;
}

void MainWindow::captureCardBaseline()
{
    m_cardBaseline = cardStateSnapshot();
    m_cardBaselineValid = true;
}

bool MainWindow::isPlacePageActive() const
{
    return ui && ui->rightPagesStack && m_placeInfoWidget
           && ui->rightPagesStack->currentWidget() == m_placeInfoWidget;
}

bool MainWindow::isContainerPageActive() const
{
    return ui && ui->rightPagesStack && m_containerRackWidget
           && ui->rightPagesStack->currentWidget() == m_containerRackWidget;
}

bool MainWindow::isEquipmentCardActive() const
{
    if (!ui || !ui->rightPagesStack || !ui->cardPage)
        return false;
    if (ui->rightPagesStack->currentWidget() != ui->cardPage)
        return false;
    // Открытая существующая карточка: scrollArea лежит на вкладке
		// Информация и не виден, когда активна другая вкладка (например,
		// Состав ТС), поэтому проверяем именно открытую карточку, а не
    // видимость вкладки.
    if (!m_currentEquipmentId.isEmpty())
        return true;
    // Новая ещё не сохранённая карточка: placeholder скрыт, форма показана.
    return ui->infoPlaceholder && !ui->infoPlaceholder->isVisible();
}

void MainWindow::setContainerMode(bool enabled)
{
    if (m_containerMode == enabled)
        return;
    m_containerMode = enabled;
    updateCardVisibility();
}

bool MainWindow::hasUnsavedChanges() const
{
    if (isContainerPageActive())
        return false; // раскладка стойки сохраняется сразу при изменении
    if (isPlacePageActive() && m_placeInfoWidget)
        return m_placeInfoWidget->hasUnsavedChanges();
    if (!m_cardBaselineValid)
        return false;
    return cardStateSnapshot() != m_cardBaseline;
}

bool MainWindow::confirmLeaveCurrentCard()
{
    if (!hasUnsavedChanges())
        return true;

    const bool placeActive = isPlacePageActive();
    QMessageBox box(this);
    box.setIcon(QMessageBox::Question);
    box.setWindowTitle(QStringLiteral("Несохранённые изменения"));
    box.setText(placeActive
                    ? QStringLiteral("В свойствах объекта есть несохранённые изменения.")
                    : QStringLiteral("В карточке есть несохранённые изменения."));
    box.setInformativeText(
        QStringLiteral("Сохранить изменения перед переходом к другому "
                       "объекту учёта?"));
    QPushButton *saveButton =
        box.addButton(QStringLiteral("Сохранить"), QMessageBox::AcceptRole);
    QPushButton *discardButton =
        box.addButton(QStringLiteral("Не сохранять"),
                      QMessageBox::DestructiveRole);
    QPushButton *cancelButton =
        box.addButton(QStringLiteral("Отмена"), QMessageBox::RejectRole);
    box.setDefaultButton(saveButton);
    box.setEscapeButton(cancelButton);
    box.exec();
    Q_UNUSED(discardButton);

    const QAbstractButton *clicked = box.clickedButton();
    if (!clicked || clicked == cancelButton)
        return false;
    if (clicked == saveButton) {
        if (placeActive && m_placeInfoWidget)
            m_placeInfoWidget->saveChanges();
        else
            onSaveEquipment();
        // Сохранение могло не пройти валидацию или запрос к БД -
        // тогда переход отменяется, а форма остаётся открытой.
        return !hasUnsavedChanges();
    }
		// Не сохранять: вызывающий код сейчас загрузит другой объект.
    return true;
}

QModelIndex MainWindow::findTreeIndexById(const QString &nodeId)
{
    if (nodeId.isEmpty() || !ui || !ui->treeView || !m_treeModel || !m_treeProxy)
        return QModelIndex();

    QModelIndex idx;
    const QModelIndex src = m_treeModel->ensureItemLoaded(nodeId);
    if (src.isValid())
        idx = m_treeProxy->mapFromSource(src);
    if (idx.isValid())
        return idx;

    std::function<bool(const QModelIndex &)> walk =
        [&](const QModelIndex &parent) -> bool {
        const int rows = m_treeProxy->rowCount(parent);
        for (int i = 0; i < rows; ++i) {
            const QModelIndex child = m_treeProxy->index(i, 0, parent);
            if (child.data(Qt::UserRole).toString() == nodeId) {
                idx = child;
                return true;
            }
            if (walk(child))
                return true;
        }
        return false;
    };
    walk(QModelIndex());
    return idx;
}

void MainWindow::selectTreeNodeById(const QString &nodeId)
{
    if (!ui || !ui->treeView)
        return;
    const QModelIndex idx = findTreeIndexById(nodeId);
    if (!idx.isValid())
        return;

    for (QModelIndex p = idx.parent(); p.isValid(); p = p.parent())
        ui->treeView->expand(p);
    if (QItemSelectionModel *selection = ui->treeView->selectionModel()) {
        selection->setCurrentIndex(
            idx, QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
    } else {
        ui->treeView->setCurrentIndex(idx);
    }
    ui->treeView->scrollTo(idx, QAbstractItemView::EnsureVisible);
}

// Слоты дерева
void MainWindow::onTreeViewClicked(const QModelIndex &index)
{
    if (!index.isValid()) return;

    QString itemType = index.data(Qt::UserRole + 1).toString();
    QString itemId = index.data(Qt::UserRole).toString();
    QString itemName = index.data(Qt::DisplayRole).toString();

    qDebug() << "Clicked:" << itemType << itemId << itemName; // Отладка

    // Комната-родитель для блока Статистика: вычисляем по исходному
    // индексу до возможного сохранения/перезагрузки модели дерева.
    QString parentRoomId;
    if (itemType == QLatin1String("equipment")) {
        const QModelIndex parent = index.parent();
        if (parent.isValid()
            && parent.data(Qt::UserRole + 1).toString()
                   == QLatin1String("room")) {
            parentRoomId = parent.data(Qt::UserRole).toString();
        }
    }

    // Переход к другому объекту учёта при несохранённых изменениях:
    // спрашиваем, сохранить ли их. Отмена возвращает выделение дерева
    // на прежний узел, карточка остаётся открытой без изменений.
    const bool isPlaceType =
        (itemType == QLatin1String("territory")   ||
         itemType == QLatin1String("building")    ||
         itemType == QLatin1String("floor")       ||
         itemType == QLatin1String("room")        ||
         itemType == QLatin1String("department")  ||
         itemType == QLatin1String("warehouse"));
    const bool sameOpenEquipment =
        itemType == QLatin1String("equipment")
        && !m_currentEquipmentId.isEmpty()
        && itemId == m_currentEquipmentId
        && isEquipmentCardActive();
    const bool sameOpenPlace =
        isPlaceType && isPlacePageActive()
        && !m_currentLocationId.isEmpty()
        && itemId == m_currentLocationId;
    const bool sameOpen = sameOpenEquipment || sameOpenPlace;
    if (sameOpen) {
        if (hasUnsavedChanges()) {
            // Повторный клик по уже открытому объекту не должен затирать
            // несохранённые правки.
            m_lastAcceptedTreeNodeId = itemId;
            return;
        }
    } else if (!confirmLeaveCurrentCard()) {
        if (!m_lastAcceptedTreeNodeId.isEmpty())
            selectTreeNodeById(m_lastAcceptedTreeNodeId);
        return;
    }

    // Подтверждение могло сохранить форму и перезагрузить модель
    // дерева - индекс из старой модели уже недействителен, поэтому
    // восстанавливаем выделение по id узла.
    if (!sameOpen && !itemId.isEmpty()) {
        selectTreeNodeById(itemId);
        m_lastAcceptedTreeNodeId = itemId;
    } else if (sameOpen) {
        m_lastAcceptedTreeNodeId = itemId;
    }

    // Локация для блока Статистика: комната-родитель для техники,
    // сам узел для узлов-мест; пусто - счёт по всей БД.
    QString statsLocationId;

    if (itemType == "equipment") {
        // Загружаем данные техники
        loadEquipmentData(itemId);

        // Показываем редактор, скрываем placeholder
        ui->infoPlaceholder->setVisible(false);
        ui->scrollArea->setVisible(true);
        ui->tabWidget->setCurrentIndex(0);

        // Статистика по комнате-родителю (если узел-родитель - комната).
        statsLocationId = parentRoomId;
    } else if (itemType == "territory") {
        clearEquipmentForm();
        ui->infoPlaceholder->setVisible(true);
        ui->scrollArea->setVisible(false);
        ui->infoPlaceholder->setText(QString("🌍 %1\n\nВыберите здание или технику").arg(itemName));

        // Статистика по территории (включая вложенные здания).
        statsLocationId = itemId;
    } else if (itemType == "building") {
        clearEquipmentForm();
        ui->infoPlaceholder->setVisible(true);
        ui->scrollArea->setVisible(false);
        ui->infoPlaceholder->setText(QString("🏢 %1\n\nВыберите технику для просмотра или нажмите <b>Добавить</b>").arg(itemName));

        // Статистика по выбранному зданию (в т.ч. вложенные кабинет/этажи).
        statsLocationId = itemId;
    } else if (itemType == "floor") {
        clearEquipmentForm();
        ui->infoPlaceholder->setVisible(true);
        ui->scrollArea->setVisible(false);
        ui->infoPlaceholder->setText(QString("🏢 Этаж %1\n\nВыберите кабинет или технику").arg(itemName));

        statsLocationId = itemId;
    } else if (itemType == "room") {
        clearEquipmentForm();
        ui->infoPlaceholder->setVisible(true);
        ui->scrollArea->setVisible(false);
        ui->infoPlaceholder->setText(QString("🚪 %1\n\nВыберите технику для просмотра или нажмите <b>Добавить</b>").arg(itemName));

        statsLocationId = itemId;
    } else if (itemType == "container") {
        // Контейнер/серверная стойка: вместо карточки техники - визуальная
        // схема юнитов (страница 2 rightPagesStack).
        clearEquipmentForm();
        ui->scrollArea->setVisible(false);
        ui->infoPlaceholder->setVisible(false);
    } else {
        clearEquipmentForm();
        ui->infoPlaceholder->setVisible(true);
        ui->infoPlaceholder->setText(QString("📍 %1\n\nВыберите элемент для просмотра").arg(itemName));
    }

    // --- Этап 2: переключение страниц правой панели --------------------
    // Узлы-места -> страница Объект (PlaceInfoWidget, аналог sSTAB5);
    // контейнер -> страница схемы юнитов (ContainerRackWidget, страница 2);
    // техника/группа/без размещения -> карточка (страница 0).
    // Переключение работает и по одиночному клику, и по двойному.
    if (m_placeInfoWidget) {
        if (isPlaceType) {
            setContainerMode(false);
            m_currentContainerId.clear();
            m_currentLocationId = itemId;
            m_placeInfoWidget->setLocationId(itemId);
            ui->rightPagesStack->setCurrentWidget(m_placeInfoWidget);
        } else if (itemType == "container" && m_containerRackWidget) {
            setContainerMode(true);
            m_currentLocationId.clear();
            m_currentContainerId = itemId;
            m_containerRackWidget->setContainerId(itemId);
            ui->rightPagesStack->setCurrentWidget(m_containerRackWidget);
        } else {
            setContainerMode(false);
            m_currentContainerId.clear();
            m_currentLocationId.clear();
            ui->rightPagesStack->setCurrentIndex(0);
        }
    }

    // Счётчики Не на балансе/Списано + весь блок Статистика:
    // для места - по локации (со всеми вложенными), для техники - по её
    // комнате, прочие узлы - по всей БД (спека §24).
    updateStatsCounters(statsLocationId);
}



void MainWindow::loadEquipmentComboBoxes()
{
    // DatabaseManager &db = DatabaseManager::instance(); // ЗАКОММЕНТИРОВАЛИ
        DbQuery query;

        // Типы техники
        ui->typeCombo->clear();
        ui->typeCombo->addItem("Выберите тип техники", "");

        query.exec("SELECT id, name, icon_emoji FROM equipment_types ORDER BY name");


    while (query.next()) {
        QString id = query.value(0).toString();
        QString name = query.value(1).toString();
        QString emoji = query.value(2).toString();
        ui->typeCombo->addItem(QString("%1 %2").arg(emoji, name), id);
    }
    
    // Размещение (локации). Этап 14В (заметки 11/12):
    //  • иерархический порядок Здание/Этаж/Кабинет (DFS, а не по типу -
    //    прежнее ORDER BY type мешало все здания, этажи и кабинеты);
    //  • отделы и склады участвуют в размещении техники.
    ui->locationCombo->clear();
    ui->locationCombo->addItem("Выберите размещение", "");

    query.exec(
        "WITH RECURSIVE lx(id, name, type, lvl, path) AS ("
        "  SELECT id, name, type, 0, name FROM locations "
        "   WHERE parent_id IS NULL "
        "  UNION ALL "
        "  SELECT l.id, l.name, l.type, lx.lvl + 1, lx.path || '/' || l.name "
        "  FROM locations l JOIN lx ON l.parent_id = lx.id) "
        "SELECT id, name, type, lvl FROM lx ORDER BY path"
    );

    while (query.next()) {
        const QString id = query.value(0).toString();
        const QString name = query.value(1).toString();
        const QString type = query.value(2).toString();
        const int lvl = query.value(3).toInt();
        QString emoji;
        if (type == "territory")       emoji = "🌍";
        else if (type == "building")   emoji = "🏢";
        else if (type == "department") emoji = "🏬";
        else if (type == "warehouse")  emoji = "🏭";
        else if (type == "floor")      emoji = "🏛️";
        else                           emoji = "🚪";   // room / прочее
        ui->locationCombo->addItem(
            QString(2 * lvl, ' ') + emoji + " " + name, id);
    }
    
    // Контейнеры - показываем с привязкой к локации
    ui->containerCombo->clear();
    ui->containerCombo->addItem("Нет контейнера", "");

    query.exec(
        "SELECT c.id, c.name, c.type, l.name as location_name "
        "FROM containers c "
        "LEFT JOIN locations l ON c.location_id = l.id "
        "ORDER BY l.name, c.name"
    );

    while (query.next()) {
        QString id = query.value(0).toString();
        QString name = query.value(1).toString();
        QString type = query.value(2).toString();
        QString location = query.value(3).toString();

        QString icon;
        if (type == "server_rack") icon = "🗄️";
        else if (type == "ups") icon = "🔋";
        else if (type == "patch_panel") icon = "🔌";
        else icon = "📦";

        QString displayText = QString("%1 %2").arg(icon, name);
        if (!location.isEmpty()) {
            displayText += QString(" [%1]").arg(location);
        }

        ui->containerCombo->addItem(displayText, id);
    }
    
    // Ответственные лица
    ui->responsibleCombo->clear();
    ui->responsibleCombo->addItem("Не назначен", "");
    
    // Этап 16: телефон кладём в роль UserRole+1 -
    // подтягивается при выборе ответственного в карточке.
    query.exec("SELECT id, name, phone FROM responsible_persons ORDER BY name");
    while (query.next()) {
        QString id = query.value(0).toString();
        QString name = query.value(1).toString();
        ui->responsibleCombo->addItem(name, id);
        ui->responsibleCombo->setItemData(
            ui->responsibleCombo->count() - 1, query.value(2),
            Qt::UserRole + 1);
    }
    ui->matResponsibleCombo->setModel(ui->responsibleCombo->model());
    ui->matResponsibleCombo->setCurrentIndex(0);
    
    // Поставщики
    ui->supplierCombo->clear();
    ui->supplierCombo->addItem("Не выбран", "");
    
    query.exec("SELECT id, name FROM suppliers ORDER BY name");
    while (query.next()) {
        QString id = query.value(0).toString();
        QString name = query.value(1).toString();
        ui->supplierCombo->addItem(name, id);
    }

    // Операционные системы (справочник dict_type=os)
    if (m_osCombo) {
        const QString current = m_osCombo->currentText();
        m_osCombo->clear();
        query.exec("SELECT name FROM dictionaries WHERE dict_type = 'os' "
                   "AND COALESCE(is_archived, 0) = 0 ORDER BY name");
        while (query.next())
            m_osCombo->addItem(query.value(0).toString());
        if (!current.isEmpty())
            m_osCombo->setCurrentText(current);
    }
}

void MainWindow::clearEquipmentForm()
{
    qDebug() << "Clearing equipment form";

    m_isLoading = true;
    // Если до этого была открыта карточка устройства на складе, снимаем
    // блокировку до очистки: иначе новые/выбранные карточки останутся
    // с выключенными полями.
    applyStorageLock(false);
    m_cardRestoreActive = true;   // этап 16: не авто-выбирать категорию
    m_lastAutoPhone.clear();      // этап 16: телефон прошлой авто-подстановки

    m_currentEquipmentId.clear();

    // Сбрасываем все поля
    ui->typeCombo->setCurrentIndex(0);
    // Тип не выбран - счётчики страниц скрыть (сигнал может не прийти,
    // если индекс и был нулевым).
    updatePageCountersVisibility(false);
    updatePrinterOnlyFieldsVisibility(false);
    ui->networkNameEdit->clear();
    ui->statusCombo->setCurrentIndex(0);
    ui->locationCombo->setCurrentIndex(0);
    ui->containerCombo->setCurrentIndex(0);
    ui->responsibleCombo->setCurrentIndex(0);
    ui->matResponsibleCombo->setCurrentIndex(0);
    ui->networkNameEdit->clear();
    ui->serialEdit->clear();
    ui->inventoryEdit->clear();
    ui->nomenclatureEdit->clear();
    ui->sealEdit->clear();
    ui->sealDateEdit->setDate(QDate::currentDate());
    ui->arrivalDateEdit->setDate(QDate::currentDate());
    ui->invoiceEdit->clear();
    ui->purchaseDateEdit->setDate(QDate::currentDate());
    ui->supplierCombo->setCurrentIndex(0);
    ui->writtenOffCheck->setChecked(false);

    // Расширенные поля Учёт и эксплуатация
    if (m_categoryCombo) m_categoryCombo->setCurrentIndex(0);
    if (m_purposeEdit) m_purposeEdit->clear();
    if (m_conditionCombo) m_conditionCombo->setCurrentIndex(0);
    if (m_priceSpin) m_priceSpin->setValue(0.0);
    if (m_bookValueSpin) m_bookValueSpin->setValue(0.0);
    if (m_osCombo) m_osCombo->setCurrentText(QString());
    if (m_antivirusEdit) m_antivirusEdit->clear();
    if (m_warrantyCheck) m_warrantyCheck->setChecked(false);
    if (m_warrantyDateEdit) m_warrantyDateEdit->setDate(QDate::currentDate());
    if (m_barcodeEdit) m_barcodeEdit->clear();
    if (m_partNumberEdit) m_partNumberEdit->clear();
    if (m_pageCounterSpin) m_pageCounterSpin->setValue(0);
    if (m_pagesPrintedSpin) m_pagesPrintedSpin->setValue(0);
    if (m_notesEdit) m_notesEdit->clear();
    if (m_lastInventoryCheck) m_lastInventoryCheck->setChecked(false);
    if (m_lastInventoryDateEdit) m_lastInventoryDateEdit->setDate(QDate::currentDate());

    // Этап 3а: legacy-поля
    if (m_aliasEdit) m_aliasEdit->clear();
    setLegacyTypeValue(QString());
    if (m_telephoneEdit) m_telephoneEdit->clear();

    // Этап 16: флаг восстановления снят - последующие ручные действия
    // пользователя (выбор типа) снова меняют категорию автоматически.
    // Пустой тип = АРМ по умолчанию: ОС/антивирус показываем.
    m_cardRestoreActive = false;
    updateOsAntivirusVisibility(true);
    setOptionalDate(m_invoiceDateCheck, m_invoiceDateEdit, QDate());
    if (m_requestRefEdit) m_requestRefEdit->clear();
    if (m_ndsCombo) m_ndsCombo->setCurrentIndex(0);
    setOptionalDate(m_writeOffDateCheck, m_writeOffDateEdit, QDate());
    setOptionalDate(m_offBalanceDateCheck, m_offBalanceDateEdit, QDate());
    if (m_offBalanceCheck) m_offBalanceCheck->setChecked(false);
    if (m_notWorkingCheck) m_notWorkingCheck->setChecked(false);
    if (m_warrantyScopeCombo) m_warrantyScopeCombo->setCurrentIndex(0);
    if (m_biosVersionEdit) m_biosVersionEdit->clear();
    setOptionalDate(m_biosDateCheck, m_biosDateEdit, QDate());
    if (m_socketEdit) m_socketEdit->clear();
    if (m_systemModelEdit) m_systemModelEdit->clear();
    if (m_systemManufacturerEdit) m_systemManufacturerEdit->clear();
    if (m_photoPathEdit) m_photoPathEdit->clear();
    if (m_widthMmSpin) m_widthMmSpin->setValue(0);
    if (m_heightMmSpin) m_heightMmSpin->setValue(0);
    if (m_depthMmSpin) m_depthMmSpin->setValue(0);
    if (m_mountTypeCombo) m_mountTypeCombo->setCurrentIndex(0);

    // Дополнительные вкладки
    clearEquipmentTabs();

    // Очищаем таблицу ТО
    QSqlQueryModel *model = new QSqlQueryModel(this);
    ui->maintenanceTable->setModel(model);

    // НЕ скрываем scrollArea здесь! Это делается в onTreeViewClicked
    // в зависимости от типа выбранного элемента

    m_isLoading = false;
    captureCardBaseline();

    qDebug() << "Equipment form cleared";
}

void MainWindow::applyStorageLock(bool locked)
{
    if (!ui || !ui->tabWidget || !ui->statusCombo)
        return;
    if (locked == m_storageLocked) {
        if (locked)
            ui->statusCombo->setEnabled(true);
        return;
    }

    if (locked) {
        // Запоминаем исходную доступность каждого поля: при разблокировке
        // восстанавливаем её, не включая то, что было отключено логикой
        // карточки (например, даты без галочки указана).
        m_storageLockStates.clear();
        const auto isInputWidget = [](QWidget *w) {
            return qobject_cast<QLineEdit *>(w)
                   || qobject_cast<QComboBox *>(w)
                   || qobject_cast<QAbstractSpinBox *>(w)
                   || qobject_cast<QAbstractButton *>(w)
                   || qobject_cast<QAbstractItemView *>(w)
                   || qobject_cast<QPlainTextEdit *>(w)
                   || qobject_cast<QTextEdit *>(w);
        };
        // Внутренние дочерние виджеты составных контролов (QLineEdit внутри
        // QSpinBox/QDateEdit/QComboBox, всплывающий список QComboBox и т.п.)
        // не блокируем и не запоминаем отдельно: при блокировке родителя они
        // становятся недоступны каскадно, а при разблокировке их состояние
        // восстанавливает сам родитель. Иначе после снятия блокировки
        // внутренние поля навсегда оставались отключёнными до перезапуска.
        const auto hasInputAncestor = [&](QWidget *w) {
            for (QWidget *p = w->parentWidget();
                 p && p != ui->tabWidget; p = p->parentWidget()) {
                if (isInputWidget(p))
                    return true;
            }
            return false;
        };
        const QList<QWidget *> widgets = ui->tabWidget->findChildren<QWidget *>();
        for (QWidget *w : widgets) {
            if (!w || w == ui->statusCombo
                || ui->statusCombo->isAncestorOf(w))
                continue;
            if (!isInputWidget(w) || hasInputAncestor(w))
                continue;
            if (!m_storageLockStates.contains(w))
                m_storageLockStates.insert(w, w->isEnabled());
            w->setEnabled(false);
        }
        // Состояние - единственный доступный орган управления: выбор
        // другого состояния снимает блокировку и возвращает устройство
        // в учёт при сохранении.
        ui->statusCombo->setEnabled(true);
        if (ui->actionSave)
            ui->actionSave->setEnabled(false);
        m_storageLocked = true;
        statusBar()->showMessage(
            QStringLiteral("Устройство на складе: поля заблокированы. "
                           "Для возврата в учёт выберите другое состояние "
                           "и сохраните карточку."), 15000);
        return;
    }

    for (auto it = m_storageLockStates.cbegin();
         it != m_storageLockStates.cend(); ++it) {
        if (it.key())
            it.key()->setEnabled(it.value());
    }
    m_storageLockStates.clear();
    m_storageLocked = false;
    if (ui->actionSave)
        ui->actionSave->setEnabled(true);
    if (!m_isLoading) {
        statusBar()->showMessage(
            QStringLiteral("Поля карточки разблокированы. Сохраните изменения, "
                           "чтобы вернуть устройство со склада в учёт."), 15000);
    }
}

void MainWindow::onStorageStatusChanged(int index)
{
    if (m_isLoading || !ui->statusCombo)
        return;
    const QString status = ui->statusCombo->itemData(index).toString();
    if (m_storageLocked && status != QLatin1String("storage"))
        applyStorageLock(false);
}

void MainWindow::loadEquipmentData(const QString &equipmentId)
{
    if (equipmentId.isEmpty()) {
        qDebug() << "loadEquipmentData: empty id";
        return;
    }
    // Открытие карточки техники (в т.ч. из схемы стойки) выключает режим
    // контейнера и возвращает правую панель на страницу карточки.
    setContainerMode(false);
    m_currentLocationId.clear();
    m_currentContainerId.clear();
    if (ui && ui->rightPagesStack)
        ui->rightPagesStack->setCurrentIndex(0);

    // Перед перезагрузкой снимаем блокировку со старых виджетов, пока
    // вкладки ещё не пересозданы (иначе в QHash останутся висячие
    // указатели на удалённые элементы).
    m_isLoading = true;
    applyStorageLock(false);

    qDebug() << "Loading equipment data for ID:" << equipmentId;

    m_currentEquipmentId = equipmentId;

    // Показываем редактор, скрываем placeholder (и возвращаем правую
    // панель на страницу карточки, если была открыта страница объекта).
    if (ui->rightPagesStack)
        ui->rightPagesStack->setCurrentIndex(0);
    ui->infoPlaceholder->setVisible(false);
    ui->scrollArea->setVisible(true);

    DbQuery query = DatabaseManager::instance().exec(
        "SELECT type_id, status, network_name, location_id, container_id, "
        "       responsible_id, mat_responsible_id, serial_number, "
        "       inventory_number, nomenclature_number, seal_number, seal_date, "
        "       arrival_date, invoice_number, purchase_date, supplier_id, "
        "       is_written_off, category, purpose, `condition`, price, book_value, "
        "       os, antivirus, warranty_until, barcode, part_number, "
        "       page_counter, pages_printed, notes, last_inventory_date, "
        "       alias, legacy_type_tag, telephone, invoice_date, request_ref, "
        "       nds_rate, write_off_date, off_balance_date, is_off_balance, "
        "       is_not_working, warranty_scope, bios_version, bios_date, "
        "       socket, system_model, system_manufacturer, photo_path, "
        "       width_mm, height_mm, depth_mm, mount_type "
        "FROM equipment WHERE id = ?", {equipmentId});

    if (query.lastError().isValid()) {
        qDebug() << "Query failed:" << query.lastError().text();
        m_isLoading = false;
        return;
    }

    if (query.next()) {
        qDebug() << "Data loaded successfully";

        // Сохраняем индекс типа
        QString typeId = query.value(0).toString();
        int typeIndex = ui->typeCombo->findData(typeId);

        // Загружаем остальные данные
        // ... (весь код загрузки данных)

        // Статус (этап 11А: по значению со findData - поддержан broken;
        // резерв по индексам - до назначения данных при особых путях).
        QString status = query.value(1).toString();
        const int statusIndex = ui->statusCombo->findData(status);
        if (statusIndex >= 0)
            ui->statusCombo->setCurrentIndex(statusIndex);
        else if (status == "working") ui->statusCombo->setCurrentIndex(0);
        else if (status == "repair") ui->statusCombo->setCurrentIndex(1);
        else if (status == "storage") ui->statusCombo->setCurrentIndex(2);

        // Сетевое имя
        ui->networkNameEdit->setText(query.value(2).toString());

        // Размещение
        QString locationId = query.value(3).toString();
        int locIndex = ui->locationCombo->findData(locationId);
        if (locIndex >= 0) ui->locationCombo->setCurrentIndex(locIndex);

        // Контейнер
        QString containerId = query.value(4).toString();
        int contIndex = ui->containerCombo->findData(containerId);
        if (contIndex >= 0) ui->containerCombo->setCurrentIndex(contIndex);

        // Ответственные
        QString respId = query.value(5).toString();
        int respIndex = ui->responsibleCombo->findData(respId);
        if (respIndex >= 0) ui->responsibleCombo->setCurrentIndex(respIndex);

        QString matRespId = query.value(6).toString();
        int matRespIndex = ui->matResponsibleCombo->findData(matRespId);
        if (matRespIndex >= 0) ui->matResponsibleCombo->setCurrentIndex(matRespIndex);

        // Номера
        ui->serialEdit->setText(query.value(7).toString());
        ui->inventoryEdit->setText(query.value(8).toString());
        ui->nomenclatureEdit->setText(query.value(9).toString());
        ui->sealEdit->setText(query.value(10).toString());

        // Даты
        QDate sealDate = query.value(11).toDate();
        if (sealDate.isValid()) ui->sealDateEdit->setDate(sealDate);

        QDate arrivalDate = query.value(12).toDate();
        if (arrivalDate.isValid()) ui->arrivalDateEdit->setDate(arrivalDate);

        ui->invoiceEdit->setText(query.value(13).toString());

        QDate purchaseDate = query.value(14).toDate();
        if (purchaseDate.isValid()) ui->purchaseDateEdit->setDate(purchaseDate);

        // Поставщик
        QString supplierId = query.value(15).toString();
        int suppIndex = ui->supplierCombo->findData(supplierId);
        if (suppIndex >= 0) ui->supplierCombo->setCurrentIndex(suppIndex);

        // Списание
        ui->writtenOffCheck->setChecked(query.value(16).toBool());

        // Расширенные поля Учёт и эксплуатация
        if (m_categoryCombo) {
            const int catIdx = m_categoryCombo->findData(query.value(17).toString());
            m_categoryCombo->setCurrentIndex(catIdx >= 0 ? catIdx : 0);
        }
        if (m_purposeEdit) m_purposeEdit->setText(query.value(18).toString());

        if (m_conditionCombo) {
            const QString condition = query.value(19).toString();
            const int condIdx = m_conditionCombo->findData(condition);
            if (condIdx >= 0) {
                m_conditionCombo->setCurrentIndex(condIdx);
            } else {
                m_conditionCombo->setCurrentIndex(-1);
                m_conditionCombo->setCurrentText(condition);
            }
        }

        if (m_priceSpin) m_priceSpin->setValue(query.value(20).toDouble());
        if (m_bookValueSpin) m_bookValueSpin->setValue(query.value(21).toDouble());
        if (m_osCombo) m_osCombo->setCurrentText(query.value(22).toString());
        if (m_antivirusEdit) m_antivirusEdit->setText(query.value(23).toString());

        {
            const QDate warranty = query.value(24).toDate();
            if (m_warrantyCheck) m_warrantyCheck->setChecked(warranty.isValid());
            if (m_warrantyDateEdit && warranty.isValid()) m_warrantyDateEdit->setDate(warranty);
        }

        if (m_barcodeEdit) m_barcodeEdit->setText(query.value(25).toString());
        if (m_partNumberEdit) m_partNumberEdit->setText(query.value(26).toString());
        if (m_pageCounterSpin) m_pageCounterSpin->setValue(query.value(27).toInt());
        if (m_pagesPrintedSpin) m_pagesPrintedSpin->setValue(query.value(28).toInt());
        if (m_notesEdit) m_notesEdit->setPlainText(query.value(29).toString());

        {
            const QDate inventory = query.value(30).toDate();
            if (m_lastInventoryCheck) m_lastInventoryCheck->setChecked(inventory.isValid());
            if (m_lastInventoryDateEdit && inventory.isValid())
                m_lastInventoryDateEdit->setDate(inventory);
        }

        // --- Этап 3а: legacy-поля (spec frmComputers §7/§12) ---------------
        // 31 alias (PSEVDONIM) - имя узла дерева из этапов 1-2.
        if (m_aliasEdit) m_aliasEdit->setText(query.value(31).toString());
        // 32 legacy_type_tag (TipTehn)
        setLegacyTypeValue(query.value(32).toString());
        // 33 telephone (TELEPHONE)
        if (m_telephoneEdit) {
            m_telephoneEdit->setText(query.value(33).toString());
            // Этап 16: телефон карточки считается авто-подтянутым для
            // текущего ответственного - смена на другого перезапишет.
            m_lastAutoPhone = m_telephoneEdit->text().trimmed();
        }
        // 34 invoice_date (dataSF)
        setOptionalDate(m_invoiceDateCheck, m_invoiceDateEdit,
                        query.value(34).toDate());
        // 35 request_ref (Zaiavk)
        if (m_requestRefEdit) m_requestRefEdit->setText(query.value(35).toString());
        // 36 nds_rate (BNDS/Desiat/Vosemn/Dvadcat)
        if (m_ndsCombo) {
            const QString ndsText = QString::number(query.value(36).toDouble(), 'g', 10);
            const int ndsIdx = m_ndsCombo->findText(ndsText);
            if (ndsIdx >= 0)
                m_ndsCombo->setCurrentIndex(ndsIdx);
            else {
                m_ndsCombo->setCurrentIndex(-1);
                m_ndsCombo->setEditText(ndsText);
            }
        }
        // 37 write_off_date (data_sp), 38 off_balance_date (date_nb)
        setOptionalDate(m_writeOffDateCheck, m_writeOffDateEdit,
                        query.value(37).toDate());
        setOptionalDate(m_offBalanceDateCheck, m_offBalanceDateEdit,
                        query.value(38).toDate());
        // 39 is_off_balance (Balans), 40 is_not_working (notwork)
        if (m_offBalanceCheck) m_offBalanceCheck->setChecked(query.value(39).toInt() != 0);
        if (m_notWorkingCheck) m_notWorkingCheck->setChecked(query.value(40).toInt() != 0);
        // 41 warranty_scope (Garantia_Sist)
        if (m_warrantyScopeCombo) {
            const QString scope = query.value(41).toString().trimmed();
            int scopeIdx = scope.isEmpty() ? 0 : m_warrantyScopeCombo->findData(scope);
            if (scopeIdx < 0 && !scope.isEmpty()) {
                // Значение из импортированной базы вне списка - не теряем.
                m_warrantyScopeCombo->addItem(scope, scope);
                scopeIdx = m_warrantyScopeCombo->count() - 1;
            }
            m_warrantyScopeCombo->setCurrentIndex(scopeIdx >= 0 ? scopeIdx : 0);
        }
        // 42 bios_version, 43 bios_date
        if (m_biosVersionEdit) m_biosVersionEdit->setText(query.value(42).toString());
        setOptionalDate(m_biosDateCheck, m_biosDateEdit, query.value(43).toDate());
        // 44 socket (CPUSocket1), 45 system_model (PATH),
        // 46 system_manufacturer (SYS_PR), 47 photo_path
        if (m_socketEdit) m_socketEdit->setText(query.value(44).toString());
        if (m_systemModelEdit) m_systemModelEdit->setText(query.value(45).toString());
        if (m_systemManufacturerEdit)
            m_systemManufacturerEdit->setText(query.value(46).toString());
        if (m_photoPathEdit) m_photoPathEdit->setText(query.value(47).toString());
        // 48 width_mm, 49 height_mm, 50 depth_mm, 51 mount_type
        if (m_widthMmSpin) m_widthMmSpin->setValue(query.value(48).toInt());
        if (m_heightMmSpin) m_heightMmSpin->setValue(query.value(49).toInt());
        if (m_depthMmSpin) m_depthMmSpin->setValue(query.value(50).toInt());
        if (m_mountTypeCombo) {
            const QString mountType = query.value(51).toString().trimmed();
            int mountIdx = mountType.isEmpty()
                ? 0 : m_mountTypeCombo->findData(mountType);
            if (mountIdx < 0) {
                m_mountTypeCombo->addItem(mountType, mountType);
                mountIdx = m_mountTypeCombo->count() - 1;
            }
            m_mountTypeCombo->setCurrentIndex(mountIdx);
        }

        // Загружаем ТО
        loadMaintenanceData(equipmentId);

        // ВАЖНО: Сначала сбрасываем флаг загрузки, потом устанавливаем тип!
        m_isLoading = false;

        // Этап 16: восстанавливается сохранённая карточка -
        // авто-выбор категории по типу отключён (в onTypeChanged), пока
        // блок установки типа ниже не завершится. При этом видимость
        // ОС/антивируса onTypeChanged всё равно пересчитает по типу.
        m_cardRestoreActive = true;

        // Теперь устанавливаем тип техники - это вызовет onTypeChanged уже с isLoading=false
        if (typeIndex >= 0) {
            qDebug() << "Setting type index to:" << typeIndex << "(isLoading=false)";
            // Этап 3б: если индекс типа НЕ изменился, сигнал currentIndexChanged
            // не придёт, а вид вкладки Состав ТС зависит и от legacy-тега
            // TipTehn (он у каждой карточки свой, см. этап 3а) - вызываем
            // onTypeChanged вручную, как это делал бы сигнал.
            const int prevTypeIndex = ui->typeCombo->currentIndex();
            ui->typeCombo->setCurrentIndex(typeIndex);
            if (prevTypeIndex == typeIndex)
                onTypeChanged(typeIndex);
            // onTypeChanged будет вызван автоматически сигналом currentIndexChanged
        }

        // Этап 16: восстановление карточки завершено - дальше пользователь.
        m_cardRestoreActive = false;

        // Этап 3а: автозаполнение тега BKO, если тип совпадает с легальным
        // значением TipTehn, а тег в БД пуст (сигнал смены типа мог не прийти -
        // индекс не изменился).
        maybeAutoFillLegacyTag();

        // Загружаем дополнительные вкладки (сеть, ПО, пользователи, сервис,
        // гарантия, заметки, периферия, перемещения).
        loadEquipmentTabs(equipmentId);

        // Этап 22: карточка на складе - только просмотр, кроме состояния.
        applyStorageLock(ui->statusCombo->currentData().toString()
                         == QLatin1String("storage"));
        captureCardBaseline();

    } else {
        qDebug() << "No data found for equipment ID:" << equipmentId;
        m_isLoading = false;
        m_cardRestoreActive = false;
        applyStorageLock(false);
        captureCardBaseline();
    }
}


void MainWindow::saveEquipmentData()
{
    // Харденинг прав: для новой записи нужно право equipment_add,
    // для существующей - equipment_edit.
    const bool isNew = m_currentEquipmentId.isEmpty();
    if (!requirePermission(isNew ? "equipment_add" : "equipment_edit"))
        return;

    // Устройство на складе: сохранение возможно только после выбора
    // другого состояния (тогда блокировка уже снята обработчиком).
    if (m_storageLocked) {
        QMessageBox::information(
            this, QStringLiteral("Устройство на складе"),
            QStringLiteral("Карточка заблокирована. Чтобы вернуть устройство "
                           "в учёт, выберите состояние <b>В работе</b>, "
                           "<b>В ремонте</b> или <b>Неисправно</b> и сохраните."));
        return;
    }

    // Значения опциональных дат: NULL, если галочка указана снята.
    const auto conditionValue = [this]() -> QVariant {
        if (!m_conditionCombo)
            return QVariant();
        const QVariant data = m_conditionCombo->currentData();
        if (data.isValid() && !data.toString().isEmpty())
            return data;
        const QString text = m_conditionCombo->currentText().trimmed();
        return text.isEmpty() ? QVariant() : QVariant(text);
    };

    // Пустые значения комбобоксов (не выбран) должны попадать в БД как NULL,
    // иначе внешние ключи (container_id, location_id, ...) не проходят.
    const auto nullableRef = [](const QVariant &value) -> QVariant {
        if (!value.isValid())
            return QVariant();
        return value.toString().isEmpty() ? QVariant() : value;
    };

    // Текстовые legacy-поля: пустое значение -> NULL (паритет импорта).
    const auto nullableText = [](const QString &raw) -> QVariant {
        const QString text = raw.trimmed();
        return text.isEmpty() ? QVariant() : QVariant(text);
    };

    // Опциональная дата: NULL, если галочка указана снята.
    const auto optionalDate = [](const QCheckBox *check, const QDateEdit *edit) -> QVariant {
        if (!check || !check->isChecked() || !edit)
            return QVariant();
        const QDate date = edit->date();
        return date.isValid() ? QVariant(date) : QVariant();
    };

    // Ставка НДС: числовое поле nds_rate (аналог legacy-флагов
    // BNDS/Desiat/Vosemn/Dvadcat; пусто = 0, без галочки без НДС).
    const QString ndsRaw = (m_ndsCombo ? m_ndsCombo->currentText().trimmed()
                                       : QString()).replace(',', '.');
    double ndsRate = 0.0;
    if (!ndsRaw.isEmpty()) {
        bool ndsOk = false;
        ndsRate = ndsRaw.toDouble(&ndsOk);
        if (!ndsOk || ndsRate < 0.0) {
            showError("Ставка НДС должна быть неотрицательным числом "
                      "(например 0, 10, 18 или 20).");
            if (m_ndsCombo) {
                m_ndsCombo->setFocus();
                m_ndsCombo->lineEdit()->selectAll();
            }
            return;
        }
    }

    // Значения legacy-полей этапа 3а (одни и те же для INSERT и UPDATE).
    const QVariant aliasValue = nullableText(
        m_aliasEdit ? m_aliasEdit->text() : QString());
    const QVariant legacyTagValue = nullableText(m_legacyTypeTag);
    const QVariant telephoneValue = nullableText(
        m_telephoneEdit ? m_telephoneEdit->text() : QString());
    const QVariant requestRefValue = nullableText(
        m_requestRefEdit ? m_requestRefEdit->text() : QString());
    const QVariant warrantyScopeValue = nullableText(
        m_warrantyScopeCombo ? m_warrantyScopeCombo->currentData().toString() : QString());
    const QVariant biosVersionValue = nullableText(
        m_biosVersionEdit ? m_biosVersionEdit->text() : QString());
    const QVariant socketValue = nullableText(
        m_socketEdit ? m_socketEdit->text() : QString());
    const QVariant systemModelValue = nullableText(
        m_systemModelEdit ? m_systemModelEdit->text() : QString());
    const QVariant systemManufacturerValue = nullableText(
        m_systemManufacturerEdit ? m_systemManufacturerEdit->text() : QString());
    const QVariant photoPathValue = nullableText(
        m_photoPathEdit ? m_photoPathEdit->text() : QString());

    // Список колонок/значений карточки (единый для INSERT и UPDATE).
    QStringList columns;
    QVector<QVariant> values;
    const auto add = [&columns, &values](const char *column, const QVariant &value) {
        columns << SqlDialect::instance().quoteIdentifier(QString::fromLatin1(column));
        values << value;
    };

    add("type_id", nullableRef(ui->typeCombo->currentData()));

    // Этап 18 (обратная связь от пользователя): модель СВТ сохраняется
    // ГЛОБАЛЬНОЙ кнопкой Сохранить - активная класс-карточка
    // (принтер/прочее/сеть) отдаёт значение поля Модель.
    QString cardModel;
    QStringList cardDictTypes;
    bool classCard = false;
    bool printerCard = false;
    bool otherCard = false;
    bool netCard = false;
    if (qobject_cast<PrinterWidget *>(m_currentComponentsWidget)) {
        classCard = true;
        printerCard = true;
        cardModel = m_printerWidget ? m_printerWidget->currentModelText()
                                    : QString();
        cardDictTypes = m_printerWidget ? m_printerWidget->modelDictTypes()
                                        : QStringList();
        // Поля карточки принтера, которых нет на основной форме: SNMP.
        // IP-адрес НЕ пишем: источник истины - network_interfaces
        // (вкладка Сеть, dbu::syncEquipmentIpAddress).
        if (m_printerWidget) {
            add("snmp_enabled", m_printerWidget->snmpEnabled() ? 1 : 0);
            const QString community = m_printerWidget->snmpCommunity();
            add("snmp_community",
                community.isEmpty() ? QVariant() : QVariant(community));
        }
    } else if (qobject_cast<OtherDeviceWidget *>(m_currentComponentsWidget)) {
        classCard = true;
        otherCard = true;
        cardModel = m_otherDeviceWidget ? m_otherDeviceWidget->currentModelText()
                                        : QString();
        cardDictTypes = m_otherDeviceWidget
                            ? m_otherDeviceWidget->modelDictTypes()
                            : QStringList();
        // SNMP-настройки прочего оборудования (в т.ч. ИБП) сохраняет
        // глобальная кнопка; IP-адреса - только вкладка Сеть.
        if (m_otherDeviceWidget) {
            add("snmp_enabled", m_otherDeviceWidget->snmpEnabled() ? 1 : 0);
            const QString community = m_otherDeviceWidget->snmpCommunity();
            add("snmp_community",
                community.isEmpty() ? QVariant() : QVariant(community));
        }
    } else if (qobject_cast<NetDeviceWidget *>(m_currentComponentsWidget)) {
        classCard = true;
        netCard = true;
        cardModel = m_netDeviceWidget ? m_netDeviceWidget->currentModelText()
                                      : QString();
        cardDictTypes = m_netDeviceWidget ? m_netDeviceWidget->modelDictTypes()
                                          : QStringList();
        // SNMP-настройки коммутатора/маршрутизатора; IP-адреса -
        // network_interfaces (вкладка Сеть).
        if (m_netDeviceWidget) {
            add("snmp_enabled", m_netDeviceWidget->snmpEnabled() ? 1 : 0);
            const QString community = m_netDeviceWidget->snmpCommunity();
            add("snmp_community",
                community.isEmpty() ? QVariant() : QVariant(community));
        }
    }
    // Колонка модели пишется для любой класс-карточки; у типов без
    // класс-справочника (Видео камера, Другое) - свободный ввод,
    // словарная привязка не нужна (cardDictTypes пуст - ensure пропустим).
    if (classCard)
        add("model", cardModel.isEmpty() ? QVariant() : QVariant(cardModel));

    // Этап 11А: значение статуса берём из данных пункта (у Неисправно -
    // broken); раньше switch по индексам молча записывал working при
    // любом статусе вне working/repair/storage.
    QString status = ui->statusCombo->currentData().toString();
    if (status.isEmpty())
        status = "working";
    add("status", status);

    // Сетевое имя/счётчики/примечания: пока активна карточка принтера,
    // авторитетны ЕЁ поля (дублируют поля основной формы) - иначе
    // глобальное сохранение перетёрло бы правки устаревшими значениями.
    const bool usePrinterFields = printerCard && m_printerWidget;
    add("network_name",
        usePrinterFields ? m_printerWidget->networkNameText()
                         : ui->networkNameEdit->text());
    add("location_id", nullableRef(ui->locationCombo->currentData()));
    add("container_id", nullableRef(ui->containerCombo->currentData()));
    add("responsible_id", nullableRef(ui->responsibleCombo->currentData()));
    add("mat_responsible_id", nullableRef(ui->matResponsibleCombo->currentData()));
    add("serial_number", ui->serialEdit->text());
    add("inventory_number", ui->inventoryEdit->text());
    add("nomenclature_number", ui->nomenclatureEdit->text());
    add("seal_number", ui->sealEdit->text());
    add("seal_date", ui->sealDateEdit->date());
    add("arrival_date", ui->arrivalDateEdit->date());
    add("invoice_number", ui->invoiceEdit->text());
    add("purchase_date", ui->purchaseDateEdit->date());
    add("supplier_id", nullableRef(ui->supplierCombo->currentData()));
    add("is_written_off", ui->writtenOffCheck->isChecked());

    // Расширенные поля Учёт и эксплуатация
    add("category", m_categoryCombo ? QVariant(m_categoryCombo->currentData()) : QVariant());
    add("purpose", m_purposeEdit ? m_purposeEdit->text() : QString());
    add("condition", conditionValue());
    add("price", m_priceSpin ? m_priceSpin->value() : 0.0);
    add("book_value", m_bookValueSpin ? m_bookValueSpin->value() : 0.0);
    add("os", m_osCombo ? m_osCombo->currentText().trimmed() : QString());
    add("antivirus", m_antivirusEdit ? m_antivirusEdit->text() : QString());
    add("warranty_until", (m_warrantyCheck && m_warrantyCheck->isChecked())
                              ? QVariant(m_warrantyDateEdit->date()) : QVariant());
    add("barcode", m_barcodeEdit ? m_barcodeEdit->text() : QString());
    add("part_number", m_partNumberEdit ? m_partNumberEdit->text() : QString());
    add("page_counter",
        usePrinterFields ? m_printerWidget->pageCounterValue()
                         : (m_pageCounterSpin ? m_pageCounterSpin->value() : 0));
    add("pages_printed",
        usePrinterFields ? m_printerWidget->pagesPrintedValue()
                         : (m_pagesPrintedSpin ? m_pagesPrintedSpin->value() : 0));
    add("notes",
        usePrinterFields ? m_printerWidget->notesText()
                         : (m_notesEdit ? m_notesEdit->toPlainText() : QString()));
    add("last_inventory_date", (m_lastInventoryCheck && m_lastInventoryCheck->isChecked())
                                   ? QVariant(m_lastInventoryDateEdit->date())
                                   : QVariant());

    // Этап 3а: legacy-поля (spec frmComputers §7/§12)
    add("alias", aliasValue);                       // PSEVDONIM
    add("legacy_type_tag", legacyTagValue);         // TipTehn
    add("telephone", telephoneValue);               // TELEPHONE
    add("invoice_date", optionalDate(m_invoiceDateCheck, m_invoiceDateEdit));   // dataSF
    add("request_ref", requestRefValue);            // Zaiavk
    add("nds_rate", ndsRate);
    add("write_off_date", optionalDate(m_writeOffDateCheck, m_writeOffDateEdit)); // data_sp
    add("off_balance_date", optionalDate(m_offBalanceDateCheck, m_offBalanceDateEdit)); // date_nb
    add("is_off_balance", (m_offBalanceCheck && m_offBalanceCheck->isChecked()));
    add("is_not_working", (m_notWorkingCheck && m_notWorkingCheck->isChecked()));
    add("warranty_scope", warrantyScopeValue);      // Garantia_Sist
    add("bios_version", biosVersionValue);
    add("bios_date", optionalDate(m_biosDateCheck, m_biosDateEdit));
    add("socket", socketValue);                     // CPUSocket1
    add("system_model", systemModelValue);          // PATH
    add("system_manufacturer", systemManufacturerValue); // SYS_PR
    add("photo_path", photoPathValue);
    add("width_mm", m_widthMmSpin ? m_widthMmSpin->value() : 0);
    add("height_mm", m_heightMmSpin ? m_heightMmSpin->value() : 0);
    add("depth_mm", m_depthMmSpin ? m_depthMmSpin->value() : 0);
    add("mount_type", m_mountTypeCombo
                          ? m_mountTypeCombo->currentData().toString()
                          : QString());

    if (m_currentEquipmentId.isEmpty()) {
        // Новая техника
        QString newId = DatabaseManager::generateUuid();

        QStringList insertColumns = columns;
        QVariantList insertValues(values);
        insertColumns.prepend(QStringLiteral("id"));
        insertValues.prepend(QVariant(newId));

        QStringList placeholders;
        for (int i = 0; i < insertColumns.size(); ++i)
            placeholders << QStringLiteral("?");

        DbQuery query;
        query.prepare(
            "INSERT INTO equipment (" + insertColumns.join(", ") + ") VALUES ("
            + placeholders.join(", ") + ")");
        for (const QVariant &value : insertValues)
            query.addBindValue(value);

        qDebug() << "Executing INSERT query for new equipment";

        if (query.exec()) {
            m_currentEquipmentId = newId;
            QMessageBox::information(this, "Успех", "Техника успешно добавлена");

            // addEXISTTEH_ (этап 18): новая модель - в справочник класса.
            if (!cardModel.isEmpty() && !cardDictTypes.isEmpty())
                dictmodels::ensureEntry(cardDictTypes.first(), cardModel);

            // Обновляем дерево (сохранение раскрытия)
            m_treeModel->loadFromDatabase();
            selectTreeEquipmentById(newId);

            // Загружаем данные только что созданной техники
            loadEquipmentData(newId);
            captureCardBaseline();
            // Обновляем блок Статистика (добавилась новая запись)
            updateStatusBar();
        } else {
            showError("Ошибка добавления:\n" + query.lastError().text());
            qDebug() << "Insert error:" << query.lastError().text();
        }
        return;
    }

    // Обновление существующей
    const QString equipmentId = m_currentEquipmentId;

    // Старый ответственный - для каскадной смены у детей (spec §7 п.2).
    const QString oldResponsibleId = dbu::scalar(
        "SELECT responsible_id FROM equipment WHERE id = ?",
        { equipmentId }).toString();
    const QString oldStatus = dbu::scalar(
        "SELECT status FROM equipment WHERE id = ?",
        { equipmentId }).toString();
    const QString newResponsibleId =
        nullableRef(ui->responsibleCombo->currentData()).toString();

    QString updateSql = "UPDATE equipment SET ";
    for (int i = 0; i < columns.size(); ++i) {
        if (i > 0)
            updateSql += ", ";
        updateSql += columns.at(i) + " = ?";
    }
    updateSql += ", updated_at = CURRENT_TIMESTAMP WHERE id = ?";

    DbQuery query;
    query.prepare(updateSql);
    for (const QVariant &value : values)
        query.addBindValue(value);
    query.addBindValue(equipmentId);

    qDebug() << "Executing UPDATE query for equipment:" << equipmentId;
    qDebug() << "Number of bind values:" << query.boundValues().size();

    QSqlDatabase db = DatabaseManager::instance().database();
    const bool txStarted = db.transaction();

    bool ok = query.exec();
    QString errorMessage;
    if (!ok)
        errorMessage = query.lastError().text();

    // Этап 3а: каскадная смена ответственного - В ТОЙ ЖЕ транзакции:
    // UPDATE детям-периферии + заметка Смена ответственного с … на ….
    if (ok && newResponsibleId != oldResponsibleId) {
        QString cascadeError;
        if (!cascadeResponsibleChange(equipmentId, oldResponsibleId,
                                      newResponsibleId, &cascadeError)) {
            ok = false;
            errorMessage = cascadeError;
            qDebug() << "Responsible cascade failed:" << cascadeError;
        }
    }

    if (!ok) {
        if (txStarted)
            db.rollback();
        if (oldStatus == QLatin1String("storage"))
            applyStorageLock(true);
        showError("Ошибка сохранения:\n" + errorMessage);
        qDebug() << "Update error:" << errorMessage;
        return;
    }

    if (txStarted && !db.commit()) {
        const QString commitError = db.lastError().text();
        db.rollback();
        if (oldStatus == QLatin1String("storage"))
            applyStorageLock(true);
        showError("Ошибка сохранения:\n" + commitError);
        qDebug() << "Commit error:" << commitError;
        return;
    }

    const QString newStatus = ui->statusCombo->currentData().toString();
    QString stockError;
    if (oldStatus == QLatin1String("storage")
        && newStatus != QLatin1String("storage")) {
        // Карточку вернули в учёт сменой состояния - закрываем её
        // складскую позицию устройства (не выдаём её в другой ПК).
        zipstore::closeDeviceStoreItemForEquipment(equipmentId, &stockError);
    }

    QMessageBox::information(this, "Успех", "Изменения сохранены");
    if (!stockError.isEmpty()) {
        QMessageBox::warning(
            this, QStringLiteral("Склад"),
            QStringLiteral("Карточка сохранена, но складскую позицию "
                           "закрыть не удалось:\n%1").arg(stockError));
    }

    // addEXISTTEH_ (этап 18): введённой модели нет в справочнике -
    // добавляется автоматически (архивная запись возвращается в работу).
    if (!cardModel.isEmpty() && !cardDictTypes.isEmpty())
        dictmodels::ensureEntry(cardDictTypes.first(), cardModel);

    // Обновляем элемент в дереве
    m_treeModel->loadFromDatabase();

    // Новая карточка не должна остаться заблокированной.
    applyStorageLock(newStatus == QLatin1String("storage"));

    // Обновляем блок Статистика (мог измениться статус/список/место)
    updateStatusBar();

    // SNMP-настройки/адреса могли измениться - обновляем состояние
    // активной карточки (кнопки опроса, кэш расходников/ИБП/портов).
    if (printerCard && m_printerWidget)
        m_printerWidget->refreshAfterSave();
    else if (otherCard && m_otherDeviceWidget)
        m_otherDeviceWidget->refreshAfterSave();
    else if (netCard && m_netDeviceWidget)
        m_netDeviceWidget->refreshAfterSave();

    captureCardBaseline();
}

// ---------------------------------------------------------------------
// Этап 3а: каскадная смена ответственного (spec §7 п.2).
// Аналог legacy-логики SaveInfTehButton: INSERT Zametki
// Смена ответственного c <старый> на <новый> и каскад
// UPDATE kompy SET OTvetstvennyj=<новый> WHERE PCL = <id>
// (в схеме: responsible_id по parent_equipment_id). Выполняется ВНУТРИ
// транзакции сохранения карточки. МОЛ (mat_responsible_id) каскада не имеет.
// ---------------------------------------------------------------------
bool MainWindow::cascadeResponsibleChange(const QString &equipmentId,
                                          const QString &oldResponsibleId,
                                          const QString &newResponsibleId,
                                          QString *errorOut)
{
    if (errorOut)
        errorOut->clear();

    const auto personName = [](const QString &id) -> QString {
        if (id.isEmpty())
            return QString();
        return dbu::scalar(
            "SELECT name FROM responsible_persons WHERE id = ?", { id }).toString().trimmed();
    };
    const auto shown = [](const QString &name) -> QString {
        return name.isEmpty() ? QStringLiteral("(не назначен)") : name;
    };
    const QString oldShown = shown(personName(oldResponsibleId));
    const QString newShown = shown(personName(newResponsibleId));

    // 1. Дети-периферия наследуют нового ответственного:
    //    UPDATE equipment SET responsible_id=? WHERE parent_equipment_id=?
    if (!dbu::execute(
            "UPDATE equipment SET responsible_id = ? WHERE parent_equipment_id = ?",
            { newResponsibleId.isEmpty() ? QVariant() : QVariant(newResponsibleId),
              equipmentId })) {
        if (errorOut)
            *errorOut = QStringLiteral("Не удалось обновить ответственного у подключённой техники.");
        return false;
    }

    // 2. Заметка (аналог таблицы Zametki): автор/текст/дата/оборудование/место.
    const QString noteText = QStringLiteral("Смена ответственного с %1 на %2")
                                 .arg(oldShown, newShown);

    QVariant locationId;
    QString compName;
    {
        DbQuery q = dbu::select(
            "SELECT location_id, "
            "       COALESCE(NULLIF(network_name, ''), NULLIF(alias, ''), "
            "                NULLIF(inventory_number, '')) "
            "FROM equipment WHERE id = ?", { equipmentId });
        if (q.next()) {
            locationId = q.value(0);
            compName = q.value(1).toString();
        }
    }
    QString placeText;
    if (!locationId.toString().isEmpty()) {
        placeText = dbu::scalar("SELECT name FROM locations WHERE id = ?",
                                { locationId }).toString();
    }

    if (!dbu::execute(
            "INSERT INTO notes (id, equipment_id, date, author, text, "
            "                   location_id, comp_name, place_text) "
            "VALUES (?, ?, ?, ?, ?, ?, ?, ?)",
            { dbu::uuid(),
              equipmentId,
              QDate::currentDate().toString(Qt::ISODate),
              DatabaseManager::instance().currentUserLogin(),
              noteText,
              locationId.isValid() && !locationId.toString().isEmpty()
                  ? locationId : QVariant(),
              compName.isEmpty() ? QVariant() : QVariant(compName),
              placeText.isEmpty() ? QVariant() : QVariant(placeText) })) {
        if (errorOut)
            *errorOut = QStringLiteral("Не удалось записать заметку о смене ответственного.");
        return false;
    }

    // 3. Журнал действий (аналог SaveActivityToLogDB).
    DatabaseManager::instance().logAction(
        "update", "equipment", equipmentId,
        QStringLiteral("Каскадная смена ответственного с %1 на %2 у подключённой "
                       "техники; заметка: <b>%3</b>").arg(oldShown, newShown, noteText));

    return true;
}

void MainWindow::loadMaintenanceData(const QString &equipmentId)
{
    QSqlQueryModel *model = new QSqlQueryModel(this);

    DbQuery query = DatabaseManager::instance().exec(
        "SELECT m.id, m.date, m.type, m.work_description, "
        "       (SELECT name FROM responsible_persons WHERE id = m.responsible_id) as responsible, "
        "       m.completion_date, "
        "       CASE WHEN m.is_completed THEN '✅ Выполнено' ELSE '❌ Не выполнено' END as status "
        "FROM maintenance m "
        "WHERE m.equipment_id = ? "
        "ORDER BY m.date DESC", {equipmentId});

    model->setQuery(std::move(query));
    model->setHeaderData(0, Qt::Horizontal, "ID");
    model->setHeaderData(1, Qt::Horizontal, "Дата");
    model->setHeaderData(2, Qt::Horizontal, "Тип ТО");
    model->setHeaderData(3, Qt::Horizontal, "Работы");
    model->setHeaderData(4, Qt::Horizontal, "Ответственный");
    model->setHeaderData(5, Qt::Horizontal, "Дата завершения");
    model->setHeaderData(6, Qt::Horizontal, "Статус");

    ui->maintenanceTable->setModel(model);
    ui->maintenanceTable->setColumnHidden(0, true);
    ui->maintenanceTable->resizeColumnsToContents();
}

QString MainWindow::getCurrentEquipmentId()
{
    return m_currentEquipmentId;
}

// Этап 14В (заметки 4/5/10): видимость элементов карточки по категории.
//  1 Системный блок и поля BIOS - только компьютеры (АРМ/сервер/ноутбук);
//  2 вкладки ПО и Периферия - тоже только компьютеры;
//  3 вкладка Сеть - у ЛЮБОЙ техники: сетевой интерфейс бывает не
//    только у ПК/оргтехники/ИБП, но и у прочих устройств (ленточные
//    библиотеки, дисковые массивы, консоли и т.п.). Пустой список
//    интерфейсов ничего не ломает, а добавить их можно в любой карточке.
// Значения скрытых полей не затираются: скрытие меняет только видимость.

void MainWindow::updateCardVisibility()
{
    const QString typeId = ui->typeCombo
                               ? ui->typeCombo->currentData().toString()
                               : QString();
    const QString cat = typeId.isEmpty()
        ? QString()
        : dbu::scalar("SELECT category FROM equipment_types WHERE id = ?",
                      { typeId }).toString();
    const bool isComputer = cat == QLatin1String("pc")
                            || cat == QLatin1String("server");

    if (m_systemGroup)
        m_systemGroup->setVisible(isComputer);
    if (m_biosVersionLabel)
        m_biosVersionLabel->setVisible(isComputer);
    if (m_biosVersionEdit)
        m_biosVersionEdit->setVisible(isComputer);
    if (m_biosDateLabel)
        m_biosDateLabel->setVisible(isComputer);
    if (m_biosDateRow)
        m_biosDateRow->setVisible(isComputer);

    const auto setTabVisible = [this](QWidget *w, bool visible) {
        const int idx = w ? ui->tabWidget->indexOf(w) : -1;
        if (idx >= 0)
            ui->tabWidget->setTabVisible(idx, visible);
    };
    if (m_containerMode) {
        // Для контейнеров/серверных стоек карточка техники не показывается:
        // скрываем вкладки, не относящиеся к объекту учёта-контейнеру.
        setTabVisible(ui->componentsTab, false);
        setTabVisible(m_networkWidget, false);
        setTabVisible(m_usersWidget, false);
        return;
    }
    setTabVisible(ui->componentsTab, true);
    setTabVisible(m_softwareWidget, isComputer);
    setTabVisible(m_peripheralsWidget, isComputer);
    // Сеть - всегда (см. комментарий к функции).
    setTabVisible(m_networkWidget, true);
    setTabVisible(m_usersWidget, true);
}

bool MainWindow::validateEquipmentInputs()
{
    if (ui->typeCombo->currentIndex() <= 0) {
        showError("Выберите тип техники");
        return false;
    }

    if (ui->locationCombo->currentIndex() <= 0) {
        showError("Выберите размещение");
        return false;
    }

    // Этап 14В (заметка 7): имя объекта обязательно, инвентарный номер -
    // нет: в базе могут быть объекты для обслуживания (не учёта).
    // Обратная связь: у печатающих устройств авторитетно поле класс-
    // карточки (PrinterWidget, Состав ТС) - проверяем его, иначе
    // имя, введённое только там, не проходило валидацию главной формы.
    const bool printerCard = currentCardIsPrinter();
    const QString objectName = printerCard
        ? m_printerWidget->networkNameText().trimmed()
        : ui->networkNameEdit->text().trimmed();
    if (objectName.isEmpty()) {
        showError("Укажите имя объекта (сетевое имя)");
        if (!printerCard)
            ui->networkNameEdit->setFocus();
        return false;
    }

    return true;
}

void MainWindow::showError(const QString &message)
{
    QMessageBox::critical(this, "Ошибка", message);
}

// ---------------------------------------------------------------------
// Этап 6: печать (аналог MOD_OPENOFFICE, spec §25). Общий помощник:
// генерирует HTML через DocumentGenerator и открывает диалог
// PrintPreviewDialog (QPrintPreviewWidget: печать / HTML / PDF).
// ---------------------------------------------------------------------
void MainWindow::openPrintPreview(const QString &title, const QString &html,
                                  const QString &generateError)
{
    if (!generateError.isEmpty() || html.isEmpty()) {
        showError(generateError.isEmpty()
                      ? QStringLiteral("Не удалось сформировать документ")
                      : generateError);
        return;
    }
    DatabaseManager::instance().logAction(
        QStringLiteral("print"), QStringLiteral("print_preview"), QString(),
        QStringLiteral("Открыт документ печати: %1").arg(title));
    PrintPreviewDialog dlg(title, html, this);
    dlg.exec();
}

void MainWindow::printEquipmentPassport(const QString &equipmentId)
{
    if (!requirePermission("reports")) // печать/отчёты
        return;
    QString err;
    QString html;
    if (DocumentGenerator::isPc(equipmentId)) {
        // OOO_SEND_PK / WRD_SEND_PK - Паспорт Компьютера
        html = DocumentGenerator::passportPC(equipmentId, &err);
    } else {
        // PASSWORD_MFU / PASSWORD_NET / PASSWORD_OTH
        html = DocumentGenerator::passportPeripheral(equipmentId, &err);
    }
    if (html.isEmpty() && err.isEmpty())
        err = QStringLiteral("Запись не найдена или пуста");
    openPrintPreview(QStringLiteral("Паспорт"), html, err);
}

void MainWindow::printEquipmentSoftware(const QString &equipmentId)
{
    if (!requirePermission("reports"))
        return;
    QString err;
    const QString html =
        DocumentGenerator::softwareListForEquipment(equipmentId, &err);
    if (html.isEmpty() && err.isEmpty())
        err = QStringLiteral("Запись не найдена или пуста");
    openPrintPreview(QStringLiteral("Список ПО"), html, err);
}

void MainWindow::printLocationBlanc(const QString &locationId)
{
    if (!requirePermission("reports"))
        return;
    QString err;
    const QString html = DocumentGenerator::placeBlanc(locationId, &err);
    openPrintPreview(QStringLiteral("Бланк объекта"), html, err);
}

void MainWindow::printLocationPassports(const QString &locationId)
{
    if (!requirePermission("reports"))
        return;
    QString err;
    // Пачечная печать (ПаспортКомпьютераToolStripMenuItem): паспорт ПК
    // каждого несписанного ПК места со страницами-разрывами.
    const QString html =
        DocumentGenerator::passportsBatchForLocation(locationId, &err);
    openPrintPreview(QStringLiteral("Паспорта компьютеров объекта"), html, err);
}

void MainWindow::printLocationSoftwareList(const QString &locationId)
{
    if (!requirePermission("reports"))
        return;
    QString err;
    // SoftInstall по месту: список ПО каждого ПК места (страницы-разрывы).
    const QString html =
        DocumentGenerator::softwareListBatchForLocation(locationId, &err);
    openPrintPreview(QStringLiteral("Список ПО объекта"), html, err);
}

bool MainWindow::requirePermission(const QString &key)
{
    DatabaseManager &db = DatabaseManager::instance();
    if (db.hasPermission(key))
        return true;

    db.logAction("access_denied", "permission", key,
                 QString("Отказано в доступе: %1").arg(key));
    QMessageBox::warning(this, "Доступ запрещён",
        "Недостаточно прав для выполнения этого действия.\n\n"
        "Обратитесь к администратору.");
    return false;
}

// Слоты для действий
void MainWindow::onActionAddTriggered()
{
    if (!requirePermission("equipment_add"))
        return;
    if (!confirmLeaveCurrentCard())
        return;
    qDebug() << "Add button clicked";

    // Очищаем форму для новой записи
    clearEquipmentForm();
    setContainerMode(false);
    m_currentLocationId.clear();
    m_currentContainerId.clear();

    // Показываем редактор, скрываем placeholder. Если до этого была
    // открыта страница объекта (здание/этаж/кабинет) или схема стойки,
    // переключаем правую панель обратно на карточку техники — иначе
    // форма готовится на скрытой странице и кнопка "Добавить" визуально
    // ничего не делает.
    if (ui->rightPagesStack)
        ui->rightPagesStack->setCurrentIndex(0);
    ui->infoPlaceholder->setVisible(false);
    ui->scrollArea->setVisible(true);

    // Если выбран кабинет или контейнер в дереве, устанавливаем его
    QModelIndex current = ui->treeView->currentIndex();
    if (current.isValid()) {
        QString type = current.data(Qt::UserRole + 1).toString();
        QString id = current.data(Qt::UserRole).toString();
        qDebug() << "Current selection:" << type << id;

        if (type == "room") {
            int index = ui->locationCombo->findData(id);
            if (index >= 0) {
                ui->locationCombo->setCurrentIndex(index);
                qDebug() << "Location set to room:" << id;
            }
        } else if (type == "container") {
            int index = ui->containerCombo->findData(id);
            if (index >= 0) {
                ui->containerCombo->setCurrentIndex(index);
                qDebug() << "Container set:" << id;
            }
        }
    }

    // Устанавливаем фокус на вкладку информации
    ui->tabWidget->setCurrentWidget(ui->infoTab);

    // Устанавливаем фокус на поле инвентарного номера
    ui->inventoryEdit->setFocus();

    // Автоподстановка кабинета выше изменила форму после очистки -
    // запоминаем её как исходное состояние новой карточки, иначе
		// переход/закрытие сразу спросит о несохранённых изменениях.
    captureCardBaseline();

    qDebug() << "Add button finished";
}

void MainWindow::onActionDeleteTriggered()
{
    if (!requirePermission("equipment_delete"))
        return;
    if (m_currentEquipmentId.isEmpty()) {
        showError("Выберите технику для удаления");
        return;
    }
    if (m_storageLocked
        || ui->statusCombo->currentData().toString()
               == QLatin1String("storage")) {
        QMessageBox::information(
            this, QStringLiteral("Устройство на складе"),
            QStringLiteral("Нельзя списать устройство, пока оно числится на "
                           "складе. Сначала верните его в учёт, изменив "
                           "состояние карточки."));
        return;
    }
    
    QMessageBox::StandardButton reply = QMessageBox::question(this, "Подтверждение",
        "Пометить технику как списанную?\n"
        "Она будет отображаться зачёркнутой в дереве.",
        QMessageBox::Yes | QMessageBox::No);
    
    if (reply == QMessageBox::Yes) {
        DbQuery query;
        query.prepare("UPDATE equipment SET is_written_off = 1 WHERE id = ?");
        query.addBindValue(m_currentEquipmentId);
        
        if (query.exec()) {
            m_treeModel->updateEquipment(m_currentEquipmentId);
            clearEquipmentForm();
            QMessageBox::information(this, "Успех", "Техника помечена как списанная");
        } else {
            showError("Ошибка при списании:\n" + query.lastError().text());
        }
    }
}

void MainWindow::onActionSaveTriggered()
{
		// Глобальная кнопка Сохранить сохраняет то, что открыто справа:
    // страницу свойств объекта структуры или карточку техники.
    if (isPlacePageActive()) {
        if (m_placeInfoWidget)
            m_placeInfoWidget->saveChanges();
        return;
    }
    if (isContainerPageActive()) {
        // Раскладка стойки сохраняется сразу при каждом размещении/снятии;
				// глобальная Сохранить лишь перечитывает её из БД.
        if (m_containerRackWidget)
            m_containerRackWidget->refresh();
        statusBar()->showMessage(
            QStringLiteral("Раскладка стойки сохраняется автоматически"), 3000);
        return;
    }
    if (!isEquipmentCardActive()) {
        QMessageBox::information(
            this, QStringLiteral("Сохранение"),
            QStringLiteral("Выберите объект учёта или карточку техники "
                           "для сохранения."));
        return;
    }
    // Работает и для новой (ещё не сохранённой) техники:
    // saveEquipmentData() выполняет INSERT, когда m_currentEquipmentId пуст.
    onSaveEquipment();
}

void MainWindow::onActionDictionariesTriggered()
{
    if (!requirePermission("dictionaries_admin"))
        return;
    QMenu menu(this);

    QAction *locationAction = menu.addAction("🏢 Здания и кабинеты");
    menu.addSeparator();
    QAction *dictionaryAction = menu.addAction("📚 Справочники");

    QAction *selected = menu.exec(QCursor::pos());

    if (selected == locationAction) {
        onLocationEditorRequested();  // Вызываем метод
    } else if (selected == dictionaryAction) {
        onDictionaryEditorRequested(); // Вызываем метод
    }
}

void MainWindow::onActionMaintenanceTriggered()
{
    // Для выбранной техники открываем добавление записи ТО,
    // иначе - общий журнал технического обслуживания.
    if (!m_currentEquipmentId.isEmpty())
        onAddMaintenance();
    else
        onActionMaintenanceRegisterTriggered();
}

void MainWindow::onSearchTextChanged(const QString &text)
{
    if (!m_treeProxy)
        return;
    const QString needle = text.trimmed();
    // Поиск/фильтр проверяет потомков рекурсивно, поэтому перед
    // фильтрацией догружаем все отложенные ветви. Это происходит только
    // при явном поиске, а не при старте.
    if (!needle.isEmpty() && m_treeModel) {
        QApplication::setOverrideCursor(Qt::WaitCursor);
        m_treeModel->ensureAllLoaded();
        QApplication::restoreOverrideCursor();
    }
    // Фильтр по SearchTextRole: учитывает NET_NAME, PSEVDONIM и прочие
    // поля независимо от текущего режима имён (spec §27).
    m_treeProxy->setFilterText(needle);
    // Показываем совпадения развёрнутыми (прокси сохраняет ветви).
    // При пустом поле не разворачиваем дерево: иначе expandAll() догрузил
    // бы верхние ветви без запроса пользователя.
    if (!needle.isEmpty())
        ui->treeView->expandAll();
}


// Слоты редактора техники
void MainWindow::onSaveEquipment()
{
    // Право зависит от операции: для новой карточки - equipment_add,
    // для существующей - equipment_edit.
    const bool isNew = m_currentEquipmentId.isEmpty();
    if (!requirePermission(isNew ? "equipment_add" : "equipment_edit"))
        return;
    if (!validateEquipmentInputs()) {
        return;
    }

    // Этап 19 (пп. 1): проверка уникальности серийных/инвентарных номеров
    // (настройки app_config.serial_unique / inventory_unique, аналог BKO).
    if (!checkUniqueNumbersOnSave())
        return;

    saveEquipmentData();
}

bool MainWindow::checkUniqueNumbersOnSave()
{
    if (!ui)
        return true;

    // По умолчанию: серийники - включено (аналог BKO), инвентарники - нет.
    const DatabaseManager &db = DatabaseManager::instance();
    const bool serialCheck =
        db.configValue(QStringLiteral("serial_unique"), QStringLiteral("1"))
            .trimmed() == QLatin1String("1");
    const bool inventoryCheck =
        db.configValue(QStringLiteral("inventory_unique"), QStringLiteral("0"))
            .trimmed() == QLatin1String("1");
    if (!serialCheck && !inventoryCheck)
        return true;

    uniquechecks::Check check;
    check.serial = ui->serialEdit->text();
    check.inventory = ui->inventoryEdit->text();
    check.excludeId = m_currentEquipmentId;
    check.checkSerial = serialCheck;
    check.checkInventory = inventoryCheck;

    const QStringList conflicts = uniquechecks::checkEquipment(check);
    if (conflicts.isEmpty())
        return true;

    QMessageBox::warning(this, "Совпадение номеров",
        QStringLiteral("Сохранение отменено - номера уже заняты:\n%1")
            .arg(conflicts.join(QStringLiteral("\n"))));
    return false;
}

void MainWindow::updatePageCountersVisibility(bool printing)
{
    // Счётчик страниц / напечатано страниц имеет смысл только для
    // печатающих устройств (specfrmComputers: sSTAB2 - Printer/MFU/KOpir,
    // плюс факс).
    if (m_pageCounterLabel)
        m_pageCounterLabel->setVisible(printing);
    if (m_pagesPrintedLabel)
        m_pagesPrintedLabel->setVisible(printing);
    if (m_pageCounterSpin)
        m_pageCounterSpin->setVisible(printing);
    if (m_pagesPrintedSpin)
        m_pagesPrintedSpin->setVisible(printing);
}

void MainWindow::updatePrinterOnlyFieldsVisibility(bool usePrinterWidget)
{
    // Обратная связь (п.7 и повторно: счётчики/сетевое имя): у
    // печатающих устройств глобальная Сохранить берёт Сетевое
    // имя, Счётчик страниц, Напечатано страниц и Примечания
    // из класс-карточки (PrinterWidget, вкладка Состав ТС; те же
    // колонки equipment). Поля главной формы для таких карточек
    // скрываются, чтобы не смущали; у прочих типов поля Сетевое
    // имя и Примечания остаются (а счётчики страниц не трогаем -
    // ими управляет updatePageCountersVisibility: факс - видны,
    // остальные - скрыты).
    if (usePrinterWidget) {
        if (m_notesLabel)
            m_notesLabel->setVisible(false);
        if (m_notesEdit)
            m_notesEdit->setVisible(false);
        if (m_pageCounterLabel)
            m_pageCounterLabel->setVisible(false);
        if (m_pageCounterSpin)
            m_pageCounterSpin->setVisible(false);
        if (m_pagesPrintedLabel)
            m_pagesPrintedLabel->setVisible(false);
        if (m_pagesPrintedSpin)
            m_pagesPrintedSpin->setVisible(false);
        if (ui->networkNameLabel)
            ui->networkNameLabel->setVisible(false);
        if (ui->networkNameEdit)
            ui->networkNameEdit->setVisible(false);
    } else {
        if (m_notesLabel)
            m_notesLabel->setVisible(true);
        if (m_notesEdit)
            m_notesEdit->setVisible(true);
        if (ui->networkNameLabel)
            ui->networkNameLabel->setVisible(true);
        if (ui->networkNameEdit)
            ui->networkNameEdit->setVisible(true);
    }
}

bool MainWindow::currentCardIsPrinter() const
{
    return m_printerWidget &&
           qobject_cast<PrinterWidget *>(m_currentComponentsWidget) != nullptr;
}

void MainWindow::onTypeChanged(int index)
{
    qDebug() << "===== onTypeChanged START =====";
    qDebug() << "Index:" << index;
    qDebug() << "isLoading:" << m_isLoading;

    if (index <= 0) {
        // Тип не выбран - счётчики страниц скрываем.
        updatePageCountersVisibility(false);
        updatePrinterOnlyFieldsVisibility(false);
        qDebug() << "Index <= 0, returning";
        return;
    }

    QString typeName = ui->typeCombo->currentText();
    QString typeId = ui->typeCombo->currentData().toString();

    qDebug() << "Type changed to:" << typeName;
    qDebug() << "Type ID:" << typeId;
    qDebug() << "Current equipment ID:" << m_currentEquipmentId;

    // Определяем категорию типа техники по справочнику equipment_types.
    QString category;
    if (!typeId.isEmpty()) {
        const QVariant cat = dbu::scalar(
            "SELECT category FROM equipment_types WHERE id = ?", {typeId});
        if (cat.isValid())
            category = cat.toString().trimmed().toLower();
    }

    // Этап 16: категория учёта ( gbc Учёт и эксплуатация)
    // выбирается автоматически по категории типа - только при ручном
    // выборе в редакторе, не при восстановлении сохранённой карточки
    // (там категория уже в БД и не должна перетираться типом).
    if (m_categoryCombo && !category.isEmpty()
        && !m_isLoading && !m_cardRestoreActive) {
        const int catIdx = m_categoryCombo->findData(category);
        if (catIdx >= 0 && catIdx != m_categoryCombo->currentIndex())
            m_categoryCombo->setCurrentIndex(catIdx);
    }

    // Резервное определение по русскому названию, если категория не найдена.
    const bool nameLooksPc = typeName.contains("Сервер") || typeName.contains("АРМ") ||
                             typeName.contains("Ноутбук") || typeName.contains("Планшет");
    const bool nameLooksPrinter = typeName.contains("Принтер") || typeName.contains("МФУ") ||
                                  typeName.contains("Копир");
    // Багрепорт №10 п.1: сканер - НЕ печатающее устройство (картриджей не
    // имеет): даже при категории printer-типа ведём его как прочее
    // оборудование (sSTAB3, справочник сканеры).
    const bool isScannerType =
        m_legacyTypeTag == QLatin1String("SCANER") ||
        typeName.contains("Сканер", Qt::CaseInsensitive);

    // Этап 3а: автозаполнение тега BKO (TipTehn), когда имя выбранного типа
    // техники совпадает с легальным значением. Ручные значения не перетираются.
    maybeAutoFillLegacyTag();

    // Этап 3б: вид вкладки Состав ТС выбирается по ПРИОРИТЕТУ - сначала
    // legacy_type_tag (TipTehn; spec frmComputers §13: PC->sSTAB1,
    // Printer/MFU/KOpir->sSTAB2, NET->sSTAB4, прочее->sSTAB3), fallback -
    // категория техники (equipment_types.category).
    const QString legacyTag = m_legacyTypeTag;

    const bool tagPc = legacyTag == QLatin1String("PC");
    const bool tagPrinter = legacyTag == QLatin1String("Printer") ||
                            legacyTag == QLatin1String("MFU") ||
                            legacyTag == QLatin1String("KOpir");
    const bool tagNet = legacyTag == QLatin1String("NET");
    static const QSet<QString> legacyOtherTags = {
        QStringLiteral("MONITOR"), QStringLiteral("USB"), QStringLiteral("IBP"),
        QStringLiteral("SOUND"), QStringLiteral("KEYB"), QStringLiteral("MOUSE"),
        QStringLiteral("SCANER"), QStringLiteral("PHOTO"), QStringLiteral("FAX"),
        QStringLiteral("PHONE"), QStringLiteral("ZIP"), QStringLiteral("FS"),
        QStringLiteral("OT")};
    const bool tagOther = legacyOtherTags.contains(legacyTag);

    // Этап 16: Операционная система и Антивирус -
    // только у АРМ/сервер/ноутбук (pc/server; fallback - имя типа
    // или легаси-тег PC при пустой категории).
    updateOsAntivirusVisibility(
        category == QLatin1String("pc") || category == QLatin1String("server")
        || (category.isEmpty()
            && (nameLooksPc || legacyTag == QLatin1String("PC"))));

    const bool usePcWidget = tagPc || (category == "pc" || category == "server") ||
                             (category.isEmpty() && nameLooksPc);
    const bool usePrinterWidget = !isScannerType &&
        (tagPrinter || (category == "printer") ||
         (category.isEmpty() && nameLooksPrinter));
    const bool useNetWidget = tagNet || category == "network";
    const bool useOtherWidget = tagOther || isScannerType ||
        (!usePcWidget && !usePrinterWidget && !useNetWidget &&
         (category == "peripheral" || category == "monitor" ||
          category == "ups" || category == "other"));

    // Счётчики страниц - только у печатающих устройств: принтер/МФУ/копир
    // (sSTAB2) + факс (legacy-тег FAX или Факс в названии типа).
    const bool isPrinting = usePrinterWidget ||
        legacyTag == QLatin1String("FAX") ||
        typeName.contains("Факс", Qt::CaseInsensitive);
    updatePageCountersVisibility(isPrinting);
    // Поля, дублирующие класс-карточку принтера (сетевое имя/счётчики/
    // примечания), живут на вкладке Состав ТС (PrinterWidget); поля
    // главной формы скрываем. У факса класс-карточки нет - поля
    // главной формы остаются.
    updatePrinterOnlyFieldsVisibility(usePrinterWidget);

    qDebug() << "Resolved category:" << category
             << "legacyTag:" << legacyTag
             << "usePcWidget:" << usePcWidget
             << "usePrinterWidget:" << usePrinterWidget
             << "useNetWidget:" << useNetWidget
             << "useOtherWidget:" << useOtherWidget;

    // Создаем соответствующий виджет
    if (usePcWidget) {

        qDebug() << "Creating PC Components Widget";

        if (!m_pcComponentsWidget) {
            qDebug() << "Initializing new PCComponentsWidget";
            m_pcComponentsWidget = new PCComponentsWidget(this);
            m_pcComponentsWidget->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
        }

        // ВАЖНО: Проверяем, добавлен ли уже виджет в stack
        if (ui->componentsStack->indexOf(m_pcComponentsWidget) == -1) {
            qDebug() << "Adding PCComponentsWidget to stack";
            ui->componentsStack->addWidget(m_pcComponentsWidget);
        }

        m_currentComponentsWidget = m_pcComponentsWidget;

        // Если редактируем существующую технику, загружаем данные
        if (!m_currentEquipmentId.isEmpty()) {
            qDebug() << "Setting equipment ID for PC widget:" << m_currentEquipmentId;
            m_pcComponentsWidget->setEquipmentId(m_currentEquipmentId);
            m_pcComponentsWidget->loadData();
        }

        // Показываем виджет
        qDebug() << "Setting current widget to PCComponentsWidget";
        ui->componentsStack->setCurrentWidget(m_pcComponentsWidget);

        // Переключаем вкладку
        qDebug() << "Switching to components tab";
        ui->tabWidget->setCurrentWidget(ui->componentsTab);

    } else if (usePrinterWidget) {

        qDebug() << "Creating Printer Widget";

        if (!m_printerWidget) {
            qDebug() << "Initializing new PrinterWidget";
            m_printerWidget = new PrinterWidget(this);
            m_printerWidget->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
        }

        // ВАЖНО: Проверяем, добавлен ли уже виджет в stack
        if (ui->componentsStack->indexOf(m_printerWidget) == -1) {
            qDebug() << "Adding PrinterWidget to stack";
            ui->componentsStack->addWidget(m_printerWidget);
        }

        m_currentComponentsWidget = m_printerWidget;

        // Багрепорт №10 пп.2–3: модели - из справочника класса
        // (Принтер -> printer, МФУ -> mfu, Копир -> kopir), а не из
        // общего Все модели с выборкой printer/mfu.
        QString printerDict = dictmodels::codeForTypeName(typeName);
        if (printerDict.isEmpty())
            printerDict = QStringLiteral("printer");
        m_printerWidget->setModelDictTypes({printerDict});

        if (!m_currentEquipmentId.isEmpty()) {
            qDebug() << "Setting equipment ID for Printer widget:" << m_currentEquipmentId;
            m_printerWidget->setEquipmentId(m_currentEquipmentId);
            m_printerWidget->loadData();
        }

        // Показываем виджет
        qDebug() << "Setting current widget to PrinterWidget";
        ui->componentsStack->setCurrentWidget(m_printerWidget);

        // Переключаем вкладку
        qDebug() << "Switching to components tab";
        ui->tabWidget->setCurrentWidget(ui->componentsTab);

    } else if (useNetWidget) {

        // Этап 3б: сетевое оборудование (NET) - вкладка Служба сети (sSTAB4)
        qDebug() << "Creating NetDevice Widget";

        if (!m_netDeviceWidget) {
            qDebug() << "Initializing new NetDeviceWidget";
            m_netDeviceWidget = new NetDeviceWidget(this);
            m_netDeviceWidget->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
        }

        // ВАЖНО: Проверяем, добавлен ли уже виджет в stack
        if (ui->componentsStack->indexOf(m_netDeviceWidget) == -1) {
            ui->componentsStack->addWidget(m_netDeviceWidget);
        }

        m_currentComponentsWidget = m_netDeviceWidget;

        if (!m_currentEquipmentId.isEmpty()) {
            m_netDeviceWidget->setEquipmentId(m_currentEquipmentId);
            m_netDeviceWidget->loadData();
        } else {
            // Новая техника: пустое состояние вместо данных прежней карточки.
            m_netDeviceWidget->setEquipmentId(QString());
            m_netDeviceWidget->loadData();
        }

        // Багрепорт №10 п.4 (уточнение от пользователя): поле Модель
        // сетевых устройств - справочник Сетевые устройства (dev_net:
        // модели коммутаторов/маршрутизаторов); адаптеры (net) - карты
        // для ПК и в списке устройств шумят.
        m_netDeviceWidget->setModelDictTypes({
            QStringLiteral("dev_net")});

        ui->componentsStack->setCurrentWidget(m_netDeviceWidget);
        ui->tabWidget->setCurrentWidget(ui->componentsTab);

    } else if (useOtherWidget) {

        // Этап 3б: прочее оборудование - вкладка Прочее оборудование (sSTAB3)
        qDebug() << "Creating OtherDevice Widget";

        if (!m_otherDeviceWidget) {
            qDebug() << "Initializing new OtherDeviceWidget";
            m_otherDeviceWidget = new OtherDeviceWidget(this);
            m_otherDeviceWidget->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
            // Привязка/отвязка периферии меняет PCL-иерархию дерева (PCL)
            connect(m_otherDeviceWidget, &OtherDeviceWidget::structureChanged,
                    this, [this]() {
                        if (m_treeModel) {
                            m_treeModel->loadFromDatabase();
                        }
                    });
        }

        // ВАЖНО: Проверяем, добавлен ли уже виджет в stack
        if (ui->componentsStack->indexOf(m_otherDeviceWidget) == -1) {
            ui->componentsStack->addWidget(m_otherDeviceWidget);
        }

        m_currentComponentsWidget = m_otherDeviceWidget;

        // ИБП: карточка получает блок мониторинга UPS MIB. Режим передаём
        // явно - у новой карточки ещё нет type_id в БД, а виджет
        // переиспользуется при переключении между типами.
        const bool isUps = category == QLatin1String("ups")
            || legacyTag == QLatin1String("IBP")
            || typeName.contains(QStringLiteral("ибп"), Qt::CaseInsensitive)
            || typeName.contains(QStringLiteral("ups"), Qt::CaseInsensitive)
            || typeName.contains(QStringLiteral("бесперебой"),
                                 Qt::CaseInsensitive);
        m_otherDeviceWidget->setUpsMode(isUps);

        if (!m_currentEquipmentId.isEmpty()) {
            m_otherDeviceWidget->setEquipmentId(m_currentEquipmentId);
            m_otherDeviceWidget->loadData();
        } else {
            m_otherDeviceWidget->setEquipmentId(QString());
            m_otherDeviceWidget->loadData();
        }

        // Багрепорт №10 п.4: поле Модель для ИБП/мониторов/мыши и пр.;
        // источник - справочник класса (dictmodels::codeForTypeName).
        m_otherDeviceWidget->setModelDictTypes(
            dictmodels::codeForTypeName(typeName).isEmpty()
                ? QStringList()
                : QStringList{dictmodels::codeForTypeName(typeName)});

        ui->componentsStack->setCurrentWidget(m_otherDeviceWidget);
        ui->tabWidget->setCurrentWidget(ui->componentsTab);

    } else {
        qDebug() << "No specialized widget for type:" << typeName;
        ui->tabWidget->setCurrentWidget(ui->infoTab);
    }

    qDebug() << "===== onTypeChanged END =====";
}

// Слоты ТО
void MainWindow::onAddMaintenance()
{
    if (m_currentEquipmentId.isEmpty()) {
        showError("Сначала выберите или сохраните технику");
        return;
    }

    MaintenanceEditDialog dlg(m_currentEquipmentId, QString(), this);
    if (dlg.exec() == QDialog::Accepted) {
        loadMaintenanceData(m_currentEquipmentId);
    }
}

void MainWindow::onEditMaintenance()
{
    if (m_currentEquipmentId.isEmpty()) {
        showError("Сначала выберите технику");
        return;
    }

    QModelIndex current = ui->maintenanceTable->currentIndex();
    if (!current.isValid()) {
        showError("Выберите запись ТО для редактирования");
        return;
    }

    const QString id = current.sibling(current.row(), 0).data().toString();
    MaintenanceEditDialog dlg(m_currentEquipmentId, id, this);
    if (dlg.exec() == QDialog::Accepted) {
        loadMaintenanceData(m_currentEquipmentId);
    }
}

void MainWindow::onDeleteMaintenance()
{
    if (m_currentEquipmentId.isEmpty())
        return;

    QModelIndex current = ui->maintenanceTable->currentIndex();
    if (!current.isValid()) {
        showError("Выберите запись ТО для удаления");
        return;
    }

    const QString id = current.sibling(current.row(), 0).data().toString();
    if (QMessageBox::question(this, "Подтверждение",
            "Удалить выбранную запись технического обслуживания?",
            QMessageBox::Yes | QMessageBox::No) != QMessageBox::Yes)
        return;

    dbu::execute("DELETE FROM maintenance WHERE id = ?", {id});
    DatabaseManager::instance().logAction("delete", "maintenance", id, QString());
    loadMaintenanceData(m_currentEquipmentId);
}

void MainWindow::updateStatusBar()
{
    DatabaseManager& dbManager = DatabaseManager::instance();
    QString dbType = dbManager.database().driverName();
    
    const QString login = dbManager.currentUserLogin().isEmpty()
                              ? QStringLiteral("—")
                              : dbManager.currentUserLogin();
    QString statusText = QString("Готов к работе | Пользователь: %1 | База данных: %2")
                            .arg(login, dbType);
    ui->statusbar->showMessage(statusText);

    // Блок Статистика (все пять меток) обновляет updateStatsCounters.
    updateStatsCounters(m_currentLocationId);
}

// ---------------------------------------------------------------------
// Счётчики статистики левой панели (спека §24).
// Обновляются ВСЕ пять меток: всего / в здании / в кабинете /
// не на балансе / списано.
// ---------------------------------------------------------------------
void MainWindow::updateStatsCounters(const QString &locationId)
{
    if (!ui->offBalanceTechLabel || !ui->writtenOffTechLabel)
        return;
    if (!ui->totalTechLabel || !ui->buildingTechLabel || !ui->roomTechLabel)
        return;

    // Рекурсивный спуск от узла: сам узел + все вложенные.
    const auto countUnder = [](const QString &rootId) -> int {
        return dbu::scalar(
                   "WITH RECURSIVE down AS ("
                   "  SELECT id FROM locations WHERE id = ?"
                   "  UNION ALL"
                   "  SELECT l.id FROM locations l JOIN down ON l.parent_id = down.id"
                   ") SELECT COUNT(*) FROM equipment e "
                   "WHERE e.location_id IN (SELECT id FROM down) "
                   "  AND COALESCE(e.is_written_off,0) = 0",
                   {rootId}).toInt();
    };

    // Техники всего - не списанная техника во всей БД.
    const int total = dbu::scalar(
        "SELECT COUNT(*) FROM equipment WHERE COALESCE(is_written_off,0) = 0").toInt();
    ui->totalTechLabel->setText(QString("Техники всего: %1 шт.").arg(total));

    if (locationId.isEmpty()) {
        // По всей базе: аналоги SELECT count(*) ... WHERE Balans=-1 / Spisan=-1.
        DbQuery q = dbu::select(
            "SELECT COALESCE(SUM(CASE WHEN COALESCE(is_off_balance,0) <> 0 "
            "                      THEN 1 ELSE 0 END), 0), "
            "       COALESCE(SUM(CASE WHEN COALESCE(is_written_off,0) <> 0 "
            "                         THEN 1 ELSE 0 END), 0) "
            "FROM equipment");
        int offBalance = 0;
        int writtenOff = 0;
        if (q.next()) {
            offBalance = q.value(0).toInt();
            writtenOff = q.value(1).toInt();
        }
        ui->offBalanceTechLabel->setText(QString("Не на балансе: %1 шт.").arg(offBalance));
        ui->writtenOffTechLabel->setText(QString("Списано: %1 шт.").arg(writtenOff));

        // Размещённая техника по всем зданиям.
        const int placed = dbu::scalar(
            "SELECT COUNT(*) FROM equipment "
            "WHERE location_id IS NOT NULL AND location_id <> '' "
            "  AND COALESCE(is_written_off,0) = 0").toInt();
        ui->buildingTechLabel->setText(QString("Техники в зданиях: %1 шт.").arg(placed));
        ui->roomTechLabel->setText(QStringLiteral("Техники в кабинете: -"));
        return;
    }

    // Для узла-места - по локации со всеми вложенными (та же логика,
    // что и в группе Статистика объекта страницы Объект).
    const PlaceInfoWidget::PlaceStats st =
        PlaceInfoWidget::statsForLocation(locationId);
    ui->offBalanceTechLabel->setText(
        QString("Не на балансе (место): %1 шт.").arg(st.offBalance));
    ui->writtenOffTechLabel->setText(
        QString("Списано (место): %1 шт.").arg(st.writtenOff));

    // Техники в здании: ближайшее здание-предок (или сам узел, если узел -
    // здание); иерархия здание->этаж->кабинет.
    const QString buildingId = dbu::scalar(
        "WITH RECURSIVE up AS ("
        "  SELECT id, parent_id, type, 0 AS depth FROM locations WHERE id = ?"
        "  UNION ALL"
        "  SELECT l.id, l.parent_id, l.type, up.depth + 1 "
        "    FROM locations l JOIN up ON l.id = up.parent_id"
        ") SELECT id FROM up WHERE type = 'building' "
        "ORDER BY depth DESC LIMIT 1", {locationId}).toString();
    if (!buildingId.isEmpty())
        ui->buildingTechLabel->setText(
            QString("Техники в здании: %1 шт.").arg(countUnder(buildingId)));
    else
        ui->buildingTechLabel->setText(QStringLiteral("Техники в здании: -"));

    // Техники в кабинете: для комнаты - её техника; для этажа - техника
    // этажа; для прочих узлов - прочерк.
    const QString nodeType = dbu::scalar(
        "SELECT type FROM locations WHERE id = ?", {locationId}).toString();
    if (nodeType == QLatin1String("room")) {
        ui->roomTechLabel->setText(
            QString("Техники в кабинете: %1 шт.").arg(countUnder(locationId)));
    } else if (nodeType == QLatin1String("floor")) {
        ui->roomTechLabel->setText(
            QString("Техники на этаже: %1 шт.").arg(countUnder(locationId)));
    } else {
        ui->roomTechLabel->setText(QStringLiteral("Техники в кабинете: -"));
    }
}

// Реализация методов для редакторов справочников
void MainWindow::onLocationEditorRequested()
{
    if (!requirePermission("dictionaries_admin"))
        return;
    LocationEditor editor(this);
    editor.exec();

    // Обновляем комбобоксы локаций
    loadEquipmentComboBoxes();
    // Обновляем дерево
    m_treeModel->loadFromDatabase();
}

void MainWindow::onDictionaryEditorRequested()
{
    DictionaryEditor editor(this);
    editor.exec();

    // Обновляем комбобоксы
    loadEquipmentComboBoxes();
}

void MainWindow::onSelectContainer()
{
    ContainerSelectorDialog dialog(this);
    if (dialog.exec() == QDialog::Accepted) {
        QString id = dialog.selectedContainerId();
        QString name = dialog.selectedContainerName();

        if (!id.isEmpty()) {
            int index = ui->containerCombo->findData(id);
            if (index >= 0) {
                ui->containerCombo->setCurrentIndex(index);
            } else {
                // Если контейнера нет в комбобоксе, добавляем
                ui->containerCombo->addItem(name, id);
                ui->containerCombo->setCurrentIndex(ui->containerCombo->count() - 1);
            }
        }
    }
}

void MainWindow::onActionContainersTriggered()
{
    // Открываем редактор справочников сразу на контейнерах
    DictionaryEditor editor(this);

    // Можно добавить метод для выбора конкретного справочника
    // или просто открыть общий редактор

    editor.exec();

    // Обновляем комбобокс контейнеров
    loadEquipmentComboBoxes();
}

// ---------------------------------------------------------------------
// Модули (этапы 2-6)
// ---------------------------------------------------------------------
void MainWindow::onActionSearchTriggered()
{
    SearchDialog dlg(this);
    if (dlg.exec() != QDialog::Accepted || dlg.selectedEquipmentId().isEmpty())
        return;

    const QString selectedId = dlg.selectedEquipmentId();
    const bool sameOpen = !m_currentEquipmentId.isEmpty()
        && selectedId == m_currentEquipmentId
        && isEquipmentCardActive();
    if (sameOpen && hasUnsavedChanges())
        return;
    if (!confirmLeaveCurrentCard())
        return;

    loadEquipmentData(selectedId);
    ui->infoPlaceholder->setVisible(false);
    ui->scrollArea->setVisible(true);
    ui->tabWidget->setCurrentWidget(ui->infoTab);
    DatabaseManager::instance().logAction("search", "equipment",
                                          selectedId, QString());
}

void MainWindow::onActionMaintenanceRegisterTriggered()
{
    if (!requirePermission("maintenance"))
        return;
    MaintenanceDialog dlg(this);
    dlg.exec();
    if (!m_currentEquipmentId.isEmpty())
        loadMaintenanceData(m_currentEquipmentId);
    updateStatusBar();
}

void MainWindow::onActionMovementsTriggered()
{
    if (!requirePermission("movements"))
        return;
    MovementsDialog dlg(this);
    dlg.exec();
    m_treeModel->loadFromDatabase();
}

void MainWindow::onActionNetworkTriggered()
{
    if (!requirePermission("network"))
        return;
    NetworkJournalDialog dlg(this);
    dlg.exec();
}

void MainWindow::onActionNetworkScanTriggered()
{
    if (!requirePermission("network"))
        return;
    NetworkScanDialog dlg(this);
    dlg.exec();
    // Сканер мог добавить карточки - перечитываем дерево.
    m_treeModel->loadFromDatabase();
}

void MainWindow::onActionRepairsTriggered()
{
    if (!requirePermission("repairs"))
        return;
    RepairsDialog dlg(this);
    dlg.exec();
    m_treeModel->loadFromDatabase();
}

void MainWindow::onActionSoftwareTriggered()
{
    if (!requirePermission("software"))
        return;
    SoftwareDialog dlg(this);
    dlg.exec();
}

void MainWindow::onActionZipStoreTriggered()
{
    // Этап 20 (пп. 2): универсальный склад ЗИП - то же право warehouse.
    if (!requirePermission("warehouse"))
        return;
    ZipStoreDialog dlg(this);
    dlg.exec();
    m_treeModel->loadFromDatabase();

    // Выдача/возврат картриджа не меняет статус техники, поэтому общая
    // перезагрузка карточки ниже не срабатывает. Перечитываем только
    // таблицу установленных картриджей - несохранённые поля формы целы.
    if (m_printerWidget && m_currentComponentsWidget == m_printerWidget)
        m_printerWidget->refreshInstalledCartridges();

    // Возврат устройства со склада меняет состояние его карточки.
    // Перезагружаем карточку только если состояние в БД разошлось с
    // формой (чтобы не потерять незавершённые правки без нужды).
    if (!m_currentEquipmentId.isEmpty()) {
        const QString dbStatus = dbu::scalar(
            "SELECT status FROM equipment WHERE id = ?",
            { m_currentEquipmentId }).toString();
        const QString formStatus =
            ui->statusCombo->currentData().toString();
        if (dbStatus != formStatus) {
            if (!confirmLeaveCurrentCard())
                return;
            loadEquipmentData(m_currentEquipmentId);
        }
    }
}

// Этап 20В (пп. 3): отправка устройства на склад из карточки/дерева.
// Позиция склада создаётся или переиспользуется с обратной ссылкой на
// карточку (zi_items.equipment_id), карточка получает status=storage.
void MainWindow::dispatchEquipmentToStoreUi(const QString &equipmentId)
{
    if (!requirePermission("warehouse"))
        return;

    // Уже на складе - не предлагаем повтор (безопасно для истории).
    const QVariantMap def = zipstore::dispatchDefaults(equipmentId);
    if (def.isEmpty()) {
        showError(QStringLiteral("Карточка техники не найдена."));
        return;
    }
    if (def.value("on_store", 0).toInt() != 0) {
        QMessageBox::information(this, QStringLiteral("Отправка на склад"),
            QStringLiteral("Устройство уже числится на складе ЗИП."));
        return;
    }

    // Отправка перезагружает карточку этого же устройства - сохраняем
    // или сбрасываем её несохранённые правки осознанно.
    if (m_currentEquipmentId == equipmentId && !confirmLeaveCurrentCard())
        return;

    DispatchToStoreDialog dlg(def, this);
    if (dlg.exec() == QDialog::Accepted && dlg.performed()) {
        m_treeModel->loadFromDatabase();
        if (m_currentEquipmentId == equipmentId)
            loadEquipmentData(equipmentId);
        statusBar()->showMessage(QStringLiteral(
            "Позиция склада #%1 записана; карточка переведена в На складе "
            "и заблокирована до возврата в учёт.")
            .arg(dlg.sentItemId()), 15000);
    }
}

// Этап 13: сессии инвентаризации.
void MainWindow::onActionInventoryTriggered()
{
    if (!requirePermission("inventory"))
        return;
    InventoryDialog dlg(this);
    dlg.exec();
    m_treeModel->loadFromDatabase();
}

void MainWindow::onActionReportsTriggered()
{
    if (!requirePermission("reports"))
        return;
    ReportsDialog dlg(this);
    dlg.exec();
}

void MainWindow::onActionUsersTriggered()
{
    if (!requirePermission("users_admin"))
        return;
    UsersDialog dlg(this);
    dlg.exec();
    updateStatusBar();
}

// Самостоятельная смена пароля текущим пользователем (доступна всем
// вошедшим, независимо от прав users_admin).
void MainWindow::onActionChangePasswordTriggered()
{
    if (DatabaseManager::instance().currentUserId().isEmpty()) {
        showError(QStringLiteral("Не удалось определить текущего пользователя."));
        return;
    }
    ChangePasswordDialog dlg(this);
    if (dlg.exec() == QDialog::Accepted)
        statusBar()->showMessage(QStringLiteral("Пароль успешно изменён."), 5000);
}

// Этап 11А: Настройки приложения - структурированная форма app_config.
// Право как у Пользователей и права (users_admin).
void MainWindow::onActionAppSettingsTriggered()
{
    if (!requirePermission("users_admin"))
        return;
    AppSettingsDialog dlg(this);
    if (dlg.exec() == QDialog::Accepted) {
        // tree_naming_mode/tree_children_sort могли измениться: модель
        // перечитывает их из app_config в loadFromDatabase().
        m_treeModel->loadFromDatabase();
    }
}

// Этап 11Б: Обслуживание базы - VACUUM / целостность / резервная копия.
// Право как у Пользователей и права (users_admin).
void MainWindow::onActionDbMaintenanceTriggered()
{
    if (!requirePermission("users_admin"))
        return;
    DbMaintenanceDialog dlg(this);
    dlg.exec();
    updateStatusBar();
}

void MainWindow::onActionAboutTriggered()
{

    DatabaseManager& dbManager = DatabaseManager::instance();
    QString dbType = dbManager.database().driverName();

    QMessageBox::about(this, "О программе",
        QString("<h3>База Компьютеров Организации</h3>"
                               "<p>Приложение для учёта оргтехники в организациях и учреждениях</p>"
                               "Версия %1<br><br>"
                               "Перенос программы <b>БКО</b> (Windows/VB.NET) на Linux/Qt6.<br><br>"
                               "Эта программа распространяется в расчете на то, что она окажется полезной,<br>"
                               "но БЕЗ КАКИХ-ЛИБО ГАРАНТИЙ, включая подразумеваемую гарантию КАЧЕСТВА либо <br>"
                               "ПРИГОДНОСТИ ДЛЯ ОПРЕДЕЛЕННЫХ ЦЕЛЕЙ. <br>"
                               "<p>Программа распространяется на условиях лицензии GNU GPL v2.</p>"
                               "База данных: <b>%2</b>.<br><br>"
                               "Пользователь: <b>%3</b>%4"
                               "<p><b>Автор:</b><br>"
                               "• LostDragon (Alex S.P.) (ldragon24@gmail.com)</b></p")
            .arg(QCoreApplication::applicationVersion(),
                 dbType,
                 DatabaseManager::instance().currentUserLogin(),
                 DatabaseManager::instance().isAdmin() ? " (администратор)" : ""));
}

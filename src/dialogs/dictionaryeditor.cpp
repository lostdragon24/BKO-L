#include "dictionaryeditor.h"
#include "dictionaryitemdialog.h"
#include "database/databasemanager.h"
#include "database/db_utils.h"

#include <QAbstractItemView>
#include <QCheckBox>
#include <QComboBox>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFont>
#include <QHBoxLayout>
#include <QHash>
#include <QHeaderView>
#include <QKeySequence>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QSet>
#include <QShortcut>
#include <QSignalBlocker>
#include <QSplitter>
#include <QSqlError>
#include <QSqlQuery>
#include <QSqlRecord>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QTreeWidget>
#include <QTreeWidgetItem>
#include <QTreeWidgetItemIterator>
#include <QVBoxLayout>
#include "database/dbquery.h"

namespace {

constexpr int RoleKind = Qt::UserRole;
constexpr int RoleSubtype = Qt::UserRole + 1;
constexpr int RoleItemId = Qt::UserRole + 2;
constexpr int RoleArchived = Qt::UserRole + 3;

// Определение ниже (humanizeCode используется хелперами алиасов).
QString humanizeCode(const QString &code);

const QVector<QPair<QString, QString>> &knownDictionaryTypes()
{
    // В дереве - справочники, которые реально читаются модулями
    // приложения: tip (RepairEditDialog), os (комбо ОС), software_type и
    // license_type (вкладка ПО), master и uroven (заявки),
    // tip_to (обслуживание), cable/cable_category/cable_panel (СКС),
    // а с этапа 18 - и класс-справочники моделей техники
    // (printer/mfu/kopir/monitor/ibp/dev_net/…: dictmodels).
    // Старые справочники BKO, дублирующие существующие справочники
    // (поставщики -> suppliers, места -> locations, otv ->
    // responsible_persons и т.п.), в дереве не показываются: записи
    // остаются в таблице dictionaries (используются импортом), но не
    // смущают в редакторе.
    // Легаси-алиасы tip_po/lic читаются вместе с canonical
    // (dictionaryAliasCodes).
    static const QVector<QPair<QString, QString>> types = {
        { QStringLiteral("tip"),              QStringLiteral("Типы заявок") },
        { QStringLiteral("os"),               QStringLiteral("Операционные системы") },
        { QStringLiteral("software_type"),    QStringLiteral("Типы ПО") },
        { QStringLiteral("master"),           QStringLiteral("Мастера") },
        { QStringLiteral("uroven"),           QStringLiteral("Уровни заявок") },
        { QStringLiteral("license_type"),     QStringLiteral("Типы лицензий") },
        { QStringLiteral("tip_to"),           QStringLiteral("Типы ТО") },
        { QStringLiteral("cable"),            QStringLiteral("Типы кабеля (СКС)") },
        { QStringLiteral("cable_category"),   QStringLiteral("Категории кабеля") },
        { QStringLiteral("cable_panel"),      QStringLiteral("Типы панелей СКС") },
        // Этап 18: модели техники по классам читаются
        // из dictionaries (dictmodels::listModels) - группы показываются
        // в редакторе, чтобы модели можно было пополнять и править.
        { QStringLiteral("printer"),          QStringLiteral("Принтеры") },
        { QStringLiteral("mfu"),              QStringLiteral("МФУ") },
        { QStringLiteral("kopir"),            QStringLiteral("Копиры") },
        { QStringLiteral("scaner"),           QStringLiteral("Сканеры") },
        { QStringLiteral("monitor"),          QStringLiteral("Мониторы") },
        { QStringLiteral("ibp"),              QStringLiteral("ИБП") },
        { QStringLiteral("mouse"),            QStringLiteral("Мыши") },
        { QStringLiteral("keyboard"),         QStringLiteral("Клавиатуры") },
        { QStringLiteral("phone"),            QStringLiteral("Телефоны") },
        { QStringLiteral("fax"),              QStringLiteral("Факсы") },
        { QStringLiteral("photo"),            QStringLiteral("Фотоаппараты") },
        { QStringLiteral("sound"),            QStringLiteral("Звуковые платы") },
        { QStringLiteral("optical"),          QStringLiteral("Приводы") },
        { QStringLiteral("modem"),            QStringLiteral("Модемы") },
        { QStringLiteral("usb"),              QStringLiteral("USB-устройства") },
        { QStringLiteral("net"),              QStringLiteral("Сетевые адаптеры") },
        { QStringLiteral("net_dev"),          QStringLiteral("Сетевые устройства (типы)") },
        { QStringLiteral("dev_net"),          QStringLiteral("Сетевые устройства") },
        { QStringLiteral("other"),            QStringLiteral("Прочее оборудование") },
        // Комплектующие ПК (диалог компонентов, модели по классам).
        { QStringLiteral("mb"),               QStringLiteral("Материнские платы") },
        { QStringLiteral("cpu"),              QStringLiteral("Процессоры") },
        { QStringLiteral("hdd"),              QStringLiteral("Накопители") },
        { QStringLiteral("ram"),              QStringLiteral("Оперативная память") },
        { QStringLiteral("svga"),             QStringLiteral("Видеокарты") },
        // Обратная связь пользователя (один раздел Универсальные
        // справочники): типы без легаси-класс-справочника - модели
        // живут в dictionaries (миграция 22 переносит их из
        // component_models), диалог компонентов пополняет через ensure.
        { QStringLiteral("psu"),              QStringLiteral("Блоки питания") },
        { QStringLiteral("case"),             QStringLiteral("Корпуса") },
        { QStringLiteral("cardreader"),       QStringLiteral("Картридеры") },
        { QStringLiteral("pci"),              QStringLiteral("PCI-устройства") }
    };
    return types;
}

// Этап 16: код dict_type -> сам + легаси-алиасы,
// содержащие те же записи. Для чтения списка справочника (IN …)
// и проверки дублей (nameExists), чтобы записи из старых кодов
// не пропадали из листа и не создавались повторно.
QStringList dictionaryAliasCodes(const QString &canonical)
{
    if (canonical == QLatin1String("software_type"))
        return { QStringLiteral("software_type"),
                 QStringLiteral("tip_po") };
    if (canonical == QLatin1String("license_type"))
        return { QStringLiteral("license_type"),
                 QStringLiteral("lic") };
    return { canonical };
}

// Заголовок справочника по canonical или по алиасу.
QString dictionaryTypeLabel(const QString &code)
{
    QString canonical = code;
    if (canonical == QLatin1String("tip_po"))
        canonical = QStringLiteral("software_type");
    else if (canonical == QLatin1String("lic"))
        canonical = QStringLiteral("license_type");
    for (const auto &entry : knownDictionaryTypes()) {
        if (entry.first == canonical)
            return entry.second;
    }
    return humanizeCode(canonical);
}

/** Смысл дополнительных полей A/B/C (обратная связь пользователя:
 *  Поле A/B/C непонятны). В BKO для каждого справочника эти колонки
 *  хранили КОНКРЕТНЫЕ параметры модели и подгружались в формы - подписи
 *  восстановлены по исходнику BKO (frmDirectory.vb: Load_SPR_TO_EDIT /
 *  btnDirAdd_Click, подписи lbl1/lbl2/gb1/gb2). Пустая подпись -
 *  параметр в этом справочнике не использовался (поле не показываем). */
struct DictionaryExtraField {
    QString label;
    QStringList suggestions;   // легаси-значения для выпадающего списка
};

struct DictionaryExtraSpec {
    DictionaryExtraField a;
    DictionaryExtraField b;
    DictionaryExtraField c;
};

DictionaryExtraSpec dictionaryExtraSpec(const QString &dictType)
{
    DictionaryExtraSpec spec;
    const QString t = dictType.trimmed().toLower();

    const auto setA = [&spec](const QString &label,
                              const QStringList &items = QStringList()) {
        spec.a.label = label;
        spec.a.suggestions = items;
    };
    const auto setB = [&spec](const QString &label,
                              const QStringList &items = QStringList()) {
        spec.b.label = label;
        spec.b.suggestions = items;
    };
    const auto setC = [&spec](const QString &label,
                              const QStringList &items = QStringList()) {
        spec.c.label = label;
        spec.c.suggestions = items;
    };

    if (t == QLatin1String("printer") || t == QLatin1String("mfu")
        || t == QLatin1String("kopir")) {
        setA(QStringLiteral("Формат бумаги"),
             {QStringLiteral("A1"), QStringLiteral("A2"), QStringLiteral("A3"),
              QStringLiteral("A4"), QStringLiteral("A5")});
        // Подсказки - из справочника моделей картриджей (zi_cartridge_models),
        // добавляются при открытии карточки записи.
        setB(QStringLiteral("Модель картриджа"));
    } else if (t == QLatin1String("monitor")) {
        setA(QStringLiteral("Тип монитора"),
             {QStringLiteral("14 LCD"), QStringLiteral("15 LCD"),
              QStringLiteral("17 LCD"), QStringLiteral("19 LCD"),
              QStringLiteral("20 LCD"), QStringLiteral("21 LCD"),
              QStringLiteral("23 LCD"), QStringLiteral("25 LCD"),
              QStringLiteral("27 LCD"), QStringLiteral("14 CRT"),
              QStringLiteral("15 CRT"), QStringLiteral("17 CRT"),
              QStringLiteral("19 CRT"), QStringLiteral("20 CRT"),
              QStringLiteral("21 CRT")});
    } else if (t == QLatin1String("ibp")) {
        setA(QStringLiteral("Мощность, Вт"));
        setB(QStringLiteral("SNMP-модель"));
    } else if (t == QLatin1String("photo")) {
        setA(QStringLiteral("Мегапиксели"));
        setB(QStringLiteral("Объём карты памяти"));
    } else if (t == QLatin1String("optical")) {
        QStringList speeds;
        for (int i = 1; i <= 77; ++i)
            speeds << QStringLiteral("%1x").arg(i);
        setA(QStringLiteral("Скорость чтения (Max)"), speeds);
        setB(QStringLiteral("Скорость записи (Max)"), speeds);
    } else if (t == QLatin1String("usb")) {
        setA(QStringLiteral("Версия USB"),
             {QStringLiteral("1x"), QStringLiteral("2x"), QStringLiteral("3x")});
    } else if (t == QLatin1String("modem")) {
        setA(QStringLiteral("Скорость, бод"));
    } else if (t == QLatin1String("sound")) {
        setA(QStringLiteral("Параметры"));
    } else if (t == QLatin1String("svga")) {
        setA(QStringLiteral("Объём памяти, МБ"));
    } else if (t == QLatin1String("hdd")) {
        setA(QStringLiteral("Объём, ГБ"));
    } else if (t == QLatin1String("mb")) {
        setA(QStringLiteral("Чипсет"));
    } else if (t == QLatin1String("ram")) {
        setA(QStringLiteral("Частота, МГц"));
    } else if (t == QLatin1String("cpu")) {
        setA(QStringLiteral("Частота, МГц"));
        setB(QStringLiteral("Сокет"));
    } else if (t == QLatin1String("psu") || t == QLatin1String("case")
               || t == QLatin1String("cardreader")) {
        setA(QStringLiteral("Параметры"));
    } else if (t == QLatin1String("dev_net")) {
        setA(QStringLiteral("Тип устройства"));
        setB(QStringLiteral("Количество портов"));
    } else if (t == QLatin1String("master")) {
        // Пользователь - учётная запись приложения (выбор из users);
        // e-mail и SMTP нужны для уведомлений мастеру.
        setA(QStringLiteral("Пользователь"));
        setB(QStringLiteral("E-Mail"));
        setC(QStringLiteral("SMTP-сервер"));
    }
    // Остальные справочники BKO поля A/B/C не использовали.
    return spec;
}

/** Справочники, где Производитель не имеет смысла и только смущает
 *  пользователя: мастера (в легаси SPR_Master.Proizv всегда пустой),
 *  типы заявок/ПО/лицензий/ТО/уровней и справочники СКС. Легаси-значения
 *  proizv не стираются: поле скрыто в списке и карточке, но сохраняется
 *  при правке других реквизитов. */
bool dictionaryUsesManufacturer(const QString &dictType)
{
    static const QStringList typesWithoutManufacturer = {
        QStringLiteral("master"),
        QStringLiteral("tip"),
        QStringLiteral("software_type"), QStringLiteral("tip_po"),
        QStringLiteral("uroven"),
        QStringLiteral("license_type"), QStringLiteral("lic"),
        QStringLiteral("tip_to"), QStringLiteral("maintenance_type"),
        QStringLiteral("cable"),
        QStringLiteral("cable_category"),
        QStringLiteral("cable_panel")
    };
    const QString type = dictType.trimmed();
    for (const QString &code : typesWithoutManufacturer) {
        if (type.compare(code, Qt::CaseInsensitive) == 0)
            return false;
    }
    return true;
}

const QVector<QPair<QString, QString>> &knownContainerTypes()
{
    static const QVector<QPair<QString, QString>> types = {
        { QStringLiteral("server_rack"), QStringLiteral("Серверная стойка") },
        { QStringLiteral("cabinet"),     QStringLiteral("Шкаф") },
        { QStringLiteral("ups"),         QStringLiteral("ИБП") },
        { QStringLiteral("patch_panel"), QStringLiteral("Патч-панель") },
        { QStringLiteral("case"),        QStringLiteral("Корпус") },
        { QStringLiteral("box"),         QStringLiteral("Ящик") },
        { QStringLiteral("container"),   QStringLiteral("Контейнер") }
    };
    return types;
}

const QVector<QPair<QString, QString>> &equipmentCategories()
{
    static const QVector<QPair<QString, QString>> categories = {
        { QStringLiteral("pc"),         QStringLiteral("Персональный компьютер") },
        { QStringLiteral("server"),     QStringLiteral("Сервер") },
        { QStringLiteral("printer"),    QStringLiteral("Печать и сканирование") },
        { QStringLiteral("network"),    QStringLiteral("Сетевое оборудование") },
        { QStringLiteral("ups"),        QStringLiteral("ИБП") },
        { QStringLiteral("monitor"),    QStringLiteral("Монитор") },
        { QStringLiteral("peripheral"), QStringLiteral("Периферия") },
        { QStringLiteral("other"),      QStringLiteral("Прочее") }
    };
    return categories;
}

QString lookupLabel(const QVector<QPair<QString, QString>> &map, const QString &code)
{
    for (const auto &entry : map) {
        if (entry.first == code)
            return entry.second;
    }
    return code;
}

QString humanizeCode(const QString &code)
{
    QString text = code;
    text.replace(QLatin1Char('_'), QLatin1Char(' '));
    if (!text.isEmpty())
        text[0] = text.at(0).toUpper();
    return text;
}

bool hasColumn(const QString &table, const QString &column)
{
    static QHash<QString, bool> cache;
    const QString key = table + QLatin1Char('.') + column;
    const auto cached = cache.constFind(key);
    if (cached != cache.cend())
        return cached.value();

    const bool found = DatabaseManager::instance().columnExists(table, column);
    cache.insert(key, found);
    return found;
}

QVariantMap queryRecord(const QString &table, const QString &id)
{
    QVariantMap result;
    DbQuery query = dbu::select(QStringLiteral("SELECT * FROM %1 WHERE id = ?").arg(table),
                                  { id });
    if (query.next()) {
        const QSqlRecord record = query.record();
        for (int i = 0; i < record.count(); ++i)
            result.insert(record.fieldName(i), query.value(i));
    }
    return result;
}

} // namespace

DictionaryEditor::DictionaryEditor(QWidget *parent)
    : QDialog(parent)
{
    buildUi();
    rebuildTree();
    loadData();
}

DictionaryEditor::~DictionaryEditor() = default;

void DictionaryEditor::editContainerById(const QString &id)
{
    if (id.isEmpty())
        return;
    const QString type = dbu::scalar(
        QStringLiteral("SELECT COALESCE(type, '') FROM containers WHERE id = ?"),
        { id }).toString();
    m_kind = Kind::Container;
    m_subtype = type;
    {
        QSignalBlocker searchBlocker(m_search);
        QSignalBlocker archiveBlocker(m_showArchived);
        if (m_search)
            m_search->clear();
        if (m_showArchived)
            m_showArchived->setChecked(false);
    }
    rebuildTree();
    loadData();
    selectRowById(id);
    editContainer(id);
}

// ---------------------------------------------------------------------
// Построение интерфейса
// ---------------------------------------------------------------------
void DictionaryEditor::buildUi()
{
    setWindowTitle(QStringLiteral("Справочники и классификаторы"));
    resize(1220, 760);

    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(10, 10, 10, 10);
    root->setSpacing(8);

    auto *splitter = new QSplitter(Qt::Horizontal, this);
    root->addWidget(splitter, 1);

    // ---- Левая панель: дерево групп ----
    auto *left = new QWidget(splitter);
    auto *leftLayout = new QVBoxLayout(left);
    leftLayout->setContentsMargins(0, 0, 8, 0);
    leftLayout->setSpacing(6);

    auto *leftTitle = new QLabel(QStringLiteral("📚 Справочники"), left);
    QFont leftFont = leftTitle->font();
    leftFont.setPointSize(leftFont.pointSize() + 2);
    leftFont.setBold(true);
    leftTitle->setFont(leftFont);
    leftLayout->addWidget(leftTitle);

    m_tree = new QTreeWidget(left);
    m_tree->setHeaderHidden(true);
    m_tree->setColumnCount(1);
    m_tree->setIndentation(16);
    m_tree->setUniformRowHeights(true);
    m_tree->setAlternatingRowColors(true);
    m_tree->setMinimumWidth(300);
    m_tree->setSelectionMode(QAbstractItemView::SingleSelection);
    leftLayout->addWidget(m_tree, 1);
    splitter->addWidget(left);

    // ---- Правая панель ----
    auto *right = new QWidget(splitter);
    auto *rightLayout = new QVBoxLayout(right);
    rightLayout->setContentsMargins(8, 0, 0, 0);
    rightLayout->setSpacing(6);

    m_titleLabel = new QLabel(QStringLiteral("📋 Справочник"), right);
    QFont titleFont = m_titleLabel->font();
    titleFont.setPointSize(titleFont.pointSize() + 3);
    titleFont.setBold(true);
    m_titleLabel->setFont(titleFont);
    rightLayout->addWidget(m_titleLabel);

    auto *searchRow = new QHBoxLayout;
    searchRow->setSpacing(8);
    auto *searchLabel = new QLabel(QStringLiteral("🔍 Поиск:"), right);
    searchRow->addWidget(searchLabel);

    m_search = new QLineEdit(right);
    m_search->setPlaceholderText(QStringLiteral("Фильтр по текущему списку…"));
    m_search->setClearButtonEnabled(true);
    searchRow->addWidget(m_search, 1);

    m_showArchived = new QCheckBox(QStringLiteral("Показывать архивные"), right);
    m_showArchived->setVisible(false);
    searchRow->addWidget(m_showArchived);
    rightLayout->addLayout(searchRow);

    auto *buttonRow = new QHBoxLayout;
    buttonRow->setSpacing(6);

    m_addButton = new QPushButton(QStringLiteral("➕ Добавить"), right);
    m_editButton = new QPushButton(QStringLiteral("✏️ Изменить"), right);
    m_deleteButton = new QPushButton(QStringLiteral("🗑️ Удалить"), right);
    m_archiveButton = new QPushButton(QStringLiteral("🗄️ В архив"), right);
    m_archiveButton->setVisible(false);
    m_refreshButton = new QPushButton(QStringLiteral("🔄 Обновить"), right);
    m_exportButton = new QPushButton(QStringLiteral("📤 Экспорт CSV"), right);
    m_importButton = new QPushButton(QStringLiteral("📥 Импорт CSV"), right);

    buttonRow->addWidget(m_addButton);
    buttonRow->addWidget(m_editButton);
    buttonRow->addWidget(m_deleteButton);
    buttonRow->addWidget(m_archiveButton);
    buttonRow->addWidget(m_refreshButton);
    buttonRow->addWidget(m_exportButton);
    buttonRow->addWidget(m_importButton);
    buttonRow->addStretch();

    auto *closeButton = new QPushButton(QStringLiteral("Закрыть"), right);
    buttonRow->addWidget(closeButton);
    rightLayout->addLayout(buttonRow);

    m_table = new QTableWidget(right);
    m_table->setColumnCount(0);
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::SingleSelection);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->setAlternatingRowColors(true);
    m_table->setSortingEnabled(true);
    m_table->setWordWrap(false);
    m_table->setTextElideMode(Qt::ElideRight);
    m_table->verticalHeader()->setVisible(false);
    m_table->horizontalHeader()->setStretchLastSection(true);
    m_table->horizontalHeader()->setSectionsMovable(true);
    rightLayout->addWidget(m_table, 1);

    auto *statusRow = new QHBoxLayout;
    m_countLabel = new QLabel(QStringLiteral("Записей: 0"), right);
    m_countLabel->setStyleSheet(QStringLiteral("font-weight: bold;"));
    m_hintLabel = new QLabel(
        QStringLiteral("Двойной щелчок или Enter - редактировать · Del - удалить"),
        right);
    m_hintLabel->setStyleSheet(QStringLiteral("color: #666;"));
    statusRow->addWidget(m_countLabel);
    statusRow->addStretch();
    statusRow->addWidget(m_hintLabel);
    rightLayout->addLayout(statusRow);

    splitter->addWidget(right);
    splitter->setStretchFactor(0, 0);
    splitter->setStretchFactor(1, 1);
    splitter->setSizes({ 320, 880 });

    // ---- Сигналы ----
    connect(m_tree, &QTreeWidget::currentItemChanged, this,
            [this](QTreeWidgetItem *, QTreeWidgetItem *) { onGroupChanged(); });
    connect(m_addButton, &QPushButton::clicked, this, &DictionaryEditor::onAddRecord);
    connect(m_editButton, &QPushButton::clicked, this, &DictionaryEditor::onEditRecord);
    connect(m_deleteButton, &QPushButton::clicked, this, &DictionaryEditor::onDeleteRecord);
    connect(m_archiveButton, &QPushButton::clicked, this, &DictionaryEditor::onArchiveRecord);
    connect(m_refreshButton, &QPushButton::clicked, this, &DictionaryEditor::onRefresh);
    connect(m_exportButton, &QPushButton::clicked, this, &DictionaryEditor::onExportCsv);
    connect(m_importButton, &QPushButton::clicked, this, &DictionaryEditor::onImportCsv);
    connect(closeButton, &QPushButton::clicked, this, &QDialog::accept);
    connect(m_search, &QLineEdit::textChanged, this, &DictionaryEditor::onSearchChanged);
    connect(m_showArchived, &QCheckBox::toggled, this,
            [this](bool) { onShowArchivedChanged(); });
    connect(m_table, &QTableWidget::cellDoubleClicked, this,
            [this](int, int) { onEditRecord(); });
    connect(m_table, &QTableWidget::currentCellChanged, this,
            &DictionaryEditor::onCurrentCellChanged);

    auto *deleteShortcut = new QShortcut(QKeySequence::Delete, m_table);
    deleteShortcut->setContext(Qt::WidgetWithChildrenShortcut);
    connect(deleteShortcut, &QShortcut::activated, this, &DictionaryEditor::onDeleteRecord);

    auto *returnShortcut = new QShortcut(QKeySequence(Qt::Key_Return), m_table);
    returnShortcut->setContext(Qt::WidgetWithChildrenShortcut);
    connect(returnShortcut, &QShortcut::activated, this, &DictionaryEditor::onEditRecord);

    auto *enterShortcut = new QShortcut(QKeySequence(Qt::Key_Enter), m_table);
    enterShortcut->setContext(Qt::WidgetWithChildrenShortcut);
    connect(enterShortcut, &QShortcut::activated, this, &DictionaryEditor::onEditRecord);
}

// ---------------------------------------------------------------------
// Дерево групп
// ---------------------------------------------------------------------
QString DictionaryEditor::dictTypeDisplayName(const QString &type) const
{
    return dictionaryTypeLabel(type);
}

QString DictionaryEditor::containerTypeDisplayName(const QString &type) const
{
    return lookupLabel(knownContainerTypes(), type);
}

QString DictionaryEditor::equipmentCategoryDisplayName(const QString &category) const
{
    return lookupLabel(equipmentCategories(), category);
}

int DictionaryEditor::countFor(Kind kind, const QString &subtype) const
{
    switch (kind) {
    case Kind::Dictionary: {
        // Этап 16 (баг №1): счётчик листа - по canonical + алиасам.
        const QStringList typeCodes = dictionaryAliasCodes(subtype);
        QVariantList bindings;
        for (const QString &tc : typeCodes)
            bindings << tc;
        QStringList placeholders;
        for (int i = 0; i < bindings.size(); ++i)
            placeholders << QStringLiteral("?");
        return dbu::scalar(
                   QStringLiteral("SELECT COUNT(*) FROM dictionaries "
                                  "WHERE dict_type IN (%1)")
                       .arg(placeholders.join(QStringLiteral(", "))), bindings)
            .toInt();
    }
    case Kind::Manufacturer:
        return dbu::scalar(QStringLiteral("SELECT COUNT(*) FROM manufacturers")).toInt();
    case Kind::Supplier:
        return dbu::scalar(QStringLiteral("SELECT COUNT(*) FROM suppliers")).toInt();
    case Kind::ResponsiblePerson:
        return dbu::scalar(QStringLiteral("SELECT COUNT(*) FROM responsible_persons")).toInt();
    case Kind::EquipmentType:
        return dbu::scalar(QStringLiteral("SELECT COUNT(*) FROM equipment_types")).toInt();
    case Kind::Container:
        if (subtype.isEmpty())
            return dbu::scalar(QStringLiteral("SELECT COUNT(*) FROM containers")).toInt();
        return dbu::scalar(QStringLiteral("SELECT COUNT(*) FROM containers WHERE type = ?"),
                           { subtype }).toInt();
    case Kind::None:
        break;
    }
    return 0;
}

void DictionaryEditor::rebuildTree()
{
    const Kind savedKind = m_kind;
    const QString savedSubtype = m_subtype;

    {
        QSignalBlocker blocker(m_tree);
        m_tree->clear();

        auto makeGroup = [this](const QString &title) {
            auto *item = new QTreeWidgetItem(m_tree, QStringList() << title);
            QFont font = item->font(0);
            font.setBold(true);
            item->setFont(0, font);
            item->setFlags(item->flags() & ~Qt::ItemIsSelectable);
            item->setExpanded(true);
            return item;
        };

        auto addLeaf = [this](QTreeWidgetItem *parent, const QString &title,
                              Kind kind, const QString &subtype) {
            auto *item = new QTreeWidgetItem(parent);
            item->setText(0, QStringLiteral("%1 (%2)").arg(title).arg(countFor(kind, subtype)));
            item->setData(0, RoleKind, static_cast<int>(kind));
            item->setData(0, RoleSubtype, subtype);
            item->setToolTip(0, subtype.isEmpty()
                                    ? title
                                    : QStringLiteral("%1\nКод: %2").arg(title, subtype));
            return item;
        };

        // --- Техника ---
        QTreeWidgetItem *equipmentGroup = makeGroup(QStringLiteral("🖥️ Техника"));
        addLeaf(equipmentGroup, QStringLiteral("📦 Типы техники"), Kind::EquipmentType, QString());
        addLeaf(equipmentGroup, QStringLiteral("🏭 Производители"), Kind::Manufacturer, QString());
        addLeaf(equipmentGroup, QStringLiteral("🚚 Поставщики"), Kind::Supplier, QString());
        addLeaf(equipmentGroup, QStringLiteral("👤 Ответственные лица"), Kind::ResponsiblePerson, QString());

        // --- Универсальные справочники ---
        QTreeWidgetItem *dictGroup = makeGroup(QStringLiteral("📚 Универсальные справочники"));
        QStringList dictTypes;
        QSet<QString> seenDictTypes;
        for (const auto &entry : knownDictionaryTypes()) {
            if (!seenDictTypes.contains(entry.first)) {
                seenDictTypes.insert(entry.first);
                dictTypes.append(entry.first);
            }
        }
        // Прочие старые справочники BKO из таблицы dictionaries
        // (complect, cart, postav, … - дубли suppliers/suppliers и пр.,
        // модулями не читаются) листьев не получают: записи остаются
        // в базе для импорта, но редактор их не показывает.
        for (const QString &type : dictTypes)
            addLeaf(dictGroup, dictTypeDisplayName(type), Kind::Dictionary, type);

        // Обратная связь пользователя: раздел Комплектующие убран -
        // он практически полностью дублировал Универсальные справочники
        // (mb/cpu/hdd/ram/svga/… теперь живут в dictionaries; psu/case/
        // cardreader/pci добавлены туда же). Модели комплектующих
        // пополняются через диалог компонентов (ensure в оба источника).

        // --- Контейнеры ---
        QTreeWidgetItem *containerGroup = makeGroup(QStringLiteral("🗄️ Контейнеры"));
        addLeaf(containerGroup, QStringLiteral("Все контейнеры"), Kind::Container, QString());
        QStringList containerTypes;
        QSet<QString> seenContainerTypes;
        for (const auto &entry : knownContainerTypes()) {
            if (!seenContainerTypes.contains(entry.first)) {
                seenContainerTypes.insert(entry.first);
                containerTypes.append(entry.first);
            }
        }
        DbQuery containerQuery = dbu::select(
            QStringLiteral("SELECT DISTINCT type FROM containers WHERE type IS NOT NULL ORDER BY type"));
        while (containerQuery.next()) {
            const QString type = containerQuery.value(0).toString();
            if (!type.isEmpty() && !seenContainerTypes.contains(type)) {
                seenContainerTypes.insert(type);
                containerTypes.append(type);
            }
        }
        for (const QString &type : containerTypes)
            addLeaf(containerGroup, containerTypeDisplayName(type), Kind::Container, type);

        QTreeWidgetItem *target = nullptr;
        QTreeWidgetItemIterator it(m_tree);
        while (*it) {
            QTreeWidgetItem *item = *it;
            if (item->data(0, RoleKind).isValid()) {
                const Kind kind = static_cast<Kind>(item->data(0, RoleKind).toInt());
                const QString subtype = item->data(0, RoleSubtype).toString();
                if (savedKind != Kind::None && kind == savedKind && subtype == savedSubtype) {
                    target = item;
                    break;
                }
                if (!target)
                    target = item;
            }
            ++it;
        }

        if (target) {
            m_kind = static_cast<Kind>(target->data(0, RoleKind).toInt());
            m_subtype = target->data(0, RoleSubtype).toString();
            m_tree->setCurrentItem(target);
            m_tree->scrollToItem(target);
        }
        m_tree->expandAll();
    }

    updateGroupHeader();
}

void DictionaryEditor::onGroupChanged()
{
    QTreeWidgetItem *item = m_tree->currentItem();
    if (!item || !item->data(0, RoleKind).isValid())
        return;

    const Kind kind = static_cast<Kind>(item->data(0, RoleKind).toInt());
    const QString subtype = item->data(0, RoleSubtype).toString();
    if (kind == m_kind && subtype == m_subtype)
        return;

    m_kind = kind;
    m_subtype = subtype;
    {
        QSignalBlocker searchBlocker(m_search);
        QSignalBlocker archiveBlocker(m_showArchived);
        m_search->clear();
        m_showArchived->setChecked(false);
    }
    updateGroupHeader();
    loadData();
}

void DictionaryEditor::updateGroupHeader()
{
    const GroupSpec spec = buildGroupSpec();
    m_currentTitle = spec.title;
    m_titleLabel->setText(QStringLiteral("📋 %1").arg(spec.title));

    const bool isDictionary = m_kind == Kind::Dictionary;
    m_archiveButton->setVisible(isDictionary);
    m_showArchived->setVisible(isDictionary);
    updateActions();
}

void DictionaryEditor::onSearchChanged(const QString &text)
{
    Q_UNUSED(text);
    applyFilter();
}

void DictionaryEditor::onShowArchivedChanged()
{
    if (m_kind == Kind::Dictionary)
        loadData();
}

void DictionaryEditor::onCurrentCellChanged(int currentRow, int currentColumn,
                                            int previousRow, int previousColumn)
{
    Q_UNUSED(currentRow);
    Q_UNUSED(currentColumn);
    Q_UNUSED(previousRow);
    Q_UNUSED(previousColumn);
    updateActions();
}

QString DictionaryEditor::currentId() const
{
    const int row = m_table->currentRow();
    if (row < 0)
        return QString();
    const QTableWidgetItem *item = m_table->item(row, 0);
    return item ? item->data(RoleItemId).toString() : QString();
}

bool DictionaryEditor::currentArchived() const
{
    const int row = m_table->currentRow();
    if (row < 0)
        return false;
    const QTableWidgetItem *item = m_table->item(row, 0);
    return item ? item->data(RoleArchived).toBool() : false;
}

void DictionaryEditor::updateActions()
{
    const bool hasSelection = !currentId().isEmpty();
    m_editButton->setEnabled(hasSelection);
    m_deleteButton->setEnabled(hasSelection);
    m_archiveButton->setEnabled(hasSelection);

    if (m_kind == Kind::Dictionary) {
        m_archiveButton->setText(currentArchived()
                                     ? QStringLiteral("♻️ Восстановить")
                                     : QStringLiteral("🗄️ В архив"));
    }
}

// ---------------------------------------------------------------------
// Описание текущей группы и загрузка данных
// ---------------------------------------------------------------------
DictionaryEditor::GroupSpec DictionaryEditor::buildGroupSpec() const
{
    GroupSpec spec;
    spec.tableName = QStringLiteral("dictionaries");
    spec.entityType = QStringLiteral("dictionary");

    auto makeColumn = [](const QString &header, const QString &field,
                         const QString &dbColumn, Format format) {
        ColumnSpec column;
        column.header = header;
        column.field = field;
        column.dbColumn = dbColumn;
        column.format = format;
        return column;
    };

    switch (m_kind) {
    case Kind::Dictionary: {
        spec.tableName = QStringLiteral("dictionaries");
        spec.entityType = QStringLiteral("dictionary");
        spec.title = QStringLiteral("Справочник: %1").arg(dictTypeDisplayName(m_subtype));

        const bool usesManufacturer = dictionaryUsesManufacturer(m_subtype);
        const bool hasCode = hasColumn(QStringLiteral("dictionaries"),
                                       QStringLiteral("code"));
        const bool hasSortOrder = hasColumn(QStringLiteral("dictionaries"),
                                            QStringLiteral("sort_order"));
        // Поля A/B/C - легаси-параметры BKO; у каждого справочника своя
        // подпись (dictionaryExtraSpec). Неиспользуемые поля остаются в
        // выборке/CSV (данные не теряются), но скрыты в таблице.
        const DictionaryExtraSpec extra = dictionaryExtraSpec(m_subtype);

        QStringList selectFields{ QStringLiteral("id"), QStringLiteral("name"),
                                  QStringLiteral("proizv"), QStringLiteral("prim"),
                                  QStringLiteral("a"), QStringLiteral("b"),
                                  QStringLiteral("c") };
        if (hasCode)
            selectFields << QStringLiteral("code");
        if (hasSortOrder)
            selectFields << QStringLiteral("sort_order");
        selectFields << QStringLiteral("is_archived");

        // Этап 16 (баг №1): читаем canonical + легаси-алиасы одним
        // листом (tip_po/lic записи из старых баз не теряются).
        const QStringList typeCodes = dictionaryAliasCodes(m_subtype);
        QStringList typePlaceholders;
        for (int i = 0; i < typeCodes.size(); ++i)
            typePlaceholders << QStringLiteral("?");
        spec.selectSql = QStringLiteral(
                              "SELECT %1 FROM dictionaries "
                              "WHERE dict_type IN (%2)")
                              .arg(selectFields.join(QStringLiteral(", ")),
                                   typePlaceholders.join(QStringLiteral(", ")));
        if (!m_showArchived || !m_showArchived->isChecked())
            spec.selectSql += QStringLiteral(" AND COALESCE(is_archived, 0) = 0");
        spec.selectSql += hasSortOrder
                              ? QStringLiteral(" ORDER BY COALESCE(sort_order, 0), "
                                               "name COLLATE NOCASE")
                              : QStringLiteral(" ORDER BY name COLLATE NOCASE");
        for (const QString &tc : typeCodes)
            spec.bindings << tc;

        spec.columns << makeColumn(QStringLiteral("Наименование"), QStringLiteral("name"),
                                   QStringLiteral("name"), Format::Text);
        ColumnSpec manufacturerColumn =
            makeColumn(QStringLiteral("Производитель"), QStringLiteral("proizv"),
                       QStringLiteral("proizv"), Format::Text);
        // Где производитель не нужен (мастера, типы, СКС) - колонка
        // скрыта; данные остаются в SELECT/CSV и не теряются при правке.
        manufacturerColumn.hidden = !usesManufacturer;
        spec.columns << manufacturerColumn;
        spec.columns << makeColumn(QStringLiteral("Примечание"), QStringLiteral("prim"),
                                   QStringLiteral("prim"), Format::Text);
        const auto addExtraColumn = [&makeColumn, &spec](
                                        const QString &field, const QString &dbColumn,
                                        const QString &legacyHeader,
                                        const DictionaryExtraField &info) {
            ColumnSpec column = makeColumn(info.label.trimmed().isEmpty()
                                               ? legacyHeader
                                               : info.label,
                                           field, dbColumn, Format::Text);
            column.hidden = info.label.trimmed().isEmpty();
            spec.columns << column;
        };
        addExtraColumn(QStringLiteral("a"), QStringLiteral("a"),
                       QStringLiteral("Поле A"), extra.a);
        addExtraColumn(QStringLiteral("b"), QStringLiteral("b"),
                       QStringLiteral("Поле B"), extra.b);
        addExtraColumn(QStringLiteral("c"), QStringLiteral("c"),
                       QStringLiteral("Поле C"), extra.c);
        if (hasCode)
            spec.columns << makeColumn(QStringLiteral("Код"), QStringLiteral("code"),
                                       QStringLiteral("code"), Format::Text);
        if (hasSortOrder)
            spec.columns << makeColumn(QStringLiteral("Порядок"),
                                       QStringLiteral("sort_order"),
                                       QStringLiteral("sort_order"), Format::Integer);
        spec.columns << makeColumn(QStringLiteral("Архив"), QStringLiteral("is_archived"),
                                   QStringLiteral("is_archived"), Format::Boolean);
        break;
    }
    case Kind::Manufacturer:
        spec.tableName = QStringLiteral("manufacturers");
        spec.entityType = QStringLiteral("manufacturer");
        spec.title = QStringLiteral("Производители");
        spec.selectSql = QStringLiteral(
            "SELECT id, name, country, website, notes FROM manufacturers "
            "ORDER BY name COLLATE NOCASE");
        spec.columns << makeColumn(QStringLiteral("Наименование"), QStringLiteral("name"),
                                   QStringLiteral("name"), Format::Text);
        spec.columns << makeColumn(QStringLiteral("Страна"), QStringLiteral("country"),
                                   QStringLiteral("country"), Format::Text);
        spec.columns << makeColumn(QStringLiteral("Сайт"), QStringLiteral("website"),
                                   QStringLiteral("website"), Format::Text);
        spec.columns << makeColumn(QStringLiteral("Примечание"), QStringLiteral("notes"),
                                   QStringLiteral("notes"), Format::Text);
        break;

    case Kind::Supplier:
        spec.tableName = QStringLiteral("suppliers");
        spec.entityType = QStringLiteral("supplier");
        spec.title = QStringLiteral("Поставщики");
        spec.selectSql = QStringLiteral(
            "SELECT id, name, contact_person, phone, email, address, notes "
            "FROM suppliers ORDER BY name COLLATE NOCASE");
        spec.columns << makeColumn(QStringLiteral("Наименование"), QStringLiteral("name"),
                                   QStringLiteral("name"), Format::Text);
        spec.columns << makeColumn(QStringLiteral("Контактное лицо"),
                                   QStringLiteral("contact_person"),
                                   QStringLiteral("contact_person"), Format::Text);
        spec.columns << makeColumn(QStringLiteral("Телефон"), QStringLiteral("phone"),
                                   QStringLiteral("phone"), Format::Text);
        spec.columns << makeColumn(QStringLiteral("Email"), QStringLiteral("email"),
                                   QStringLiteral("email"), Format::Text);
        spec.columns << makeColumn(QStringLiteral("Адрес"), QStringLiteral("address"),
                                   QStringLiteral("address"), Format::Text);
        spec.columns << makeColumn(QStringLiteral("Примечание"), QStringLiteral("notes"),
                                   QStringLiteral("notes"), Format::Text);
        break;

    case Kind::ResponsiblePerson:
        spec.tableName = QStringLiteral("responsible_persons");
        spec.entityType = QStringLiteral("responsible_person");
        spec.title = QStringLiteral("Ответственные лица");
        spec.selectSql = QStringLiteral(
            "SELECT id, name, phone, department, position, email, notes "
            "FROM responsible_persons ORDER BY name COLLATE NOCASE");
        spec.columns << makeColumn(QStringLiteral("ФИО"), QStringLiteral("name"),
                                   QStringLiteral("name"), Format::Text);
        spec.columns << makeColumn(QStringLiteral("Телефон"), QStringLiteral("phone"),
                                   QStringLiteral("phone"), Format::Text);
        spec.columns << makeColumn(QStringLiteral("Отдел"), QStringLiteral("department"),
                                   QStringLiteral("department"), Format::Text);
        spec.columns << makeColumn(QStringLiteral("Должность"), QStringLiteral("position"),
                                   QStringLiteral("position"), Format::Text);
        spec.columns << makeColumn(QStringLiteral("Email"), QStringLiteral("email"),
                                   QStringLiteral("email"), Format::Text);
        spec.columns << makeColumn(QStringLiteral("Примечание"), QStringLiteral("notes"),
                                   QStringLiteral("notes"), Format::Text);
        break;

    case Kind::EquipmentType: {
        spec.tableName = QStringLiteral("equipment_types");
        spec.entityType = QStringLiteral("equipment_type");
        spec.title = QStringLiteral("Типы техники");
        spec.selectSql = QStringLiteral(
            "SELECT id, name, icon_emoji, category, sort_order FROM equipment_types "
            "ORDER BY COALESCE(sort_order, 0), name COLLATE NOCASE");
        spec.columns << makeColumn(QStringLiteral("Наименование"), QStringLiteral("name"),
                                   QStringLiteral("name"), Format::Text);
        spec.columns << makeColumn(QStringLiteral("Значок"), QStringLiteral("icon_emoji"),
                                   QStringLiteral("icon_emoji"), Format::Text);
        ColumnSpec category = makeColumn(QStringLiteral("Категория"),
                                         QStringLiteral("category"),
                                         QStringLiteral("category"), Format::Enum);
        for (const auto &entry : equipmentCategories())
            category.enumLabels.insert(entry.first, entry.second);
        spec.columns << category;
        spec.columns << makeColumn(QStringLiteral("Порядок"), QStringLiteral("sort_order"),
                                   QStringLiteral("sort_order"), Format::Integer);
        break;
    }
    case Kind::Container: {
        spec.tableName = QStringLiteral("containers");
        spec.entityType = QStringLiteral("container");
        spec.title = m_subtype.isEmpty()
                         ? QStringLiteral("Все контейнеры")
                         : QStringLiteral("Контейнеры: %1")
                               .arg(containerTypeDisplayName(m_subtype));
        spec.selectSql = QStringLiteral(
            "SELECT c.id, c.name, c.type, l.name AS location_name, "
            "p.name AS parent_name, c.model, m.name AS manufacturer_name, "
            "c.serial_number, c.inventory_number, c.height, c.width, c.depth, "
            "c.max_weight, c.description "
            "FROM containers c "
            "LEFT JOIN locations l ON l.id = c.location_id "
            "LEFT JOIN containers p ON p.id = c.parent_container_id "
            "LEFT JOIN manufacturers m ON m.id = c.manufacturer_id");
        if (!m_subtype.isEmpty()) {
            spec.selectSql += QStringLiteral(" WHERE c.type = ?");
            spec.bindings << m_subtype;
        }
        spec.selectSql += QStringLiteral(" ORDER BY c.type, c.name COLLATE NOCASE");

        spec.columns << makeColumn(QStringLiteral("Наименование"), QStringLiteral("name"),
                                   QStringLiteral("name"), Format::Text);
        ColumnSpec containerType = makeColumn(QStringLiteral("Тип"), QStringLiteral("type"),
                                              QStringLiteral("type"), Format::Enum);
        for (const auto &entry : knownContainerTypes())
            containerType.enumLabels.insert(entry.first, entry.second);
        spec.columns << containerType;
        ColumnSpec location = makeColumn(QStringLiteral("Размещение"),
                                         QStringLiteral("location_name"),
                                         QStringLiteral("location_id"),
                                         Format::ForeignKey);
        location.fkTable = QStringLiteral("locations");
        location.fkDisplay = QStringLiteral("name");
        spec.columns << location;
        ColumnSpec parent = makeColumn(QStringLiteral("Родительский контейнер"),
                                       QStringLiteral("parent_name"),
                                       QStringLiteral("parent_container_id"),
                                       Format::ForeignKey);
        parent.fkTable = QStringLiteral("containers");
        parent.fkDisplay = QStringLiteral("name");
        spec.columns << parent;
        spec.columns << makeColumn(QStringLiteral("Модель"), QStringLiteral("model"),
                                   QStringLiteral("model"), Format::Text);
        ColumnSpec containerManufacturer = makeColumn(QStringLiteral("Производитель"),
                                                      QStringLiteral("manufacturer_name"),
                                                      QStringLiteral("manufacturer_id"),
                                                      Format::ForeignKey);
        containerManufacturer.fkTable = QStringLiteral("manufacturers");
        containerManufacturer.fkDisplay = QStringLiteral("name");
        spec.columns << containerManufacturer;
        spec.columns << makeColumn(QStringLiteral("Серийный номер"),
                                   QStringLiteral("serial_number"),
                                   QStringLiteral("serial_number"), Format::Text);
        spec.columns << makeColumn(QStringLiteral("Инв. номер"),
                                   QStringLiteral("inventory_number"),
                                   QStringLiteral("inventory_number"), Format::Text);
        spec.columns << makeColumn(QStringLiteral("Высота (U)"), QStringLiteral("height"),
                                   QStringLiteral("height"), Format::Integer);
        spec.columns << makeColumn(QStringLiteral("Ширина"), QStringLiteral("width"),
                                   QStringLiteral("width"), Format::Integer);
        spec.columns << makeColumn(QStringLiteral("Глубина"), QStringLiteral("depth"),
                                   QStringLiteral("depth"), Format::Integer);
        spec.columns << makeColumn(QStringLiteral("Макс. вес"), QStringLiteral("max_weight"),
                                   QStringLiteral("max_weight"), Format::Integer);
        spec.columns << makeColumn(QStringLiteral("Описание"), QStringLiteral("description"),
                                   QStringLiteral("description"), Format::Text);
        break;
    }

    case Kind::None:
        spec.title = QStringLiteral("Справочники");
        break;
    }

    return spec;
}

bool DictionaryEditor::loadData()
{
    if (m_kind == Kind::None)
        return false;

    const GroupSpec spec = buildGroupSpec();
    m_columns = spec.columns;

    DbQuery query = dbu::select(spec.selectSql, spec.bindings);
    if (query.lastError().isValid()) {
        dbu::showError(this, QStringLiteral("Не удалось загрузить данные:\n%1")
                                 .arg(query.lastError().text()));
        return false;
    }

    QVector<RowData> rows;
    while (query.next()) {
        RowData row;
        row.id = query.value(0).toString();
        row.values.reserve(spec.columns.size());

        for (int i = 0; i < spec.columns.size(); ++i) {
            const ColumnSpec &column = spec.columns.at(i);
            const QVariant raw = query.value(i + 1);
            QString display;

            switch (column.format) {
            case Format::Text:
                display = raw.toString();
                break;
            case Format::Integer:
                if (!raw.isNull())
                    display = QString::number(raw.toLongLong());
                break;
            case Format::Real:
                if (!raw.isNull())
                    display = QString::number(raw.toDouble(), 'g', 12);
                break;
            case Format::Boolean: {
                const bool value = raw.toInt() != 0;
                display = value ? QStringLiteral("Да") : QStringLiteral("Нет");
                if (column.dbColumn == QLatin1String("is_archived"))
                    row.archived = value;
                break;
            }
            case Format::Enum:
                display = column.enumLabels.value(raw.toString(), raw.toString());
                break;
            case Format::ForeignKey:
                display = raw.toString();
                break;
            }
            row.values << display;
        }
        rows << row;
    }

    m_rows = rows;
    populateTable(rows);
    applyFilter();
    updateActions();
    return true;
}

void DictionaryEditor::populateTable(const QVector<RowData> &rows)
{
    m_table->setSortingEnabled(false);
    m_table->clear();
    m_table->setColumnCount(m_columns.size());

    QStringList headers;
    for (const ColumnSpec &column : m_columns)
        headers << column.header;
    m_table->setHorizontalHeaderLabels(headers);
    for (int i = 0; i < m_columns.size(); ++i)
        m_table->setColumnHidden(i, m_columns.at(i).hidden);

    m_table->setRowCount(rows.size());
    for (int rowIndex = 0; rowIndex < rows.size(); ++rowIndex) {
        const RowData &row = rows.at(rowIndex);
        for (int columnIndex = 0; columnIndex < m_columns.size(); ++columnIndex) {
            const ColumnSpec &column = m_columns.at(columnIndex);
            auto *item = new QTableWidgetItem(
                columnIndex < row.values.size() ? row.values.at(columnIndex) : QString());
            if (columnIndex == 0) {
                item->setData(RoleItemId, row.id);
                item->setData(RoleArchived, row.archived);
            }
            if (column.format == Format::Integer || column.format == Format::Real)
                item->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
            m_table->setItem(rowIndex, columnIndex, item);
        }
    }

    m_table->setSortingEnabled(true);
    m_table->resizeColumnsToContents();
    for (int column = 0; column < m_table->columnCount(); ++column) {
        if (m_table->columnWidth(column) > 360)
            m_table->setColumnWidth(column, 360);
    }
}

void DictionaryEditor::applyFilter()
{
    const QString needle = m_search ? m_search->text().trimmed() : QString();
    int visible = 0;

    for (int row = 0; row < m_table->rowCount(); ++row) {
        bool match = needle.isEmpty();
        if (!match) {
            for (int column = 0; column < m_table->columnCount(); ++column) {
                const QTableWidgetItem *item = m_table->item(row, column);
                if (item && item->text().contains(needle, Qt::CaseInsensitive)) {
                    match = true;
                    break;
                }
            }
        }
        m_table->setRowHidden(row, !match);
        if (match)
            ++visible;
    }

    if (m_countLabel) {
        if (needle.isEmpty()) {
            m_countLabel->setText(QStringLiteral("Записей: %1").arg(visible));
        } else {
            m_countLabel->setText(QStringLiteral("Записей: %1 из %2")
                                      .arg(visible).arg(m_table->rowCount()));
        }
    }
}

void DictionaryEditor::updateStatus()
{
    applyFilter();
}

void DictionaryEditor::selectRowById(const QString &id)
{
    if (id.isEmpty())
        return;
    for (int row = 0; row < m_table->rowCount(); ++row) {
        const QTableWidgetItem *item = m_table->item(row, 0);
        if (item && item->data(RoleItemId).toString() == id) {
            m_table->setCurrentCell(row, 0);
            m_table->selectRow(row);
            m_table->scrollToItem(item);
            updateActions();
            return;
        }
    }
}

void DictionaryEditor::refreshData(const QString &selectId)
{
    const QString keepId = selectId;
    rebuildTree();
    loadData();
    if (!keepId.isEmpty())
        selectRowById(keepId);
}


// ---------------------------------------------------------------------
// Вспомогательные запросы и проверки
// ---------------------------------------------------------------------
QVariantMap DictionaryEditor::fetchRecord(const QString &table, const QString &id) const
{
    return queryRecord(table, id);
}

bool DictionaryEditor::nameExists(const QString &table, const QString &name,
                                  const QString &excludeId,
                                  const QString &extraWhere,
                                  const QVariantList &extraBindings) const
{
    QString sql = QStringLiteral("SELECT COUNT(*) FROM %1 WHERE name = ? COLLATE NOCASE")
                      .arg(table);
    QVariantList bindings{ name };
    if (!excludeId.isEmpty()) {
        sql += QStringLiteral(" AND id <> ?");
        bindings << excludeId;
    }
    if (!extraWhere.isEmpty()) {
        sql += QStringLiteral(" AND ") + extraWhere;
        bindings += extraBindings;
    }
    return dbu::scalar(sql, bindings).toInt() > 0;
}

QStringList DictionaryEditor::usageFor(Kind kind, const QString &id,
                                       const QString &name) const
{
    struct Check {
        QString label;
        QString sql;
        QVariantList bindings;
    };

    QVector<Check> checks;
    switch (kind) {
    case Kind::Dictionary:
        // Записи универсальных справочников теперь включают и модели
        // техники/комплектующих - проверяем использование по имени.
        checks << Check{ QStringLiteral("Установленные компоненты"),
                         QStringLiteral("SELECT COUNT(*) FROM equipment_components "
                                        "WHERE model = ? COLLATE NOCASE"),
                         { name } };
        break;
    case Kind::Manufacturer:
        checks << Check{ QStringLiteral("Техника"),
                         QStringLiteral("SELECT COUNT(*) FROM equipment WHERE manufacturer_id = ?"),
                         { id } };
        checks << Check{ QStringLiteral("Модели комплектующих"),
                         QStringLiteral("SELECT COUNT(*) FROM component_models WHERE manufacturer_id = ?"),
                         { id } };
        checks << Check{ QStringLiteral("Установленные компоненты"),
                         QStringLiteral("SELECT COUNT(*) FROM equipment_components WHERE manufacturer_id = ?"),
                         { id } };
        checks << Check{ QStringLiteral("Контейнеры"),
                         QStringLiteral("SELECT COUNT(*) FROM containers WHERE manufacturer_id = ?"),
                         { id } };
        break;
    case Kind::Supplier:
        checks << Check{ QStringLiteral("Техника"),
                         QStringLiteral("SELECT COUNT(*) FROM equipment WHERE supplier_id = ?"),
                         { id } };
        checks << Check{ QStringLiteral("Установленные компоненты"),
                         QStringLiteral("SELECT COUNT(*) FROM equipment_components WHERE supplier_id = ?"),
                         { id } };
        checks << Check{ QStringLiteral("Гарантии"),
                         QStringLiteral("SELECT COUNT(*) FROM guarantees WHERE supplier_id = ?"),
                         { id } };
        break;
    case Kind::ResponsiblePerson:
        checks << Check{ QStringLiteral("Техника (ответственный)"),
                         QStringLiteral("SELECT COUNT(*) FROM equipment WHERE responsible_id = ?"),
                         { id } };
        checks << Check{ QStringLiteral("Техника (материально ответственный)"),
                         QStringLiteral("SELECT COUNT(*) FROM equipment WHERE mat_responsible_id = ?"),
                         { id } };
        checks << Check{ QStringLiteral("Обслуживание"),
                         QStringLiteral("SELECT COUNT(*) FROM maintenance WHERE responsible_id = ?"),
                         { id } };
        checks << Check{ QStringLiteral("Ремонты"),
                         QStringLiteral("SELECT COUNT(*) FROM repairs WHERE responsible_id = ?"),
                         { id } };
        checks << Check{ QStringLiteral("Напоминания"),
                         QStringLiteral("SELECT COUNT(*) FROM reminders WHERE responsible_id = ?"),
                         { id } };
        checks << Check{ QStringLiteral("Локации"),
                         QStringLiteral("SELECT COUNT(*) FROM locations WHERE responsible_id = ?"),
                         { id } };
        checks << Check{ QStringLiteral("Инвентаризации"),
                         QStringLiteral("SELECT COUNT(*) FROM inventory_sessions WHERE responsible_id = ?"),
                         { id } };
        checks << Check{ QStringLiteral("Заявки на склад"),
                         QStringLiteral("SELECT COUNT(*) FROM warehouse_requests WHERE responsible_id = ?"),
                         { id } };
        break;
    case Kind::EquipmentType:
        checks << Check{ QStringLiteral("Техника"),
                         QStringLiteral("SELECT COUNT(*) FROM equipment WHERE type_id = ?"),
                         { id } };
        break;
    case Kind::Container:
        checks << Check{ QStringLiteral("Техника"),
                         QStringLiteral("SELECT COUNT(*) FROM equipment WHERE container_id = ?"),
                         { id } };
        checks << Check{ QStringLiteral("Вложенные контейнеры"),
                         QStringLiteral("SELECT COUNT(*) FROM containers WHERE parent_container_id = ?"),
                         { id } };
        checks << Check{ QStringLiteral("Перемещения (откуда)"),
                         QStringLiteral("SELECT COUNT(*) FROM movements WHERE from_container_id = ?"),
                         { id } };
        checks << Check{ QStringLiteral("Перемещения (куда)"),
                         QStringLiteral("SELECT COUNT(*) FROM movements WHERE to_container_id = ?"),
                         { id } };
        checks << Check{ QStringLiteral("Инвентаризация (ожидаемое)"),
                         QStringLiteral("SELECT COUNT(*) FROM inventory_lines WHERE expected_container_id = ?"),
                         { id } };
        checks << Check{ QStringLiteral("Инвентаризация (фактическое)"),
                         QStringLiteral("SELECT COUNT(*) FROM inventory_lines WHERE actual_container_id = ?"),
                         { id } };
        break;
    default:
        break;
    }

    QStringList result;
    for (const Check &check : checks) {
        const int count = dbu::scalar(check.sql, check.bindings).toInt();
        if (count > 0)
            result << QStringLiteral("%1: %2").arg(check.label).arg(count);
    }
    return result;
}

void DictionaryEditor::writeLog(const QString &action, const QString &entityType,
                                const QString &entityId, const QString &details)
{
    DatabaseManager::instance().logAction(action, entityType, entityId, details);
}

QVector<QPair<QString, QVariant>> DictionaryEditor::manufacturerOptions(bool withEmpty) const
{
    QVector<QPair<QString, QVariant>> options;
    if (withEmpty)
        options.append({ QStringLiteral("- не указан -"), QString() });

    DbQuery query = dbu::select(
        QStringLiteral("SELECT id, name FROM manufacturers ORDER BY name COLLATE NOCASE"));
    while (query.next())
        options.append({ query.value(1).toString(), query.value(0) });
    return options;
}

QVector<QPair<QString, QVariant>> DictionaryEditor::userOptions(bool withEmpty) const
{
    QVector<QPair<QString, QVariant>> options;
    if (withEmpty)
        options.append({ QStringLiteral("- не выбран -"), QString() });

    // Мастер - это почти всегда учётная запись приложения. Показываем
    // ФИО и логин, храним логин (легаси-поле dictionaries.a).
    DbQuery query = dbu::select(
        QStringLiteral("SELECT login, full_name, is_active FROM users "
                       "ORDER BY full_name COLLATE NOCASE, login COLLATE NOCASE"));
    while (query.next()) {
        const QString login = query.value(0).toString().trimmed();
        if (login.isEmpty())
            continue;
        const QString fullName = query.value(1).toString().trimmed();
        QString label = fullName.isEmpty()
                            ? login
                            : QStringLiteral("%1 (%2)").arg(fullName, login);
        if (query.value(2).isValid() && query.value(2).toInt() == 0)
            label += QStringLiteral(" — неактивен");
        options.append({ label, login });
    }
    return options;
}

QVector<QPair<QString, QVariant>> DictionaryEditor::locationOptions(bool withEmpty) const
{
    QVector<QPair<QString, QVariant>> options;
    if (withEmpty)
        options.append({ QStringLiteral("- не выбрано -"), QString() });

    // Этап 16: DFS-порядок как в mainwindow
    // (рекурсивный CTE по path) + эмодзи типов, вместо плоского
    // ORDER BY type, name.
    DbQuery query = dbu::select(QStringLiteral(
        "WITH RECURSIVE lx(id, name, type, lvl, path) AS ("
        "  SELECT id, name, type, 0, name FROM locations "
        "   WHERE parent_id IS NULL "
        "  UNION ALL "
        "  SELECT l.id, l.name, l.type, lx.lvl + 1, lx.path || '/' || l.name "
        "  FROM locations l JOIN lx ON l.parent_id = lx.id) "
        "SELECT id, name, type, lvl FROM lx ORDER BY path"));
    while (query.next()) {
        const QString type = query.value(2).toString();
        QString emoji;
        if (type == QLatin1String("territory"))
            emoji = QStringLiteral("🌍");
        else if (type == QLatin1String("building"))
            emoji = QStringLiteral("🏢");
        else if (type == QLatin1String("department"))
            emoji = QStringLiteral("🏬");
        else if (type == QLatin1String("warehouse"))
            emoji = QStringLiteral("🏭");
        else if (type == QLatin1String("floor"))
            emoji = QStringLiteral("🏛️");
        else
            emoji = QStringLiteral("🚪"); // room / прочее
        const int lvl = query.value(3).toInt();
        options.append({ QString(2 * lvl, QLatin1Char(' ')) + emoji
                             + QLatin1Char(' ') + query.value(1).toString(),
                         query.value(0) });
    }

    // Осиротевшие записи (битый parent_id) - в конец, как в
    // buildLocationOptions диалога контейнеров.
    DbQuery orphans = dbu::select(QStringLiteral(
        "SELECT id, name FROM locations l WHERE parent_id IS NOT NULL "
        "AND NOT EXISTS (SELECT 1 FROM locations p WHERE p.id = l.parent_id)"));
    while (orphans.next())
        options.append({ orphans.value(1).toString(), orphans.value(0) });
    return options;
}

QVector<QPair<QString, QVariant>> DictionaryEditor::parentContainerOptions(
    const QString &excludeId) const
{
    QVector<QPair<QString, QVariant>> options;
    options.append({ QStringLiteral("- нет -"), QString() });

    QString sql = QStringLiteral("SELECT id, name FROM containers");
    QVariantList bindings;
    if (!excludeId.isEmpty()) {
        sql += QStringLiteral(" WHERE id <> ?");
        bindings << excludeId;
    }
    sql += QStringLiteral(" ORDER BY name COLLATE NOCASE");

    DbQuery query = dbu::select(sql, bindings);
    while (query.next())
        options.append({ query.value(1).toString(), query.value(0) });
    return options;
}

QVector<QPair<QString, QVariant>> DictionaryEditor::equipmentCategoryOptions() const
{
    QVector<QPair<QString, QVariant>> options;
    for (const auto &entry : equipmentCategories())
        options.append({ entry.second, entry.first });
    return options;
}

QVector<QPair<QString, QVariant>> DictionaryEditor::containerTypeOptions() const
{
    QVector<QPair<QString, QVariant>> options;
    for (const auto &entry : knownContainerTypes())
        options.append({ entry.second, entry.first });
    return options;
}

QVariant DictionaryEditor::nullIfEmpty(const QVariant &value)
{
    if (!value.isValid() || value.toString().trimmed().isEmpty())
        return QVariant();
    return value;
}

// ---------------------------------------------------------------------
// CRUD: общие обработчики
// ---------------------------------------------------------------------
void DictionaryEditor::onAddRecord()
{
    switch (m_kind) {
    case Kind::Dictionary:        editDictionary(QString()); break;
    case Kind::Manufacturer:      editManufacturer(QString()); break;
    case Kind::Supplier:          editSupplier(QString()); break;
    case Kind::ResponsiblePerson: editResponsiblePerson(QString()); break;
    case Kind::EquipmentType:     editEquipmentType(QString()); break;
    case Kind::Container:         editContainer(QString()); break;
    case Kind::None:              break;
    }
}

void DictionaryEditor::onEditRecord()
{
    const QString id = currentId();
    if (id.isEmpty()) {
        QMessageBox::warning(this, QStringLiteral("Редактирование"),
                             QStringLiteral("Выберите запись для редактирования."));
        return;
    }

    switch (m_kind) {
    case Kind::Dictionary:        editDictionary(id); break;
    case Kind::Manufacturer:      editManufacturer(id); break;
    case Kind::Supplier:          editSupplier(id); break;
    case Kind::ResponsiblePerson: editResponsiblePerson(id); break;
    case Kind::EquipmentType:     editEquipmentType(id); break;
    case Kind::Container:         editContainer(id); break;
    case Kind::None:              break;
    }
}

void DictionaryEditor::onDeleteRecord()
{
    const QString id = currentId();
    if (id.isEmpty()) {
        QMessageBox::warning(this, QStringLiteral("Удаление"),
                             QStringLiteral("Выберите запись для удаления."));
        return;
    }

    if (m_kind == Kind::Dictionary) {
        const QVariantMap record = fetchRecord(QStringLiteral("dictionaries"), id);
        deleteDictionary(id, record.value(QStringLiteral("name")).toString(),
                         record.value(QStringLiteral("is_archived")).toBool());
        return;
    }

    const GroupSpec spec = buildGroupSpec();
    const QVariantMap record = fetchRecord(spec.tableName, id);
    deleteSimpleRecord(m_kind, spec.tableName, spec.entityType, id,
                       record.value(QStringLiteral("name")).toString());
}

void DictionaryEditor::onArchiveRecord()
{
    if (m_kind != Kind::Dictionary)
        return;
    const QString id = currentId();
    if (id.isEmpty())
        return;
    setArchived(id, !currentArchived());
    refreshData(id);
}

void DictionaryEditor::onRefresh()
{
    const QString keepId = currentId();
    refreshData(keepId);
}

// ---------------------------------------------------------------------
// Универсальный справочник
// ---------------------------------------------------------------------
void DictionaryEditor::editDictionary(const QString &id)
{
    const bool isNew = id.isEmpty();
    if (m_subtype.isEmpty()) {
        QMessageBox::warning(this, QStringLiteral("Справочник"),
                             QStringLiteral("Не выбран тип справочника."));
        return;
    }

    const QVariantMap record = isNew ? QVariantMap()
                                     : fetchRecord(QStringLiteral("dictionaries"), id);
    if (!isNew && record.isEmpty()) {
        QMessageBox::warning(this, QStringLiteral("Редактирование"),
                             QStringLiteral("Запись не найдена."));
        return;
    }

    const bool hasCode = hasColumn(QStringLiteral("dictionaries"), QStringLiteral("code"));
    const bool hasSortOrder = hasColumn(QStringLiteral("dictionaries"),
                                        QStringLiteral("sort_order"));

    DictionaryItemDialog dialog(this);
    dialog.setTitle(isNew ? QStringLiteral("Новая запись справочника")
                          : QStringLiteral("Редактирование записи"));
    dialog.setInfoText(QStringLiteral("Справочник: %1 (dict_type: %2)")
                           .arg(dictTypeDisplayName(m_subtype), m_subtype));
    dialog.addLineEdit(QStringLiteral("name"), QStringLiteral("Наименование"),
                       record.value(QStringLiteral("name")).toString(), true);

    // Производитель - выпадающий список с полем ввода: значения из
    // справочника производителей и уже введённые в карточках; своё
    // значение можно ввести вручную (оно пополнит справочник при сохранении).
    // Где производитель не нужен (мастера, типы ПО/заявок/ТО, СКС) -
    // поле не показываем.
    if (dictionaryUsesManufacturer(m_subtype)) {
        QStringList manufacturerNames;
        {
            const auto appendUnique = [&manufacturerNames](const QString &value) {
                const QString trimmed = value.trimmed();
                if (trimmed.isEmpty())
                    return;
                for (const QString &existing : manufacturerNames) {
                    if (existing.compare(trimmed, Qt::CaseInsensitive) == 0)
                        return;
                }
                manufacturerNames << trimmed;
            };
            DbQuery q = dbu::select(QStringLiteral(
                "SELECT name FROM manufacturers WHERE TRIM(COALESCE(name, '')) <> '' "
                "UNION "
                "SELECT proizv FROM dictionaries WHERE TRIM(COALESCE(proizv, '')) <> '' "
                "ORDER BY 1 COLLATE NOCASE"));
            while (q.next())
                appendUnique(q.value(0).toString());
        }
        dialog.addComboEdit(QStringLiteral("proizv"), QStringLiteral("Производитель"),
                            record.value(QStringLiteral("proizv")).toString(),
                            manufacturerNames);
    }

    dialog.addTextEdit(QStringLiteral("prim"), QStringLiteral("Примечание"),
                       record.value(QStringLiteral("prim")).toString());

    // Поля A/B/C: в BKO каждый справочник использовал их под конкретные
    // параметры (см. dictionaryExtraSpec). Неиспользуемые поля не показываем;
    // легаси-значение (если есть) даём увидеть и очистить.
    DictionaryExtraSpec extra = dictionaryExtraSpec(m_subtype);
    if (extra.b.label == QStringLiteral("Модель картриджа")) {
        DbQuery q = dbu::select(QStringLiteral(
            "SELECT name FROM zi_cartridge_models "
            "WHERE TRIM(COALESCE(name, '')) <> '' "
            "ORDER BY name COLLATE NOCASE"));
        while (q.next()) {
            const QString modelName = q.value(0).toString().trimmed();
            if (!modelName.isEmpty())
                extra.b.suggestions << modelName;
        }
    }
    const auto addExtraField = [&dialog, &record](const QString &key,
                                                  const QString &fallbackName,
                                                  const DictionaryExtraField &field) {
        const QString value = record.value(key).toString();
        if (!field.label.trimmed().isEmpty()) {
            if (field.suggestions.isEmpty())
                dialog.addLineEdit(key, field.label, value);
            else
                dialog.addComboEdit(key, field.label, value, field.suggestions);
        } else if (!value.trimmed().isEmpty()) {
            dialog.addLineEdit(key,
                               QStringLiteral("Дополнительно %1").arg(fallbackName),
                               value);
        }
    };
    const bool isMasterDict =
        m_subtype.compare(QLatin1String("master"), Qt::CaseInsensitive) == 0;
    if (isMasterDict) {
        // Мастер - почти всегда пользователь приложения: вместо ручного
        // ввода предлагаем учётные записи users.
        dialog.addCombo(QStringLiteral("a"),
                        extra.a.label.trimmed().isEmpty()
                            ? QStringLiteral("Пользователь")
                            : extra.a.label,
                        userOptions(true), record.value(QStringLiteral("a")));
    } else {
        addExtraField(QStringLiteral("a"), QStringLiteral("A"), extra.a);
    }
    addExtraField(QStringLiteral("b"), QStringLiteral("B"), extra.b);
    addExtraField(QStringLiteral("c"), QStringLiteral("C"), extra.c);

    if (isMasterDict) {
        // ФИО и e-mail свободных полей подставляем из выбранного
        // пользователя (уже введённые значения не перезаписываем).
        auto *userCombo = qobject_cast<QComboBox *>(dialog.field(QStringLiteral("a")));
        auto *nameEdit = qobject_cast<QLineEdit *>(dialog.field(QStringLiteral("name")));
        auto *emailEdit = qobject_cast<QLineEdit *>(dialog.field(QStringLiteral("b")));
        if (userCombo && nameEdit) {
            const auto applyUser = [userCombo, nameEdit, emailEdit]() {
                const QString login = userCombo->currentData().toString().trimmed();
                if (login.isEmpty())
                    return;
                DbQuery q = dbu::select(
                    QStringLiteral("SELECT full_name, email FROM users WHERE login = ?"),
                    { login });
                if (!q.next())
                    return;
                const QString fullName = q.value(0).toString().trimmed();
                const QString email = q.value(1).toString().trimmed();
                if (nameEdit->text().trimmed().isEmpty() && !fullName.isEmpty())
                    nameEdit->setText(fullName);
                if (emailEdit && emailEdit->text().trimmed().isEmpty()
                    && !email.isEmpty()) {
                    emailEdit->setText(email);
                }
            };
            QObject::connect(userCombo, &QComboBox::currentIndexChanged, &dialog,
                             [applyUser](int) { applyUser(); });
            applyUser();
        }
    }

    if (hasCode) {
        dialog.addLineEdit(QStringLiteral("code"), QStringLiteral("Код"),
                           record.value(QStringLiteral("code")).toString());
    }
    if (hasSortOrder) {
        dialog.addSpinBox(QStringLiteral("sort_order"), QStringLiteral("Порядок"),
                          record.value(QStringLiteral("sort_order")).toInt(), 0, 999999);
    }
    dialog.addCheckBox(QStringLiteral("is_archived"), QStringLiteral("Архивная запись"),
                       record.value(QStringLiteral("is_archived")).toBool());

    if (dialog.exec() != QDialog::Accepted)
        return;

    const QString name = dialog.textValue(QStringLiteral("name")).trimmed();
    // Этап 16 (баг №1): дубль ищем по canonical + алиасам - запись,
    // хранящаяся под старым кодом (tip_po/lic), тоже считается дублем.
    const QStringList checkCodeList = dictionaryAliasCodes(m_subtype);
    QVariantList checkCodes;
    for (const QString &tc : checkCodeList)
        checkCodes << tc;
    QStringList checkPlaceholders;
    for (int i = 0; i < checkCodes.size(); ++i)
        checkPlaceholders << QStringLiteral("?");
    if (nameExists(QStringLiteral("dictionaries"), name, isNew ? QString() : id,
                   QStringLiteral("dict_type IN (%1)")
                       .arg(checkPlaceholders.join(QStringLiteral(", "))),
                   checkCodes)) {
        QMessageBox::warning(this, QStringLiteral("Проверка данных"),
                             QStringLiteral("Запись с наименованием <b>%1</b> уже существует "
                                            "в этом справочнике.").arg(name));
        return;
    }

    const QString newId = isNew ? dbu::uuid() : id;
    const bool archived = dialog.boolValue(QStringLiteral("is_archived"));
    const bool usesManufacturer = dictionaryUsesManufacturer(m_subtype);
    // Поле скрыто: сохраняем прежнее значение proizv, чтобы
    // легаси-данные не потерялись при правке других полей.
    const QVariant manufacturerValue =
        usesManufacturer ? dialog.value(QStringLiteral("proizv"))
                         : record.value(QStringLiteral("proizv"));
    bool ok = false;

    if (isNew) {
        QStringList columns{ QStringLiteral("id"), QStringLiteral("dict_type"),
                             QStringLiteral("name"), QStringLiteral("proizv"),
                             QStringLiteral("prim"), QStringLiteral("a"),
                             QStringLiteral("b"), QStringLiteral("c") };
        QVariantList bindings{ newId, m_subtype, name, manufacturerValue,
                               dialog.value(QStringLiteral("prim")),
                               dialog.value(QStringLiteral("a")),
                               dialog.value(QStringLiteral("b")),
                               dialog.value(QStringLiteral("c")) };
        if (hasCode) {
            columns << QStringLiteral("code");
            bindings << dialog.value(QStringLiteral("code"));
        }
        if (hasSortOrder) {
            columns << QStringLiteral("sort_order");
            bindings << dialog.intValue(QStringLiteral("sort_order"));
        }
        columns << QStringLiteral("is_archived");
        bindings << (archived ? 1 : 0);

        QStringList placeholders;
        for (int i = 0; i < columns.size(); ++i)
            placeholders << QStringLiteral("?");
        ok = dbu::execute(
            QStringLiteral("INSERT INTO dictionaries(%1) VALUES (%2)")
                .arg(columns.join(QStringLiteral(", ")),
                     placeholders.join(QStringLiteral(", "))),
            bindings);
    } else {
        QStringList assignments{ QStringLiteral("name = ?"), QStringLiteral("proizv = ?"),
                                 QStringLiteral("prim = ?"), QStringLiteral("a = ?"),
                                 QStringLiteral("b = ?"), QStringLiteral("c = ?") };
        QVariantList bindings{ name, manufacturerValue,
                               dialog.value(QStringLiteral("prim")),
                               dialog.value(QStringLiteral("a")),
                               dialog.value(QStringLiteral("b")),
                               dialog.value(QStringLiteral("c")) };
        if (hasCode) {
            assignments << QStringLiteral("code = ?");
            bindings << dialog.value(QStringLiteral("code"));
        }
        if (hasSortOrder) {
            assignments << QStringLiteral("sort_order = ?");
            bindings << dialog.intValue(QStringLiteral("sort_order"));
        }
        assignments << QStringLiteral("is_archived = ?");
        bindings << (archived ? 1 : 0);
        // id уникален; dict_type существующей записи может быть алиасом
        // (tip_po/lic) - имя группы в дереве совпадает, код не меняем.
        bindings << id;
        ok = dbu::execute(
            QStringLiteral("UPDATE dictionaries SET %1 WHERE id = ?")
                .arg(assignments.join(QStringLiteral(", "))),
            bindings);
    }

    if (!ok) {
        dbu::showError(this, QStringLiteral("Не удалось сохранить запись справочника."));
        return;
    }

    // Введённый вручную производитель пополняет справочник производителей
    // (дубли без учёта регистра не создаются) - справочники видны и пополняются.
    // Для мастеров поля производителя нет - справочник не трогаем.
    if (usesManufacturer) {
        const QString manufacturer =
            dialog.textValue(QStringLiteral("proizv")).trimmed();
        if (!manufacturer.isEmpty()
            && dbu::scalar(QStringLiteral("SELECT COUNT(*) FROM manufacturers "
                                          "WHERE name = ? COLLATE NOCASE"),
                           { manufacturer }).toInt() == 0) {
            dbu::execute(QStringLiteral("INSERT INTO manufacturers(id, name) VALUES(?, ?)"),
                         { dbu::uuid(), manufacturer });
        }
    }

    writeLog(isNew ? QStringLiteral("create") : QStringLiteral("update"),
             QStringLiteral("dictionary"), newId,
             QStringLiteral("Справочник %1: %2").arg(m_subtype, name));
    refreshData(newId);
}

// ---------------------------------------------------------------------
// Модели комплектующих
// ---------------------------------------------------------------------
// ---------------------------------------------------------------------
// Производители
// ---------------------------------------------------------------------
void DictionaryEditor::editManufacturer(const QString &id)
{
    const bool isNew = id.isEmpty();
    const QVariantMap record = isNew ? QVariantMap()
                                     : fetchRecord(QStringLiteral("manufacturers"), id);
    if (!isNew && record.isEmpty()) {
        QMessageBox::warning(this, QStringLiteral("Редактирование"),
                             QStringLiteral("Запись не найдена."));
        return;
    }

    DictionaryItemDialog dialog(this);
    dialog.setTitle(isNew ? QStringLiteral("Новый производитель")
                          : QStringLiteral("Редактирование производителя"));
    dialog.addLineEdit(QStringLiteral("name"), QStringLiteral("Наименование"),
                       record.value(QStringLiteral("name")).toString(), true);
    dialog.addLineEdit(QStringLiteral("country"), QStringLiteral("Страна"),
                       record.value(QStringLiteral("country")).toString());
    dialog.addLineEdit(QStringLiteral("website"), QStringLiteral("Сайт"),
                       record.value(QStringLiteral("website")).toString());
    dialog.addTextEdit(QStringLiteral("notes"), QStringLiteral("Примечание"),
                       record.value(QStringLiteral("notes")).toString());

    if (dialog.exec() != QDialog::Accepted)
        return;

    const QString name = dialog.textValue(QStringLiteral("name")).trimmed();
    if (nameExists(QStringLiteral("manufacturers"), name, isNew ? QString() : id)) {
        QMessageBox::warning(this, QStringLiteral("Проверка данных"),
                             QStringLiteral("Производитель <b>%1</b> уже существует.").arg(name));
        return;
    }

    const QString newId = isNew ? dbu::uuid() : id;
    bool ok = false;
    if (isNew) {
        ok = dbu::execute(
            QStringLiteral("INSERT INTO manufacturers(id, name, country, website, notes) "
                           "VALUES (?, ?, ?, ?, ?)"),
            { newId, name,
              dialog.value(QStringLiteral("country")),
              dialog.value(QStringLiteral("website")),
              dialog.value(QStringLiteral("notes")) });
    } else {
        ok = dbu::execute(
            QStringLiteral("UPDATE manufacturers SET name = ?, country = ?, website = ?, "
                           "notes = ? WHERE id = ?"),
            { name,
              dialog.value(QStringLiteral("country")),
              dialog.value(QStringLiteral("website")),
              dialog.value(QStringLiteral("notes")),
              id });
    }

    if (!ok) {
        dbu::showError(this, QStringLiteral("Не удалось сохранить производителя."));
        return;
    }

    writeLog(isNew ? QStringLiteral("create") : QStringLiteral("update"),
             QStringLiteral("manufacturer"), newId,
             QStringLiteral("Производитель: %1").arg(name));
    refreshData(newId);
}

// ---------------------------------------------------------------------
// Поставщики
// ---------------------------------------------------------------------
void DictionaryEditor::editSupplier(const QString &id)
{
    const bool isNew = id.isEmpty();
    const QVariantMap record = isNew ? QVariantMap()
                                     : fetchRecord(QStringLiteral("suppliers"), id);
    if (!isNew && record.isEmpty()) {
        QMessageBox::warning(this, QStringLiteral("Редактирование"),
                             QStringLiteral("Запись не найдена."));
        return;
    }

    DictionaryItemDialog dialog(this);
    dialog.setTitle(isNew ? QStringLiteral("Новый поставщик")
                          : QStringLiteral("Редактирование поставщика"));
    dialog.addLineEdit(QStringLiteral("name"), QStringLiteral("Наименование"),
                       record.value(QStringLiteral("name")).toString(), true);
    dialog.addLineEdit(QStringLiteral("contact_person"), QStringLiteral("Контактное лицо"),
                       record.value(QStringLiteral("contact_person")).toString());
    dialog.addLineEdit(QStringLiteral("phone"), QStringLiteral("Телефон"),
                       record.value(QStringLiteral("phone")).toString());
    dialog.addLineEdit(QStringLiteral("email"), QStringLiteral("Email"),
                       record.value(QStringLiteral("email")).toString());
    dialog.addLineEdit(QStringLiteral("address"), QStringLiteral("Адрес"),
                       record.value(QStringLiteral("address")).toString());
    dialog.addTextEdit(QStringLiteral("notes"), QStringLiteral("Примечание"),
                       record.value(QStringLiteral("notes")).toString());

    if (dialog.exec() != QDialog::Accepted)
        return;

    const QString name = dialog.textValue(QStringLiteral("name")).trimmed();
    const QString newId = isNew ? dbu::uuid() : id;
    bool ok = false;
    if (isNew) {
        ok = dbu::execute(
            QStringLiteral("INSERT INTO suppliers(id, name, contact_person, phone, email, "
                           "address, notes) VALUES (?, ?, ?, ?, ?, ?, ?)"),
            { newId, name,
              dialog.value(QStringLiteral("contact_person")),
              dialog.value(QStringLiteral("phone")),
              dialog.value(QStringLiteral("email")),
              dialog.value(QStringLiteral("address")),
              dialog.value(QStringLiteral("notes")) });
    } else {
        ok = dbu::execute(
            QStringLiteral("UPDATE suppliers SET name = ?, contact_person = ?, phone = ?, "
                           "email = ?, address = ?, notes = ? WHERE id = ?"),
            { name,
              dialog.value(QStringLiteral("contact_person")),
              dialog.value(QStringLiteral("phone")),
              dialog.value(QStringLiteral("email")),
              dialog.value(QStringLiteral("address")),
              dialog.value(QStringLiteral("notes")),
              id });
    }

    if (!ok) {
        dbu::showError(this, QStringLiteral("Не удалось сохранить поставщика."));
        return;
    }

    writeLog(isNew ? QStringLiteral("create") : QStringLiteral("update"),
             QStringLiteral("supplier"), newId,
             QStringLiteral("Поставщик: %1").arg(name));
    refreshData(newId);
}

// ---------------------------------------------------------------------
// Ответственные лица
// ---------------------------------------------------------------------
void DictionaryEditor::editResponsiblePerson(const QString &id)
{
    const bool isNew = id.isEmpty();
    const QVariantMap record = isNew ? QVariantMap()
                                     : fetchRecord(QStringLiteral("responsible_persons"), id);
    if (!isNew && record.isEmpty()) {
        QMessageBox::warning(this, QStringLiteral("Редактирование"),
                             QStringLiteral("Запись не найдена."));
        return;
    }

    DictionaryItemDialog dialog(this);
    dialog.setTitle(isNew ? QStringLiteral("Новое ответственное лицо")
                          : QStringLiteral("Редактирование ответственного лица"));
    dialog.addLineEdit(QStringLiteral("name"), QStringLiteral("ФИО"),
                       record.value(QStringLiteral("name")).toString(), true);
    dialog.addLineEdit(QStringLiteral("phone"), QStringLiteral("Телефон"),
                       record.value(QStringLiteral("phone")).toString());
    dialog.addLineEdit(QStringLiteral("department"), QStringLiteral("Отдел"),
                       record.value(QStringLiteral("department")).toString());
    dialog.addLineEdit(QStringLiteral("position"), QStringLiteral("Должность"),
                       record.value(QStringLiteral("position")).toString());
    dialog.addLineEdit(QStringLiteral("email"), QStringLiteral("Email"),
                       record.value(QStringLiteral("email")).toString());
    dialog.addTextEdit(QStringLiteral("notes"), QStringLiteral("Примечание"),
                       record.value(QStringLiteral("notes")).toString());

    if (dialog.exec() != QDialog::Accepted)
        return;

    const QString name = dialog.textValue(QStringLiteral("name")).trimmed();
    const QString newId = isNew ? dbu::uuid() : id;
    bool ok = false;
    if (isNew) {
        ok = dbu::execute(
            QStringLiteral("INSERT INTO responsible_persons(id, name, phone, department, "
                           "position, email, notes) VALUES (?, ?, ?, ?, ?, ?, ?)"),
            { newId, name,
              dialog.value(QStringLiteral("phone")),
              dialog.value(QStringLiteral("department")),
              dialog.value(QStringLiteral("position")),
              dialog.value(QStringLiteral("email")),
              dialog.value(QStringLiteral("notes")) });
    } else {
        ok = dbu::execute(
            QStringLiteral("UPDATE responsible_persons SET name = ?, phone = ?, "
                           "department = ?, position = ?, email = ?, notes = ? "
                           "WHERE id = ?"),
            { name,
              dialog.value(QStringLiteral("phone")),
              dialog.value(QStringLiteral("department")),
              dialog.value(QStringLiteral("position")),
              dialog.value(QStringLiteral("email")),
              dialog.value(QStringLiteral("notes")),
              id });
    }

    if (!ok) {
        dbu::showError(this, QStringLiteral("Не удалось сохранить ответственное лицо."));
        return;
    }

    writeLog(isNew ? QStringLiteral("create") : QStringLiteral("update"),
             QStringLiteral("responsible_person"), newId,
             QStringLiteral("Ответственный: %1").arg(name));
    refreshData(newId);
}

// ---------------------------------------------------------------------
// Типы техники
// ---------------------------------------------------------------------
void DictionaryEditor::editEquipmentType(const QString &id)
{
    const bool isNew = id.isEmpty();
    const QVariantMap record = isNew ? QVariantMap()
                                     : fetchRecord(QStringLiteral("equipment_types"), id);
    if (!isNew && record.isEmpty()) {
        QMessageBox::warning(this, QStringLiteral("Редактирование"),
                             QStringLiteral("Запись не найдена."));
        return;
    }

    QString category = record.value(QStringLiteral("category")).toString();
    if (category.isEmpty())
        category = QStringLiteral("other");

    DictionaryItemDialog dialog(this);
    dialog.setTitle(isNew ? QStringLiteral("Новый тип техники")
                          : QStringLiteral("Редактирование типа техники"));
    dialog.addLineEdit(QStringLiteral("name"), QStringLiteral("Наименование"),
                       record.value(QStringLiteral("name")).toString(), true);
    dialog.addLineEdit(QStringLiteral("icon_emoji"), QStringLiteral("Значок (эмодзи)"),
                       record.value(QStringLiteral("icon_emoji")).toString());
    dialog.addCombo(QStringLiteral("category"), QStringLiteral("Категория"),
                    equipmentCategoryOptions(), category, true);
    dialog.addSpinBox(QStringLiteral("sort_order"), QStringLiteral("Порядок"),
                      record.value(QStringLiteral("sort_order")).toInt(), 0, 999999);

    if (dialog.exec() != QDialog::Accepted)
        return;

    const QString name = dialog.textValue(QStringLiteral("name")).trimmed();
    if (nameExists(QStringLiteral("equipment_types"), name, isNew ? QString() : id)) {
        QMessageBox::warning(this, QStringLiteral("Проверка данных"),
                             QStringLiteral("Тип техники <b>%1</b> уже существует.").arg(name));
        return;
    }

    const QString newId = isNew ? dbu::uuid() : id;
    const QString selectedCategory = dialog.textValue(QStringLiteral("category"));
    bool ok = false;
    if (isNew) {
        ok = dbu::execute(
            QStringLiteral("INSERT INTO equipment_types(id, name, icon_emoji, category, "
                           "sort_order) VALUES (?, ?, ?, ?, ?)"),
            { newId, name,
              dialog.value(QStringLiteral("icon_emoji")),
              selectedCategory,
              dialog.intValue(QStringLiteral("sort_order")) });
    } else {
        ok = dbu::execute(
            QStringLiteral("UPDATE equipment_types SET name = ?, icon_emoji = ?, "
                           "category = ?, sort_order = ? WHERE id = ?"),
            { name,
              dialog.value(QStringLiteral("icon_emoji")),
              selectedCategory,
              dialog.intValue(QStringLiteral("sort_order")),
              id });
    }

    if (!ok) {
        dbu::showError(this, QStringLiteral("Не удалось сохранить тип техники."));
        return;
    }

    writeLog(isNew ? QStringLiteral("create") : QStringLiteral("update"),
             QStringLiteral("equipment_type"), newId,
             QStringLiteral("Тип техники: %1").arg(name));
    refreshData(newId);
}

// ---------------------------------------------------------------------
// Контейнеры
// ---------------------------------------------------------------------
void DictionaryEditor::editContainer(const QString &id)
{
    const bool isNew = id.isEmpty();
    const QVariantMap record = isNew ? QVariantMap()
                                     : fetchRecord(QStringLiteral("containers"), id);
    if (!isNew && record.isEmpty()) {
        QMessageBox::warning(this, QStringLiteral("Редактирование"),
                             QStringLiteral("Запись не найдена."));
        return;
    }

    const QVector<QPair<QString, QVariant>> locations = locationOptions(true);
    if (locations.size() <= 1) {
        QMessageBox::warning(this, QStringLiteral("Контейнеры"),
                             QStringLiteral("Сначала создайте хотя бы одну локацию "
                                            "(редактор локаций)."));
        return;
    }

    QString type = record.value(QStringLiteral("type")).toString();
    if (type.isEmpty())
        type = m_subtype;
    if (type.isEmpty())
        type = QStringLiteral("cabinet");

    DictionaryItemDialog dialog(this);
    dialog.setTitle(isNew ? QStringLiteral("Новый контейнер")
                          : QStringLiteral("Редактирование контейнера"));
    dialog.addLineEdit(QStringLiteral("name"), QStringLiteral("Наименование"),
                       record.value(QStringLiteral("name")).toString(), true);
    dialog.addCombo(QStringLiteral("type"), QStringLiteral("Тип"),
                    containerTypeOptions(), type, true);
    dialog.addCombo(QStringLiteral("location_id"), QStringLiteral("Размещение"),
                    locations, record.value(QStringLiteral("location_id")), true);
    dialog.addCombo(QStringLiteral("parent_container_id"),
                    QStringLiteral("Родительский контейнер"),
                    parentContainerOptions(isNew ? QString() : id),
                    record.value(QStringLiteral("parent_container_id")));
    dialog.addLineEdit(QStringLiteral("model"), QStringLiteral("Модель"),
                       record.value(QStringLiteral("model")).toString());
    dialog.addCombo(QStringLiteral("manufacturer_id"), QStringLiteral("Производитель"),
                    manufacturerOptions(true),
                    record.value(QStringLiteral("manufacturer_id")));
    dialog.addLineEdit(QStringLiteral("serial_number"), QStringLiteral("Серийный номер"),
                       record.value(QStringLiteral("serial_number")).toString());
    dialog.addLineEdit(QStringLiteral("inventory_number"), QStringLiteral("Инв. номер"),
                       record.value(QStringLiteral("inventory_number")).toString());
    int storedHeight = record.value(QStringLiteral("height")).toInt();
    if (storedHeight > 100) // старые данные в мм -> U (1U = 44,45 мм)
        storedHeight = qBound(1, qRound(static_cast<double>(storedHeight) / 44.45), 999);
    dialog.addSpinBox(QStringLiteral("height"), QStringLiteral("Высота (U)"),
                      qBound(0, storedHeight, 999), 0, 999,
                      QStringLiteral("-"));
    dialog.addSpinBox(QStringLiteral("width"), QStringLiteral("Ширина"),
                      record.value(QStringLiteral("width")).toInt(), 0, 99999,
                      QStringLiteral("-"));
    dialog.addSpinBox(QStringLiteral("depth"), QStringLiteral("Глубина"),
                      record.value(QStringLiteral("depth")).toInt(), 0, 99999,
                      QStringLiteral("-"));
    dialog.addSpinBox(QStringLiteral("max_weight"), QStringLiteral("Макс. вес"),
                      record.value(QStringLiteral("max_weight")).toInt(), 0, 999999,
                      QStringLiteral("-"));
    dialog.addTextEdit(QStringLiteral("description"), QStringLiteral("Описание"),
                       record.value(QStringLiteral("description")).toString());

    if (dialog.exec() != QDialog::Accepted)
        return;

    const QString name = dialog.textValue(QStringLiteral("name")).trimmed();
    const QString selectedType = dialog.textValue(QStringLiteral("type"));
    const QVariant locationId = dialog.value(QStringLiteral("location_id"));
    if (selectedType.isEmpty() || locationId.toString().isEmpty()) {
        QMessageBox::warning(this, QStringLiteral("Проверка данных"),
                             QStringLiteral("Укажите тип контейнера и размещение."));
        return;
    }

    QVariant parentId = nullIfEmpty(dialog.value(QStringLiteral("parent_container_id")));
    if (!isNew && parentId.toString() == id)
        parentId = QVariant();
    const QVariant manufacturerId =
        nullIfEmpty(dialog.value(QStringLiteral("manufacturer_id")));

    const QString newId = isNew ? dbu::uuid() : id;
    bool ok = false;
    if (isNew) {
        ok = dbu::execute(
            QStringLiteral(
                "INSERT INTO containers(id, name, type, location_id, parent_container_id, "
                "model, manufacturer_id, serial_number, inventory_number, height, width, "
                "depth, max_weight, description) "
                "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)"),
            { newId, name, selectedType, locationId, parentId,
              dialog.value(QStringLiteral("model")), manufacturerId,
              dialog.value(QStringLiteral("serial_number")),
              dialog.value(QStringLiteral("inventory_number")),
              dialog.intValue(QStringLiteral("height")),
              dialog.intValue(QStringLiteral("width")),
              dialog.intValue(QStringLiteral("depth")),
              dialog.intValue(QStringLiteral("max_weight")),
              dialog.value(QStringLiteral("description")) });
    } else {
        ok = dbu::execute(
            QStringLiteral(
                "UPDATE containers SET name = ?, type = ?, location_id = ?, "
                "parent_container_id = ?, model = ?, manufacturer_id = ?, "
                "serial_number = ?, inventory_number = ?, height = ?, width = ?, "
                "depth = ?, max_weight = ?, description = ?, "
                "updated_at = CURRENT_TIMESTAMP WHERE id = ?"),
            { name, selectedType, locationId, parentId,
              dialog.value(QStringLiteral("model")), manufacturerId,
              dialog.value(QStringLiteral("serial_number")),
              dialog.value(QStringLiteral("inventory_number")),
              dialog.intValue(QStringLiteral("height")),
              dialog.intValue(QStringLiteral("width")),
              dialog.intValue(QStringLiteral("depth")),
              dialog.intValue(QStringLiteral("max_weight")),
              dialog.value(QStringLiteral("description")),
              id });
    }

    if (!ok) {
        dbu::showError(this, QStringLiteral("Не удалось сохранить контейнер."));
        return;
    }

    writeLog(isNew ? QStringLiteral("create") : QStringLiteral("update"),
             QStringLiteral("container"), newId,
             QStringLiteral("Контейнер: %1 (%2)").arg(name, selectedType));
    refreshData(newId);
}

// ---------------------------------------------------------------------
// Удаление и архивирование
// ---------------------------------------------------------------------
void DictionaryEditor::deleteDictionary(const QString &id, const QString &name,
                                        bool archived)
{
    QMessageBox box(this);
    box.setWindowTitle(QStringLiteral("Удаление из справочника"));
    box.setIcon(QMessageBox::Question);
    box.setText(QStringLiteral("Что сделать с записью <b>%1</b>?").arg(name));
    box.setInformativeText(
        QStringLiteral("Записи справочников могут использоваться в карточках техники, "
                       "заявках и отчётах. Рекомендуется архивировать запись вместо "
                       "безвозвратного удаления."));

    QPushButton *archiveButton = box.addButton(
        archived ? QStringLiteral("♻️ Восстановить") : QStringLiteral("🗄️ Архивировать"),
        QMessageBox::AcceptRole);
    QPushButton *deleteButton = box.addButton(QStringLiteral("Удалить навсегда"),
                                              QMessageBox::DestructiveRole);
    box.addButton(QStringLiteral("Отмена"), QMessageBox::RejectRole);

    box.exec();
    if (box.clickedButton() == archiveButton) {
        setArchived(id, !archived);
        refreshData(id);
        return;
    }
    if (box.clickedButton() != deleteButton)
        return;

    // Записи универсальных справочников включают модели техники -
    // проверяем использование (раньше проверял отдельный тип Комплектующие).
    const QStringList usages = usageFor(Kind::Dictionary, id, name);
    if (!usages.isEmpty()) {
        QMessageBox::warning(
            this, QStringLiteral("Удаление невозможно"),
            QStringLiteral("Запись <b>%1</b> используется:\n\n%2\n\n"
                           "Сначала удалите или переназначьте связанные записи.")
                .arg(name, usages.join(QStringLiteral("\n"))));
        return;
    }

    const QMessageBox::StandardButton answer = QMessageBox::question(
        this, QStringLiteral("Подтверждение удаления"),
        QStringLiteral("Удалить запись <b>%1</b> без возможности восстановления?").arg(name),
        QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
    if (answer != QMessageBox::Yes)
        return;

    if (!dbu::execute(QStringLiteral("DELETE FROM dictionaries WHERE id = ?"), { id })) {
        dbu::showError(this, QStringLiteral("Не удалось удалить запись справочника."));
        return;
    }

    writeLog(QStringLiteral("delete"), QStringLiteral("dictionary"), id,
             QStringLiteral("Удалена запись справочника: %1").arg(name));
    refreshData();
}

void DictionaryEditor::deleteSimpleRecord(Kind kind, const QString &tableName,
                                          const QString &entityType,
                                          const QString &id, const QString &name)
{
    const QStringList usages = usageFor(kind, id, name);
    if (!usages.isEmpty()) {
        QMessageBox::warning(
            this, QStringLiteral("Удаление невозможно"),
            QStringLiteral("Запись <b>%1</b> используется:\n\n%2\n\n"
                           "Сначала удалите или переназначьте связанные записи.")
                .arg(name, usages.join(QStringLiteral("\n"))));
        return;
    }

    const QMessageBox::StandardButton answer = QMessageBox::question(
        this, QStringLiteral("Удаление"),
        QStringLiteral("Удалить запись <b>%1</b>?").arg(name),
        QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
    if (answer != QMessageBox::Yes)
        return;

    if (!dbu::execute(QStringLiteral("DELETE FROM %1 WHERE id = ?").arg(tableName),
                      { id })) {
        dbu::showError(this, QStringLiteral("Не удалось удалить запись."));
        return;
    }

    writeLog(QStringLiteral("delete"), entityType, id,
             QStringLiteral("Удалено: %1").arg(name));
    refreshData();
}

void DictionaryEditor::setArchived(const QString &id, bool archived)
{
    if (!dbu::execute(
            QStringLiteral("UPDATE dictionaries SET is_archived = ? WHERE id = ?"),
            { archived ? 1 : 0, id })) {
        dbu::showError(this, QStringLiteral("Не удалось изменить состояние архива."));
        return;
    }

    const QString name = fetchRecord(QStringLiteral("dictionaries"), id)
                             .value(QStringLiteral("name")).toString();
    writeLog(archived ? QStringLiteral("archive") : QStringLiteral("restore"),
             QStringLiteral("dictionary"), id,
             QStringLiteral("%1: %2")
                 .arg(archived ? QStringLiteral("В архив") : QStringLiteral("Восстановлено"),
                      name));
}

// ---------------------------------------------------------------------
// CSV: экспорт
// ---------------------------------------------------------------------
QString DictionaryEditor::csvEscape(const QString &value)
{
    if (value.contains(QLatin1Char(';')) || value.contains(QLatin1Char('"')) ||
        value.contains(QLatin1Char('\n')) || value.contains(QLatin1Char('\r'))) {
        QString escaped = value;
        escaped.replace(QLatin1Char('"'), QStringLiteral("\"\""));
        return QStringLiteral("\"%1\"").arg(escaped);
    }
    return value;
}

void DictionaryEditor::onExportCsv()
{
    if (m_kind == Kind::None)
        return;

    QString suggested = m_currentTitle;
    suggested.replace(QLatin1Char(' '), QLatin1Char('_'));
    suggested.remove(QLatin1Char('/')).remove(QLatin1Char('\\')).remove(QLatin1Char(':'));
    if (!suggested.endsWith(QStringLiteral(".csv"), Qt::CaseInsensitive))
        suggested += QStringLiteral(".csv");

    QString path = QFileDialog::getSaveFileName(
        this, QStringLiteral("Экспорт CSV"), suggested,
        QStringLiteral("CSV-файлы (*.csv);;Все файлы (*)"));
    if (path.isEmpty())
        return;
    if (!path.endsWith(QStringLiteral(".csv"), Qt::CaseInsensitive))
        path += QStringLiteral(".csv");

    QString content;
    content += QStringLiteral("id");
    for (const ColumnSpec &column : m_columns)
        content += QLatin1Char(';') + csvEscape(column.header);
    content += QLatin1Char('\n');

    for (const RowData &row : m_rows) {
        content += csvEscape(row.id);
        for (const QString &value : row.values)
            content += QLatin1Char(';') + csvEscape(value);
        content += QLatin1Char('\n');
    }

    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        dbu::showError(this, QStringLiteral("Не удалось открыть файл для записи:\n%1")
                                 .arg(file.errorString()));
        return;
    }

    // UTF-8 с BOM - чтобы Excel корректно распознавал кириллицу.
    file.write("\xEF\xBB\xBF", 3);
    file.write(content.toUtf8());
    file.close();

    QMessageBox::information(
        this, QStringLiteral("Экспорт CSV"),
        QStringLiteral("Экспортировано записей: %1\nФайл: %2")
            .arg(m_rows.size()).arg(path));
    writeLog(QStringLiteral("export"), buildGroupSpec().entityType, QString(),
             QStringLiteral("Экспорт CSV: %1").arg(QFileInfo(path).fileName()));
}

// ---------------------------------------------------------------------
// CSV: импорт
// ---------------------------------------------------------------------
QString DictionaryEditor::normalizedHeader(const QString &text)
{
    return text.trimmed().toCaseFolded();
}

QVector<QStringList> DictionaryEditor::parseCsv(const QString &source)
{
    QString text = source;
    text.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
    text.replace(QLatin1Char('\r'), QLatin1Char('\n'));

    QVector<QStringList> rows;
    QStringList row;
    QString field;
    bool quoted = false;

    for (int i = 0; i < text.size(); ++i) {
        const QChar ch = text.at(i);
        if (quoted) {
            if (ch == QLatin1Char('"')) {
                if (i + 1 < text.size() && text.at(i + 1) == QLatin1Char('"')) {
                    field += QLatin1Char('"');
                    ++i;
                } else {
                    quoted = false;
                }
            } else {
                field += ch;
            }
        } else {
            if (ch == QLatin1Char('"')) {
                quoted = true;
            } else if (ch == QLatin1Char(';')) {
                row << field;
                field.clear();
            } else if (ch == QLatin1Char('\n')) {
                row << field;
                rows << row;
                row.clear();
                field.clear();
            } else {
                field += ch;
            }
        }
    }

    if (!field.isEmpty() || !row.isEmpty()) {
        row << field;
        rows << row;
    }
    return rows;
}

void DictionaryEditor::onImportCsv()
{
    if (m_kind == Kind::None)
        return;
    if (m_kind == Kind::Dictionary && m_subtype.isEmpty()) {
        QMessageBox::warning(this, QStringLiteral("Импорт CSV"),
                             QStringLiteral("Не выбран тип справочника."));
        return;
    }

    const QString path = QFileDialog::getOpenFileName(
        this, QStringLiteral("Импорт CSV"), QString(),
        QStringLiteral("CSV-файлы (*.csv);;Все файлы (*)"));
    if (path.isEmpty())
        return;

    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        dbu::showError(this, QStringLiteral("Не удалось открыть файл:\n%1")
                                 .arg(file.errorString()));
        return;
    }
    QByteArray bytes = file.readAll();
    file.close();
    if (bytes.size() >= 3 && static_cast<unsigned char>(bytes.at(0)) == 0xEF &&
        static_cast<unsigned char>(bytes.at(1)) == 0xBB &&
        static_cast<unsigned char>(bytes.at(2)) == 0xBF) {
        bytes.remove(0, 3);
    }

    const QVector<QStringList> parsed = parseCsv(QString::fromUtf8(bytes));
    if (parsed.isEmpty()) {
        QMessageBox::warning(this, QStringLiteral("Импорт CSV"),
                             QStringLiteral("Файл пуст."));
        return;
    }

    const QStringList header = parsed.first();
    QMap<QString, int> headerIndex;
    for (int i = 0; i < header.size(); ++i) {
        const QString key = normalizedHeader(header.at(i));
        if (!key.isEmpty() && !headerIndex.contains(key))
            headerIndex.insert(key, i);
    }

    const GroupSpec spec = buildGroupSpec();

    int idIndex = -1;
    if (headerIndex.contains(QStringLiteral("id")))
        idIndex = headerIndex.value(QStringLiteral("id"));

    struct MappedColumn {
        int specIndex = -1;
        int csvIndex = -1;
    };

    QVector<MappedColumn> mapped;
    QSet<int> usedCsvColumns;
    for (int i = 0; i < spec.columns.size(); ++i) {
        const ColumnSpec &column = spec.columns.at(i);
        QStringList candidates{ column.header, column.field, column.dbColumn };
        // Совместимость со старыми выгрузками: колонки A/B/C назывались
        // 'Поле A/B/C' до расшифровки легаси-параметров.
        if (column.field == QLatin1String("a"))
            candidates << QStringLiteral("Поле A");
        else if (column.field == QLatin1String("b"))
            candidates << QStringLiteral("Поле B");
        else if (column.field == QLatin1String("c"))
            candidates << QStringLiteral("Поле C");
        int csvIndex = -1;
        for (const QString &candidate : candidates) {
            const QString key = normalizedHeader(candidate);
            if (key.isEmpty() || !headerIndex.contains(key))
                continue;
            const int index = headerIndex.value(key);
            if (!usedCsvColumns.contains(index)) {
                csvIndex = index;
                break;
            }
        }
        if (csvIndex >= 0) {
            mapped << MappedColumn{ i, csvIndex };
            usedCsvColumns.insert(csvIndex);
        }
    }

    if (mapped.isEmpty()) {
        QMessageBox::warning(
            this, QStringLiteral("Импорт CSV"),
            QStringLiteral("В файле не найдено ни одной известной колонки.\n"
                           "Ожидаются заголовки вида: Наименование, Модель, Тип и т. п."));
        return;
    }

    auto hasMappedColumn = [&mapped, &spec](const QString &dbColumn) {
        for (const MappedColumn &item : mapped) {
            if (spec.columns.at(item.specIndex).dbColumn == dbColumn)
                return true;
        }
        return false;
    };

    if (!hasMappedColumn(QStringLiteral("name"))) {
        QMessageBox::warning(this, QStringLiteral("Импорт CSV"),
                             QStringLiteral("В файле отсутствует обязательная колонка "
                                            "<b>Наименование</b> (name)."));
        return;
    }
    if (m_kind == Kind::Container &&
        !hasMappedColumn(QStringLiteral("location_id"))) {
        QMessageBox::warning(this, QStringLiteral("Импорт CSV"),
                             QStringLiteral("В файле отсутствует обязательная колонка "
                                            "<b>Размещение</b> (location_id)."));
        return;
    }
    if (m_kind == Kind::Container && m_subtype.isEmpty() &&
        !hasMappedColumn(QStringLiteral("type"))) {
        QMessageBox::warning(this, QStringLiteral("Импорт CSV"),
                             QStringLiteral("Для импорта всех контейнеров нужна колонка "
                                            "<b>Тип</b> (type)."));
        return;
    }

    auto enumToCode = [](const ColumnSpec &column, const QString &raw) {
        if (raw.isEmpty())
            return QString();
        for (auto it = column.enumLabels.cbegin(); it != column.enumLabels.cend(); ++it) {
            if (it.value().compare(raw, Qt::CaseInsensitive) == 0)
                return it.key();
        }
        if (column.enumLabels.contains(raw))
            return raw;

        bool codeLike = true;
        for (const QChar ch : raw) {
            if (!(ch.isLetterOrNumber() || ch == QLatin1Char('_') || ch == QLatin1Char('-'))) {
                codeLike = false;
                break;
            }
        }
        return codeLike ? raw : QString();
    };

    auto resolveForeignKey = [](const ColumnSpec &column, const QString &raw,
                                QString *resolved) {
        DbQuery query = dbu::select(
            QStringLiteral("SELECT id FROM %1 WHERE %2 = ? COLLATE NOCASE LIMIT 1")
                .arg(column.fkTable, column.fkDisplay),
            { raw });
        if (query.next()) {
            *resolved = query.value(0).toString();
            return true;
        }
        query = dbu::select(
            QStringLiteral("SELECT id FROM %1 WHERE id = ? LIMIT 1").arg(column.fkTable),
            { raw });
        if (query.next()) {
            *resolved = query.value(0).toString();
            return true;
        }
        return false;
    };

    QSqlDatabase db = DatabaseManager::instance().database();
    const bool inTransaction = db.transaction();

    int inserted = 0;
    int updated = 0;
    int skipped = 0;
    QMap<QString, int> skipReasons;

    auto skipRow = [&skipped, &skipReasons](const QString &reason) {
        ++skipped;
        skipReasons[reason] = skipReasons.value(reason) + 1;
    };

    for (int rowIndex = 1; rowIndex < parsed.size(); ++rowIndex) {
        const QStringList &row = parsed.at(rowIndex);
        bool allEmpty = true;
        for (const QString &cell : row) {
            if (!cell.trimmed().isEmpty()) {
                allEmpty = false;
                break;
            }
        }
        if (allEmpty)
            continue;

        const QString idText = idIndex >= 0 ? row.value(idIndex).trimmed() : QString();
        QVariantMap values;
        bool bad = false;
        QString reason;

        for (const MappedColumn &item : mapped) {
            const ColumnSpec &column = spec.columns.at(item.specIndex);
            const QString raw = row.value(item.csvIndex).trimmed();

            if (m_kind == Kind::Container && !m_subtype.isEmpty() &&
                column.dbColumn == QLatin1String("type")) {
                continue; // тип группы имеет приоритет
            }

            switch (column.format) {
            case Format::Text:
                values.insert(column.dbColumn, raw);
                break;
            case Format::Integer: {
                if (raw.isEmpty()) {
                    values.insert(column.dbColumn, QVariant());
                } else {
                    bool ok = false;
                    const qlonglong number = raw.toLongLong(&ok);
                    if (!ok) {
                        bad = true;
                        reason = QStringLiteral("некорректное число: %1").arg(raw.left(32));
                    } else {
                        values.insert(column.dbColumn, number);
                    }
                }
                break;
            }
            case Format::Real: {
                if (raw.isEmpty()) {
                    values.insert(column.dbColumn, QVariant());
                } else {
                    bool ok = false;
                    const double number = raw.toDouble(&ok);
                    if (!ok) {
                        bad = true;
                        reason = QStringLiteral("некорректное число: %1").arg(raw.left(32));
                    } else {
                        values.insert(column.dbColumn, number);
                    }
                }
                break;
            }
            case Format::Boolean: {
                const QString lower = raw.toLower();
                bool booleanValue = false;
                if (raw.isEmpty() || lower == QStringLiteral("нет") ||
                    lower == QStringLiteral("0") || lower == QStringLiteral("false") ||
                    lower == QStringLiteral("no")) {
                    booleanValue = false;
                } else if (lower == QStringLiteral("да") ||
                           lower == QStringLiteral("1") ||
                           lower == QStringLiteral("true") ||
                           lower == QStringLiteral("yes")) {
                    booleanValue = true;
                } else {
                    bad = true;
                    reason = QStringLiteral("некорректное логическое значение: %1")
                                 .arg(raw.left(32));
                    break;
                }
                values.insert(column.dbColumn, booleanValue ? 1 : 0);
                break;
            }
            case Format::Enum: {
                const QString code = enumToCode(column, raw);
                if (!raw.isEmpty() && code.isEmpty()) {
                    bad = true;
                    reason = QStringLiteral("неизвестное значение <b>%1</b> в колонке <b>%2</b>")
                                 .arg(raw.left(32), column.header);
                    break;
                }
                values.insert(column.dbColumn, code);
                break;
            }
            case Format::ForeignKey: {
                if (raw.isEmpty()) {
                    values.insert(column.dbColumn, QVariant());
                    break;
                }
                QString resolved;
                if (!resolveForeignKey(column, raw, &resolved)) {
                    bad = true;
                    reason = QStringLiteral("не найдена связанная запись <b>%1</b> (%2)")
                                 .arg(raw.left(32), column.header);
                    break;
                }
                if (column.dbColumn == QLatin1String("parent_container_id") &&
                    !idText.isEmpty() && resolved == idText) {
                    bad = true;
                    reason = QStringLiteral("контейнер не может быть родителем сам себе");
                    break;
                }
                values.insert(column.dbColumn, resolved);
                break;
            }
            }
            if (bad)
                break;
        }

        if (bad) {
            skipRow(reason);
            continue;
        }

        if (m_kind == Kind::Dictionary)
            values.insert(QStringLiteral("dict_type"), m_subtype);
        if (m_kind == Kind::Container && !m_subtype.isEmpty())
            values.insert(QStringLiteral("type"), m_subtype);

        const QString name = values.value(QStringLiteral("name")).toString().trimmed();
        if (name.isEmpty()) {
            skipRow(QStringLiteral("не указано наименование"));
            continue;
        }
        if (m_kind == Kind::Container) {
            if (values.value(QStringLiteral("type")).toString().trimmed().isEmpty()) {
                skipRow(QStringLiteral("не указан тип контейнера"));
                continue;
            }
            if (values.value(QStringLiteral("location_id")).toString().trimmed().isEmpty()) {
                skipRow(QStringLiteral("не указано размещение контейнера"));
                continue;
            }
        }

        // Проверка уникальности для таблиц с UNIQUE(name).
        QString duplicateSql;
        QVariantList duplicateBindings;
        if (m_kind == Kind::Dictionary) {
            // Этап 16 (баг №1): дубль ищем и под legacy-кодами (tip_po/lic),
            // чтобы импорт не создавал по имени вторую запись группы.
            const QStringList dupCodes = dictionaryAliasCodes(m_subtype);
            QStringList dupPh;
            for (const QString &dc : dupCodes) {
                dupPh << QStringLiteral("?");
                duplicateBindings << dc;
            }
            duplicateSql = QStringLiteral(
                "SELECT COUNT(*) FROM dictionaries WHERE dict_type IN (%1) AND "
                "name = ? COLLATE NOCASE AND id <> ?")
                .arg(dupPh.join(QStringLiteral(", ")));
            duplicateBindings << name << idText;
        } else if (m_kind == Kind::Manufacturer) {
            duplicateSql = QStringLiteral(
                "SELECT COUNT(*) FROM manufacturers WHERE name = ? COLLATE NOCASE "
                "AND id <> ?");
            duplicateBindings = { name, idText };
        } else if (m_kind == Kind::EquipmentType) {
            duplicateSql = QStringLiteral(
                "SELECT COUNT(*) FROM equipment_types WHERE name = ? COLLATE NOCASE "
                "AND id <> ?");
            duplicateBindings = { name, idText };
        }
        if (!duplicateSql.isEmpty() &&
            dbu::scalar(duplicateSql, duplicateBindings).toInt() > 0) {
            skipRow(QStringLiteral("дубликат по наименованию: %1").arg(name.left(32)));
            continue;
        }

        QString actualId = idText;
        bool exists = false;
        if (!actualId.isEmpty()) {
            exists = dbu::scalar(
                         QStringLiteral("SELECT COUNT(*) FROM %1 WHERE id = ?")
                             .arg(spec.tableName),
                         { actualId }).toInt() > 0;
        }

        bool ok = false;
        if (exists) {
            QStringList assignments;
            QVariantList bindings;
            for (auto it = values.cbegin(); it != values.cend(); ++it) {
                assignments << QStringLiteral("%1 = ?").arg(it.key());
                bindings << it.value();
            }
            if (assignments.isEmpty()) {
                skipRow(QStringLiteral("нет данных для обновления"));
                continue;
            }
            if (m_kind == Kind::Container)
                assignments << QStringLiteral("updated_at = CURRENT_TIMESTAMP");
            bindings << actualId;
            ok = dbu::execute(
                QStringLiteral("UPDATE %1 SET %2 WHERE id = ?")
                    .arg(spec.tableName, assignments.join(QStringLiteral(", "))),
                bindings);
        } else {
            if (actualId.isEmpty())
                actualId = dbu::uuid();
            values.insert(QStringLiteral("id"), actualId);

            QStringList columns;
            QStringList placeholders;
            QVariantList bindings;
            for (auto it = values.cbegin(); it != values.cend(); ++it) {
                columns << it.key();
                placeholders << QStringLiteral("?");
                bindings << it.value();
            }
            ok = dbu::execute(
                QStringLiteral("INSERT INTO %1 (%2) VALUES (%3)")
                    .arg(spec.tableName, columns.join(QStringLiteral(", ")),
                         placeholders.join(QStringLiteral(", "))),
                bindings);
        }

        if (!ok) {
            skipRow(QStringLiteral("ошибка записи в базу данных"));
            continue;
        }

        if (exists)
            ++updated;
        else
            ++inserted;

        writeLog(exists ? QStringLiteral("update") : QStringLiteral("create"),
                 spec.entityType, actualId,
                 QStringLiteral("CSV импорт: %1").arg(name));
    }

    if (inTransaction && !db.commit()) {
        db.rollback();
        dbu::showError(this, QStringLiteral("Не удалось зафиксировать импорт:\n%1")
                                 .arg(db.lastError().text()));
        return;
    }

    refreshData();

    QString message = QStringLiteral("Файл: %1\n\nДобавлено: %2\nОбновлено: %3\n"
                                     "Пропущено: %4")
                          .arg(QFileInfo(path).fileName())
                          .arg(inserted)
                          .arg(updated)
                          .arg(skipped);
    if (!skipReasons.isEmpty()) {
        QStringList details;
        int shown = 0;
        for (auto it = skipReasons.cbegin(); it != skipReasons.cend() && shown < 6;
             ++it, ++shown) {
            details << QStringLiteral("• %1 - %2").arg(it.key()).arg(it.value());
        }
        message += QStringLiteral("\n\nПричины пропуска:\n") + details.join(QLatin1Char('\n'));
    }

    QMessageBox::information(this, QStringLiteral("Импорт CSV"), message);
}

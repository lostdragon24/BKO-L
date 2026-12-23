#include "reportsdialog.h"
#include "csv_exporter.h"
#include "report_format.h"

#include "database/db_utils.h"
#include "database/databasemanager.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDate>
#include <QDateEdit>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QMessageBox>
#include <QMetaType>
#include <QPushButton>
#include <QSqlError>
#include <QSqlQuery>
#include <QSqlQueryModel>
#include <QStyledItemDelegate>
#include <QTabWidget>
#include <QTableView>
#include <QVBoxLayout>
#include "database/dbquery.h"
#include "database/sqldialect.h"

namespace {

// Числовые ячейки отчётов: обычная запись с двумя знаками после запятой,
// без группировки разрядов и без экспоненты. Штатный делегат Qt рисует
// double через QLocale::toString() с 6 значащими цифрами, из-за чего
// сумма 7458199 выглядит как 7,4582e+06.
class ReportNumberDelegate : public QStyledItemDelegate
{
public:
    using QStyledItemDelegate::QStyledItemDelegate;

    QString displayText(const QVariant& value, const QLocale& locale) const override
    {
        const int type = value.userType();
        if (type == QMetaType::Double || type == QMetaType::Float)
            return formatReportNumber(value.toDouble(), locale);
        return QStyledItemDelegate::displayText(value, locale);
    }
};


// 1. Комплектующие по отделам.
// Для каждой единицы техники категории pc/server считаем компоненты по типам.
// Подразделение - полный путь места установки (здание / этаж / кабинет):
// одинаковые названия этажей и кабинетов в разных зданиях не путаются.
const char* kSqlComponentsByDepartment = R"SQL(
WITH RECURSIVE loc_path(loc_id, cur_id, path, depth) AS (
    SELECT
        id,
        parent_id,
        COALESCE(NULLIF(TRIM(name), ''), 'Не указано'),
        1
    FROM locations
    UNION ALL
    SELECT
        p.loc_id,
        l.parent_id,
        COALESCE(NULLIF(TRIM(l.name), ''), 'Не указано') || ' / ' || p.path,
        p.depth + 1
    FROM loc_path p
    JOIN locations l ON l.id = p.cur_id
    WHERE p.cur_id IS NOT NULL
      AND TRIM(p.cur_id) <> ''
      AND p.depth < 20
),
loc_full AS (
    SELECT p.loc_id, p.path
    FROM loc_path p
    JOIN (
        SELECT loc_id, MAX(depth) AS max_depth
        FROM loc_path
        GROUP BY loc_id
    ) m ON m.loc_id = p.loc_id AND m.max_depth = p.depth
)
SELECT
    COALESCE(lp.path, 'Не указано')     AS "Подразделение",
    COALESCE(et.name, e.category)       AS "Тип",
    COALESCE(NULLIF(TRIM(e.network_name), ''), NULLIF(TRIM(e.alias), ''),
             NULLIF(TRIM(e.model), ''), '') AS "Модель",
    COALESCE(e.inventory_number, '')    AS "Инв. номер",
    CASE e.status WHEN 'working' THEN 'работает'
                  WHEN 'repair'  THEN 'ремонт'
                  WHEN 'storage' THEN 'склад'
                  WHEN 'broken'  THEN 'неисправно'
                  ELSE COALESCE(e.status, '') END AS "Статус",
    SUM(CASE WHEN c.component_type = 'cpu' THEN 1 ELSE 0 END)                   AS "Процессоры",
    SUM(CASE WHEN c.component_type IN ('ram','memory') THEN 1 ELSE 0 END)       AS "Память",
    SUM(CASE WHEN c.component_type IN ('storage','hdd','ssd') THEN 1 ELSE 0 END) AS "Накопители",
    SUM(CASE WHEN c.component_type = 'gpu' THEN 1 ELSE 0 END)                   AS "Видео",
    SUM(CASE WHEN c.component_type IN ('network','nic') THEN 1 ELSE 0 END)      AS "Сеть",
    COUNT(c.id)                         AS "Компонентов"
FROM equipment e
LEFT JOIN equipment_types et ON et.id = e.type_id
LEFT JOIN loc_full lp ON lp.loc_id = e.location_id
LEFT JOIN equipment_components c ON c.equipment_id = e.id
WHERE e.category IN ('pc','server')
GROUP BY e.id
ORDER BY 1, 3
)SQL";

// 2. Ремонты: база SELECT; WHERE собирается по фильтрам (Rem_clk,
//    frmReports): мастер, уровень узла prefix, выполнение, период
//    (D_T BETWEEN), только незакрытые (chkNZ).
const char* kSqlRepairsBase = R"SQL(
SELECT
  COALESCE(r.number, '') AS "Номер",
  r.request_date AS "Дата",
  COALESCE(
    NULLIF(TRIM(e.network_name), ''),
    NULLIF(TRIM(e.alias), ''),
    NULLIF(TRIM(e.model), ''),
    ''
  ) AS "Оборудование",
  COALESCE(e.inventory_number, '') AS "Инв. номер",
  COALESCE(e.serial_number, '') AS "Серийный номер",
  COALESCE(r.prefix, '') AS "Уровень",
  CASE r.status
    WHEN 'open' THEN 'открыт'
    WHEN 'in_progress' THEN 'в работе'
    WHEN 'done' THEN 'выполнен'
    WHEN 'rejected' THEN 'отклонён'
    ELSE COALESCE(r.status, '')
  END AS "Статус",
  COALESCE(r.master, '') AS "Мастер",
  r.deadline AS "Срок",
  r.close_date AS "Закрыт",
  COALESCE(r.cost, 0) + COALESCE(p.parts_total, 0) AS "Стоимость"
FROM repairs r
LEFT JOIN equipment e
  ON e.id = r.equipment_id
LEFT JOIN (
  SELECT
    repair_id,
    SUM(COALESCE(quantity, 0) * COALESCE(price, 0)) AS parts_total
  FROM repair_parts
  GROUP BY repair_id
) p
  ON p.repair_id = r.id
)SQL";

// 3. Гарантия: срок действия и сколько дней осталось. Если гарантия
//    оформлена на комплектующее (component_id) - показываем
//    Сетевое имя\Модель компонента, иначе просто имя техники.
const char* kSqlGuarantees = R"SQL(
SELECT
    COALESCE(NULLIF(TRIM(e.network_name), ''), NULLIF(TRIM(e.alias), ''),
             NULLIF(TRIM(e.model), ''), '')
    || CASE WHEN c.id IS NOT NULL
            THEN CHAR(92) || COALESCE(NULLIF(TRIM(c.model), ''),
                                 'комплектующее')
            ELSE '' END AS "Оборудование",
    COALESCE(e.inventory_number, '') AS "Инв. номер",
    COALESCE(s.name, '')             AS "Поставщик",
    g.start_date                     AS "Начало",
    g.end_date                       AS "Окончание",
    CAST(julianday(g.end_date) - julianday(date('now')) AS INTEGER) AS "Осталось дней"
FROM guarantees g
LEFT JOIN equipment e ON e.id = g.equipment_id
LEFT JOIN equipment_components c ON c.id = g.component_id
LEFT JOIN suppliers s ON s.id = g.supplier_id
ORDER BY g.end_date
)SQL";

// 4. Ответственные: количество оборудования по материально ответственным лицам.
const char* kSqlResponsible = R"SQL(
SELECT
    rp.name                                                          AS "Ответственный",
    COALESCE(rp.department, '')                                      AS "Подразделение",
    COALESCE(rp.position, '')                                        AS "Должность",
    COALESCE(rp.phone, '')                                           AS "Телефон",
    COUNT(e.id)                                                      AS "Оборудования",
    COALESCE(SUM(CASE WHEN e.is_written_off = 1 THEN 1 ELSE 0 END), 0) AS "Списано",
    COALESCE(SUM(e.book_value), 0)                                   AS "Балансовая стоимость"
FROM responsible_persons rp
LEFT JOIN equipment e ON e.responsible_id = rp.id
GROUP BY rp.id
ORDER BY COUNT(e.id) DESC, rp.name
)SQL";

// 5. Затраты по подразделениям: стоимость оборудования и ремонтов.
const char* kSqlCosts = R"SQL(
WITH RECURSIVE loc_path(loc_id, cur_id, path, depth) AS (
    SELECT
        id,
        parent_id,
        COALESCE(NULLIF(TRIM(name), ''), 'Не указано'),
        1
    FROM locations
    UNION ALL
    SELECT
        p.loc_id,
        l.parent_id,
        COALESCE(NULLIF(TRIM(l.name), ''), 'Не указано') || ' / ' || p.path,
        p.depth + 1
    FROM loc_path p
    JOIN locations l ON l.id = p.cur_id
    WHERE p.cur_id IS NOT NULL
      AND TRIM(p.cur_id) <> ''
      AND p.depth < 20
),
loc_full AS (
    SELECT
        p.loc_id,
        p.path AS dept_name
    FROM loc_path p
    JOIN (
        SELECT loc_id, MAX(depth) AS max_depth
        FROM loc_path
        GROUP BY loc_id
    ) m ON m.loc_id = p.loc_id AND m.max_depth = p.depth
)
SELECT
    dept AS "Подразделение",
    SUM(cnt) AS "Оборудования",
    SUM(price) AS "Сумма цен",
    SUM(book) AS "Балансовая стоимость",
    SUM(repair_count) AS "Ремонтов",
    SUM(cost) AS "Стоимость ремонтов",
    SUM(book) + SUM(cost) AS "Итого затрат"
FROM (
    SELECT
        COALESCE(d.dept_name, 'Не указано') AS dept,
        COUNT(e.id) AS cnt,
        COALESCE(SUM(e.price), 0) AS price,
        COALESCE(SUM(e.book_value), 0) AS book,
        0 AS repair_count,
        0 AS cost
    FROM equipment e
    LEFT JOIN loc_full d ON d.loc_id = e.location_id
    GROUP BY COALESCE(d.dept_name, 'Не указано')

    UNION ALL

    SELECT
        COALESCE(d.dept_name, 'Не указано') AS dept,
        0 AS cnt,
        0 AS price,
        0 AS book,
        COUNT(r.id) AS repair_count,
        COALESCE(SUM(r.cost), 0) AS cost
    FROM repairs r
    JOIN equipment e ON e.id = r.equipment_id
    LEFT JOIN loc_full d ON d.loc_id = e.location_id
    GROUP BY COALESCE(d.dept_name, 'Не указано')
) sub
GROUP BY dept
ORDER BY dept
)SQL";

// 6. Планово-предупредительный ремонт: план и незавершённые работы.
const char* kSqlMaintenancePlan = R"SQL(
SELECT
    'План ППР'                      AS "Вид",
    COALESCE(NULLIF(TRIM(e.network_name), ''), NULLIF(TRIM(e.alias), ''),
             NULLIF(TRIM(e.model), ''), '') AS "Оборудование",
    COALESCE(mp.tip_to, '')         AS "Тип ТО",
    COALESCE(mp.kvartal, '')        AS "Квартал",
    COALESCE(mp.year, '')           AS "Год",
    NULL                            AS "Дата",
    'запланировано'                 AS "Статус",
    COALESCE(mp.notes, '')          AS "Примечание"
FROM maintenance_plan mp
LEFT JOIN equipment e ON e.id = mp.equipment_id

UNION ALL

SELECT
    'ТО (не завершено)'             AS "Вид",
    COALESCE(NULLIF(TRIM(e.network_name), ''), NULLIF(TRIM(e.alias), ''),
             NULLIF(TRIM(e.model), ''), '') AS "Оборудование",
    COALESCE(m.type, '')            AS "Тип ТО",
    ''                              AS "Квартал",
    ''                              AS "Год",
    m.date                          AS "Дата",
    'в работе'                      AS "Статус",
    COALESCE(m.work_description, '') AS "Примечание"
FROM maintenance m
LEFT JOIN equipment e ON e.id = m.equipment_id
WHERE COALESCE(m.is_completed, 0) = 0
ORDER BY 1, 5, 6
)SQL";

// 7. Инвентаризация: сводка по типам техники (аналог MOD_INVENT).
const char* kSqlInventory = R"SQL(
SELECT
    COALESCE(et.name, e.category, 'Без типа')                                      AS "Тип техники",
    COUNT(e.id)                                                                    AS "Всего",
    COALESCE(SUM(CASE WHEN COALESCE(e.is_written_off, 0) = 0 THEN 1 ELSE 0 END), 0) AS "В эксплуатации",
    COALESCE(SUM(CASE WHEN e.is_written_off = 1 THEN 1 ELSE 0 END), 0)              AS "Списано",
    COALESCE(SUM(e.price), 0)                                                      AS "Сумма цен",
    COALESCE(SUM(e.book_value), 0)                                                 AS "Балансовая стоимость"
FROM equipment e
LEFT JOIN equipment_types et ON et.id = e.type_id
GROUP BY et.id
ORDER BY COUNT(e.id) DESC, "Тип техники"
)SQL";

} // namespace

QString ReportsDialog::repairsSql(const RepairsFilters& filters, QVariantList* binds)
{
    if (binds)
        binds->clear();

    QStringList where;
    if (!filters.allMasters && !filters.master.trimmed().isEmpty()) {
        where << QStringLiteral("r.master = ?");
        if (binds)
            *binds << filters.master.trimmed();
    }
    if (!filters.allUroven && !filters.uroven.trimmed().isEmpty()) {
        where << QStringLiteral("r.prefix = ?");
        if (binds)
            *binds << filters.uroven.trimmed();
    }
    switch (filters.vipMode) {
    case 1: // выполнены: закрытые либо статус done
        where << QStringLiteral(
            "(COALESCE(r.is_closed,0) = 1 OR r.status = 'done')");
        break;
    case 2: // не выполнены: открытые/в работе
        where << QStringLiteral(
            "(COALESCE(r.is_closed,0) = 0 AND r.status IN ('open','in_progress'))");
        break;
    default:
        break;
    }
    if (filters.usePeriod && !filters.dateFrom.isEmpty() && !filters.dateTo.isEmpty()) {
        where << QStringLiteral("r.request_date BETWEEN ? AND ?");
        if (binds)
            *binds << filters.dateFrom << filters.dateTo;
    }
    if (filters.notClosedOnly)
        where << QStringLiteral("COALESCE(r.is_closed,0) = 0");

    QString sql = QString::fromUtf8(kSqlRepairsBase);
    if (!where.isEmpty())
        sql += QStringLiteral(" WHERE ") + where.join(QLatin1String(" AND "));
    // Порядок легаси: D_T DESC, id DESC, zakryt (0 = незакрытые первыми).
    sql += QStringLiteral(
        " ORDER BY r.request_date DESC, COALESCE(r.is_closed,0), r.number");
    return sql;
}

QString ReportsDialog::componentsByDepartmentSql()
{
    return QString::fromUtf8(kSqlComponentsByDepartment);
}

ReportsDialog::ReportsDialog(QWidget* parent)
    : QDialog(parent)
{
    setWindowTitle(QStringLiteral("Отчёты"));
    resize(1150, 720);

    setupUi();

    DatabaseManager::instance().logAction(
        QStringLiteral("open"),
        QStringLiteral("report"),
        QString(),
        QStringLiteral("Открыт модуль отчётов"));
}

void ReportsDialog::setupUi()
{
    auto* layout = new QVBoxLayout(this);

    auto* hint = new QLabel(
        QStringLiteral("Отчёты формируются по текущим данным базы. "
                       "Экспорт сохраняет выбранный отчёт в CSV (UTF-8)."),
        this);
    hint->setWordWrap(true);
    layout->addWidget(hint);

    m_tabs = new QTabWidget(this);
    layout->addWidget(m_tabs, 1);

    addReportTab(QStringLiteral("Комплектующие по отделам"),
                 componentsByDepartmentSql(),
                 QStringLiteral("komplektuyushie_po_otdelam"));
    addReportTab(QStringLiteral("Ремонты"),
                 QString::fromUtf8(kSqlRepairsBase),
                 QStringLiteral("remonty"),
                 1);
    addReportTab(QStringLiteral("Гарантия"),
                 QString::fromUtf8(kSqlGuarantees),
                 QStringLiteral("garantiya"));
    addReportTab(QStringLiteral("Ответственные"),
                 QString::fromUtf8(kSqlResponsible),
                 QStringLiteral("otvetstvennye"));
    addReportTab(QStringLiteral("Затраты"),
                 QString::fromUtf8(kSqlCosts),
                 QStringLiteral("zatraty"));
    addReportTab(QStringLiteral("Планово-предупредительный ремонт"),
                 QString::fromUtf8(kSqlMaintenancePlan),
                 QStringLiteral("ppr"));
    addReportTab(QStringLiteral("Инвентаризация"),
                 QString::fromUtf8(kSqlInventory),
                 QStringLiteral("inventarizaciya"));

    connect(m_tabs, &QTabWidget::currentChanged,
            this, &ReportsDialog::onCurrentTabChanged);

    if (!m_reports.isEmpty())
        refreshTab(0);
}

void ReportsDialog::addReportTab(const QString& title, const QString& sql, const QString& csvName,
                                 int sqlKey)
{
    auto* page = new QWidget(m_tabs);
    auto* layout = new QVBoxLayout(page);

    auto* toolbar = new QHBoxLayout();
    toolbar->addStretch();

    auto* exportButton = new QPushButton(QStringLiteral("Экспорт в CSV"), page);
    exportButton->setToolTip(QStringLiteral("Сохранить текущий отчёт в файл CSV"));
    toolbar->addWidget(exportButton);

    layout->addLayout(toolbar);

    // Вкладка Ремонты: фильтры в паритет frmReports.Rem_clk.
    if (sqlKey == 1)
        addRepairsFilterBar(page);

    auto* view = new QTableView(page);
    view->setEditTriggers(QAbstractItemView::NoEditTriggers);
    view->setSelectionBehavior(QAbstractItemView::SelectRows);
    view->setSelectionMode(QAbstractItemView::SingleSelection);
    view->setAlternatingRowColors(true);
    view->setSortingEnabled(false);
    view->setItemDelegate(new ReportNumberDelegate(view));
    view->horizontalHeader()->setStretchLastSection(true);
    view->horizontalHeader()->setDefaultAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    view->verticalHeader()->setVisible(false);

    auto* model = new QSqlQueryModel(view);
    view->setModel(model);

    layout->addWidget(view, 1);

    ReportTab tab;
    tab.model = model;
    tab.view = view;
    tab.sql = sql;
    tab.csvName = csvName;
    tab.sqlKey = sqlKey;
    m_reports.append(tab);

    m_tabs->addTab(page, title);

    connect(exportButton, &QPushButton::clicked,
            this, &ReportsDialog::onExportCurrentTab);
}

void ReportsDialog::addRepairsFilterBar(QWidget* page)
{
    auto* bar = new QHBoxLayout();
    bar->setContentsMargins(0, 0, 0, 0);

    m_repMasterCombo = new QComboBox(page);
    m_repMasterCombo->setToolTip(QStringLiteral("Мастер (легаси CmbRemont)"));
    m_repMasterCombo->clear();
    {
        // Мастера: словарь dict_type=master, при пустоте - ответственные
        // (та же логика, что в RepairEditDialog).
        DbQuery q = dbu::select(QStringLiteral(
            "SELECT name FROM dictionaries WHERE dict_type='master' "
            "AND COALESCE(is_archived,0)=0 ORDER BY name"));
        while (q.next())
            m_repMasterCombo->addItem(q.value(0).toString());
        if (m_repMasterCombo->count() == 0) {
            DbQuery q2 = dbu::select(QStringLiteral(
                "SELECT name FROM responsible_persons ORDER BY name"));
            while (q2.next())
                m_repMasterCombo->addItem(q2.value(0).toString());
        }
    }
    m_repMasterCombo->insertItem(0, QStringLiteral("Все"));
    m_repMasterCombo->setCurrentIndex(0);
    bar->addWidget(m_repMasterCombo, 1);

    m_repUrovenCombo = new QComboBox(page);
    m_repUrovenCombo->setToolTip(QStringLiteral(
        "Уровень узла заявки (легаси cmbUr / sPREF)"));
    m_repUrovenCombo->addItem(QStringLiteral("Все"), QString());
    m_repUrovenCombo->addItem(QStringLiteral("Техника (C)"), QStringLiteral("C"));
    m_repUrovenCombo->addItem(QStringLiteral("Филиал (G)"), QStringLiteral("G"));
    m_repUrovenCombo->addItem(QStringLiteral("Отдел (O)"), QStringLiteral("O"));
    m_repUrovenCombo->addItem(QStringLiteral("Кабинет (K)"), QStringLiteral("K"));
    m_repUrovenCombo->addItem(QStringLiteral("Склад (OT)"), QStringLiteral("OT"));
    m_repUrovenCombo->setCurrentIndex(0);
    bar->addWidget(m_repUrovenCombo, 1);

    m_repVipCombo = new QComboBox(page);
    m_repVipCombo->setToolTip(QStringLiteral("Выполнение (легаси cmbVip)"));
    m_repVipCombo->addItem(QStringLiteral("Все"));
    m_repVipCombo->addItem(QStringLiteral("Выполнены"));
    m_repVipCombo->addItem(QStringLiteral("Не выполнены"));
    m_repVipCombo->setCurrentIndex(0);
    bar->addWidget(m_repVipCombo, 1);

    m_repPeriodCheck = new QCheckBox(QStringLiteral("Период"), page);
    m_repPeriodCheck->setToolTip(QStringLiteral(
        "Фильтр по дате заявки (легаси chkFltr / DTP+DTPD)"));
    bar->addWidget(m_repPeriodCheck);
    m_repFromEdit = new QDateEdit(page);
    m_repFromEdit->setCalendarPopup(true);
    m_repToEdit = new QDateEdit(page);
    m_repToEdit->setCalendarPopup(true);
    const QDate today = QDate::currentDate();
    // Легаси: период по умолчанию - со вчера по завтра.
    m_repFromEdit->setDate(today.addDays(-1));
    m_repToEdit->setDate(today.addDays(1));
    m_repFromEdit->setEnabled(false);
    m_repToEdit->setEnabled(false);
    bar->addWidget(m_repFromEdit);
    bar->addWidget(m_repToEdit);

    m_repNzCheck = new QCheckBox(QStringLiteral("Только незакрытые"), page);
    m_repNzCheck->setToolTip(QStringLiteral(
        "Показывать только открытые/в работе заявки (легаси chkNZ)"));
    bar->addWidget(m_repNzCheck);

    m_repRefresh = new QPushButton(QStringLiteral("Обновить"), page);
    m_repRefresh->setToolTip(QStringLiteral(
        "Переформировать отчёт по выбранным фильтрам"));
    bar->addWidget(m_repRefresh);

    auto* pageLayout = qobject_cast<QVBoxLayout*>(page->layout());
    if (pageLayout)
        pageLayout->insertLayout(1, bar); // после строки кнопок, до таблицы

    // Автообновление по изменению любого фильтра + кнопка.
    connect(m_repMasterCombo, &QComboBox::currentIndexChanged,
            this, &ReportsDialog::onRepairsFilterChanged);
    connect(m_repUrovenCombo, &QComboBox::currentIndexChanged,
            this, &ReportsDialog::onRepairsFilterChanged);
    connect(m_repVipCombo, &QComboBox::currentIndexChanged,
            this, &ReportsDialog::onRepairsFilterChanged);
    connect(m_repPeriodCheck, &QCheckBox::toggled, this,
            [this](bool on) {
                m_repFromEdit->setEnabled(on);
                m_repToEdit->setEnabled(on);
                onRepairsFilterChanged();
            });
    connect(m_repFromEdit, &QDateEdit::dateChanged,
            this, &ReportsDialog::onRepairsFilterChanged);
    connect(m_repToEdit, &QDateEdit::dateChanged,
            this, &ReportsDialog::onRepairsFilterChanged);
    connect(m_repNzCheck, &QCheckBox::toggled,
            this, &ReportsDialog::onRepairsFilterChanged);
    connect(m_repRefresh, &QPushButton::clicked, this, [this]() {
        refreshTab(1);
    });
}

ReportsDialog::RepairsFilters ReportsDialog::repairsFiltersFromUi() const
{
    RepairsFilters f;
    if (m_repMasterCombo && m_repMasterCombo->currentIndex() > 0) {
        f.allMasters = false;
        f.master = m_repMasterCombo->currentText();
    }
    if (m_repUrovenCombo) {
        const QVariant data = m_repUrovenCombo->currentData();
        if (data.isValid() && !data.toString().isEmpty()) {
            f.allUroven = false;
            f.uroven = data.toString();
        }
    }
    if (m_repVipCombo)
        f.vipMode = m_repVipCombo->currentIndex();
    if (m_repPeriodCheck && m_repFromEdit && m_repToEdit) {
        f.usePeriod = m_repPeriodCheck->isChecked();
        f.dateFrom = m_repFromEdit->date().toString(Qt::ISODate);
        f.dateTo = m_repToEdit->date().toString(Qt::ISODate);
    }
    if (m_repNzCheck)
        f.notClosedOnly = m_repNzCheck->isChecked();
    return f;
}

void ReportsDialog::onRepairsFilterChanged()
{
    // Вкладка Ремонты - вторая (индекс 1).
    if (m_tabs && m_reports.size() > 1)
        refreshTab(1);
}

void ReportsDialog::refreshTab(int index)
{
    if (index < 0 || index >= m_reports.size())
        return;

    ReportTab& tab = m_reports[index];

    // Вкладка Ремонты (sqlKey 1) с фильтрами - SQL собирается динамически.
    if (tab.sqlKey == 1) {
        QVariantList binds;
        const QString sql = repairsSql(repairsFiltersFromUi(), &binds);
        DbQuery q(DatabaseManager::instance().database());
        q.prepare(sql);
        for (const QVariant& v : binds)
            q.addBindValue(v);
        q.exec();
        tab.model->setQuery(std::move(q));
    } else {
        tab.model->setQuery(SqlDialect::instance().translate(tab.sql),
                            DatabaseManager::instance().database());
    }

    if (tab.model->lastError().isValid()) {
        dbu::showError(this,
            QStringLiteral("Не удалось сформировать отчёт:\n%1")
                .arg(tab.model->lastError().text()));
        return;
    }

    tab.view->resizeColumnsToContents();

    // Ограничиваем слишком широкие столбцы, чтобы таблица оставалась читаемой.
    for (int column = 0; column < tab.model->columnCount(); ++column) {
        if (tab.view->columnWidth(column) > 320)
            tab.view->setColumnWidth(column, 320);
    }
}

void ReportsDialog::onCurrentTabChanged(int index)
{
    refreshTab(index);
}

void ReportsDialog::onExportCurrentTab()
{
    const int index = m_tabs->currentIndex();
    if (index < 0 || index >= m_reports.size())
        return;

    ReportTab& tab = m_reports[index];
    if (!tab.model)
        return;

    const QString path = askCsvPath(this, tab.csvName);
    if (path.isEmpty()) // пользователь отменил выбор
        return;

    if (!exportModelToCsv(tab.model, path)) {
        dbu::showError(this,
            QStringLiteral("Не удалось сохранить файл:\n%1").arg(path));
        return;
    }

    DatabaseManager::instance().logAction(
        QStringLiteral("export"),
        QStringLiteral("report"),
        tab.csvName,
        QStringLiteral("Экспорт отчёта %1 в файл %2")
            .arg(m_tabs->tabText(index), QFileInfo(path).fileName()));

    QMessageBox::information(
        this,
        QStringLiteral("Экспорт завершён"),
        QStringLiteral("Отчёт сохранён в файл:\n%1").arg(path));
}

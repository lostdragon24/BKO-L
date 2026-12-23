#include "repairs.h"
#include "repaireditdialog.h"
#include "repairpartsdialog.h"

#include "database/db_utils.h"
#include "database/databasemanager.h"
#include "modules/printing/printpreview.h"

#include <QApplication>
#include <QBrush>
#include <QCheckBox>
#include <QColor>
#include <QComboBox>
#include <QFont>
#include <QDate>
#include <QDateEdit>
#include <QDialogButtonBox>
#include <QFile>
#include <QFileDialog>
#include <QFormLayout>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSqlQuery>
#include <QStringConverter>
#include <QTableWidget>
#include <QTextStream>
#include <QVBoxLayout>
#include "database/dbquery.h"

// --- Вспомогательные цвета индикации ---------------------------------------
namespace {
const QColor kOverdueColor(0xC0, 0x39, 0x2B);   // просрочено - красный
const QColor kClosedColor(0x80, 0x80, 0x80);    // закрыто - серый
const QColor kOpenColor(0xB8, 0x86, 0x0B);      // открыто - тёмно-жёлтый
const QColor kProgressColor(0x00, 0x57, 0xB8);  // в работе - синий
const QColor kRejectedColor(0x8E, 0x44, 0xAD);  // отклонено - фиолетовый
}

RepairsDialog::RepairsDialog(QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(QStringLiteral("Учёт заявок и ремонтов"));
    resize(1180, 640);
    setupUi();
    loadRepairs();
}

RepairsDialog::~RepairsDialog() = default;

// ---------------------------------------------------------------------------
// Критичность (этап 9Б) и права
// ---------------------------------------------------------------------------
// Критичная заявка: крит_rem заполнена и не начинается с Обыч…. Как и в
// legacy, крит_rem - свободный текст (§17.2); порт пишет значения комбо.
bool RepairsDialog::critValueCritical(const QString &value)
{
    const QString v = value.trimmed();
    return !v.isEmpty() && !v.startsWith(QStringLiteral("Обыч"),
                                         Qt::CaseInsensitive);
}

// uLevelRepAdd (§28: addRem / RepAddBr / btnRemAdd).
bool RepairsDialog::canAddRepairs()
{
    DatabaseManager &db = DatabaseManager::instance();
    return db.hasPermission(QStringLiteral("repairs"))
        || db.hasPermission(QStringLiteral("repairs_add"));
}

// uLevelRepDel (§28: btnRemDel).
bool RepairsDialog::canDeleteRepairs()
{
    DatabaseManager &db = DatabaseManager::instance();
    return db.hasPermission(QStringLiteral("repairs"))
        || db.hasPermission(QStringLiteral("repairs_del"));
}

// ---------------------------------------------------------------------------
// Построение интерфейса
// ---------------------------------------------------------------------------
void RepairsDialog::setupUi()
{
    // --- Панель фильтров ---
    m_searchEdit = new QLineEdit(this);
    m_searchEdit->setPlaceholderText(QStringLiteral("Поиск по номеру, описанию, оборудованию, мастеру…"));
    m_searchEdit->setClearButtonEnabled(true);

    m_statusCombo = new QComboBox(this);
    m_statusCombo->addItem(QStringLiteral("Все статусы"), QString());
    m_statusCombo->addItem(statusText(QStringLiteral("open")), QStringLiteral("open"));
    m_statusCombo->addItem(statusText(QStringLiteral("in_progress")), QStringLiteral("in_progress"));
    m_statusCombo->addItem(statusText(QStringLiteral("done")), QStringLiteral("done"));
    m_statusCombo->addItem(statusText(QStringLiteral("rejected")), QStringLiteral("rejected"));

    // Уровень узла (PREF, спецификация §17.1): C - техника, G - филиал,
    // O - отдел, K - кабинет, OT - склад; значения дополняются из БД.
    m_prefixCombo = new QComboBox(this);
    m_prefixCombo->addItem(QStringLiteral("Все уровни"), QString());
    m_prefixCombo->addItem(QStringLiteral("Техника (C)"), QStringLiteral("C"));
    m_prefixCombo->addItem(QStringLiteral("Филиал (G)"), QStringLiteral("G"));
    m_prefixCombo->addItem(QStringLiteral("Отдел (O)"), QStringLiteral("O"));
    m_prefixCombo->addItem(QStringLiteral("Кабинет (K)"), QStringLiteral("K"));
    m_prefixCombo->addItem(QStringLiteral("Склад (OT)"), QStringLiteral("OT"));

    m_onlyOpenCheck = new QCheckBox(QStringLiteral("Только открытые"), this);
    m_onlyCriticalCheck = new QCheckBox(QStringLiteral("Только критические"), this);
    m_onlyCriticalCheck->setToolTip(
        QStringLiteral("Заявки с заполненной критичностью кроме <b>Обычной</b>"));

    // Заявки уровня места (prefix G/O/K/OT, §17.1) - заявка по объекту.
    m_onlyPlaceCheck = new QCheckBox(QStringLiteral("Только по объекту"), this);
    m_onlyPlaceCheck->setToolTip(
        QStringLiteral("Заявки по объекту (филиал/отдел/кабинет/склад), "
                       "без привязки к технике"));

    m_periodCheck = new QCheckBox(QStringLiteral("Период с"), this);
    m_dateFrom = new QDateEdit(QDate::currentDate().addMonths(-1), this);
    m_dateFrom->setCalendarPopup(true);
    m_dateFrom->setDisplayFormat(QStringLiteral("dd.MM.yyyy"));
    m_dateTo = new QDateEdit(QDate::currentDate(), this);
    m_dateTo->setCalendarPopup(true);
    m_dateTo->setDisplayFormat(QStringLiteral("dd.MM.yyyy"));

    QGridLayout *filterLayout = new QGridLayout;
    filterLayout->addWidget(new QLabel(QStringLiteral("Поиск:"), this), 0, 0);
    filterLayout->addWidget(m_searchEdit, 0, 1, 1, 3);
    filterLayout->addWidget(new QLabel(QStringLiteral("Статус:"), this), 0, 4);
    filterLayout->addWidget(m_statusCombo, 0, 5);
    filterLayout->addWidget(m_onlyOpenCheck, 0, 6);
    filterLayout->addWidget(m_onlyCriticalCheck, 0, 7);
    filterLayout->addWidget(new QLabel(QStringLiteral("Уровень узла:"), this), 1, 4);
    filterLayout->addWidget(m_prefixCombo, 1, 5);
    filterLayout->addWidget(m_onlyPlaceCheck, 1, 6, 1, 2);

    filterLayout->addWidget(m_periodCheck, 1, 0);
    filterLayout->addWidget(m_dateFrom, 1, 1);
    filterLayout->addWidget(new QLabel(QStringLiteral("по"), this), 1, 2);
    filterLayout->addWidget(m_dateTo, 1, 3);
    filterLayout->setColumnStretch(1, 1);
    filterLayout->setColumnStretch(3, 1);

    // --- Таблица заявок ---
    m_table = new QTableWidget(this);
    m_table->setColumnCount(ColCount);
    m_table->setHorizontalHeaderLabels(QStringList()
        << QStringLiteral("Номер")
        << QStringLiteral("Дата заявки")
        << QStringLiteral("Оборудование")
        << QStringLiteral("Описание")
        << QStringLiteral("Уровень")
        << QStringLiteral("Тип")
        << QStringLiteral("Критичность")
        << QStringLiteral("Мастер")
        << QStringLiteral("Статус")
        << QStringLiteral("Работ")
        << QStringLiteral("Ответственный")
        << QStringLiteral("Срок")
        << QStringLiteral("Дата закрытия")
        << QStringLiteral("Запчасти")
        << QStringLiteral("Стоимость (с запчастями)"));
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::SingleSelection);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->setContextMenuPolicy(Qt::CustomContextMenu);   // этап 10А: SRASP*
    m_table->setAlternatingRowColors(true);
    m_table->verticalHeader()->setVisible(false);
    m_table->horizontalHeader()->setStretchLastSection(false);
    m_table->horizontalHeader()->setSectionResizeMode(ColDescription, QHeaderView::Stretch);
    m_table->setColumnWidth(ColNumber, 90);
    m_table->setColumnWidth(ColEquipment, 200);
    m_table->setColumnWidth(ColLevel, 90);
    m_table->setColumnWidth(ColTip, 110);
    m_table->setColumnWidth(ColCritical, 110);
    m_table->setColumnWidth(ColMaster, 130);
    m_table->setColumnWidth(ColStatus, 110);
    m_table->setColumnWidth(ColWorks, 60);
    m_table->setColumnWidth(ColResponsible, 140);
    m_table->setColumnWidth(ColDate, 90);
    m_table->setColumnWidth(ColDeadline, 90);
    m_table->setColumnWidth(ColCloseDate, 90);
    m_table->setColumnWidth(ColParts, 90);
    m_table->setColumnWidth(ColCost, 90);

    // --- Кнопки управления ---
    QPushButton *addButton    = new QPushButton(QStringLiteral("Добавить"), this);
    m_editButton              = new QPushButton(QStringLiteral("Редактировать"), this);
    m_deleteButton            = new QPushButton(QStringLiteral("Удалить"), this);
    m_answerButton            = new QPushButton(QStringLiteral("Ответить/Закрыть"), this);
    m_partsButton             = new QPushButton(QStringLiteral("Запчасти"), this);
    QPushButton *refreshButton = new QPushButton(QStringLiteral("Обновить"), this);
    QPushButton *exportButton  = new QPushButton(QStringLiteral("Экспорт CSV"), this);
    QPushButton *closeButton   = new QPushButton(QStringLiteral("Закрыть"), this);

    QHBoxLayout *buttonLayout = new QHBoxLayout;
    buttonLayout->addWidget(addButton);
    buttonLayout->addWidget(m_editButton);
    buttonLayout->addWidget(m_deleteButton);
    buttonLayout->addWidget(m_answerButton);
    buttonLayout->addWidget(m_partsButton);
    buttonLayout->addStretch();
    buttonLayout->addWidget(refreshButton);
    buttonLayout->addWidget(exportButton);
    buttonLayout->addWidget(closeButton);

    m_statusLabel = new QLabel(this);

    QVBoxLayout *mainLayout = new QVBoxLayout(this);
    mainLayout->addLayout(filterLayout);
    mainLayout->addWidget(m_table, 1);
    mainLayout->addWidget(m_statusLabel);
    mainLayout->addLayout(buttonLayout);

    // --- Сигналы ---
    connect(addButton,    &QPushButton::clicked, this, &RepairsDialog::onAdd);
    connect(m_editButton, &QPushButton::clicked, this, &RepairsDialog::onEdit);
    connect(m_deleteButton, &QPushButton::clicked, this, &RepairsDialog::onDelete);
    connect(m_answerButton, &QPushButton::clicked, this, &RepairsDialog::onAnswer);
    connect(m_partsButton,  &QPushButton::clicked, this, &RepairsDialog::onParts);

    // Права (§28 uLevelRepAdd/uLevelRepDel): кнопки создания/удаления
    // заявок недоступны без право модуля либо фрагмента.
    addButton->setEnabled(canAddRepairs());
    m_deleteButton->setEnabled(false);   // становится активной при выборе
    connect(refreshButton, &QPushButton::clicked, this, &RepairsDialog::onRefresh);
    connect(exportButton,  &QPushButton::clicked, this, &RepairsDialog::onExportCsv);
    connect(closeButton,   &QPushButton::clicked, this, &QDialog::accept);

    connect(m_searchEdit, &QLineEdit::textChanged, this, &RepairsDialog::loadRepairs);
    connect(m_statusCombo, &QComboBox::currentIndexChanged, this, &RepairsDialog::loadRepairs);
    connect(m_prefixCombo, &QComboBox::currentIndexChanged, this, &RepairsDialog::loadRepairs);
    connect(m_onlyOpenCheck, &QCheckBox::toggled, this, &RepairsDialog::loadRepairs);
    connect(m_onlyCriticalCheck, &QCheckBox::toggled, this, &RepairsDialog::loadRepairs);
    connect(m_onlyPlaceCheck, &QCheckBox::toggled, this, &RepairsDialog::loadRepairs);
    connect(m_periodCheck, &QCheckBox::toggled, this, &RepairsDialog::loadRepairs);
    connect(m_dateFrom, &QDateEdit::dateChanged, this, &RepairsDialog::loadRepairs);
    connect(m_dateTo, &QDateEdit::dateChanged, this, &RepairsDialog::loadRepairs);
    connect(m_table, &QTableWidget::itemSelectionChanged, this, &RepairsDialog::onSelectionChanged);
    connect(m_table, &QTableWidget::doubleClicked, this, &RepairsDialog::onEdit);
    // Этап 10А: контекстное меню печати по заявке (аналог CMServices Печать, §8.4).
    connect(m_table, &QTableWidget::customContextMenuRequested,
            this, &RepairsDialog::onContextMenu);

    onSelectionChanged();
}

// ---------------------------------------------------------------------------
// Загрузка списка заявок
// ---------------------------------------------------------------------------
void RepairsDialog::loadRepairs()
{
    const QString search = m_searchEdit->text().trimmed();
    const QString status = m_statusCombo->currentData().toString();

    QStringList where;
    QVariantList bindings;

    if (!search.isEmpty()) {
        where << QStringLiteral(
            "(COALESCE(r.number,'') LIKE ? OR COALESCE(r.description,'') LIKE ? "
            "OR COALESCE(r.master,'') LIKE ? OR COALESCE(e.model,'') LIKE ? "
            "OR COALESCE(e.network_name,'') LIKE ? OR COALESCE(e.alias,'') LIKE ? "
            "OR COALESCE(e.inventory_number,'') LIKE ? OR COALESCE(rp.name,'') LIKE ?)");
        const QString pattern = QStringLiteral("%") + search + QStringLiteral("%");
        for (int i = 0; i < 8; ++i)
            bindings << pattern;
    }

    if (!status.isEmpty()) {
        where << QStringLiteral("r.status = ?");
        bindings << status;
    }
    if (m_onlyOpenCheck->isChecked()) {
        where << QStringLiteral("COALESCE(r.is_closed,0) = 0 AND r.status IN ('open','in_progress')");
    }

    // Уровень узла (PREF, §17.1).
    const QString prefix = m_prefixCombo->currentData().toString();
    if (!prefix.isEmpty()) {
        where << QStringLiteral("COALESCE(r.prefix,'') = ?");
        bindings << prefix;
    }

    // Только критические (этап 9Б): крит_rem заполнена и не Обычная….
    // LIKE для кириллицы в SQLite сравнивается по байтам, поэтому две
    // формы префикса покрывают комбо (Обычная) и строчный ввод.
    if (m_onlyCriticalCheck->isChecked()) {
        where << QStringLiteral(
            "COALESCE(TRIM(r.crit_rem),'') <> '' "
            "AND COALESCE(r.crit_rem,'') NOT LIKE 'Обыч%' "
            "AND COALESCE(r.crit_rem,'') NOT LIKE 'обыч%'");
    }

    // Только заявки по объекту (§17.1): PREFIX уровня места без техники.
    if (m_onlyPlaceCheck->isChecked()) {
        where << QStringLiteral(
            "COALESCE(r.prefix,'') IN ('G','O','K','OT')");
    }

    if (m_periodCheck->isChecked()) {
        where << QStringLiteral("DATE(r.request_date) >= DATE(?) AND DATE(r.request_date) <= DATE(?)");
        bindings << m_dateFrom->date().toString(Qt::ISODate);
        bindings << m_dateTo->date().toString(Qt::ISODate);
    }

    QString sql = QStringLiteral(
        "SELECT r.id, r.number, r.request_date, "
        // Этап 21 (доработка): в колонке Оборудование - сетевое имя /
        // псевдоним (обязательные поля), модель - последний фолбэк.
        "TRIM(COALESCE(e.inventory_number,'') || ' ' || "
        "     COALESCE(NULLIF(TRIM(e.network_name),''), "
        "              NULLIF(TRIM(e.alias),''), "
        "              NULLIF(TRIM(e.model),''), '')) AS equipment_name, "
        "r.description, r.level, COALESCE(r.tip,''), COALESCE(r.crit_rem,''), r.master, r.status, "
        "COALESCE(rp.name,'') AS responsible_name, "
        "r.deadline, r.close_date, "
        // Этап 21 п.3 + доработка: отдельно сумма запчастей и итог
        // (работы + запчасти) - как на вкладке Сервис карточки.
        "COALESCE(r.cost, 0) AS labor_cost, "
        "(SELECT COALESCE(SUM(parts.price * parts.quantity), 0) "
        " FROM repair_parts parts WHERE parts.repair_id = r.id) AS parts_cost, "
        "COALESCE(r.cost, 0) + (SELECT COALESCE(SUM(parts.price * parts.quantity), 0) "
        "                        FROM repair_parts parts "
        "                        WHERE parts.repair_id = r.id), "
        "COALESCE(r.is_closed,0), "
        "(SELECT COUNT(*) FROM repair_events re WHERE re.repair_id = r.id) AS work_count "
        "FROM repairs r "
        "LEFT JOIN equipment e ON e.id = r.equipment_id "
        "LEFT JOIN responsible_persons rp ON rp.id = r.responsible_id");
    if (!where.isEmpty())
        sql += QStringLiteral(" WHERE ") + where.join(QStringLiteral(" AND "));
    sql += QStringLiteral(" ORDER BY DATE(r.request_date) DESC, r.number DESC");

    m_table->setRowCount(0);
    DbQuery q = dbu::select(sql, bindings);

    int row = 0;
    while (q.next()) {
        const QString id          = q.value(0).toString();
        const QString number      = q.value(1).toString();
        const QString date        = q.value(2).toString();
        const QString equipment   = q.value(3).toString();
        const QString description = q.value(4).toString();
        const QString level       = q.value(5).toString();
        const QString tip         = q.value(6).toString();
        const QString critical    = q.value(7).toString();
        const QString master      = q.value(8).toString();
        const QString statusCode  = q.value(9).toString();
        const QString responsible = q.value(10).toString();
        const QString deadline    = q.value(11).toString();
        const QString closeDate   = q.value(12).toString();
        const QVariant cost       = q.value(15);
        const int workCount       = q.value(17).toInt();
        const double partsCost    = q.value(14).toDouble();
        const bool closed         = q.value(16).toInt() != 0
                                    || statusCode == QLatin1String("done")
                                    || statusCode == QLatin1String("rejected");

        m_table->insertRow(row);

        auto *workItem = new QTableWidgetItem(workCount > 0
            ? QString::number(workCount) : QString());
        workItem->setTextAlignment(Qt::AlignCenter);

        const QStringList cells = {
            number, date, equipment, description, level, tip, critical, master,
            statusGlyph(statusCode) + QLatin1Char(' ') + statusText(statusCode),
            QString(),                         // Работ заполняется ниже
            responsible, deadline, closeDate,
            partsCost > 0 ? QString::number(partsCost, 'f', 2) : QString(),
            cost.isNull() ? QString() : QString::number(cost.toDouble(), 'f', 2)
        };
        for (int col = 0; col < ColCount; ++col) {
            if (col == ColWorks) {
                m_table->setItem(row, col, workItem);
                continue;
            }
            QTableWidgetItem *item = new QTableWidgetItem(cells.value(col));
            if (col == ColStatus)
                item->setData(Qt::UserRole, statusCode);
            // Индикатор критичности (этап 9Б): 🔴 у важных заявок.
            if (col == ColCritical && critValueCritical(critical)) {
                item->setToolTip(item->text());
                item->setText(QStringLiteral("🔴 ") + item->text());
            }
            m_table->setItem(row, col, item);
        }
        // Id заявки храним в первом столбце
        m_table->item(row, ColNumber)->setData(Qt::UserRole, id);
        m_table->item(row, ColDescription)->setToolTip(description);

        applyRowStyle(row, statusCode, closed, deadline);
        ++row;
    }

    m_statusLabel->setText(QStringLiteral("Заявок: %1").arg(row));
    onSelectionChanged();
}

// ---------------------------------------------------------------------------
// Оформление строки
// ---------------------------------------------------------------------------
void RepairsDialog::applyRowStyle(int row, const QString &status, bool closed,
                                  const QString &deadline)
{
    QColor color;
    bool bold = false;

    const bool overdue = !closed
        && !deadline.isEmpty()
        && QDate::fromString(deadline.left(10), Qt::ISODate).isValid()
        && QDate::fromString(deadline.left(10), Qt::ISODate) < QDate::currentDate();

    if (closed) {
        color = kClosedColor;
    } else if (overdue) {
        color = kOverdueColor;
        bold = true;
    } else if (status == QLatin1String("done") || status == QLatin1String("rejected")) {
        color = kClosedColor;
    } else if (status == QLatin1String("in_progress")) {
        color = kProgressColor;
    } else if (status == QLatin1String("rejected")) {
        color = kRejectedColor;
    } else {
        color = kOpenColor;
    }

    for (int col = 0; col < ColCount; ++col) {
        QTableWidgetItem *item = m_table->item(row, col);
        if (!item)
            continue;
        item->setForeground(QBrush(color));
        if (bold) {
            QFont f = item->font();
            f.setBold(true);
            item->setFont(f);
        }
        if (closed)
            item->setBackground(QBrush(QColor(0xF0, 0xF0, 0xF0)));
    }
}

QString RepairsDialog::statusText(const QString &status)
{
    if (status == QLatin1String("open"))
        return QStringLiteral("Открыта");
    if (status == QLatin1String("in_progress"))
        return QStringLiteral("В работе");
    if (status == QLatin1String("done"))
        return QStringLiteral("Закрыта");
    if (status == QLatin1String("rejected"))
        return QStringLiteral("Отклонена");
    return status;
}

// Иконка статуса (§17.4): открытый/закрытый/в работе/отклонённый.
QString RepairsDialog::statusGlyph(const QString &status)
{
    if (status == QLatin1String("open"))
        return QStringLiteral("🔴");        // открытая
    if (status == QLatin1String("in_progress"))
        return QStringLiteral("🟡");        // в работе
    if (status == QLatin1String("done"))
        return QStringLiteral("🟢");        // закрытая
    if (status == QLatin1String("rejected"))
        return QStringLiteral("🟣");        // отклонённая
    return QStringLiteral("🔴");
}

QString RepairsDialog::selectedRepairId() const
{
    const QList<QTableWidgetItem *> selected = m_table->selectedItems();
    if (selected.isEmpty())
        return QString();
    const int row = selected.first()->row();
    QTableWidgetItem *item = m_table->item(row, ColNumber);
    return item ? item->data(Qt::UserRole).toString() : QString();
}

void RepairsDialog::onSelectionChanged()
{
    const bool hasSelection = m_table->currentRow() >= 0;
    m_editButton->setEnabled(hasSelection);
    m_deleteButton->setEnabled(hasSelection && canDeleteRepairs());
    m_answerButton->setEnabled(hasSelection);
    m_partsButton->setEnabled(hasSelection);
}

// ---------------------------------------------------------------------------
// Действия
// ---------------------------------------------------------------------------
void RepairsDialog::onAdd()
{
    // uLevelRepAdd (§28): право модуля либо фрагмент repairs_add.
    if (!canAddRepairs()) {
        DatabaseManager &db = DatabaseManager::instance();
        db.logAction(QStringLiteral("access_denied"), QStringLiteral("permission"),
                     QStringLiteral("repairs_add"),
                     QStringLiteral("Отказано в доступе: repairs_add"));
        QMessageBox::warning(this, QStringLiteral("Доступ запрещён"),
            QStringLiteral("Недостаточно прав для добавления заявок.\n\n"
                           "Обратитесь к администратору."));
        return;
    }

    RepairEditDialog dialog(this);
    dialog.setNew();
    if (dialog.exec() == QDialog::Accepted)
        loadRepairs();
}

void RepairsDialog::onEdit()
{
    const QString id = selectedRepairId();
    if (id.isEmpty()) {
        QMessageBox::warning(this, QStringLiteral("Редактирование"),
                             QStringLiteral("Выберите заявку для редактирования."));
        return;
    }

    RepairEditDialog dialog(this);
    dialog.load(id);
    if (dialog.exec() == QDialog::Accepted)
        loadRepairs();
}

void RepairsDialog::onDelete()
{
    // uLevelRepDel (§28): право модуля либо фрагмент repairs_del.
    if (!canDeleteRepairs()) {
        DatabaseManager &db = DatabaseManager::instance();
        db.logAction(QStringLiteral("access_denied"), QStringLiteral("permission"),
                     QStringLiteral("repairs_del"),
                     QStringLiteral("Отказано в доступе: repairs_del"));
        QMessageBox::warning(this, QStringLiteral("Доступ запрещён"),
            QStringLiteral("Недостаточно прав для удаления заявок.\n\n"
                           "Обратитесь к администратору."));
        return;
    }

    const QString id = selectedRepairId();
    if (id.isEmpty()) {
        QMessageBox::warning(this, QStringLiteral("Удаление"),
                             QStringLiteral("Выберите заявку для удаления."));
        return;
    }

    const int row = m_table->currentRow();
    const QString number = m_table->item(row, ColNumber)
                               ? m_table->item(row, ColNumber)->text() : id;

    if (QMessageBox::question(this, QStringLiteral("Удаление заявки"),
            QStringLiteral("Удалить заявку №%1 и связанные запчасти?").arg(number),
            QMessageBox::Yes | QMessageBox::No) != QMessageBox::Yes) {
        return;
    }

    dbu::execute(QStringLiteral("DELETE FROM repair_parts WHERE repair_id = ?"), {id});
    if (dbu::execute(QStringLiteral("DELETE FROM repairs WHERE id = ?"), {id})) {
        DatabaseManager::instance().logAction(QStringLiteral("delete"), QStringLiteral("repair"),
                                              id, QStringLiteral("Удалена заявка №%1").arg(number));
        loadRepairs();
    } else {
        dbu::showError(this, QStringLiteral("Не удалось удалить заявку."));
    }
}

void RepairsDialog::onAnswer()
{
    const QString id = selectedRepairId();
    if (id.isEmpty()) {
        QMessageBox::warning(this, QStringLiteral("Ответ по заявке"),
                             QStringLiteral("Выберите заявку."));
        return;
    }

    // Небольшой диалог ответа (аналог legacy frmservice_add_otvets)
    QDialog dialog(this);
    dialog.setWindowTitle(QStringLiteral("Ответ на заявку"));

    QComboBox *masterCombo = new QComboBox(&dialog);
    masterCombo->setEditable(true);
    {
        DbQuery q = dbu::select(QStringLiteral(
            "SELECT name FROM dictionaries WHERE dict_type='master' "
            "AND COALESCE(is_archived,0)=0 ORDER BY name"));
        while (q.next())
            masterCombo->addItem(q.value(0).toString());
        if (masterCombo->count() == 0) {
            DbQuery q2 = dbu::select(QStringLiteral(
                "SELECT name FROM responsible_persons ORDER BY name"));
            while (q2.next())
                masterCombo->addItem(q2.value(0).toString());
        }
    }

    QCheckBox *closeCheck = new QCheckBox(QStringLiteral("Закрыть заявку"), &dialog);
    closeCheck->setChecked(true);

    QPlainTextEdit *answerEdit = new QPlainTextEdit(&dialog);
    answerEdit->setPlaceholderText(QStringLiteral("Ответственное решение по заявке…"));

    QDialogButtonBox *box = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel, &dialog);
    box->button(QDialogButtonBox::Save)->setText(QStringLiteral("Сохранить"));
    box->button(QDialogButtonBox::Cancel)->setText(QStringLiteral("Отмена"));
    connect(box, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(box, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);

    QFormLayout *form = new QFormLayout;
    form->addRow(QStringLiteral("Мастер:"), masterCombo);
    form->addRow(QString(), closeCheck);
    form->addRow(QStringLiteral("Ответ:"), answerEdit);

    QVBoxLayout *layout = new QVBoxLayout(&dialog);
    layout->addLayout(form);
    layout->addWidget(box);
    dialog.resize(520, 360);

    if (dialog.exec() != QDialog::Accepted)
        return;

    const QString answer = answerEdit->toPlainText();
    const QString master = masterCombo->currentText();
    const bool close = closeCheck->isChecked();

    QString sql = QStringLiteral(
        "UPDATE repairs SET answer = ?, master = ?, updated_at = ?");
    QVariantList bindings;
    bindings << answer << master << dbu::nowIso();

    if (close) {
        sql += QStringLiteral(", status = 'done', is_closed = 1, close_date = ?");
        bindings << dbu::todayIso();
    }
    sql += QStringLiteral(" WHERE id = ?");
    bindings << id;

    if (dbu::execute(sql, bindings)) {
        DatabaseManager::instance().logAction(
            QStringLiteral("update"), QStringLiteral("repair"), id,
            close ? QStringLiteral("Заявка закрыта, добавлен ответ")
                  : QStringLiteral("Добавлен ответ по заявке"));
        loadRepairs();
    } else {
        dbu::showError(this, QStringLiteral("Не удалось сохранить ответ."));
    }
}

void RepairsDialog::onParts()
{
    const QString id = selectedRepairId();
    if (id.isEmpty()) {
        QMessageBox::warning(this, QStringLiteral("Запчасти"),
                             QStringLiteral("Выберите заявку."));
        return;
    }

    RepairPartsDialog dialog(id, this);
    dialog.exec();
    loadRepairs();
}

// Права печати документов (аналог uLevelRep в MOD_PRINT): право reports.
bool RepairsDialog::canPrintReports()
{
    return DatabaseManager::instance().hasPermission(QStringLiteral("reports"));
}

void RepairsDialog::warnNoReportsPermission()
{
    DatabaseManager &db = DatabaseManager::instance();
    db.logAction(QStringLiteral("access_denied"), QStringLiteral("permission"),
                 QStringLiteral("reports"),
                 QStringLiteral("Отказано в доступе: reports"));
    QMessageBox::warning(this, QStringLiteral("Доступ запрещён"),
        QStringLiteral("Недостаточно прав для печати документов.\n\n"
                       "Обратитесь к администратору."));
}

void RepairsDialog::openPrintPreview(const QString &title, const QString &html,
                                     const QString &generateError)
{
    if (html.isEmpty() || !generateError.isEmpty()) {
        QMessageBox::warning(this, QStringLiteral("Печать"),
            generateError.isEmpty()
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

void RepairsDialog::onContextMenu(const QPoint &pos)
{
    // Меню только по выбранной заявке (аналог CMServices, §8.4).
    const QString id = selectedRepairId();
    if (id.isEmpty())
        return;

    const bool canPrint = canPrintReports();   // право reports (этап 6)

    QMenu menu(this);
    QAction *receiptAction = menu.addAction(QStringLiteral("🖨 Расписка…"));
    QMenu *orderMenu = menu.addMenu(QStringLiteral("🖨 Наряд / Мат. пропуск…"));
    QAction *orderAction = orderMenu->addAction(QStringLiteral("Наряд-заказ"));
    QAction *passAction  = orderMenu->addAction(QStringLiteral("Материальный пропуск"));
    receiptAction->setEnabled(canPrint);
    orderAction->setEnabled(canPrint);
    passAction->setEnabled(canPrint);
    if (!canPrint)
        receiptAction->setStatusTip(
            tr("Недостаточно прав: требуется право <b>reports</b>"));

    QAction *selected = menu.exec(m_table->viewport()->mapToGlobal(pos));
    if (selected == receiptAction)
        onPrintReceipt();
    else if (selected == orderAction)
        onPrintOrder();
    else if (selected == passAction)
        onPrintPass();
}

void RepairsDialog::onPrintReceipt()
{
    if (!canPrintReports())
        return warnNoReportsPermission();
    const QString id = selectedRepairId();
    if (id.isEmpty()) {
        QMessageBox::warning(this, QStringLiteral("Расписка"),
                             QStringLiteral("Выберите заявку."));
        return;
    }
    QString err;
    const QString html = DocumentGenerator::repairReceipt(id, &err); // SRASP
    openPrintPreview(QStringLiteral("Расписка"), html, err);
}

void RepairsDialog::onPrintOrder()
{
    if (!canPrintReports())
        return warnNoReportsPermission();
    const QString id = selectedRepairId();
    if (id.isEmpty()) {
        QMessageBox::warning(this, QStringLiteral("Наряд-заказ"),
                             QStringLiteral("Выберите заявку."));
        return;
    }
    QString err;
    const QString html = DocumentGenerator::repairOrder(
        id, QStringLiteral("order"), &err);   // SRASP2 nariad.doc
    openPrintPreview(QStringLiteral("Наряд-заказ"), html, err);
}

void RepairsDialog::onPrintPass()
{
    if (!canPrintReports())
        return warnNoReportsPermission();
    const QString id = selectedRepairId();
    if (id.isEmpty()) {
        QMessageBox::warning(this, QStringLiteral("Материальный пропуск"),
                             QStringLiteral("Выберите заявку."));
        return;
    }
    QString err;
    const QString html = DocumentGenerator::repairOrder(
        id, QStringLiteral("pass"), &err);    // SRASP2 mp.doc
    openPrintPreview(QStringLiteral("Материальный пропуск"), html, err);
}

void RepairsDialog::onRefresh()
{
    loadRepairs();
}

void RepairsDialog::onExportCsv()
{
    if (m_table->rowCount() == 0) {
        QMessageBox::information(this, QStringLiteral("Экспорт"),
                                 QStringLiteral("Нет данных для экспорта."));
        return;
    }

    const QString fileName = QFileDialog::getSaveFileName(
        this, QStringLiteral("Экспорт заявок в CSV"),
        QStringLiteral("repairs.csv"),
        QStringLiteral("CSV-файлы (*.csv);;Все файлы (*)"));
    if (fileName.isEmpty())
        return;

    QFile file(fileName);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        dbu::showError(this, QStringLiteral("Не удалось открыть файл для записи."));
        return;
    }

    QTextStream out(&file);
    out.setEncoding(QStringConverter::Utf8);

    QStringList headers;
    for (int col = 0; col < ColCount; ++col)
        headers << m_table->horizontalHeaderItem(col)->text();
    out << headers.join(QStringLiteral(";")) << '\n';

    for (int row = 0; row < m_table->rowCount(); ++row) {
        QStringList cells;
        for (int col = 0; col < ColCount; ++col) {
            QTableWidgetItem *item = m_table->item(row, col);
            QString text = item ? item->text() : QString();
            text.replace(QLatin1Char('"'), QLatin1String("\"\""));
            if (text.contains(QLatin1Char(';')) || text.contains(QLatin1Char('"')))
                text = QLatin1Char('"') + text + QLatin1Char('"');
            cells << text;
        }
        out << cells.join(QStringLiteral(";")) << '\n';
    }
    file.close();

    QMessageBox::information(this, QStringLiteral("Экспорт"),
                             QStringLiteral("Список заявок сохранён в файл:\n%1").arg(fileName));
    DatabaseManager::instance().logAction(QStringLiteral("export"), QStringLiteral("repair"),
                                          QString(), fileName);
}

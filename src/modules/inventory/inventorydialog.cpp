#include "inventorydialog.h"

#include "database/db_utils.h"
#include "database/databasemanager.h"
#include "modules/printing/documenttemplates.h"
#include "modules/printing/printpreview.h"

#include <QBrush>
#include <QCheckBox>
#include <QColor>
#include <QComboBox>
#include <QDate>
#include <QDateEdit>
#include <QDateTime>
#include <QDialogButtonBox>
#include <QFile>
#include <QFileDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QSet>
#include <QStringConverter>
#include <QTableWidget>
#include <QTextStream>
#include <QVBoxLayout>

#include <algorithm>
#include "database/dbquery.h"

// --- Цвета индикации (как в repairs) ---------------------------------------
namespace {
const QColor kAbsentColor(0xF6, 0xD5, 0xD2);   // нет - розово-красный фон
const QColor kPresentColor(0xDC, 0xF2, 0xDE);  // есть - светло-зелёный фон
const QColor kMismatchColor(0xFF, 0xF0, 0xC2); // расхождение места - жёлтый
const QColor kExtraColor(0xFD, 0xE4, 0xC6);    // лишняя (вне scope) - оранжевый
const QColor kScanColor(0x8F, 0xD1, 0x9E);      // подсветка отсканированной
} // namespace

namespace {

/** Подпись типа локации (как в aidainiimportdialog). */
QString locationTypeLabel(const QString &type)
{
    if (type == QLatin1String("territory"))  return QStringLiteral("Территория");
    if (type == QLatin1String("building"))   return QStringLiteral("Здание");
    if (type == QLatin1String("floor"))      return QStringLiteral("Этаж");
    if (type == QLatin1String("room"))       return QStringLiteral("Кабинет");
    if (type == QLatin1String("department")) return QStringLiteral("Отдел");
    if (type == QLatin1String("warehouse"))  return QStringLiteral("Склад");
    return type;
}

/** Полный путь места Здание / Этаж / Кабинет (как placeinfowidget). */
QString placePath(const QString &locationId)
{
    if (locationId.trimmed().isEmpty())
        return QString();
    QStringList parts;
    QSet<QString> visited;
    QString id = locationId;
    while (!id.isEmpty() && !visited.contains(id)) {
        visited.insert(id);
        DbQuery q = dbu::select(
            "SELECT COALESCE(parent_id,''), name FROM locations WHERE id = ?",
            { id });
        if (!q.next())
            break;
        const QString name = q.value(1).toString();
        if (!name.isEmpty())
            parts.prepend(name);
        id = q.value(0).toString();
    }
    return parts.join(QStringLiteral(" / "));
}

/** Комбо scope-локаций Тип: Здание / … / Кабинет (паттерн этапа 12Б). */
void fillLocationCombo(QComboBox *combo)
{
    combo->clear();
    combo->addItem(QStringLiteral("- вся база -"), QString());

    struct Loc { QString name, type, parent; };
    QHash<QString, Loc> locs;
    DbQuery q = dbu::select(
        "SELECT id, name, type, COALESCE(parent_id,'') FROM locations "
        "ORDER BY name COLLATE NOCASE");
    while (q.next()) {
        Loc l;
        l.name = q.value(1).toString();
        l.type = q.value(2).toString();
        l.parent = q.value(3).toString();
        locs.insert(q.value(0).toString(), l);
    }

    struct Option { QString label, id; };
    QList<Option> options;
    for (auto it = locs.constBegin(); it != locs.constEnd(); ++it) {
        // Полный путь вверх по parent_id (защита от циклов).
        QStringList chain{ it.value().name };
        QString cur = it.value().parent;
        int guard = 0;
        while (!cur.isEmpty() && locs.contains(cur) && guard++ <= locs.size()) {
            chain.prepend(locs.value(cur).name);
            cur = locs.value(cur).parent;
        }
        Option o;
        o.label = QStringLiteral("%1: %2")
                      .arg(locationTypeLabel(it.value().type),
                           chain.join(QStringLiteral(" / ")));
        o.id = it.key();
        options.append(o);
    }
    std::sort(options.begin(), options.end(),
              [](const Option &a, const Option &b) { return a.label < b.label; });
    for (const Option &o : options)
        combo->addItem(o.label, o.id);
}

/** Экранирование поля для CSV (разделитель ;) - как в cartridges. */
QString csvField(const QString &value)
{
    QString text = value;
    text.replace(QLatin1Char('"'), QStringLiteral("\"\""));
    if (text.contains(QLatin1Char(';')) || text.contains(QLatin1Char('"'))
        || text.contains(QLatin1Char('\n')) || text.contains(QLatin1Char('\r'))) {
        return QLatin1Char('"') + text + QLatin1Char('"');
    }
    return text;
}

} // namespace

// ===========================================================================
// InventoryDialog - список сессий
// ===========================================================================

InventoryDialog::InventoryDialog(QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(QStringLiteral("Инвентаризация"));
    resize(1100, 540);
    setupUi();
    loadSessions();
}

InventoryDialog::~InventoryDialog() = default;

// Русская подпись статуса сессии.
QString InventoryDialog::statusText(const QString &status)
{
    if (status == QLatin1String("open"))     return QStringLiteral("Открыта");
    if (status == QLatin1String("closed"))   return QStringLiteral("Закрыта");
    if (status == QLatin1String("cancelled")) return QStringLiteral("Отменена");
    return status;
}

void InventoryDialog::setupUi()
{
    m_table = new QTableWidget(this);
    m_table->setColumnCount(ColCount);
    m_table->setHorizontalHeaderLabels(QStringList()
        << QStringLiteral("Название")
        << QStringLiteral("Статус")
        << QStringLiteral("Период")
        << QStringLiteral("Место")
        << QStringLiteral("Ответственный")
        << QStringLiteral("Прогресс"));
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::SingleSelection);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->setAlternatingRowColors(true);
    m_table->verticalHeader()->setVisible(false);
    m_table->horizontalHeader()->setStretchLastSection(true);
    m_table->setColumnWidth(ColName, 230);
    m_table->setColumnWidth(ColStatus, 90);
    m_table->setColumnWidth(ColPeriod, 180);
    m_table->setColumnWidth(ColLocation, 180);
    m_table->setColumnWidth(ColResponsible, 160);

    QPushButton *newButton     = new QPushButton(QStringLiteral("➕ Новая"), this);
    m_openButton               = new QPushButton(QStringLiteral("✏ Открыть"), this);
    m_closeButton              = new QPushButton(QStringLiteral("🏁 Закрыть"), this);
    m_deleteButton             = new QPushButton(QStringLiteral("🗑 Удалить"), this);
    m_sheetButton              = new QPushButton(QStringLiteral("🖨 Ведомость"), this);
    QPushButton *refreshButton = new QPushButton(QStringLiteral("🔄 Обновить"), this);
    QPushButton *closeButton   = new QPushButton(QStringLiteral("Закрыть"), this);

    QHBoxLayout *buttons = new QHBoxLayout;
    buttons->addWidget(newButton);
    buttons->addWidget(m_openButton);
    buttons->addWidget(m_closeButton);
    buttons->addWidget(m_deleteButton);
    buttons->addWidget(m_sheetButton);
    buttons->addStretch();
    buttons->addWidget(refreshButton);
    buttons->addWidget(closeButton);

    QVBoxLayout *mainLayout = new QVBoxLayout(this);
    mainLayout->addWidget(m_table, 1);
    mainLayout->addLayout(buttons);

    connect(newButton,     &QPushButton::clicked, this, &InventoryDialog::onNew);
    connect(m_openButton,  &QPushButton::clicked, this, &InventoryDialog::onOpen);
    connect(m_closeButton, &QPushButton::clicked, this, &InventoryDialog::onClose);
    connect(m_deleteButton, &QPushButton::clicked, this, &InventoryDialog::onDelete);
    connect(m_sheetButton, &QPushButton::clicked, this, &InventoryDialog::onSheet);
    connect(refreshButton, &QPushButton::clicked, this, &InventoryDialog::loadSessions);
    connect(closeButton,   &QPushButton::clicked, this, &QDialog::accept);

    // Кнопки активны только при выбранной сессии.
    connect(m_table, &QTableWidget::itemSelectionChanged, this, [this]() {
        const bool has = !selectedSessionId().isEmpty();
        m_openButton->setEnabled(has);
        m_closeButton->setEnabled(has);
        m_deleteButton->setEnabled(has);
        m_sheetButton->setEnabled(has);
    });
    connect(m_table, &QTableWidget::doubleClicked, this, &InventoryDialog::onOpen);

    m_openButton->setEnabled(false);
    m_closeButton->setEnabled(false);
    m_deleteButton->setEnabled(false);
    m_sheetButton->setEnabled(false);
}

QString InventoryDialog::selectedSessionId() const
{
    const QList<QTableWidgetItem *> sel = m_table->selectedItems();
    if (sel.isEmpty())
        return QString();
    return m_table->item(sel.first()->row(), 0)
        ? m_table->item(sel.first()->row(), 0)->data(Qt::UserRole).toString()
        : QString();
}

QString InventoryDialog::selectedStatus() const
{
    const QList<QTableWidgetItem *> sel = m_table->selectedItems();
    if (sel.isEmpty())
        return QString();
    return m_table->item(sel.first()->row(), 1)
        ? m_table->item(sel.first()->row(), 1)->data(Qt::UserRole).toString()
        : QString();
}

void InventoryDialog::loadSessions()
{
    m_table->setRowCount(0);
    DbQuery q = dbu::select(QStringLiteral(
        "SELECT s.id, s.name, COALESCE(s.status,''), s.start_date, s.end_date, "
        "       COALESCE(l.name,''), COALESCE(rp.name,''), "
        "       (SELECT COUNT(*) FROM inventory_lines il WHERE il.session_id = s.id), "
        "       (SELECT COUNT(*) FROM inventory_lines il WHERE il.session_id = s.id "
        "         AND il.presence <> 'unknown') "
        "FROM inventory_sessions s "
        "LEFT JOIN locations l ON l.id = s.location_id "
        "LEFT JOIN responsible_persons rp ON rp.id = s.responsible_id "
        "ORDER BY s.created_at DESC, s.name"));
    int row = 0;
    while (q.next()) {
        m_table->insertRow(row);
        auto *nameItem = new QTableWidgetItem(q.value(1).toString());
        nameItem->setData(Qt::UserRole, q.value(0).toString()); // id
        m_table->setItem(row, ColName, nameItem);

        auto *statusItem = new QTableWidgetItem(statusText(q.value(2).toString()));
        statusItem->setData(Qt::UserRole, q.value(2).toString()); // status
        m_table->setItem(row, ColStatus, statusItem);

        const QDate start = QDate::fromString(q.value(3).toString(), Qt::ISODate);
        const QDate end = QDate::fromString(q.value(4).toString(), Qt::ISODate);
        QString period;
        if (start.isValid()) {
            period = end.isValid()
                ? QStringLiteral("%1 - %2")
                      .arg(start.toString(QStringLiteral("dd.MM.yyyy")),
                           end.toString(QStringLiteral("dd.MM.yyyy")))
                : QStringLiteral("с %1")
                      .arg(start.toString(QStringLiteral("dd.MM.yyyy")));
        }
        m_table->setItem(row, ColPeriod, new QTableWidgetItem(period));
        m_table->setItem(row, ColLocation, new QTableWidgetItem(q.value(5).toString()));
        m_table->setItem(row, ColResponsible, new QTableWidgetItem(q.value(6).toString()));
        m_table->setItem(row, ColProgress, new QTableWidgetItem(
            QStringLiteral("проверено %1 из %2").arg(q.value(8).toInt()).arg(q.value(7).toInt())));
        ++row;
    }
    m_table->clearSelection();
}

void InventoryDialog::onNew()
{
    QDialog form(this);
    form.setWindowTitle(QStringLiteral("Новая сессия инвентаризации"));

    auto *nameEdit = new QLineEdit(
        QStringLiteral("Инвентаризация %1").arg(
            QDate::currentDate().toString(QStringLiteral("dd.MM.yyyy"))), &form);
    auto *dateEdit = new QDateEdit(QDate::currentDate(), &form);
    dateEdit->setCalendarPopup(true);
    dateEdit->setDisplayFormat(QStringLiteral("dd.MM.yyyy"));
    auto *locCombo = new QComboBox(&form);
    fillLocationCombo(locCombo);
    auto *respCombo = new QComboBox(&form);
    dbu::fillCombo(respCombo,
                   "SELECT id, name FROM responsible_persons ORDER BY name",
                   {}, QStringLiteral("Не назначен"));
    auto *notesEdit = new QLineEdit(&form);

    auto *formLayout = new QFormLayout;
    formLayout->addRow(QStringLiteral("Название:"), nameEdit);
    formLayout->addRow(QStringLiteral("Дата начала:"), dateEdit);
    formLayout->addRow(QStringLiteral("Место (scope):"), locCombo);
    formLayout->addRow(QStringLiteral("Ответственный:"), respCombo);
    formLayout->addRow(QStringLiteral("Примечание:"), notesEdit);

    auto *buttons = new QDialogButtonBox(
        QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &form);
    buttons->button(QDialogButtonBox::Ok)->setText(QStringLiteral("Создать"));
    connect(buttons, &QDialogButtonBox::accepted, &form, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &form, &QDialog::reject);

    auto *layout = new QVBoxLayout(&form);
    layout->addLayout(formLayout);
    layout->addWidget(buttons);

    const auto toVariant = [](const QString &v) {
        return v.isEmpty() ? QVariant() : QVariant(v);
    };

    if (form.exec() != QDialog::Accepted)
        return;
    const QString name = nameEdit->text().trimmed();
    if (name.isEmpty()) {
        dbu::showError(this, QStringLiteral("Укажите название сессии."));
        return;
    }
    const bool ok = dbu::execute(
        "INSERT INTO inventory_sessions(id, name, start_date, location_id, "
        "                             responsible_id, status, notes) "
        "VALUES (?, ?, ?, ?, ?, 'open', ?)",
        { dbu::uuid(), name,
          dateEdit->date().toString(Qt::ISODate),
          toVariant(locCombo->currentData().toString()),
          toVariant(respCombo->currentData().toString()),
          notesEdit->text().trimmed() });
    if (!ok) {
        dbu::showError(this, QStringLiteral("Не удалось создать сессию."));
        return;
    }
    DatabaseManager::instance().logAction(
        QStringLiteral("inventory"), QStringLiteral("inventory_session"), QString(),
        QStringLiteral("Создана сессия: %1").arg(name));
    loadSessions();
}

void InventoryDialog::onOpen()
{
    const QString id = selectedSessionId();
    if (id.isEmpty())
        return;
    EditSessionDialog dlg(id, this);
    dlg.exec();
    loadSessions();
}

void InventoryDialog::onClose()
{
    const QString id = selectedSessionId();
    const QString status = selectedStatus();
    if (id.isEmpty())
        return;
    if (status != QLatin1String("open")) {
        QMessageBox::information(this, QStringLiteral("Закрытие сессии"),
            QStringLiteral("Закрыть можно только открытую сессию."));
        return;
    }

    QMessageBox box(this);
    box.setIcon(QMessageBox::Question);
    box.setWindowTitle(QStringLiteral("Закрытие сессии"));
    box.setText(QStringLiteral(
        "Закрыть сессию? Дальнейшие отметки будут невозможны."));
    auto *updateDates = new QCheckBox(QStringLiteral(
        "Обновить даты последней инвентаризации у проверенной техники"));
    updateDates->setChecked(true);
    box.setCheckBox(updateDates);
    box.setStandardButtons(QMessageBox::Yes | QMessageBox::No);
    box.setDefaultButton(QMessageBox::Yes);
    if (box.exec() != QMessageBox::Yes)
        return;

    // Транзакция: last_inventory_date есть/у present-техники + закрытие.
    DatabaseManager &db = DatabaseManager::instance();
    const bool txStarted = db.database().transaction();
    bool ok = true;
    if (updateDates->isChecked()) {
        ok = dbu::execute(
            "UPDATE equipment SET last_inventory_date = ? "
            "WHERE id IN (SELECT equipment_id FROM inventory_lines "
            "             WHERE session_id = ? AND presence = 'present' "
            "               AND equipment_id IS NOT NULL)",
            { dbu::todayIso(), id });
    }
    if (ok) {
        ok = dbu::execute(
            "UPDATE inventory_sessions SET status = 'closed', end_date = ? "
            "WHERE id = ?",
            { dbu::todayIso(), id });
    }
    if (txStarted) {
        if (ok)
            db.database().commit();
        else
            db.database().rollback();
    }
    if (!ok) {
        dbu::showError(this, QStringLiteral("Не удалось закрыть сессию."));
        return;
    }
    db.logAction(QStringLiteral("inventory"), QStringLiteral("inventory_session"),
                 id, QStringLiteral("Сессия закрыта"));
    loadSessions();
}

void InventoryDialog::onDelete()
{
    const QString id = selectedSessionId();
    const QString status = selectedStatus();
    if (id.isEmpty())
        return;
    if (status == QLatin1String("closed")) {
        QMessageBox::information(this, QStringLiteral("Удаление сессии"),
            QStringLiteral("Закрытую сессию удалять нельзя."));
        return;
    }
    if (QMessageBox::question(this, QStringLiteral("Удаление сессии"),
            QStringLiteral("Удалить сессию вместе со всеми строками?"
                           "\nЭто действие нельзя отменить."))
        != QMessageBox::Yes)
        return;
    // FOREIGN KEY … ON DELETE CASCADE удалит строки сессии.
    if (!dbu::execute("DELETE FROM inventory_sessions WHERE id = ?", { id })) {
        dbu::showError(this, QStringLiteral("Не удалось удалить сессию."));
        return;
    }
    DatabaseManager::instance().logAction(
        QStringLiteral("inventory"), QStringLiteral("inventory_session"), id,
        QStringLiteral("Сессия удалена"));
    loadSessions();
}

void InventoryDialog::onSheet()
{
    const QString id = selectedSessionId();
    if (id.isEmpty())
        return;
    QString err;
    const QString html = DocumentGenerator::inventorySheet(id, &err);
    if (html.isEmpty() || !err.isEmpty()) {
        QMessageBox::warning(this, QStringLiteral("Печать"),
            err.isEmpty()
                ? QStringLiteral("Не удалось сформировать документ")
                : err);
        return;
    }
    DatabaseManager::instance().logAction(
        QStringLiteral("print"), QStringLiteral("print_preview"), QString(),
        QStringLiteral("Открыт документ печати: Ведомость инвентаризации"));
    PrintPreviewDialog dlg(QStringLiteral("Ведомость инвентаризации"), html, this);
    dlg.exec();
}

// ===========================================================================
// EditSessionDialog - строки сессии, скан, отметки
// ===========================================================================

EditSessionDialog::EditSessionDialog(const QString &sessionId, QWidget *parent)
    : QDialog(parent)
    , m_sessionId(sessionId)
{
    setWindowTitle(QStringLiteral("Инвентаризация"));
    resize(1150, 660);
    setupUi();
    if (!loadSession())
        return;
    ensureLines();
    loadLines();
    m_scanEdit->setFocus();
}

EditSessionDialog::~EditSessionDialog() = default;

void EditSessionDialog::setupUi()
{
    // --- Шапка сессии ---
    m_headerLabel = new QLabel(this);
    m_headerLabel->setTextFormat(Qt::RichText);
    m_headerLabel->setWordWrap(true);
    m_countersLabel = new QLabel(this);
    m_countersLabel->setTextFormat(Qt::RichText);

    // --- Скан-поле ---
    m_scanEdit = new QLineEdit(this);
    m_scanEdit->setPlaceholderText(QStringLiteral(
        "Штрихкод / инв.№ / серийник / сетевое имя"));
    m_scanEdit->setClearButtonEnabled(true);
    connect(m_scanEdit, &QLineEdit::returnPressed, this, &EditSessionDialog::onScan);

    // --- Таблица строк ---
    m_table = new QTableWidget(this);
    m_table->setColumnCount(ColCount);
    m_table->setHorizontalHeaderLabels(QStringList()
        << QStringLiteral("Техника")
        << QStringLiteral("Инв.№")
        << QStringLiteral("Серийный")
        << QStringLiteral("Ожидаемое место")
        << QStringLiteral("Статус")
        << QStringLiteral("Факт. место")
        << QStringLiteral("Примечание"));
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::SingleSelection);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->verticalHeader()->setVisible(false);
    m_table->horizontalHeader()->setStretchLastSection(false);
    m_table->horizontalHeader()->setSectionResizeMode(ColEquipment, QHeaderView::Stretch);
    m_table->setColumnWidth(ColInventory, 100);
    m_table->setColumnWidth(ColSerial, 130);
    m_table->setColumnWidth(ColExpected, 200);
    m_table->setColumnWidth(ColPresence, 60);
    m_table->setColumnWidth(ColActual, 200);
    m_table->setColumnWidth(ColNotes, 170);
    connect(m_table, &QTableWidget::cellChanged, this, &EditSessionDialog::onItemChanged);

    // --- Отметки для выбранной строки ---
    auto *presentButton = new QPushButton(QStringLiteral("✅ Отметить как есть"), this);
    auto *absentButton  = new QPushButton(QStringLiteral("❌ Отметить отсутствующей"), this);
    auto *clearButton   = new QPushButton(QStringLiteral("↩ Снять"), this);
    connect(presentButton, &QPushButton::clicked,
            this, &EditSessionDialog::onMarkPresent);
    connect(absentButton, &QPushButton::clicked,
            this, &EditSessionDialog::onMarkAbsent);
    connect(clearButton, &QPushButton::clicked,
            this, &EditSessionDialog::onClearMark);

    // --- Фильтры и экспорт ---
    m_onlyUnchecked = new QCheckBox(QStringLiteral("только непроверенные"), this);
    m_onlyMismatch  = new QCheckBox(QStringLiteral("только расхождения"), this);
    connect(m_onlyUnchecked, &QCheckBox::toggled, this, &EditSessionDialog::loadLines);
    connect(m_onlyMismatch, &QCheckBox::toggled, this, &EditSessionDialog::loadLines);

    auto *exportButton = new QPushButton(QStringLiteral("Экспорт CSV"), this);
    connect(exportButton, &QPushButton::clicked, this, &EditSessionDialog::onExportCsv);
    auto *closeButton = new QPushButton(QStringLiteral("Закрыть"), this);
    connect(closeButton, &QPushButton::clicked, this, &QDialog::accept);

    auto *buttons = new QHBoxLayout;
    buttons->addWidget(presentButton);
    buttons->addWidget(absentButton);
    buttons->addWidget(clearButton);
    buttons->addStretch();
    buttons->addWidget(m_onlyUnchecked);
    buttons->addWidget(m_onlyMismatch);
    buttons->addWidget(exportButton);
    buttons->addWidget(closeButton);

    m_messageLabel = new QLabel(this);
    m_messageLabel->setTextFormat(Qt::RichText);

    auto *layout = new QVBoxLayout(this);
    layout->addWidget(m_headerLabel);
    layout->addWidget(m_countersLabel);
    auto *scanLayout = new QHBoxLayout;
    scanLayout->addWidget(new QLabel(QStringLiteral("Скан:"), this));
    scanLayout->addWidget(m_scanEdit, 1);
    layout->addLayout(scanLayout);
    layout->addWidget(m_table, 1);
    layout->addWidget(m_messageLabel);
    layout->addLayout(buttons);
}

bool EditSessionDialog::loadSession()
{
    DbQuery q = dbu::select(
        "SELECT s.name, COALESCE(s.status,''), s.start_date, s.end_date, "
        "       s.location_id, COALESCE(rp.name,''), s.notes "
        "FROM inventory_sessions s "
        "LEFT JOIN responsible_persons rp ON rp.id = s.responsible_id "
        "WHERE s.id = ?", { m_sessionId });
    if (!q.next()) {
        dbu::showError(this, QStringLiteral("Сессия не найдена."));
        reject();
        return false;
    }
    m_scopeLocationId = q.value(4).toString();
    m_scopeLabel = m_scopeLocationId.isEmpty()
        ? QStringLiteral("вся база") : placePath(m_scopeLocationId);
    m_headerLabel->setText(QStringLiteral(
        "<b>%1</b> - %2<br>"
        "Место: %3&#160;&#160;Ответственный: %4&#160;&#160;Период: %5&#8230;%6")
        .arg(q.value(0).toString(), InventoryDialog::statusText(q.value(1).toString()),
             m_scopeLabel,
             q.value(5).toString().isEmpty()
                 ? QStringLiteral("-") : q.value(5).toString(),
             QDate::fromString(q.value(2).toString(), Qt::ISODate)
                 .toString(QStringLiteral("dd.MM.yyyy")),
             q.value(3).isNull()
                 ? QStringLiteral("-")
                 : QDate::fromString(q.value(3).toString(), Qt::ISODate)
                       .toString(QStringLiteral("dd.MM.yyyy"))));
    return true;
}

bool EditSessionDialog::ensureLines()
{
    // Scope: для локации - её поддерево (location + контейнеры), для
    // вся база - вся активная (несписанная) техника, как statsForLocation.
    const QString scope = m_scopeLocationId.isEmpty()
        ? QString()
        : QStringLiteral(
            "WITH RECURSIVE sub(id) AS ( "
            "  SELECT ? "
            "  UNION ALL "
            "  SELECT l.id FROM locations l JOIN sub s ON l.parent_id = s.id ) ");
    const QString inPlace =
        " (e.location_id IN (SELECT id FROM sub) "
        "  OR e.container_id IN "
        "     (SELECT id FROM containers WHERE location_id IN (SELECT id FROM sub))) ";

    QString sql = QStringLiteral(
        "SELECT e.id, e.location_id FROM equipment e "
        "WHERE COALESCE(e.is_written_off, 0) = 0");
    if (!scope.isEmpty())
        sql += QStringLiteral(" AND %1").arg(inPlace);

    // Строки создаются только там, где ещё нет (повторное открытие безопасно).
    sql += QStringLiteral(
        " AND NOT EXISTS (SELECT 1 FROM inventory_lines il "
        "                 WHERE il.session_id = ? AND il.equipment_id = e.id)");

    DbQuery q = dbu::select(sql.prepend(scope),
                              m_scopeLocationId.isEmpty()
                                  ? QVariantList{ m_sessionId }
                                  : QVariantList{ m_scopeLocationId, m_sessionId });

    DbQuery ins(DatabaseManager::instance().database());
    ins.prepare("INSERT INTO inventory_lines"
                "(id, session_id, equipment_id, expected_location_id, presence) "
                "VALUES (?, ?, ?, ?, 'unknown')");
    int created = 0;
    while (q.next()) {
        ins.addBindValue(dbu::uuid());
        ins.addBindValue(m_sessionId);
        ins.addBindValue(q.value(0)); // equipment_id
        ins.addBindValue(q.value(1)); // ожидаемое место = текущая локация
        if (!ins.exec())
            continue;
        ++created;
    }
    if (created) {
        DatabaseManager::instance().logAction(
            QStringLiteral("inventory"), QStringLiteral("inventory_session"),
            m_sessionId,
            QStringLiteral("Созданы строки ожидания: %1").arg(created));
    }
    return true;
}

void EditSessionDialog::loadLines()
{
    DbQuery q = dbu::select(QStringLiteral(
        "SELECT il.id, il.equipment_id, il.expected_location_id, "
        "       il.actual_location_id, il.presence, il.notes, il.checked_at, "
        "       COALESCE(NULLIF(e.network_name,''), NULLIF(e.alias,''), "
        "                NULLIF(e.model,''), il.equipment_id) AS eqname, "
        "       COALESCE(et.name, e.category,'') AS typename, "
        "       COALESCE(e.inventory_number,''), COALESCE(e.serial_number,''), "
        "       e.location_id "
        "FROM inventory_lines il "
        "LEFT JOIN equipment e ON e.id = il.equipment_id "
        "LEFT JOIN equipment_types et ON et.id = e.type_id "
        "WHERE il.session_id = ? "
        "ORDER BY CASE WHEN il.expected_location_id IS NULL THEN 1 ELSE 0 END, "
        "         COALESCE(et.name,''), COALESCE(e.inventory_number,'')")
        , { m_sessionId });

    m_table->blockSignals(true);
    m_table->setRowCount(0);
    m_lineIds.clear();
    m_eqIds.clear();
    m_expectedIds.clear();
    m_actualIds.clear();
    m_presenceList.clear();
    int row = 0;
    while (q.next()) {
        m_table->insertRow(row);

        const QString name = q.value(7).toString();
        const QString type = q.value(8).toString();
        m_table->setItem(row, ColEquipment, new QTableWidgetItem(
            type.isEmpty() ? name : QStringLiteral("%1 (%2)").arg(name, type)));
        m_table->setItem(row, ColInventory, new QTableWidgetItem(q.value(9).toString()));
        m_table->setItem(row, ColSerial, new QTableWidgetItem(q.value(10).toString()));
        m_table->setItem(row, ColExpected, new QTableWidgetItem(
            placePath(q.value(2).toString())));
        const QString presence = q.value(4).toString();
        m_table->setItem(row, ColPresence, new QTableWidgetItem(
            presence == QLatin1String("present") ? QStringLiteral("✅")
            : presence == QLatin1String("absent") ? QStringLiteral("❌")
            : QStringLiteral("-")));
        m_table->setItem(row, ColActual,
                         new QTableWidgetItem(placePath(q.value(3).toString())));

        auto *notes = new QTableWidgetItem(q.value(5).toString());
        notes->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsEditable);
        m_table->setItem(row, ColNotes, notes);

        // Индексация строки (для скана/отметок): line id, eq id,
        // expected/actual/presence.
        m_lineIds << q.value(0).toString();
        m_eqIds << q.value(1).toString();
        m_expectedIds << q.value(2).toString();
        m_actualIds << q.value(3).toString();
        m_presenceList << presence;

        applyRowStyle(row);

        // Фильтры: только непроверенные / только расхождения.
        bool hidden = false;
        if (m_onlyUnchecked->isChecked()
            && presence != QLatin1String("unknown"))
            hidden = true;
        if (m_onlyMismatch->isChecked() && !rowMismatch(row))
            hidden = true;
        m_table->setRowHidden(row, hidden);
        ++row;
    }
    m_table->blockSignals(false);
    updateCounters();
}

void EditSessionDialog::applyRowStyle(int row)
{
    const QString expected = m_expectedIds.value(row);
    const QString actual = m_actualIds.value(row);
    const QString presence = m_presenceList.value(row);
    const bool extra = expected.isEmpty();

    QColor bg;
    if (extra)
        bg = kExtraColor;                       // лишняя техника
    else if (presence == QLatin1String("absent"))
        bg = kAbsentColor;                      // отсутствует
    else if (presence == QLatin1String("present"))
        bg = kPresentColor;                     // отмечена как есть

    const bool placeMismatch = !extra
        && presence == QLatin1String("present")
        && actual != expected;                  // место не совпало

    for (int col = 0; col < ColCount; ++col) {
        if (QTableWidgetItem *it = m_table->item(row, col)) {
            it->setBackground(bg.isValid() ? QBrush(bg) : QBrush());
            // Расхождение места - подсветка факта жёлтым.
            if (col == ColActual && placeMismatch)
                it->setBackground(QBrush(kMismatchColor));
        }
    }
}

void EditSessionDialog::updateCounters()
{
    int total = m_presenceList.size();
    int checked = 0, present = 0, absent = 0, extra = 0;
    for (int i = 0; i < m_presenceList.size(); ++i) {
        const QString p = m_presenceList.at(i);
        if (p != QLatin1String("unknown"))
            ++checked;
        if (p == QLatin1String("present"))
            ++present;
        else if (p == QLatin1String("absent"))
            ++absent;
        if (m_expectedIds.value(i).isEmpty())
            ++extra;
    }
    m_countersLabel->setText(QStringLiteral(
        "<b>Всего: %1</b> / Проверено: %2 / Есть: %3 / Нет: %4 / Лишние: %5")
        .arg(total).arg(checked).arg(present).arg(absent).arg(extra));
}

bool EditSessionDialog::rowMismatch(int row) const
{
    const bool extra = m_expectedIds.value(row).isEmpty();
    return extra
        || m_presenceList.value(row) == QLatin1String("absent")
        || (m_presenceList.value(row) == QLatin1String("present")
            && m_actualIds.value(row) != m_expectedIds.value(row));
}

QString EditSessionDialog::findEquipment(const QString &code, QString *placeName) const
{
    // Exact-match OR: barcode / инв.№ / серийник / сетевое имя.
    DbQuery q = dbu::select(
        "SELECT id, location_id FROM equipment "
        "WHERE COALESCE(inventory_number,'') = ? "
        "   OR COALESCE(serial_number,'') = ? "
        "   OR COALESCE(network_name,'') = ? "
        "   OR COALESCE(barcode,'') = ? "
        "LIMIT 1",
        { code, code, code, code });
    if (!q.next())
        return QString();
    if (placeName)
        *placeName = q.value(1).isNull()
            ? QStringLiteral("-") : placePath(q.value(1).toString());
    return q.value(0).toString();
}

void EditSessionDialog::onScan()
{
    const QString code = m_scanEdit->text().trimmed();
    if (code.isEmpty()) {
        m_scanEdit->setFocus();
        return;
    }

    QString placeName;
    const QString eqId = findEquipment(code, &placeName);
    QString highlightLine; // id строки для подсветки/скролла

    if (eqId.isEmpty()) {
        // Не найдена вообще.
        m_messageLabel->setStyleSheet(
            QStringLiteral("color: #C0392B;"));
        m_messageLabel->setText(QStringLiteral("Не найдено: %1").arg(code));
    } else {
        // Есть ли уже строка у этой техники в сессии?
        bool lineFound = false;
        for (int row = 0; row < m_eqIds.size(); ++row) {
            if (m_eqIds.at(row) != eqId)
                continue;
            lineFound = true;
            highlightLine = m_lineIds.at(row);
            DbQuery upd(DatabaseManager::instance().database());
            upd.prepare("UPDATE inventory_lines SET presence = 'present', "
                        " actual_location_id = "
                        " (SELECT location_id FROM equipment WHERE id = ?), "
                        " checked_at = ? WHERE id = ?");
            upd.addBindValue(eqId);
            upd.addBindValue(dbu::nowIso());
            upd.addBindValue(highlightLine);
            if (upd.exec()) {
                m_messageLabel->setStyleSheet(QString());
                m_messageLabel->setText(QStringLiteral("✅ Отмечено (есть): %1")
                                            .arg(code));
            }
            DatabaseManager::instance().logAction(
                QStringLiteral("inventory"), QStringLiteral("inventory_session"),
                m_sessionId, QStringLiteral("Скан (есть): %1").arg(code));
            break;
        }

        if (!lineFound) {
            // Найдена в базе, но не в scope - лишняя
            // (строка с expected NULL; actual = текущее место).
            const QString lineId = dbu::uuid();
            DbQuery ins(DatabaseManager::instance().database());
            ins.prepare(
                "INSERT INTO inventory_lines"
                "(id, session_id, equipment_id, actual_location_id, "
                " presence, checked_at) "
                "SELECT ?, ?, ?, location_id, 'present', ? "
                "FROM equipment WHERE id = ?");
            ins.addBindValue(lineId);
            ins.addBindValue(m_sessionId);
            ins.addBindValue(eqId);
            ins.addBindValue(dbu::nowIso());
            ins.addBindValue(eqId);
            ins.exec();
            highlightLine = lineId;
            m_messageLabel->setStyleSheet(QStringLiteral("color: #B8600B;"));
            m_messageLabel->setText(QStringLiteral(
                "Лишняя техника: %1 (текущее место: %2)").arg(code, placeName));
            DatabaseManager::instance().logAction(
                QStringLiteral("inventory"), QStringLiteral("inventory_session"),
                m_sessionId, QStringLiteral("Скан (лишняя): %1").arg(code));
        }
    }

    loadLines();

    // Подсветка строки зелёным + автоскролл.
    if (!highlightLine.isEmpty()) {
        for (int row = 0; row < m_lineIds.size(); ++row) {
            if (m_lineIds.at(row) != highlightLine)
                continue;
            for (int col = 0; col < ColCount; ++col) {
                if (QTableWidgetItem *it = m_table->item(row, col))
                    it->setBackground(QBrush(kScanColor));
            }
            m_table->scrollToItem(m_table->item(row, ColEquipment),
                                  QAbstractItemView::PositionAtCenter);
            break;
        }
    }

    m_scanEdit->clear();
    m_scanEdit->setFocus();
    m_scanEdit->selectAll();
}

void EditSessionDialog::onMarkPresent()
{
    markSelectedRow(QStringLiteral("present"));
}

void EditSessionDialog::onMarkAbsent()
{
    markSelectedRow(QStringLiteral("absent"));
}

void EditSessionDialog::onClearMark()
{
    markSelectedRow(QStringLiteral("unknown"));
}

void EditSessionDialog::markSelectedRow(const QString &presence)
{
    const QList<QTableWidgetItem *> sel = m_table->selectedItems();
    if (sel.isEmpty())
        return;
    const int row = sel.first()->row();
    const QString lineId = m_lineIds.value(row);
    if (lineId.isEmpty())
        return;

    if (presence == QLatin1String("present")) {
        // Как есть: fact = текущая локация техники.
        DbQuery upd(DatabaseManager::instance().database());
        upd.prepare("UPDATE inventory_lines SET presence = 'present', "
                    " actual_location_id = "
                    " (SELECT location_id FROM equipment WHERE id = ?), "
                    " checked_at = ? WHERE id = ?");
        upd.addBindValue(m_eqIds.value(row));
        upd.addBindValue(dbu::nowIso());
        upd.addBindValue(lineId);
        upd.exec();
    } else if (presence == QLatin1String("absent")) {
        DbQuery upd(DatabaseManager::instance().database());
        upd.prepare("UPDATE inventory_lines SET presence = 'absent', "
                    " actual_location_id = NULL, checked_at = ? WHERE id = ?");
        upd.addBindValue(dbu::nowIso());
        upd.addBindValue(lineId);
        upd.exec();
    } else {
        // Снять отметку: unknown + actual NULL + checked_at NULL.
        DbQuery upd(DatabaseManager::instance().database());
        upd.prepare("UPDATE inventory_lines SET presence = 'unknown', "
                    " actual_location_id = NULL, checked_at = NULL WHERE id = ?");
        upd.addBindValue(lineId);
        upd.exec();
    }

    loadLines();
}

void EditSessionDialog::onItemChanged(int row, int column)
{
    if (column != ColNotes)
        return;
    const QString lineId = m_lineIds.value(row);
    if (lineId.isEmpty())
        return;
    dbu::execute("UPDATE inventory_lines SET notes = ? WHERE id = ?",
                 { m_table->item(row, column)->text().trimmed(), lineId });
}

void EditSessionDialog::onExportCsv()
{
    // Экспорт видимых строк: UTF-8 с BOM, разделитель ; (как в cartridges).
    int visible = 0;
    for (int row = 0; row < m_table->rowCount(); ++row)
        if (!m_table->isRowHidden(row))
            ++visible;
    if (visible == 0) {
        QMessageBox::information(this, QStringLiteral("Экспорт CSV"),
                                 QStringLiteral("Таблица пуста - нечего экспортировать."));
        return;
    }

    QString fileName = QFileDialog::getSaveFileName(
        this, QStringLiteral("Экспорт в CSV"),
        QStringLiteral("Ведомость_инвентаризации.csv"),
        QStringLiteral("CSV (*.csv)"));
    if (fileName.isEmpty())
        return;
    if (!fileName.endsWith(QLatin1String(".csv"), Qt::CaseInsensitive))
        fileName += QLatin1String(".csv");

    QFile file(fileName);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        dbu::showError(this,
            QStringLiteral("Не удалось открыть файл для записи:\n") + fileName);
        return;
    }
    QTextStream out(&file);
    out.setEncoding(QStringConverter::Utf8);
    out << QChar(0xFEFF); // BOM для Excel

    out << csvField(QStringLiteral("Техника")) << ';'
        << csvField(QStringLiteral("Тип")) << ';'
        << csvField(QStringLiteral("Инв.№")) << ';'
        << csvField(QStringLiteral("Серийный")) << ';'
        << csvField(QStringLiteral("Ожидаемое место")) << ';'
        << csvField(QStringLiteral("Статус")) << ';'
        << csvField(QStringLiteral("Факт. место")) << ';'
        << csvField(QStringLiteral("Примечание")) << '\n';

    for (int row = 0; row < m_table->rowCount(); ++row) {
        if (m_table->isRowHidden(row))
            continue;
        const QString presence = m_presenceList.value(row);
        const QString presenceText =
            presence == QLatin1String("present") ? QStringLiteral("Есть")
            : presence == QLatin1String("absent") ? QStringLiteral("Нет")
            : QStringLiteral("Не проверено");
        out << csvField(m_table->item(row, ColEquipment)->text()) << ';'
            << csvField(m_table->item(row, ColInventory)->text()) << ';'
            << csvField(m_table->item(row, ColSerial)->text()) << ';'
            << csvField(m_table->item(row, ColExpected)->text()) << ';'
            << csvField(presenceText) << ';'
            << csvField(m_table->item(row, ColActual)->text()) << ';'
            << csvField(m_table->item(row, ColNotes)->text()) << '\n';
    }
    file.close();
    QMessageBox::information(this, QStringLiteral("Экспорт CSV"),
                             QStringLiteral("Данные экспортированы в файл:\n") + fileName);
}

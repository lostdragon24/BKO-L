#include "cartridgesdialog.h"

#include "cartridgeeditdialog.h"
#include "cartridgemovementdialog.h"
#include "cartridgerefilldialog.h"

#include "database/db_utils.h"
#include "database/databasemanager.h"
#include "modules/network/EquipmentSelectDialog.h"

#include <QDate>
#include <QDateEdit>
#include <QDialogButtonBox>
#include <QFile>
#include <QFileDialog>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QMessageBox>
#include <QPageSize>
#include <QPrinter>
#include <QPrintPreviewDialog>
#include <QPushButton>
#include <QSqlRecord>
#include <QStringConverter>
#include <QTime>
#include <QStringList>
#include <QTabWidget>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QTextDocument>
#include <QTextStream>
#include <QVBoxLayout>
#include "database/dbquery.h"

namespace {

// Человекочитаемое название статуса картриджа.
QString statusLabel(const QString &status)
{
    if (status == QLatin1String("in_use"))
        return QStringLiteral("В работе");
    if (status == QLatin1String("stock"))
        return QStringLiteral("На складе");
    if (status == QLatin1String("refilled"))
        return QStringLiteral("Заправлен");
    if (status == QLatin1String("written_off"))
        return QStringLiteral("Списан");
    return status;
}

// Экранирование поля для CSV (разделитель ';').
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

QString formatMoney(double value)
{
    return QString::number(value, 'f', 2);
}

} // namespace

CartridgesDialog::CartridgesDialog(QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(QStringLiteral("Учёт картриджей"));
    resize(1000, 640);

    buildUi();
    reloadAll();
}

void CartridgesDialog::buildUi()
{
    auto *layout = new QVBoxLayout(this);

    m_tabs = new QTabWidget(this);
    m_tabs->addTab(buildCartridgesTab(), QStringLiteral("Картриджи"));
    m_tabs->addTab(buildRefillsTab(), QStringLiteral("Заправки"));
    m_tabs->addTab(buildMovementsTab(), QStringLiteral("Перемещения"));
    m_tabs->addTab(buildReportsTab(), QStringLiteral("Отчёты"));
    layout->addWidget(m_tabs);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
    buttons->button(QDialogButtonBox::Close)->setText(QStringLiteral("Закрыть"));
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    layout->addWidget(buttons);
}

QWidget *CartridgesDialog::buildCartridgesTab()
{
    auto *page = new QWidget(this);
    auto *layout = new QVBoxLayout(page);

    auto *buttons = new QHBoxLayout();
    auto *btnAdd = new QPushButton(QStringLiteral("Добавить"), page);
    auto *btnEdit = new QPushButton(QStringLiteral("Редактировать"), page);
    auto *btnDelete = new QPushButton(QStringLiteral("Удалить"), page);
    auto *btnAssign = new QPushButton(QStringLiteral("Назначить..."), page);
    auto *btnDetach = new QPushButton(QStringLiteral("Снять"), page);
    auto *btnRefresh = new QPushButton(QStringLiteral("Обновить"), page);
    auto *btnExport = new QPushButton(QStringLiteral("Экспорт CSV"), page);
    buttons->addWidget(btnAdd);
    buttons->addWidget(btnEdit);
    buttons->addWidget(btnDelete);
    buttons->addWidget(btnAssign);
    buttons->addWidget(btnDetach);
    buttons->addWidget(btnRefresh);
    buttons->addStretch();
    buttons->addWidget(btnExport);
    layout->addLayout(buttons);

    m_cartTable = new QTableWidget(page);
    m_cartTable->setColumnCount(10);
    m_cartTable->setHorizontalHeaderLabels({
        QStringLiteral("Модель"), QStringLiteral("Тип"), QStringLiteral("Цвет"),
        QStringLiteral("Серийный номер"), QStringLiteral("Ресурс"),
        QStringLiteral("Цена"), QStringLiteral("Статус"),
        QStringLiteral("Оборудование"), QStringLiteral("Локация"),
        QStringLiteral("Заметки")
    });
    m_cartTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_cartTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_cartTable->setSelectionMode(QAbstractItemView::SingleSelection);
    m_cartTable->setAlternatingRowColors(true);
    m_cartTable->verticalHeader()->setVisible(false);
    m_cartTable->horizontalHeader()->setStretchLastSection(true);
    m_cartTable->setSortingEnabled(false);
    layout->addWidget(m_cartTable);

    connect(btnAdd, &QPushButton::clicked, this, &CartridgesDialog::addCartridge);
    connect(btnEdit, &QPushButton::clicked, this, &CartridgesDialog::editCartridge);
    connect(btnDelete, &QPushButton::clicked, this, &CartridgesDialog::deleteCartridge);
    connect(btnAssign, &QPushButton::clicked, this, &CartridgesDialog::assignCartridge);
    connect(btnDetach, &QPushButton::clicked, this, &CartridgesDialog::detachCartridge);
    connect(btnRefresh, &QPushButton::clicked, this, &CartridgesDialog::loadCartridges);
    connect(btnExport, &QPushButton::clicked, this, &CartridgesDialog::exportActiveTab);
    connect(m_cartTable, &QTableWidget::doubleClicked, this, &CartridgesDialog::editCartridge);

    return page;
}

QWidget *CartridgesDialog::buildRefillsTab()
{
    auto *page = new QWidget(this);
    auto *layout = new QVBoxLayout(page);

    auto *buttons = new QHBoxLayout();
    auto *btnAdd = new QPushButton(QStringLiteral("Добавить"), page);
    auto *btnEdit = new QPushButton(QStringLiteral("Редактировать"), page);
    auto *btnDelete = new QPushButton(QStringLiteral("Удалить"), page);
    auto *btnPrint = new QPushButton(QStringLiteral("Акт заправки"), page);
    auto *btnRefresh = new QPushButton(QStringLiteral("Обновить"), page);
    auto *btnExport = new QPushButton(QStringLiteral("Экспорт CSV"), page);
    buttons->addWidget(btnAdd);
    buttons->addWidget(btnEdit);
    buttons->addWidget(btnDelete);
    buttons->addWidget(btnPrint);
    buttons->addWidget(btnRefresh);
    buttons->addStretch();
    buttons->addWidget(btnExport);
    layout->addLayout(buttons);

    m_refillTable = new QTableWidget(page);
    m_refillTable->setColumnCount(9);
    m_refillTable->setHorizontalHeaderLabels({
        QStringLiteral("Дата"), QStringLiteral("Картридж"), QStringLiteral("Номер"),
        QStringLiteral("Сумма"), QStringLiteral("Акт"), QStringLiteral("Стоимость"),
        QStringLiteral("Бумага"), QStringLiteral("Восстановлен"), QStringLiteral("Заметки")
    });
    m_refillTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_refillTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_refillTable->setSelectionMode(QAbstractItemView::SingleSelection);
    m_refillTable->setAlternatingRowColors(true);
    m_refillTable->verticalHeader()->setVisible(false);
    m_refillTable->horizontalHeader()->setStretchLastSection(true);
    layout->addWidget(m_refillTable);

    connect(btnAdd, &QPushButton::clicked, this, &CartridgesDialog::addRefill);
    connect(btnEdit, &QPushButton::clicked, this, &CartridgesDialog::editRefill);
    connect(btnDelete, &QPushButton::clicked, this, &CartridgesDialog::deleteRefill);
    connect(btnPrint, &QPushButton::clicked, this, &CartridgesDialog::printRefillAct);
    connect(btnRefresh, &QPushButton::clicked, this, &CartridgesDialog::loadRefills);
    connect(btnExport, &QPushButton::clicked, this, &CartridgesDialog::exportActiveTab);
    connect(m_refillTable, &QTableWidget::doubleClicked, this, &CartridgesDialog::editRefill);

    return page;
}

QWidget *CartridgesDialog::buildMovementsTab()
{
    auto *page = new QWidget(this);
    auto *layout = new QVBoxLayout(page);

    auto *buttons = new QHBoxLayout();
    auto *btnAdd = new QPushButton(QStringLiteral("Добавить"), page);
    auto *btnEdit = new QPushButton(QStringLiteral("Редактировать"), page);
    auto *btnDelete = new QPushButton(QStringLiteral("Удалить"), page);
    auto *btnRefresh = new QPushButton(QStringLiteral("Обновить"), page);
    auto *btnExport = new QPushButton(QStringLiteral("Экспорт CSV"), page);
    buttons->addWidget(btnAdd);
    buttons->addWidget(btnEdit);
    buttons->addWidget(btnDelete);
    buttons->addWidget(btnRefresh);
    buttons->addStretch();
    buttons->addWidget(btnExport);
    layout->addLayout(buttons);

    m_moveTable = new QTableWidget(page);
    m_moveTable->setColumnCount(6);
    m_moveTable->setHorizontalHeaderLabels({
        QStringLiteral("Картридж"), QStringLiteral("Откуда"), QStringLiteral("Куда"),
        QStringLiteral("Причина"), QStringLiteral("Дата"), QStringLiteral("Время")
    });
    m_moveTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_moveTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_moveTable->setSelectionMode(QAbstractItemView::SingleSelection);
    m_moveTable->setAlternatingRowColors(true);
    m_moveTable->verticalHeader()->setVisible(false);
    m_moveTable->horizontalHeader()->setStretchLastSection(true);
    layout->addWidget(m_moveTable);

    connect(btnAdd, &QPushButton::clicked, this, &CartridgesDialog::addMovement);
    connect(btnEdit, &QPushButton::clicked, this, &CartridgesDialog::editMovement);
    connect(btnDelete, &QPushButton::clicked, this, &CartridgesDialog::deleteMovement);
    connect(btnRefresh, &QPushButton::clicked, this, &CartridgesDialog::loadMovements);
    connect(btnExport, &QPushButton::clicked, this, &CartridgesDialog::exportActiveTab);
    connect(m_moveTable, &QTableWidget::doubleClicked, this, &CartridgesDialog::editMovement);

    return page;
}

QWidget *CartridgesDialog::buildReportsTab()
{
    auto *page = new QWidget(this);
    auto *layout = new QVBoxLayout(page);

    auto *period = new QHBoxLayout();
    period->addWidget(new QLabel(QStringLiteral("Период:"), page));

    m_reportFrom = new QDateEdit(page);
    m_reportFrom->setCalendarPopup(true);
    m_reportFrom->setDisplayFormat(QStringLiteral("dd.MM.yyyy"));
    m_reportFrom->setDate(QDate(QDate::currentDate().year(), 1, 1));
    period->addWidget(m_reportFrom);

    period->addWidget(new QLabel(QStringLiteral("-"), page));

    m_reportTo = new QDateEdit(page);
    m_reportTo->setCalendarPopup(true);
    m_reportTo->setDisplayFormat(QStringLiteral("dd.MM.yyyy"));
    m_reportTo->setDate(QDate::currentDate());
    period->addWidget(m_reportTo);

    period->addStretch();
    layout->addLayout(period);

    auto *buttons = new QHBoxLayout();
    auto *btnCosts = new QPushButton(QStringLiteral("Затраты на заправки"), page);
    auto *btnStock = new QPushButton(QStringLiteral("Остатки на складе"), page);
    auto *btnDue = new QPushButton(QStringLiteral("Требуют заправки"), page);
    auto *btnNonRefill = new QPushButton(QStringLiteral("Не заправляемые"), page);
    auto *btnPrint = new QPushButton(QStringLiteral("Печать"), page);
    auto *btnExport = new QPushButton(QStringLiteral("Экспорт CSV"), page);
    buttons->addWidget(btnCosts);
    buttons->addWidget(btnStock);
    buttons->addWidget(btnDue);
    buttons->addWidget(btnNonRefill);
    buttons->addStretch();
    buttons->addWidget(btnPrint);
    buttons->addWidget(btnExport);
    layout->addLayout(buttons);

    m_reportTitle = new QLabel(QStringLiteral("Выберите отчёт"), page);
    QFont titleFont = m_reportTitle->font();
    titleFont.setBold(true);
    m_reportTitle->setFont(titleFont);
    layout->addWidget(m_reportTitle);

    m_reportTable = new QTableWidget(page);
    m_reportTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_reportTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_reportTable->setAlternatingRowColors(true);
    m_reportTable->verticalHeader()->setVisible(false);
    m_reportTable->horizontalHeader()->setStretchLastSection(true);
    layout->addWidget(m_reportTable);

    connect(btnCosts, &QPushButton::clicked, this, &CartridgesDialog::runReportCosts);
    connect(btnStock, &QPushButton::clicked, this, &CartridgesDialog::runReportStock);
    connect(btnDue, &QPushButton::clicked, this, &CartridgesDialog::runReportDue);
    connect(btnNonRefill, &QPushButton::clicked, this, &CartridgesDialog::runReportNonRefillable);
    connect(btnPrint, &QPushButton::clicked, this, [this]() {
        if (!m_reportTable || m_reportTable->rowCount() == 0) {
            QMessageBox::information(this, QStringLiteral("Печать"),
                                     QStringLiteral("Сначала постройте отчёт."));
            return;
        }
        QString html = QStringLiteral("<h3>%1</h3><table border='1' cellspacing='0' "
                                     "cellpadding='4' width='100%'><tr>")
                           .arg(m_lastReportTitle.toHtmlEscaped());
        for (int col = 0; col < m_reportTable->columnCount(); ++col) {
            QTableWidgetItem *item = m_reportTable->horizontalHeaderItem(col);
            html += QStringLiteral("<th>%1</th>")
                        .arg(item ? item->text().toHtmlEscaped() : QString());
        }
        html += QStringLiteral("</tr>");
        for (int row = 0; row < m_reportTable->rowCount(); ++row) {
            html += QStringLiteral("<tr>");
            for (int col = 0; col < m_reportTable->columnCount(); ++col) {
                QTableWidgetItem *item = m_reportTable->item(row, col);
                html += QStringLiteral("<td>%1</td>")
                            .arg(item ? item->text().toHtmlEscaped() : QString());
            }
            html += QStringLiteral("</tr>");
        }
        html += QStringLiteral("</table>");
        printHtml(html, m_lastReportTitle);
    });
    connect(btnExport, &QPushButton::clicked, this, &CartridgesDialog::exportReport);

    return page;
}

QString CartridgesDialog::selectedId(QTableWidget *table) const
{
    const int row = table->currentRow();
    if (row < 0)
        return QString();
    QTableWidgetItem *item = table->item(row, 0);
    return item ? item->data(Qt::UserRole).toString() : QString();
}

void CartridgesDialog::reloadAll()
{
    loadCartridges();
    loadRefills();
    loadMovements();
}

void CartridgesDialog::loadCartridges()
{
    DbQuery q = dbu::select(
        QStringLiteral("SELECT c.id, c.model, c.cartridge_type, c.color, c.serial_number, "
                       "c.yield_pages, c.price, c.status, "
                       "TRIM(COALESCE(e.inventory_number,'') || ' ' || COALESCE(e.model,'')) AS eq, "
                       "l.name, c.notes "
                       "FROM cartridges c "
                       "LEFT JOIN equipment e ON e.id = c.equipment_id "
                       "LEFT JOIN locations l ON l.id = c.location_id "
                       "ORDER BY c.model, c.serial_number"));

    m_cartTable->setRowCount(0);
    int row = 0;
    while (q.next()) {
        m_cartTable->insertRow(row);

        auto *idItem = new QTableWidgetItem(q.value(1).toString());
        idItem->setData(Qt::UserRole, q.value(0).toString());
        m_cartTable->setItem(row, 0, idItem);

        m_cartTable->setItem(row, 1, new QTableWidgetItem(q.value(2).toString()));
        m_cartTable->setItem(row, 2, new QTableWidgetItem(q.value(3).toString()));
        m_cartTable->setItem(row, 3, new QTableWidgetItem(q.value(4).toString()));
        m_cartTable->setItem(row, 4, new QTableWidgetItem(q.value(5).toString()));
        m_cartTable->setItem(row, 5, new QTableWidgetItem(formatMoney(q.value(6).toDouble())));
        m_cartTable->setItem(row, 6, new QTableWidgetItem(statusLabel(q.value(7).toString())));
        m_cartTable->setItem(row, 7, new QTableWidgetItem(q.value(8).toString()));
        m_cartTable->setItem(row, 8, new QTableWidgetItem(q.value(9).toString()));
        m_cartTable->setItem(row, 9, new QTableWidgetItem(q.value(10).toString()));
        ++row;
    }
}

void CartridgesDialog::loadRefills()
{
    DbQuery q = dbu::select(
        QStringLiteral("SELECT r.id, r.date, COALESCE(NULLIF(c.model,''),'(без модели)') AS cm, "
                       "r.number, r.amount, r.act_number, r.cost, r.paper, r.restored, "
                       "r.cartridge_id, r.notes "
                       "FROM cartridge_refills r "
                       "LEFT JOIN cartridges c ON c.id = r.cartridge_id "
                       "ORDER BY r.date DESC, r.number"));

    m_refillTable->setRowCount(0);
    int row = 0;
    while (q.next()) {
        m_refillTable->insertRow(row);

        auto *dateItem = new QTableWidgetItem(q.value(1).toString());
        dateItem->setData(Qt::UserRole, q.value(0).toString());
        dateItem->setData(Qt::UserRole + 1, q.value(9).toString());
        m_refillTable->setItem(row, 0, dateItem);

        m_refillTable->setItem(row, 1, new QTableWidgetItem(q.value(2).toString()));
        m_refillTable->setItem(row, 2, new QTableWidgetItem(q.value(3).toString()));
        m_refillTable->setItem(row, 3, new QTableWidgetItem(formatMoney(q.value(4).toDouble())));
        m_refillTable->setItem(row, 4, new QTableWidgetItem(q.value(5).toString()));
        m_refillTable->setItem(row, 5, new QTableWidgetItem(formatMoney(q.value(6).toDouble())));
        m_refillTable->setItem(row, 6, new QTableWidgetItem(q.value(7).toString()));
        m_refillTable->setItem(row, 7, new QTableWidgetItem(
            q.value(8).toBool() ? QStringLiteral("Да") : QStringLiteral("Нет")));
        m_refillTable->setItem(row, 8, new QTableWidgetItem(q.value(10).toString()));
        ++row;
    }
}

void CartridgesDialog::loadMovements()
{
    DbQuery q = dbu::select(
        QStringLiteral("SELECT m.id, COALESCE(NULLIF(c.model,''),'(без модели)') AS cm, "
                       "m.from_location, m.to_location, m.reason, m.date, m.time "
                       "FROM cartridge_movements m "
                       "LEFT JOIN cartridges c ON c.id = m.cartridge_id "
                       "ORDER BY m.date DESC, m.time DESC"));

    m_moveTable->setRowCount(0);
    int row = 0;
    while (q.next()) {
        m_moveTable->insertRow(row);

        auto *cartItem = new QTableWidgetItem(q.value(1).toString());
        cartItem->setData(Qt::UserRole, q.value(0).toString());
        m_moveTable->setItem(row, 0, cartItem);

        m_moveTable->setItem(row, 1, new QTableWidgetItem(q.value(2).toString()));
        m_moveTable->setItem(row, 2, new QTableWidgetItem(q.value(3).toString()));
        m_moveTable->setItem(row, 3, new QTableWidgetItem(q.value(4).toString()));
        m_moveTable->setItem(row, 4, new QTableWidgetItem(q.value(5).toString()));
        m_moveTable->setItem(row, 5, new QTableWidgetItem(q.value(6).toString()));
        ++row;
    }
}

void CartridgesDialog::addCartridge()
{
    CartridgeEditDialog dlg(this);
    if (dlg.exec() == QDialog::Accepted)
        loadCartridges();
}

void CartridgesDialog::editCartridge()
{
    const QString id = selectedId(m_cartTable);
    if (id.isEmpty()) {
        QMessageBox::information(this, QStringLiteral("Картриджи"),
                                 QStringLiteral("Выберите картридж в таблице."));
        return;
    }
    CartridgeEditDialog dlg(this, id);
    if (dlg.exec() == QDialog::Accepted)
        loadCartridges();
}

void CartridgesDialog::deleteCartridge()
{
    const QString id = selectedId(m_cartTable);
    if (id.isEmpty()) {
        QMessageBox::information(this, QStringLiteral("Картриджи"),
                                 QStringLiteral("Выберите картридж в таблице."));
        return;
    }
    const QTableWidgetItem *item = m_cartTable->item(m_cartTable->currentRow(), 0);
    const QString model = item ? item->text() : QString();
    if (QMessageBox::question(this, QStringLiteral("Удаление"),
                              QStringLiteral("Удалить картридж <b>%1</b>?\n"
                                             "Связанные заправки и перемещения также будут удалены.")
                                  .arg(model))
        != QMessageBox::Yes) {
        return;
    }

    if (!dbu::execute(QStringLiteral("DELETE FROM cartridges WHERE id = ?"), { id })) {
        dbu::showError(this, QStringLiteral("Не удалось удалить картридж."));
        return;
    }
    DatabaseManager::instance().logAction(
        QStringLiteral("delete"), QStringLiteral("cartridge"), id,
        QStringLiteral("Удалён картридж: ") + model);
    reloadAll();
}

void CartridgesDialog::addRefill()
{
    const QString preset = selectedId(m_cartTable);
    CartridgeRefillDialog dlg(this, QString(), preset);
    if (dlg.exec() == QDialog::Accepted)
        loadRefills();
}

void CartridgesDialog::editRefill()
{
    const QString id = selectedId(m_refillTable);
    if (id.isEmpty()) {
        QMessageBox::information(this, QStringLiteral("Заправки"),
                                 QStringLiteral("Выберите заправку в таблице."));
        return;
    }
    CartridgeRefillDialog dlg(this, id);
    if (dlg.exec() == QDialog::Accepted)
        loadRefills();
}

void CartridgesDialog::deleteRefill()
{
    const QString id = selectedId(m_refillTable);
    if (id.isEmpty()) {
        QMessageBox::information(this, QStringLiteral("Заправки"),
                                 QStringLiteral("Выберите заправку в таблице."));
        return;
    }
    if (QMessageBox::question(this, QStringLiteral("Удаление"),
                              QStringLiteral("Удалить выбранную заправку?"))
        != QMessageBox::Yes) {
        return;
    }

    if (!dbu::execute(QStringLiteral("DELETE FROM cartridge_refills WHERE id = ?"), { id })) {
        dbu::showError(this, QStringLiteral("Не удалось удалить заправку."));
        return;
    }
    DatabaseManager::instance().logAction(
        QStringLiteral("delete"), QStringLiteral("cartridge_refill"), id,
        QStringLiteral("Удалена заправка картриджа"));
    loadRefills();
}

void CartridgesDialog::addMovement()
{
    // Второй аргумент - id перемещения (пусто = создание),
    // третий - предварительно выбранный картридж.
    const QString preset = selectedId(m_cartTable);
    CartridgeMovementDialog dlg(this, QString(), preset);
    if (dlg.exec() == QDialog::Accepted) {
        loadMovements();
        loadCartridges();
    }
}

void CartridgesDialog::editMovement()
{
    const QString id = selectedId(m_moveTable);
    if (id.isEmpty()) {
        QMessageBox::information(this, QStringLiteral("Перемещения"),
                                 QStringLiteral("Выберите перемещение в таблице."));
        return;
    }
    CartridgeMovementDialog dlg(this, id);
    if (dlg.exec() == QDialog::Accepted) {
        loadMovements();
        loadCartridges();
    }
}

void CartridgesDialog::deleteMovement()
{
    const QString id = selectedId(m_moveTable);
    if (id.isEmpty()) {
        QMessageBox::information(this, QStringLiteral("Перемещения"),
                                 QStringLiteral("Выберите перемещение в таблице."));
        return;
    }
    if (QMessageBox::question(this, QStringLiteral("Удаление"),
                              QStringLiteral("Удалить выбранное перемещение?"))
        != QMessageBox::Yes) {
        return;
    }

    if (!dbu::execute(QStringLiteral("DELETE FROM cartridge_movements WHERE id = ?"), { id })) {
        dbu::showError(this, QStringLiteral("Не удалось удалить перемещение."));
        return;
    }
    DatabaseManager::instance().logAction(
        QStringLiteral("delete"), QStringLiteral("cartridge_movement"), id,
        QStringLiteral("Удалено перемещение картриджа"));
    loadMovements();
}

void CartridgesDialog::exportActiveTab()
{
    QTableWidget *table = nullptr;
    QString suggested;
    switch (m_tabs->currentIndex()) {
    case 0:
        table = m_cartTable;
        suggested = QStringLiteral("cartridges.csv");
        break;
    case 1:
        table = m_refillTable;
        suggested = QStringLiteral("cartridge_refills.csv");
        break;
    case 2:
        table = m_moveTable;
        suggested = QStringLiteral("cartridge_movements.csv");
        break;
    case 3:
        exportReport();
        return;
    default:
        return;
    }
    exportTable(table, suggested);
}

void CartridgesDialog::exportTable(QTableWidget *table, const QString &suggestedName)
{
    if (!table || table->rowCount() == 0) {
        QMessageBox::information(this, QStringLiteral("Экспорт CSV"),
                                 QStringLiteral("Таблица пуста - нечего экспортировать."));
        return;
    }

    QString fileName = QFileDialog::getSaveFileName(
        this, QStringLiteral("Экспорт в CSV"), suggestedName,
        QStringLiteral("CSV (*.csv)"));
    if (fileName.isEmpty())
        return;
    if (!fileName.endsWith(QLatin1String(".csv"), Qt::CaseInsensitive))
        fileName += QLatin1String(".csv");

    QFile file(fileName);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        dbu::showError(this, QStringLiteral("Не удалось открыть файл для записи:\n") + fileName);
        return;
    }

    QTextStream out(&file);
    out.setEncoding(QStringConverter::Utf8);
    out << QChar(0xFEFF); // BOM для корректного открытия в Excel

    QStringList headers;
    for (int col = 0; col < table->columnCount(); ++col) {
        QTableWidgetItem *header = table->horizontalHeaderItem(col);
        headers << csvField(header ? header->text() : QString());
    }
    out << headers.join(QLatin1Char(';')) << '\n';

    for (int row = 0; row < table->rowCount(); ++row) {
        QStringList cells;
        for (int col = 0; col < table->columnCount(); ++col) {
            QTableWidgetItem *item = table->item(row, col);
            cells << csvField(item ? item->text() : QString());
        }
        out << cells.join(QLatin1Char(';')) << '\n';
    }

    file.close();
    QMessageBox::information(this, QStringLiteral("Экспорт CSV"),
                             QStringLiteral("Данные экспортированы в файл:\n") + fileName);
}

// ---------------------------------------------------------------------
// Назначение / снятие картриджа
// ---------------------------------------------------------------------

QString CartridgesDialog::pickEquipment()
{
    return EquipmentSelectDialog::select(this);
}

void CartridgesDialog::assignCartridge()
{
    const QString id = selectedId(m_cartTable);
    if (id.isEmpty()) {
        QMessageBox::information(this, QStringLiteral("Картриджи"),
                                 QStringLiteral("Выберите картридж в таблице."));
        return;
    }

    const QString equipmentId = pickEquipment();
    if (equipmentId.isEmpty())
        return;

    QVariant equipmentTitle = dbu::scalar(
        QStringLiteral("SELECT TRIM(COALESCE(inventory_number,'') || ' ' || "
                       "COALESCE(model,'')) FROM equipment WHERE id = ?"),
        {equipmentId});
    const QString title = equipmentTitle.toString().trimmed();

    QVariant previous = dbu::scalar(
        QStringLiteral("SELECT COALESCE(NULLIF(TRIM(COALESCE(e.inventory_number,'') || ' ' || "
                       "COALESCE(e.model,'')),''), 'Склад') "
                       "FROM cartridges c LEFT JOIN equipment e ON e.id = c.equipment_id "
                       "WHERE c.id = ?"),
        {id});

    QSqlDatabase db = DatabaseManager::instance().database();
    if (!db.transaction()) {
        dbu::showError(this, QStringLiteral("Не удалось начать транзакцию."));
        return;
    }

    const bool ok =
        dbu::execute(QStringLiteral("UPDATE cartridges SET equipment_id = ?, location_id = NULL, "
                                    "status = 'in_use', updated_at = CURRENT_TIMESTAMP WHERE id = ?"),
                     {equipmentId, id})
        && dbu::execute(QStringLiteral("INSERT INTO cartridge_movements"
                                       "(id, cartridge_id, from_location, to_location, reason, date, time) "
                                       "VALUES(?,?,?,?,?,?,?)"),
                        {DatabaseManager::generateUuid(), id, previous.toString(), title,
                         QStringLiteral("Назначение картриджа"), dbu::todayIso(),
                         QTime::currentTime().toString(QStringLiteral("HH:mm"))});

    if (!ok) {
        db.rollback();
        dbu::showError(this, QStringLiteral("Не удалось назначить картридж."));
        return;
    }
    db.commit();

    DatabaseManager::instance().logAction(
        QStringLiteral("update"), QStringLiteral("cartridge"), id,
        QStringLiteral("Картридж назначен: ") + title);
    loadCartridges();
    loadMovements();
}

void CartridgesDialog::detachCartridge()
{
    const QString id = selectedId(m_cartTable);
    if (id.isEmpty()) {
        QMessageBox::information(this, QStringLiteral("Картриджи"),
                                 QStringLiteral("Выберите картридж в таблице."));
        return;
    }

    QVariant equipmentId = dbu::scalar(
        QStringLiteral("SELECT equipment_id FROM cartridges WHERE id = ?"), {id});
    if (equipmentId.toString().isEmpty()) {
        QMessageBox::information(this, QStringLiteral("Картриджи"),
                                 QStringLiteral("Картридж уже не привязан к технике."));
        return;
    }

    QVariant title = dbu::scalar(
        QStringLiteral("SELECT COALESCE(NULLIF(TRIM(COALESCE(inventory_number,'') || ' ' || "
                       "COALESCE(model,'')),''), 'Техника') FROM equipment WHERE id = ?"),
        {equipmentId});

    QSqlDatabase db = DatabaseManager::instance().database();
    if (!db.transaction()) {
        dbu::showError(this, QStringLiteral("Не удалось начать транзакцию."));
        return;
    }

    const bool ok =
        dbu::execute(QStringLiteral("UPDATE cartridges SET equipment_id = NULL, "
                                    "status = 'stock', updated_at = CURRENT_TIMESTAMP WHERE id = ?"),
                     {id})
        && dbu::execute(QStringLiteral("INSERT INTO cartridge_movements"
                                       "(id, cartridge_id, from_location, to_location, reason, date, time) "
                                       "VALUES(?,?,?,?,?,?,?)"),
                        {DatabaseManager::generateUuid(), id, title.toString(),
                         QStringLiteral("Склад"), QStringLiteral("Снятие картриджа"),
                         dbu::todayIso(),
                         QTime::currentTime().toString(QStringLiteral("HH:mm"))});

    if (!ok) {
        db.rollback();
        dbu::showError(this, QStringLiteral("Не удалось снять картридж."));
        return;
    }
    db.commit();

    DatabaseManager::instance().logAction(
        QStringLiteral("update"), QStringLiteral("cartridge"), id,
        QStringLiteral("Картридж снят с техники"));
    loadCartridges();
    loadMovements();
}

// ---------------------------------------------------------------------
// Акт заправки
// ---------------------------------------------------------------------

void CartridgesDialog::printRefillAct()
{
    const QString id = selectedId(m_refillTable);
    if (id.isEmpty()) {
        QMessageBox::information(this, QStringLiteral("Заправки"),
                                 QStringLiteral("Выберите заправку в таблице."));
        return;
    }

    DbQuery q = dbu::select(
        QStringLiteral("SELECT r.date, r.number, r.amount, r.act_number, r.cost, r.paper, "
                       "r.restored, r.notes, c.model, c.serial_number, c.cartridge_type, "
                       "c.color, COALESCE(e.inventory_number,''), COALESCE(e.model,''), "
                       "COALESCE(l.name,'') "
                       "FROM cartridge_refills r "
                       "LEFT JOIN cartridges c ON c.id = r.cartridge_id "
                       "LEFT JOIN equipment e ON e.id = c.equipment_id "
                       "LEFT JOIN locations l ON l.id = COALESCE(e.location_id, c.location_id) "
                       "WHERE r.id = ?"),
        {id});
    if (!q.next()) {
        dbu::showError(this, QStringLiteral("Заправка не найдена."));
        return;
    }

    const QString date = QDate::fromString(q.value(0).toString(), Qt::ISODate)
                             .toString(QStringLiteral("dd.MM.yyyy"));
    const QString html = QStringLiteral(
        "<h2 align='center'>Акт заправки картриджа</h2>"
        "<p align='right'>Дата: %1</p>"
        "<table border='0' cellpadding='6' width='100%'>"
        "<tr><td><b>Картридж:</b></td><td>%2</td></tr>"
        "<tr><td><b>Тип / цвет:</b></td><td>%3 / %4</td></tr>"
        "<tr><td><b>Серийный номер:</b></td><td>%5</td></tr>"
        "<tr><td><b>Техника:</b></td><td>%6 %7</td></tr>"
        "<tr><td><b>Размещение:</b></td><td>%8</td></tr>"
        "<tr><td><b>Номер заправки:</b></td><td>%9</td></tr>"
        "<tr><td><b>Номер акта:</b></td><td>%10</td></tr>"
        "<tr><td><b>Количество:</b></td><td>%11</td></tr>"
        "<tr><td><b>Стоимость:</b></td><td>%12 руб.</td></tr>"
        "<tr><td><b>Бумага:</b></td><td>%13</td></tr>"
        "<tr><td><b>Восстановлен:</b></td><td>%14</td></tr>"
        "<tr><td><b>Примечания:</b></td><td>%15</td></tr>"
        "</table><br><br>"
        "<table width='100%'><tr>"
        "<td>Сдал: ____________________</td>"
        "<td>Принял: ____________________</td>"
        "</tr></table>")
                             .arg(date,
                                  q.value(8).toString().toHtmlEscaped(),
                                  q.value(10).toString().toHtmlEscaped(),
                                  q.value(11).toString().toHtmlEscaped(),
                                  q.value(9).toString().toHtmlEscaped(),
                                  q.value(12).toString().toHtmlEscaped(),
                                  q.value(13).toString().toHtmlEscaped(),
                                  q.value(14).toString().toHtmlEscaped(),
                                  q.value(1).toString().toHtmlEscaped(),
                                  q.value(3).toString().toHtmlEscaped(),
                                  QString::number(q.value(2).toDouble(), 'f', 0),
                                  QString::number(q.value(4).toDouble(), 'f', 2),
                                  q.value(5).toString().toHtmlEscaped(),
                                  q.value(6).toBool() ? QStringLiteral("Да") : QStringLiteral("Нет"),
                                  q.value(7).toString().toHtmlEscaped());

    printHtml(html, QStringLiteral("Акт заправки"));
}

// ---------------------------------------------------------------------
// Отчёты
// ---------------------------------------------------------------------

void CartridgesDialog::runReportCosts()
{
    runReport(
        QStringLiteral(
            "SELECT COALESCE(NULLIF(c.model,''),'(без модели)') AS \"Модель\", "
            "       COALESCE(c.cartridge_type,'') AS \"Тип\", "
            "       COUNT(r.id) AS \"Заправок\", "
            "       ROUND(COALESCE(SUM(r.amount),0),2) AS \"Количество\", "
            "       ROUND(COALESCE(SUM(r.cost),0),2) AS \"Стоимость, руб.\", "
            "       ROUND(COALESCE(AVG(r.cost),0),2) AS \"Средняя, руб.\" "
            "FROM cartridge_refills r "
            "LEFT JOIN cartridges c ON c.id = r.cartridge_id "
            "WHERE date(r.date) BETWEEN date(?) AND date(?) "
            "GROUP BY c.id ORDER BY COALESCE(SUM(r.cost),0) DESC"),
        {m_reportFrom->date().toString(Qt::ISODate), m_reportTo->date().toString(Qt::ISODate)},
        QStringLiteral("Затраты на заправки за период"));
}

void CartridgesDialog::runReportStock()
{
    runReport(
        QStringLiteral(
            "SELECT COALESCE(NULLIF(c.model,''),'(без модели)') AS \"Модель\", "
            "       COALESCE(c.cartridge_type,'') AS \"Тип\", "
            "       COALESCE(c.color,'') AS \"Цвет\", "
            "       COALESCE(c.serial_number,'') AS \"Серийный номер\", "
            "       c.yield_pages AS \"Ресурс\", "
            "       ROUND(COALESCE(c.price,0),2) AS \"Цена, руб.\", "
            "       COALESCE(c.refill_count,0) AS \"Заправок\", "
            "       CASE c.status WHEN 'stock' THEN 'На складе' "
            "            WHEN 'refilled' THEN 'Заправлен' "
            "            WHEN 'in_use' THEN 'В работе' "
            "            WHEN 'written_off' THEN 'Списан' ELSE c.status END AS \"Статус\", "
            "       COALESCE(l.name,'') AS \"Локация\" "
            "FROM cartridges c LEFT JOIN locations l ON l.id = c.location_id "
            "WHERE c.status IN ('stock','refilled') "
            "ORDER BY c.model, c.serial_number"),
        {}, QStringLiteral("Остатки картриджей на складе"));
}

void CartridgesDialog::runReportDue()
{
    runReport(
        QStringLiteral(
            "SELECT COALESCE(NULLIF(c.model,''),'(без модели)') AS \"Модель\", "
            "       COALESCE(c.serial_number,'') AS \"Серийный номер\", "
            "       COALESCE(c.yield_pages,0) AS \"Ресурс\", "
            "       COALESCE(c.pages_printed,0) AS \"Напечатано\", "
            "       COALESCE(c.refill_count,0) AS \"Заправок\", "
            "       COALESCE(e.inventory_number,'') AS \"Инв. № техники\", "
            "       COALESCE(l.name,'') AS \"Размещение\" "
            "FROM cartridges c "
            "LEFT JOIN equipment e ON e.id = c.equipment_id "
            "LEFT JOIN locations l ON l.id = e.location_id "
            "WHERE COALESCE(c.is_refillable,1) = 1 "
            "  AND COALESCE(c.yield_pages,0) > 0 "
            "  AND COALESCE(c.pages_printed,0) >= c.yield_pages "
            "ORDER BY (COALESCE(c.pages_printed,0) - c.yield_pages) DESC"),
        {}, QStringLiteral("Картриджи, требующие заправки"));
}

void CartridgesDialog::runReportNonRefillable()
{
    runReport(
        QStringLiteral(
            "SELECT COALESCE(NULLIF(c.model,''),'(без модели)') AS \"Модель\", "
            "       COALESCE(c.cartridge_type,'') AS \"Тип\", "
            "       COALESCE(c.serial_number,'') AS \"Серийный номер\", "
            "       COALESCE(c.status,'') AS \"Статус\", "
            "       COALESCE(e.inventory_number,'') AS \"Инв. № техники\", "
            "       COALESCE(l.name,'') AS \"Размещение\", "
            "       ROUND(COALESCE(c.price,0),2) AS \"Цена, руб.\" "
            "FROM cartridges c "
            "LEFT JOIN equipment e ON e.id = c.equipment_id "
            "LEFT JOIN locations l ON l.id = COALESCE(e.location_id, c.location_id) "
            "WHERE COALESCE(c.is_refillable,1) = 0 "
            "ORDER BY c.model"),
        {}, QStringLiteral("Не заправляемые картриджи"));
}

void CartridgesDialog::runReport(const QString &sql, const QVariantList &bindings,
                                 const QString &title)
{
    if (!m_reportTable)
        return;

    DbQuery q = dbu::select(sql, bindings);
    m_reportTable->clear();
    m_reportTable->setSortingEnabled(false);

    const QSqlRecord record = q.record();
    const int columns = record.count();
    m_reportTable->setColumnCount(columns);

    QStringList headers;
    for (int i = 0; i < columns; ++i)
        headers << record.fieldName(i);
    m_reportTable->setHorizontalHeaderLabels(headers);

    int row = 0;
    while (q.next()) {
        m_reportTable->insertRow(row);
        for (int col = 0; col < columns; ++col) {
            const QVariant value = q.value(col);
            QString text;
            if (value.typeId() == QMetaType::Double)
                text = QString::number(value.toDouble(), 'f', 2);
            else
                text = value.toString();
            m_reportTable->setItem(row, col, new QTableWidgetItem(text));
        }
        ++row;
    }

    m_reportTable->resizeColumnsToContents();
    m_reportTitle->setText(QStringLiteral("%1 - записей: %2").arg(title).arg(row));
    m_lastReportTitle = title;
    m_reportName = title;
}

void CartridgesDialog::exportReport()
{
    if (!m_reportTable || m_reportTable->rowCount() == 0) {
        QMessageBox::information(this, QStringLiteral("Экспорт CSV"),
                                 QStringLiteral("Сначала постройте отчёт."));
        return;
    }
    exportTable(m_reportTable, QStringLiteral("cartridge_report.csv"));
}

void CartridgesDialog::printHtml(const QString &html, const QString &title)
{
    QTextDocument document;
    document.setHtml(html);

    QPrinter printer(QPrinter::HighResolution);
    printer.setPageSize(QPageSize(QPageSize::A4));
    printer.setDocName(title);

    QPrintPreviewDialog preview(&printer, this);
    preview.setWindowTitle(title);
    connect(&preview, &QPrintPreviewDialog::paintRequested, this,
            [&document](QPrinter *p) { document.print(p); });
    preview.exec();
}

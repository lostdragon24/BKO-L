#include "servicehistorywidget.h"

#include "database/db_utils.h"
#include "database/databasemanager.h"

#include <QColor>
#include <QDate>
#include <QDateEdit>
#include <QDateTime>
#include <QDialogButtonBox>
#include <QFont>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSplitter>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QVBoxLayout>
#include <QVariant>
#include "database/dbquery.h"

namespace {

QString displayDate(const QVariant &value)
{
    const QString text = value.toString();
    const QDate date = QDate::fromString(text, Qt::ISODate);
    if (date.isValid())
        return date.toString(QStringLiteral("dd.MM.yyyy"));
    const QDateTime dateTime = QDateTime::fromString(text, Qt::ISODate);
    if (dateTime.isValid())
        return dateTime.toString(QStringLiteral("dd.MM.yyyy HH:mm"));
    return text;
}

QString displayDateTime(const QVariant &value)
{
    const QString text = value.toString();
    const QDateTime dateTime = QDateTime::fromString(text, Qt::ISODate);
    if (dateTime.isValid())
        return dateTime.toString(QStringLiteral("dd.MM.yyyy HH:mm"));
    const QDate date = QDate::fromString(text, Qt::ISODate);
    if (date.isValid())
        return date.toString(QStringLiteral("dd.MM.yyyy"));
    return text;
}

QString statusTitle(const QString &status)
{
    if (status == QLatin1String("open"))
        return QStringLiteral("Открыта");
    if (status == QLatin1String("in_progress"))
        return QStringLiteral("В работе");
    if (status == QLatin1String("done"))
        return QStringLiteral("Выполнена");
    if (status == QLatin1String("rejected"))
        return QStringLiteral("Отклонена");
    return status.isEmpty() ? QStringLiteral("Открыта") : status;
}

QColor statusColor(const QString &status)
{
    if (status == QLatin1String("done"))
        return QColor(QStringLiteral("#1b7a1b"));
    if (status == QLatin1String("rejected"))
        return QColor(QStringLiteral("#888888"));
    if (status == QLatin1String("in_progress"))
        return QColor(QStringLiteral("#b35c00"));
    return QColor(QStringLiteral("#1f6fb2"));
}

} // namespace

ServiceHistoryWidget::ServiceHistoryWidget(QWidget *parent)
    : QWidget(parent)
{
    setupUi();
    updateButtons();
}

void ServiceHistoryWidget::setupUi()
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(4, 4, 4, 4);

    m_contextLabel = new QLabel(QStringLiteral("История обслуживания"), this);
    QFont titleFont = m_contextLabel->font();
    titleFont.setBold(true);
    m_contextLabel->setFont(titleFont);

    m_addButton = new QPushButton(QStringLiteral("Добавить заявку"), this);
    m_openButton = new QPushButton(QStringLiteral("Редактировать заявку"), this);
    m_openButton->setToolTip(QStringLiteral(
        "Открыть форму выбранной заявки (двойной клик по строке - то же)"));
    m_refreshButton = new QPushButton(QStringLiteral("Обновить"), this);

    auto *headerLayout = new QHBoxLayout;
    headerLayout->addWidget(m_contextLabel);
    headerLayout->addStretch();
    headerLayout->addWidget(m_addButton);
    headerLayout->addWidget(m_openButton);
    headerLayout->addWidget(m_refreshButton);
    layout->addLayout(headerLayout);

    auto *splitter = new QSplitter(Qt::Vertical, this);

    auto *repairsPane = new QWidget(splitter);
    auto *repairsLayout = new QVBoxLayout(repairsPane);
    repairsLayout->setContentsMargins(0, 0, 0, 0);

    m_table = new QTableWidget(repairsPane);
    m_table->setColumnCount(10);
    m_table->setHorizontalHeaderLabels({
        QStringLiteral("Номер"), QStringLiteral("Дата"), QStringLiteral("Описание"),
        QStringLiteral("Уровень"), QStringLiteral("Критичность"),
        QStringLiteral("Мастер"), QStringLiteral("Статус"),
        QStringLiteral("Срок"), QStringLiteral("Закрыта"),
        QStringLiteral("Стоимость (с запчастями)")
    });
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::SingleSelection);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->setAlternatingRowColors(true);
    m_table->verticalHeader()->setVisible(false);
    m_table->horizontalHeader()->setStretchLastSection(true);
    m_table->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Stretch);
    repairsLayout->addWidget(m_table, 1);

    m_emptyLabel = new QLabel(repairsPane);
    m_emptyLabel->setAlignment(Qt::AlignCenter);
    m_emptyLabel->setStyleSheet(QStringLiteral("color: #777; padding: 6px;"));
    repairsLayout->addWidget(m_emptyLabel);
    splitter->addWidget(repairsPane);

    auto *eventsPane = new QWidget(splitter);
    auto *eventsLayout = new QVBoxLayout(eventsPane);
    eventsLayout->setContentsMargins(0, 4, 0, 0);

    m_eventsLabel = new QLabel(QStringLiteral("События по выбранной заявке"), eventsPane);
    QFont eventsFont = m_eventsLabel->font();
    eventsFont.setBold(true);
    m_eventsLabel->setFont(eventsFont);

    // Этап 21 п.2: нельзя создать событие по заявке - кнопка добавления
    // события (repair_events) с датой/автором/статусом/текстом.
    m_addEventButton = new QPushButton(QStringLiteral("Добавить событие"), eventsPane);
    auto *eventsHeader = new QHBoxLayout;
    eventsHeader->addWidget(m_eventsLabel);
    eventsHeader->addStretch();
    eventsHeader->addWidget(m_addEventButton);
    eventsLayout->addLayout(eventsHeader);

    m_eventsTable = new QTableWidget(eventsPane);
    m_eventsTable->setColumnCount(4);
    m_eventsTable->setHorizontalHeaderLabels({
        QStringLiteral("Дата"), QStringLiteral("Автор"), QStringLiteral("Статус"),
        QStringLiteral("Текст")
    });
    m_eventsTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_eventsTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_eventsTable->setAlternatingRowColors(true);
    m_eventsTable->verticalHeader()->setVisible(false);
    m_eventsTable->horizontalHeader()->setStretchLastSection(true);
    m_eventsTable->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    m_eventsTable->horizontalHeader()->setSectionResizeMode(3, QHeaderView::Stretch);
    eventsLayout->addWidget(m_eventsTable, 1);
    splitter->addWidget(eventsPane);

    splitter->setStretchFactor(0, 3);
    splitter->setStretchFactor(1, 2);
    layout->addWidget(splitter, 1);

    connect(m_addButton, &QPushButton::clicked,
            this, [this] { emit addRepairRequested(m_equipmentId); });
    connect(m_openButton, &QPushButton::clicked,
            this, &ServiceHistoryWidget::openSelected);
    connect(m_refreshButton, &QPushButton::clicked,
            this, &ServiceHistoryWidget::loadData);
    connect(m_addEventButton, &QPushButton::clicked,
            this, &ServiceHistoryWidget::addEvent);
    connect(m_table, &QTableWidget::itemSelectionChanged,
            this, &ServiceHistoryWidget::loadEvents);
    connect(m_table, &QTableWidget::itemSelectionChanged,
            this, &ServiceHistoryWidget::updateButtons);
    connect(m_table, &QTableWidget::itemDoubleClicked,
            this, [this](QTableWidgetItem *) { openSelected(); });
}

void ServiceHistoryWidget::setEquipmentId(const QString &id)
{
    m_equipmentId = id;
    updateButtons();
}

QString ServiceHistoryWidget::selectedId() const
{
    const QList<QTableWidgetItem *> selected = m_table->selectedItems();
    if (selected.isEmpty())
        return QString();
    const QTableWidgetItem *item = m_table->item(selected.first()->row(), 0);
    return item ? item->data(Qt::UserRole).toString() : QString();
}

void ServiceHistoryWidget::updateButtons()
{
    const bool hasEquipment = !m_equipmentId.isEmpty();
    // uLevelRepAdd (§28): право модуля repairs либо фрагмент repairs_add
    // (кнопка Добавить заявку = addRem на вкладке Сервис).
    DatabaseManager &db = DatabaseManager::instance();
    const bool canAdd = db.hasPermission(QStringLiteral("repairs"))
                     || db.hasPermission(QStringLiteral("repairs_add"));
    m_addButton->setEnabled(hasEquipment && canAdd);
    m_openButton->setEnabled(!selectedId().isEmpty());
    m_refreshButton->setEnabled(hasEquipment);
    // Этап 21 п.2: событие по заявке - то же право, что на заявку.
    m_addEventButton->setEnabled(!selectedId().isEmpty() && canAdd);
}

/** Этап 21 п.2: добавление события (repair_events) по выбранной заявке -
 *  отслеживание цикла ремонта (заявка -> диагностика -> ремонт -> выдача). */
void ServiceHistoryWidget::addEvent()
{
    const QString repairId = selectedId();
    if (repairId.isEmpty())
        return;
    DatabaseManager &db = DatabaseManager::instance();
    if (!(db.hasPermission(QStringLiteral("repairs"))
          || db.hasPermission(QStringLiteral("repairs_add"))))
        return;

    QDialog dlg(this);
    dlg.setWindowTitle(QStringLiteral("Добавить событие по заявке"));
    dlg.setMinimumWidth(420);

    auto *form = new QFormLayout(&dlg);
    auto *date = new QDateEdit(QDate::currentDate(), &dlg);
    date->setCalendarPopup(true);
    date->setDisplayFormat(QStringLiteral("dd.MM.yyyy"));
    form->addRow(QStringLiteral("Дата:"), date);

    auto *author = new QLineEdit(db.currentUserLogin().trimmed(), &dlg);
    form->addRow(QStringLiteral("Автор:"), author);

    auto *status = new QLineEdit(&dlg);
    status->setPlaceholderText(QStringLiteral("например: Диагностика, В ремонте…"));
    form->addRow(QStringLiteral("Статус:"), status);

    auto *text = new QPlainTextEdit(&dlg);
    form->addRow(QStringLiteral("Текст:"), text);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok
                                         | QDialogButtonBox::Cancel, &dlg);
    connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    form->addRow(buttons);

    if (dlg.exec() != QDialog::Accepted)
        return;

    const QString body = text->toPlainText().trimmed();
    if (body.isEmpty()) {
        QMessageBox::information(this, QStringLiteral("Событие"),
                                 QStringLiteral("Текст события пуст - запись не создана."));
        return;
    }
    const bool ok = dbu::execute(QStringLiteral(
        "INSERT INTO repair_events(id, repair_id, date, author, text, status, "
        "is_public) VALUES(?,?,?,?,?,?,1)"),
        { dbu::uuid(), repairId,
          date->date().toString(Qt::ISODate),
          author->text().trimmed(), body, status->text().trimmed() });
    if (!ok) {
        QMessageBox::critical(this, QStringLiteral("Событие"),
                              QStringLiteral("Не удалось добавить событие."));
        return;
    }
    db.logAction(QStringLiteral("insert"), QStringLiteral("repair_events"),
                 repairId,
                 QStringLiteral("Этап 21 п.2: событие по заявке - %1")
                     .arg(status->text().trimmed()));
    loadEvents();
}

void ServiceHistoryWidget::loadData()
{
    m_table->setRowCount(0);
    m_eventsTable->setRowCount(0);

    if (m_equipmentId.isEmpty()) {
        m_contextLabel->setText(QStringLiteral("История обслуживания: оборудование не выбрано"));
        m_emptyLabel->setText(QStringLiteral("Оборудование не выбрано."));
        m_emptyLabel->setVisible(true);
        m_eventsLabel->setText(QStringLiteral("События по выбранной заявке"));
        updateButtons();
        return;
    }

    const QVariant name = dbu::scalar(
        "SELECT COALESCE(NULLIF(inventory_number, ''), NULLIF(network_name, ''), "
        "NULLIF(model, ''), id) FROM equipment WHERE id = ?", {m_equipmentId});
    m_contextLabel->setText(
        QStringLiteral("История обслуживания: %1")
            .arg(name.isValid() ? name.toString() : m_equipmentId));

    // Спецификация §17.1 (LOAD_REPAIR): в карточке показываются заявки
    // уровня узла техники - PREF = C. Пустой/NULL префикс (заявки,
    // созданные портом до ведения уровня) также относятся к уровню C.
    // Этап 21 п.3: в стоимости показываем работы + запчасти
    // (repair_parts), иначе добавленные запчасти не видны в сумме.
    DbQuery q = dbu::select(
        "SELECT id, number, request_date, description, level, COALESCE(crit_rem,''), "
        "master, status, deadline, is_closed, "
        "COALESCE(cost, 0) + (SELECT COALESCE(SUM(rp.price * rp.quantity), 0) "
        "                      FROM repair_parts rp WHERE rp.repair_id = repairs.id), "
        "close_date "
        "FROM repairs WHERE equipment_id = ? "
        "AND UPPER(COALESCE(NULLIF(prefix, ''), 'C')) = 'C' "
        "ORDER BY request_date DESC, number DESC", {m_equipmentId});
    while (q.next()) {
        const int row = m_table->rowCount();
        m_table->insertRow(row);

        auto *numberItem = new QTableWidgetItem(q.value(1).toString());
        numberItem->setData(Qt::UserRole, q.value(0).toString());
        m_table->setItem(row, 0, numberItem);
        m_table->setItem(row, 1, new QTableWidgetItem(displayDate(q.value(2))));
        m_table->setItem(row, 2, new QTableWidgetItem(q.value(3).toString()));
        m_table->setItem(row, 3, new QTableWidgetItem(q.value(4).toString()));
        m_table->setItem(row, 4, new QTableWidgetItem(q.value(5).toString()));
        m_table->setItem(row, 5, new QTableWidgetItem(q.value(6).toString()));

        const QString status = q.value(7).toString();
        auto *statusItem = new QTableWidgetItem(statusTitle(status));
        statusItem->setForeground(statusColor(status));
        m_table->setItem(row, 6, statusItem);

        const bool closed = q.value(9).toBool();
        auto *deadlineItem = new QTableWidgetItem(displayDate(q.value(8)));
        if (!closed) {
            const QDate deadline = QDate::fromString(q.value(8).toString(), Qt::ISODate);
            if (deadline.isValid() && deadline < QDate::currentDate())
                deadlineItem->setForeground(QColor(QStringLiteral("#c62828")));
        }
        m_table->setItem(row, 7, deadlineItem);

        auto *closedItem = new QTableWidgetItem(closed ? QStringLiteral("Да")
                                                       : QStringLiteral("Нет"));
        closedItem->setTextAlignment(Qt::AlignCenter);
        if (closed)
            closedItem->setToolTip(
                QStringLiteral("Закрыта: %1").arg(displayDate(q.value(11))));
        m_table->setItem(row, 8, closedItem);

        auto *costItem = new QTableWidgetItem(
            QString::number(q.value(10).toDouble(), 'f', 2));
        costItem->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
        m_table->setItem(row, 9, costItem);
    }

    m_emptyLabel->setText(QStringLiteral("Заявок на ремонт нет."));
    m_emptyLabel->setVisible(m_table->rowCount() == 0);
    updateButtons();
}

void ServiceHistoryWidget::loadEvents()
{
    m_eventsTable->setRowCount(0);
    const QString repairId = selectedId();
    if (repairId.isEmpty()) {
        m_eventsLabel->setText(QStringLiteral("События по выбранной заявке"));
        return;
    }

    QString number;
    for (int column = 0; column < m_table->columnCount(); ++column) {
        const QTableWidgetItem *item = m_table->item(m_table->currentRow(), column);
        if (column == 0 && item)
            number = item->text();
    }
    m_eventsLabel->setText(
        number.isEmpty() ? QStringLiteral("События по выбранной заявке")
                         : QStringLiteral("События по заявке %1").arg(number));

    DbQuery q = dbu::select(
        "SELECT date, author, status, text FROM repair_events WHERE repair_id = ? "
        "ORDER BY date", {repairId});
    while (q.next()) {
        const int row = m_eventsTable->rowCount();
        m_eventsTable->insertRow(row);
        m_eventsTable->setItem(row, 0, new QTableWidgetItem(displayDateTime(q.value(0))));
        m_eventsTable->setItem(row, 1, new QTableWidgetItem(q.value(1).toString()));

        const QString status = q.value(2).toString();
        auto *statusItem = new QTableWidgetItem(status.isEmpty() ? QString()
                                                                 : statusTitle(status));
        if (!status.isEmpty())
            statusItem->setForeground(statusColor(status));
        m_eventsTable->setItem(row, 2, statusItem);
        m_eventsTable->setItem(row, 3, new QTableWidgetItem(q.value(3).toString()));
    }
}

void ServiceHistoryWidget::openSelected()
{
    const QString id = selectedId();
    if (id.isEmpty())
        return;
    emit openRepairRequested(id);
}

void ServiceHistoryWidget::saveData()
{
    // Виджет только для чтения.
}

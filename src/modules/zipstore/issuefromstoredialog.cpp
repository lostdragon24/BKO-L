#include "issuefromstoredialog.h"

#include "zipstore.h"

#include "database/db_utils.h"

#include <QDateEdit>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QHeaderView>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QSqlQuery>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QVBoxLayout>
#include <QVariant>
#include "database/dbquery.h"

IssueFromStoreDialog::IssueFromStoreDialog(const QStringList &componentTypes,
                                           const QString &equipmentId,
                                           QWidget *parent)
    : QDialog(parent)
    , m_componentTypes(componentTypes)
    , m_equipmentId(equipmentId)
{
    setupUi();
    reloadItems();
}

void IssueFromStoreDialog::setupUi()
{
    setObjectName(QStringLiteral("issueFromStoreDialog"));
    setWindowTitle(QStringLiteral("Добавить со склада ЗИП"));
    resize(880, 560);

    auto *layout = new QVBoxLayout(this);

    m_hint = new QLabel(QStringLiteral(
        "Показаны только позиции в наличии, подходящие по типу. "
        "Выдача сразу попадёт в историю склада и в состав карточки."),
        this);
    m_hint->setWordWrap(true);
    m_hint->setStyleSheet(QStringLiteral("color:#555;"));
    layout->addWidget(m_hint);

    auto *searchLayout = new QHBoxLayout;
    auto *searchLabel = new QLabel(QStringLiteral("Поиск:"), this);
    m_search = new QLineEdit(this);
    m_search->setObjectName(QStringLiteral("storeSearchEdit"));
    m_search->setClearButtonEnabled(true);
    m_search->setPlaceholderText(QStringLiteral(
        "тип, производитель, модель, серийный или инвентарный номер…"));
    searchLayout->addWidget(searchLabel);
    searchLayout->addWidget(m_search, 1);
    layout->addLayout(searchLayout);

    m_table = new QTableWidget(0, 7, this);
    m_table->setObjectName(QStringLiteral("storeItemsTable"));
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::SingleSelection);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->setAlternatingRowColors(true);
    m_table->verticalHeader()->setVisible(false);
    m_table->horizontalHeader()->setStretchLastSection(true);
    m_table->horizontalHeader()->setSectionResizeMode(
        QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Stretch);
    m_table->setWordWrap(false);
    m_table->setHorizontalHeaderLabels({
        QStringLiteral("Тип"), QStringLiteral("Производитель"),
        QStringLiteral("Модель"), QStringLiteral("Серийный №"),
        QStringLiteral("Объём"), QStringLiteral("Интерфейс"),
        QStringLiteral("Примечание")
    });
    layout->addWidget(m_table, 1);

    m_availableLabel = new QLabel(this);
    m_availableLabel->setObjectName(QStringLiteral("storeAvailableLabel"));
    m_availableLabel->setStyleSheet(QStringLiteral("color:#555;"));
    layout->addWidget(m_availableLabel);

    auto *form = new QFormLayout;
    m_whatEdit = new QLineEdit(this);
    m_whatEdit->setObjectName(QStringLiteral("storeIssueWhat"));
    m_whatEdit->setReadOnly(true);
    m_whatEdit->setPlaceholderText(QStringLiteral("выберите позицию в таблице"));
    form->addRow(QStringLiteral("Что выдано:"), m_whatEdit);

    m_whereEdit = new QLineEdit(equipmentLabel(), this);
    m_whereEdit->setObjectName(QStringLiteral("storeIssueWhere"));
    m_whereEdit->setReadOnly(true);
    form->addRow(QStringLiteral("Куда выдано:"), m_whereEdit);

    m_dateEdit = new QDateEdit(QDate::currentDate(), this);
    m_dateEdit->setObjectName(QStringLiteral("storeIssueDate"));
    m_dateEdit->setCalendarPopup(true);
    m_dateEdit->setDisplayFormat(QStringLiteral("dd.MM.yyyy"));
    form->addRow(QStringLiteral("Когда выдано:"), m_dateEdit);

    m_commentEdit = new QLineEdit(this);
    m_commentEdit->setObjectName(QStringLiteral("storeIssueComment"));
    m_commentEdit->setPlaceholderText(
        QStringLiteral("кому/для чего выдано (необязательно)"));
    form->addRow(QStringLiteral("Комментарий:"), m_commentEdit);
    layout->addLayout(form);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok
                                         | QDialogButtonBox::Cancel, this);
    m_issueButton = buttons->button(QDialogButtonBox::Ok);
    m_issueButton->setObjectName(QStringLiteral("storeIssueButton"));
    m_issueButton->setText(QStringLiteral("📥 Выдать"));
    m_issueButton->setEnabled(false);
    connect(buttons, &QDialogButtonBox::accepted,
            this, &IssueFromStoreDialog::apply);
    connect(buttons, &QDialogButtonBox::rejected,
            this, &QDialog::reject);
    layout->addWidget(buttons);

    connect(m_search, &QLineEdit::textChanged,
            this, &IssueFromStoreDialog::reloadItems);
    connect(m_table, &QTableWidget::itemSelectionChanged,
            this, &IssueFromStoreDialog::updateSelection);
}

QString IssueFromStoreDialog::equipmentLabel() const
{
    DbQuery q = dbu::select(QStringLiteral(
        "SELECT COALESCE(NULLIF(TRIM(e.network_name), ''), "
        "                NULLIF(TRIM(e.alias), ''), "
        "                NULLIF(TRIM(e.inventory_number), ''), "
        "                NULLIF(TRIM(e.model), ''), e.id), "
        "       COALESCE(t.name, '') "
        "FROM equipment e "
        "LEFT JOIN equipment_types t ON t.id = e.type_id "
        "WHERE e.id = ?"), { m_equipmentId });
    if (!q.next())
        return m_equipmentId;
    const QString name = q.value(0).toString();
    const QString type = q.value(1).toString();
    return type.isEmpty()
        ? name
        : QStringLiteral("%1 (%2)").arg(name, type);
}

int IssueFromStoreDialog::selectedItemId() const
{
    int row = m_table ? m_table->currentRow() : -1;
    if (row < 0 && m_table && !m_table->selectedItems().isEmpty())
        row = m_table->selectedItems().first()->row();
    if (row < 0)
        return 0;
    const QTableWidgetItem *item = m_table->item(row, 0);
    return item ? item->data(Qt::UserRole).toInt() : 0;
}

QDate IssueFromStoreDialog::issueDate() const
{
    return m_dateEdit ? m_dateEdit->date() : QDate();
}

QString IssueFromStoreDialog::comments() const
{
    return m_commentEdit ? m_commentEdit->text().trimmed() : QString();
}

int IssueFromStoreDialog::rowForItem(int itemId) const
{
    if (!m_table || itemId <= 0)
        return -1;
    for (int row = 0; row < m_table->rowCount(); ++row) {
        const QTableWidgetItem *item = m_table->item(row, 0);
        if (item && item->data(Qt::UserRole).toInt() == itemId)
            return row;
    }
    return -1;
}

void IssueFromStoreDialog::setItemSelected(int itemId)
{
    const int row = rowForItem(itemId);
    if (row >= 0)
        m_table->selectRow(row);
}

QString IssueFromStoreDialog::itemLabel(const QVariantMap &item) const
{
    QStringList head;
    const QString type = item.value(QStringLiteral("material_type")).toString();
    const QString maker = item.value(QStringLiteral("manufacturer")).toString();
    const QString model = item.value(QStringLiteral("model_name")).toString();
    if (!type.isEmpty())
        head << type;
    if (!maker.isEmpty())
        head << maker;
    if (!model.isEmpty())
        head << model;

    QString label = head.join(QLatin1Char(' '));
    QStringList details;
    const QString serial = item.value(QStringLiteral("serial_number")).toString();
    const QString part = item.value(QStringLiteral("part_number")).toString();
    const QString capacity = item.value(QStringLiteral("capacity")).toString();
    const QString iface = item.value(QStringLiteral("interface_type")).toString();
    const QString notes = item.value(QStringLiteral("notes")).toString();
    if (!serial.isEmpty())
        details << QStringLiteral("с/н: %1").arg(serial);
    if (!part.isEmpty())
        details << QStringLiteral("P/N: %1").arg(part);
    if (!capacity.isEmpty())
        details << capacity;
    if (!iface.isEmpty())
        details << iface;
    if (!notes.isEmpty())
        details << notes;
    if (!details.isEmpty())
        label += QStringLiteral(" (%1)").arg(details.join(QStringLiteral("; ")));
    if (label.isEmpty())
        label = QStringLiteral("Позиция #%1")
                    .arg(item.value(QStringLiteral("id")).toInt());
    return label;
}

void IssueFromStoreDialog::reloadItems()
{
    const int keepId = selectedItemId();
    m_table->setRowCount(0);

    const QList<QVariantMap> items =
        zipstore::availableForComponents(m_componentTypes, m_search->text());
    for (const QVariantMap &item : items) {
        const int row = m_table->rowCount();
        m_table->insertRow(row);

        auto *typeItem =
            new QTableWidgetItem(item.value(QStringLiteral("material_type")).toString());
        typeItem->setData(Qt::UserRole, item.value(QStringLiteral("id")).toInt());
        m_table->setItem(row, 0, typeItem);
        m_table->setItem(row, 1, new QTableWidgetItem(
            item.value(QStringLiteral("manufacturer")).toString()));
        m_table->setItem(row, 2, new QTableWidgetItem(
            item.value(QStringLiteral("model_name")).toString()));
        m_table->setItem(row, 3, new QTableWidgetItem(
            item.value(QStringLiteral("serial_number")).toString()));
        m_table->setItem(row, 4, new QTableWidgetItem(
            item.value(QStringLiteral("capacity")).toString()));
        m_table->setItem(row, 5, new QTableWidgetItem(
            item.value(QStringLiteral("interface_type")).toString()));
        m_table->setItem(row, 6, new QTableWidgetItem(
            item.value(QStringLiteral("notes")).toString()));
    }

    if (items.isEmpty()) {
        m_availableLabel->setText(m_search->text().trimmed().isEmpty()
            ? QStringLiteral("Нет доступных позиций на складе для этого типа.")
            : QStringLiteral("По запросу ничего не найдено среди доступных позиций."));
    } else {
        m_availableLabel->setText(
            QStringLiteral("Доступно на складе: %1 поз.").arg(items.size()));
        if (keepId > 0)
            setItemSelected(keepId);
    }
    updateSelection();
}

void IssueFromStoreDialog::updateSelection()
{
    const int itemId = selectedItemId();
    if (itemId <= 0) {
        m_whatEdit->clear();
        m_issueButton->setEnabled(false);
        return;
    }
    const QVariantMap item = zipstore::itemById(itemId);
    m_whatEdit->setText(itemLabel(item));
    m_issueButton->setEnabled(
        item.value(QStringLiteral("status")).toString()
        == QLatin1String("available"));
}

void IssueFromStoreDialog::apply()
{
    const int itemId = selectedItemId();
    if (itemId <= 0)
        return;

    // Позицию могли выдать в другом окне, пока диалог был открыт.
    const QVariantMap item = zipstore::itemById(itemId);
    if (item.isEmpty()
        || item.value(QStringLiteral("status")).toString()
               != QLatin1String("available")) {
        QMessageBox::warning(this, QStringLiteral("Выдача со склада"),
                             QStringLiteral("Эта позиция уже недоступна - "
                                            "обновите список и выберите другую."));
        reloadItems();
        return;
    }

    zipstore::Issue issue;
    issue.itemId = itemId;
    issue.issuedTo = m_whereEdit->text().trimmed();
    issue.issueDate = m_dateEdit->date();
    issue.comments = m_commentEdit->text().trimmed();
    issue.equipmentId = m_equipmentId;

    QString componentId;
    if (!zipstore::issueItem(issue, &componentId)) {
        QMessageBox::critical(this, QStringLiteral("Выдача со склада"),
                              QStringLiteral("Не удалось оформить выдачу. "
                                             "Проверьте наличие позиции и "
                                             "журнал ошибок."));
        reloadItems();
        return;
    }

    m_createdComponentId = componentId;
    accept();
}

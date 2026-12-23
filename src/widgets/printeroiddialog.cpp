#include "printeroiddialog.h"

#include "database/db_utils.h"
#include "modules/printerstatus/printeroidstore.h"

#include <QAbstractItemView>
#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFont>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QSet>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QVBoxLayout>

#include <algorithm>

namespace {

enum Column {
    ColLabel = 0,
    ColRole,
    ColOid,
    ColMaxOid,
    ColUnit,
    ColInvert,
    ColEnabled,
    ColumnCount
};

QString roleKey(int type, int supplyClass, bool pageCounter)
{
    return QStringLiteral("%1|%2|%3")
        .arg(type)
        .arg(supplyClass)
        .arg(pageCounter ? QStringLiteral("page_counter")
                         : QStringLiteral("supply"));
}

void fillRoleCombo(QComboBox *combo, const PrinterOidRule &rule)
{
    combo->addItem(QStringLiteral("Тонер-картридж"), roleKey(21, 3, false));
    combo->addItem(QStringLiteral("Тонер"), roleKey(3, 3, false));
    combo->addItem(QStringLiteral("Барабан"), roleKey(9, 3, false));
    combo->addItem(QStringLiteral("Фьюзер"), roleKey(15, 3, false));
    combo->addItem(QStringLiteral("Бункер отработки"), roleKey(4, 4, false));
    combo->addItem(QStringLiteral("Девелопер"), roleKey(10, 3, false));
    combo->addItem(QStringLiteral("Чернила"), roleKey(5, 3, false));
    combo->addItem(QStringLiteral("Лента"), roleKey(7, 3, false));
    combo->addItem(QStringLiteral("Другой расходник"), roleKey(1, 3, false));
    combo->addItem(QStringLiteral("Счётчик страниц"),
                   roleKey(0, 0, true));

    const bool pageCounter = rule.role == QLatin1String("page_counter");
    const QString key = roleKey(rule.supplyType, rule.supplyClass, pageCounter);
    int index = combo->findData(key);
    if (index < 0) {
        combo->addItem(pageCounter
                           ? QStringLiteral("Счётчик страниц")
                           : PrinterSnmp::typeName(rule.supplyType),
                       key);
        index = combo->count() - 1;
    }
    combo->setCurrentIndex(index);
}

void fillUnitCombo(QComboBox *combo, const QString &unit)
{
    combo->addItem(QStringLiteral("%"), QStringLiteral("percent"));
    combo->addItem(QStringLiteral("абс."), QStringLiteral("absolute"));
    const int index = combo->findData(unit == QLatin1String("absolute")
                                          ? QStringLiteral("absolute")
                                          : QStringLiteral("percent"));
    combo->setCurrentIndex(index >= 0 ? index : 0);
}

QString itemText(const QTableWidget *table, int row, int column)
{
    const QTableWidgetItem *item = table->item(row, column);
    return item ? item->text().trimmed() : QString();
}

} // namespace

PrinterOidDialog::PrinterOidDialog(const QString &equipmentId, QWidget *parent)
    : QDialog(parent)
    , m_equipmentId(equipmentId)
{
    setupUi();
    loadRules();
}

void PrinterOidDialog::setupUi()
{
    setWindowTitle(QStringLiteral("\u2699 OID-профиль устройства"));
    resize(980, 540);

    auto *layout = new QVBoxLayout(this);

    m_contextLabel = new QLabel(this);
    QFont titleFont = m_contextLabel->font();
    titleFont.setBold(true);
    m_contextLabel->setFont(titleFont);

    const QString name = dbu::scalar(QStringLiteral(
        "SELECT COALESCE(NULLIF(TRIM(network_name), ''), "
        "                NULLIF(TRIM(model), ''), '') "
        "FROM equipment WHERE id = ?"), { m_equipmentId }).toString();
    m_contextLabel->setText(name.isEmpty()
        ? QStringLiteral("Устройство")
        : QStringLiteral("Устройство: %1").arg(name));
    layout->addWidget(m_contextLabel);

    auto *hint = new QLabel(
        QStringLiteral(
            "Правила нужны, если устройство не отдаёт стандартный Printer MIB "
            "или отдаёт его неполно. Указывайте полный OID экземпляра "
            "(с индексом), например 1.3.6.1.4.1.11.2.3.9.1.1.2.1.1.\n"
            "Если включено хотя бы одно правило расходника, стандартный обход "
            "Printer MIB не выполняется. Пустая таблица - стандартный опрос. "
            "Инверсия нужна, когда устройство отдаёт остаток, а не заполнение "
            "(обычно для бункера отработки)."),
        this);
    hint->setWordWrap(true);
    hint->setStyleSheet(QStringLiteral("color: #555;"));
    layout->addWidget(hint);

    m_table = new QTableWidget(this);
    m_table->setObjectName(QStringLiteral("printerOidTable"));
    m_table->setColumnCount(ColumnCount);
    m_table->setHorizontalHeaderLabels({
        QStringLiteral("Название"), QStringLiteral("Что это"),
        QStringLiteral("OID значения"), QStringLiteral("OID максимума"),
        QStringLiteral("Ед."), QStringLiteral("Инверсия"),
        QStringLiteral("Вкл.")
    });
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_table->setAlternatingRowColors(true);
    m_table->verticalHeader()->setVisible(false);
    m_table->horizontalHeader()->setSectionResizeMode(
        QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setSectionResizeMode(ColLabel,
                                                      QHeaderView::Stretch);
    m_table->horizontalHeader()->setSectionResizeMode(ColOid,
                                                      QHeaderView::Stretch);
    m_table->horizontalHeader()->setSectionResizeMode(ColMaxOid,
                                                      QHeaderView::Stretch);
    m_table->setMinimumHeight(260);
    layout->addWidget(m_table, 1);

    auto *buttons = new QHBoxLayout;
    auto *addBtn = new QPushButton(QStringLiteral("➕ Добавить"), this);
    addBtn->setObjectName(QStringLiteral("printerOidAddButton"));
    auto *removeBtn = new QPushButton(QStringLiteral("➖ Удалить"), this);
    removeBtn->setObjectName(QStringLiteral("printerOidRemoveButton"));
    buttons->addWidget(addBtn);
    buttons->addWidget(removeBtn);
    buttons->addStretch();
    layout->addLayout(buttons);

    auto *box = new QDialogButtonBox(QDialogButtonBox::Save
                                     | QDialogButtonBox::Cancel, this);
    box->button(QDialogButtonBox::Save)->setText(QStringLiteral("Сохранить"));
    box->button(QDialogButtonBox::Cancel)->setText(QStringLiteral("Отмена"));
    layout->addWidget(box);

    connect(addBtn, &QPushButton::clicked, this, &PrinterOidDialog::addRule);
    connect(removeBtn, &QPushButton::clicked,
            this, &PrinterOidDialog::removeSelected);
    connect(box, &QDialogButtonBox::accepted,
            this, &PrinterOidDialog::saveRules);
    connect(box, &QDialogButtonBox::rejected, this, &QDialog::reject);
}

void PrinterOidDialog::loadRules()
{
    m_table->setRowCount(0);
    const QVector<PrinterOidRule> rules = PrinterOidStore::load(m_equipmentId);
    for (const PrinterOidRule &rule : rules)
        addRuleRow(rule);
    if (m_table->rowCount() == 0)
        addRuleRow(PrinterOidRule());
}

void PrinterOidDialog::addRule()
{
    addRuleRow(PrinterOidRule());
    m_table->scrollToBottom();
}

void PrinterOidDialog::addRuleRow(const PrinterOidRule &rule)
{
    const int row = m_table->rowCount();
    m_table->insertRow(row);

    m_table->setItem(row, ColLabel, new QTableWidgetItem(rule.label));

    auto *role = new QComboBox(m_table);
    fillRoleCombo(role, rule);
    m_table->setCellWidget(row, ColRole, role);

    auto *oid = new QTableWidgetItem(rule.oid);
    oid->setToolTip(QStringLiteral(
        "Полный числовой OID экземпляра, например "
        "1.3.6.1.4.1.11.2.3.9.1.1.2.1.1"));
    m_table->setItem(row, ColOid, oid);

    m_table->setItem(row, ColMaxOid, new QTableWidgetItem(rule.maxOid));

    auto *unit = new QComboBox(m_table);
    fillUnitCombo(unit, rule.unit);
    m_table->setCellWidget(row, ColUnit, unit);

    auto *invert = new QCheckBox(m_table);
    invert->setChecked(rule.invert);
    invert->setToolTip(QStringLiteral(
        "Устройство отдаёт остаток, а не заполнение: процент будет "
        "пересчитан как 100 − значение."));
    m_table->setCellWidget(row, ColInvert, invert);

    auto *enabled = new QCheckBox(m_table);
    enabled->setChecked(rule.enabled);
    m_table->setCellWidget(row, ColEnabled, enabled);
}

PrinterOidRule PrinterOidDialog::ruleAt(int row) const
{
    PrinterOidRule rule;
    rule.label = itemText(m_table, row, ColLabel);
    rule.oid = itemText(m_table, row, ColOid);
    rule.maxOid = itemText(m_table, row, ColMaxOid);

    if (auto *role = qobject_cast<QComboBox *>(
            m_table->cellWidget(row, ColRole))) {
        const QStringList parts = role->currentData().toString()
                                      .split(QLatin1Char('|'));
        rule.supplyType = parts.value(0).toInt();
        rule.supplyClass = parts.value(1).toInt();
        rule.role = parts.value(2) == QLatin1String("page_counter")
            ? QStringLiteral("page_counter")
            : QStringLiteral("supply");
    }

    if (auto *unit = qobject_cast<QComboBox *>(
            m_table->cellWidget(row, ColUnit))) {
        rule.unit = unit->currentData().toString();
    }
    if (auto *invert = qobject_cast<QCheckBox *>(
            m_table->cellWidget(row, ColInvert))) {
        rule.invert = invert->isChecked();
    }
    if (auto *enabled = qobject_cast<QCheckBox *>(
            m_table->cellWidget(row, ColEnabled))) {
        rule.enabled = enabled->isChecked();
    }
    rule.sortOrder = row;
    return rule;
}

void PrinterOidDialog::removeSelected()
{
    QSet<int> selected;
    for (const QTableWidgetItem *item : m_table->selectedItems())
        selected.insert(item->row());
    if (selected.isEmpty() && m_table->currentRow() >= 0)
        selected.insert(m_table->currentRow());

    QList<int> rows = selected.values();
    std::sort(rows.begin(), rows.end(), std::greater<int>());
    for (int row : rows)
        m_table->removeRow(row);
}

void PrinterOidDialog::saveRules()
{
    QVector<PrinterOidRule> rules;
    for (int row = 0; row < m_table->rowCount(); ++row) {
        const QString oidText = itemText(m_table, row, ColOid);
        const QString label = itemText(m_table, row, ColLabel);
        if (oidText.isEmpty() && label.isEmpty())
            continue;

        PrinterOidRule rule = ruleAt(row);
        rule.oid = PrinterSnmp::normalizeOid(oidText);
        if (rule.oid.isEmpty()) {
            QMessageBox::warning(this, QStringLiteral("OID"),
                QStringLiteral("Строка %1: укажите корректный числовой OID.")
                    .arg(row + 1));
            m_table->setCurrentCell(row, ColOid);
            return;
        }
        if (rule.unit == QLatin1String("absolute")
            && !rule.maxOid.trimmed().isEmpty()) {
            rule.maxOid = PrinterSnmp::normalizeOid(rule.maxOid);
            if (rule.maxOid.isEmpty()) {
                QMessageBox::warning(this, QStringLiteral("OID"),
                    QStringLiteral("Строка %1: OID максимума имеет "
                                   "неверный формат.").arg(row + 1));
                m_table->setCurrentCell(row, ColMaxOid);
                return;
            }
        } else {
            rule.maxOid.clear();
        }
        rules.append(rule);
    }

    QString error;
    if (!PrinterOidStore::save(m_equipmentId, rules, &error)) {
        QMessageBox::critical(this, QStringLiteral("OID-профиль"),
            error.isEmpty()
                ? QStringLiteral("Не удалось сохранить OID-правила.")
                : error);
        return;
    }
    accept();
}

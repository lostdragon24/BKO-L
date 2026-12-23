#include "maintenancedialog.h"
#include "maintenanceeditdialog.h"
#include "modules/printing/printpreview.h"   // этап 14А: График ППР…

#include "database/db_utils.h"
#include "database/databasemanager.h"

#include <QCheckBox>
#include <QColor>
#include <QComboBox>
#include <QDateEdit>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFile>
#include <QFileDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QStringConverter>
#include <QTabWidget>
#include <QTableWidget>
#include <QTextStream>
#include <QVBoxLayout>
#include "database/dbquery.h"

namespace {

// Экранирование поля для CSV (разделитель ;).
QString csvField(const QString& value)
{
    QString s = value;
    s.replace(QLatin1Char('"'), QStringLiteral("\"\""));
    s.replace(QLatin1Char('\n'), QLatin1Char(' '));
    s.replace(QLatin1Char('\r'), QLatin1Char(' '));
    return QLatin1Char('"') + s + QLatin1Char('"');
}

// SQL-выражение "модель (инв. номер)" для оборудования.
QString equipmentExpr(const QString& alias)
{
    // Этап 21 (доработка): имя = сетевое имя -> псевдоним -> модель
    // (у самосборной техники модели нет, сетевое имя/псевдоним
    // обязательны); инвентарный номер - в скобках, как раньше.
    const QString p = alias.isEmpty() ? QString() : alias + QLatin1Char('.');
    return QStringLiteral(
        "TRIM(COALESCE(NULLIF(TRIM(%1network_name),''), "
        "     NULLIF(TRIM(%1alias),''), NULLIF(TRIM(%1model),''), '') || "
        "CASE WHEN COALESCE(%1inventory_number,'') <> '' "
        "THEN ' (' || %1inventory_number || ')' ELSE '' END)")
        .arg(p);
}

} // namespace

MaintenanceDialog::MaintenanceDialog(QWidget* parent)
    : QDialog(parent)
{
    setWindowTitle(QStringLiteral("Техническое обслуживание (ТО/ППР)"));
    resize(1024, 640);

    setupUi();

    refreshMaintenance();
    refreshPlan();
    refreshReminders();
}

void MaintenanceDialog::setupUi()
{
    m_tabs = new QTabWidget(this);
    m_tabs->addTab(buildMaintenanceTab(), QStringLiteral("Обслуживание"));
    m_tabs->addTab(buildPlanTab(), QStringLiteral("План ППР"));
    m_tabs->addTab(buildRemindersTab(), QStringLiteral("Напоминания"));

    auto* closeBox = new QDialogButtonBox(QDialogButtonBox::Close, this);
    closeBox->button(QDialogButtonBox::Close)->setText(QStringLiteral("Закрыть"));
    connect(closeBox, &QDialogButtonBox::rejected, this, &QDialog::accept);

    auto* layout = new QVBoxLayout(this);
    layout->addWidget(m_tabs);
    layout->addWidget(closeBox);
}

// ---------------------------------------------------------------------------
//  Вкладка 1: глобальный реестр ТО
// ---------------------------------------------------------------------------
QWidget* MaintenanceDialog::buildMaintenanceTab()
{
    auto* page = new QWidget(this);
    auto* layout = new QVBoxLayout(page);

    // --- Панель фильтров ---
    auto* filterRow = new QHBoxLayout;
    filterRow->addWidget(new QLabel(QStringLiteral("Поиск:"), page));
    m_searchEdit = new QLineEdit(page);
    m_searchEdit->setPlaceholderText(QStringLiteral("тип ТО, описание работ, оборудование..."));
    m_searchEdit->setClearButtonEnabled(true);
    filterRow->addWidget(m_searchEdit, 1);

    filterRow->addWidget(new QLabel(QStringLiteral("Оборудование:"), page));
    m_equipmentFilter = new QComboBox(page);
    m_equipmentFilter->setMinimumWidth(220);
    filterRow->addWidget(m_equipmentFilter, 1);

    m_onlyOpenCheck = new QCheckBox(QStringLiteral("Только невыполненные"), page);
    filterRow->addWidget(m_onlyOpenCheck);
    layout->addLayout(filterRow);

    // --- Период ---
    auto* periodRow = new QHBoxLayout;
    m_periodCheck = new QCheckBox(QStringLiteral("Период:"), page);
    periodRow->addWidget(m_periodCheck);
    periodRow->addWidget(new QLabel(QStringLiteral("с"), page));
    m_dateFrom = new QDateEdit(QDate::currentDate().addYears(-1), page);
    m_dateFrom->setCalendarPopup(true);
    m_dateFrom->setDisplayFormat(QStringLiteral("dd.MM.yyyy"));
    m_dateFrom->setEnabled(false);
    periodRow->addWidget(m_dateFrom);
    periodRow->addWidget(new QLabel(QStringLiteral("по"), page));
    m_dateTo = new QDateEdit(QDate::currentDate().addYears(1), page);
    m_dateTo->setCalendarPopup(true);
    m_dateTo->setDisplayFormat(QStringLiteral("dd.MM.yyyy"));
    m_dateTo->setEnabled(false);
    periodRow->addWidget(m_dateTo);
    periodRow->addStretch(1);

    auto* applyBtn = new QPushButton(QStringLiteral("Применить"), page);
    periodRow->addWidget(applyBtn);
    layout->addLayout(periodRow);

    // --- Таблица ---
    m_maintenanceTable = new QTableWidget(page);
    m_maintenanceTable->setColumnCount(8);
    m_maintenanceTable->setHorizontalHeaderLabels({
        QStringLiteral("Оборудование"),
        QStringLiteral("Дата"),
        QStringLiteral("Тип ТО"),
        QStringLiteral("Описание работ"),
        QStringLiteral("Ответственный"),
        QStringLiteral("Дата завершения"),
        QStringLiteral("Стоимость"),
        QStringLiteral("Статус")
    });
    m_maintenanceTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_maintenanceTable->setSelectionMode(QAbstractItemView::SingleSelection);
    m_maintenanceTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_maintenanceTable->verticalHeader()->setVisible(false);
    m_maintenanceTable->horizontalHeader()->setStretchLastSection(true);
    layout->addWidget(m_maintenanceTable, 1);

    // --- Кнопки ---
    auto* buttons = new QHBoxLayout;
    auto* addBtn    = new QPushButton(QStringLiteral("Добавить"), page);
    auto* editBtn   = new QPushButton(QStringLiteral("Редактировать"), page);
    auto* delBtn    = new QPushButton(QStringLiteral("Удалить"), page);
    auto* refreshBtn= new QPushButton(QStringLiteral("Обновить"), page);
    auto* exportBtn = new QPushButton(QStringLiteral("Экспорт в CSV"), page);
    buttons->addWidget(addBtn);
    buttons->addWidget(editBtn);
    buttons->addWidget(delBtn);
    buttons->addWidget(refreshBtn);
    buttons->addStretch(1);
    buttons->addWidget(exportBtn);
    layout->addLayout(buttons);

    // --- Сигналы ---
    connect(addBtn, &QPushButton::clicked, this, &MaintenanceDialog::onAddMaintenance);
    connect(editBtn, &QPushButton::clicked, this, &MaintenanceDialog::onEditMaintenance);
    connect(delBtn, &QPushButton::clicked, this, &MaintenanceDialog::onDeleteMaintenance);
    connect(refreshBtn, &QPushButton::clicked, this, &MaintenanceDialog::onApplyFilters);
    connect(exportBtn, &QPushButton::clicked, this, &MaintenanceDialog::exportActiveTableToCsv);
    connect(applyBtn, &QPushButton::clicked, this, &MaintenanceDialog::onApplyFilters);

    connect(m_searchEdit, &QLineEdit::textChanged, this, &MaintenanceDialog::onApplyFilters);
    connect(m_equipmentFilter, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &MaintenanceDialog::onApplyFilters);
    connect(m_onlyOpenCheck, &QCheckBox::toggled, this, &MaintenanceDialog::onApplyFilters);
    connect(m_periodCheck, &QCheckBox::toggled, this, [this](bool on) {
        m_dateFrom->setEnabled(on);
        m_dateTo->setEnabled(on);
        onApplyFilters();
    });
    connect(m_dateFrom, &QDateEdit::dateChanged, this, &MaintenanceDialog::onApplyFilters);
    connect(m_dateTo, &QDateEdit::dateChanged, this, &MaintenanceDialog::onApplyFilters);
    connect(m_maintenanceTable, &QTableWidget::cellDoubleClicked,
            this, &MaintenanceDialog::onMaintenanceDoubleClicked);

    return page;
}

void MaintenanceDialog::refreshMaintenance()
{
    // Фильтр по оборудованию подготавливаем один раз
    if (m_equipmentFilter->count() == 0) {
        const QSignalBlocker blocker(m_equipmentFilter);
        dbu::fillCombo(m_equipmentFilter,
            QStringLiteral("SELECT id, %1 FROM equipment ORDER BY 2")
                .arg(equipmentExpr(QString())),
            {}, QStringLiteral("Все оборудование"));
    }

    QString sql = QStringLiteral(
        "SELECT m.id, %1 AS eq, m.date, m.type, m.work_description, "
        "COALESCE(rp.name,'') AS resp, m.completion_date, m.cost, "
        "COALESCE(m.is_completed,0) AS done "
        "FROM maintenance m "
        "LEFT JOIN equipment e ON e.id = m.equipment_id "
        "LEFT JOIN responsible_persons rp ON rp.id = m.responsible_id "
        "WHERE 1=1").arg(equipmentExpr(QStringLiteral("e")));

    QVariantList bind;

    const QString search = m_searchEdit ? m_searchEdit->text().trimmed() : QString();
    if (!search.isEmpty()) {
        sql += QStringLiteral(" AND (m.type LIKE ? OR m.work_description LIKE ? "
                              "OR e.model LIKE ? OR e.network_name LIKE ? "
                              "OR e.alias LIKE ? OR e.inventory_number LIKE ?)");
        const QString like = QStringLiteral("%") + search + QStringLiteral("%");
        bind << like << like << like << like << like << like;
    }

    const QString eqId = m_equipmentFilter ? m_equipmentFilter->currentData().toString() : QString();
    if (!eqId.isEmpty()) {
        sql += QStringLiteral(" AND m.equipment_id = ?");
        bind << eqId;
    }

    if (m_onlyOpenCheck && m_onlyOpenCheck->isChecked()) {
        sql += QStringLiteral(" AND COALESCE(m.is_completed,0) = 0");
    }

    if (m_periodCheck && m_periodCheck->isChecked()) {
        sql += QStringLiteral(" AND m.date >= ? AND m.date <= ?");
        bind << m_dateFrom->date().toString(Qt::ISODate)
             << m_dateTo->date().toString(Qt::ISODate);
    }

    sql += QStringLiteral(" ORDER BY m.date DESC, m.id DESC");

    DbQuery q = dbu::select(sql, bind);

    m_maintenanceTable->setRowCount(0);
    const QDate today = QDate::currentDate();
    int row = 0;
    while (q.next()) {
        const bool done = q.value(8).toBool();
        const QDate mdate = q.value(2).toDate();
        const bool overdue = !done && mdate.isValid() && mdate < today;

        m_maintenanceTable->insertRow(row);

        auto setItem = [&](int col, const QString& text) {
            auto* item = new QTableWidgetItem(text);
            if (done) {
                item->setBackground(QColor(212, 237, 218));   // зелёный - выполнено
            } else {
                item->setBackground(QColor(248, 215, 218));   // красный - не выполнено
                if (overdue)
                    item->setForeground(QColor(160, 0, 0));
            }
            m_maintenanceTable->setItem(row, col, item);
        };

        setItem(0, q.value(1).toString());
        setItem(1, mdate.isValid() ? mdate.toString(QStringLiteral("dd.MM.yyyy")) : QString());
        setItem(2, q.value(3).toString());
        setItem(3, q.value(4).toString());
        setItem(4, q.value(5).toString());
        setItem(5, q.value(6).toDate().isValid()
                        ? q.value(6).toDate().toString(QStringLiteral("dd.MM.yyyy"))
                        : QString());
        setItem(6, QString::number(q.value(7).toDouble(), 'f', 2));
        setItem(7, done ? QStringLiteral("Выполнено") : QStringLiteral("Не выполнено"));

        // id сохраняем в user-data каждой ячейки строки (для удобства выборки)
        for (int c = 0; c < 8; ++c)
            m_maintenanceTable->item(row, c)->setData(Qt::UserRole, q.value(0).toString());

        ++row;
    }

    m_maintenanceTable->resizeColumnsToContents();
    m_maintenanceTable->horizontalHeader()->setStretchLastSection(true);
}

void MaintenanceDialog::onApplyFilters()
{
    refreshMaintenance();
}

void MaintenanceDialog::onAddMaintenance()
{
    const QString eqId = m_equipmentFilter ? m_equipmentFilter->currentData().toString() : QString();
    MaintenanceEditDialog dlg(eqId, QString(), this);
    if (dlg.exec() == QDialog::Accepted)
        refreshMaintenance();
}

void MaintenanceDialog::onEditMaintenance()
{
    const int row = m_maintenanceTable->currentRow();
    if (row < 0) {
        QMessageBox::information(this, QStringLiteral("Редактирование"),
                                 QStringLiteral("Выберите запись для редактирования."));
        return;
    }

    const QString id = m_maintenanceTable->item(row, 0)->data(Qt::UserRole).toString();
    const QString eqId = dbu::scalar(QStringLiteral("SELECT equipment_id FROM maintenance WHERE id=?"),
                                     { id }).toString();

    MaintenanceEditDialog dlg(eqId, id, this);
    if (dlg.exec() == QDialog::Accepted)
        refreshMaintenance();
}

void MaintenanceDialog::onDeleteMaintenance()
{
    const int row = m_maintenanceTable->currentRow();
    if (row < 0) {
        QMessageBox::information(this, QStringLiteral("Удаление"),
                                 QStringLiteral("Выберите запись для удаления."));
        return;
    }

    const QString id = m_maintenanceTable->item(row, 0)->data(Qt::UserRole).toString();
    if (QMessageBox::question(this, QStringLiteral("Удаление"),
            QStringLiteral("Удалить выбранную запись ТО?"),
            QMessageBox::Yes | QMessageBox::No) != QMessageBox::Yes)
        return;

    if (dbu::execute(QStringLiteral("DELETE FROM maintenance WHERE id=?"), { id })) {
        DatabaseManager::instance().logAction(QStringLiteral("delete"),
            QStringLiteral("maintenance"), id, QStringLiteral("Удаление записи ТО"));
        refreshMaintenance();
    } else {
        showError(QStringLiteral("Не удалось удалить запись ТО."));
    }
}

void MaintenanceDialog::onMaintenanceDoubleClicked(int row, int column)
{
    Q_UNUSED(row);
    Q_UNUSED(column);
    onEditMaintenance();
}

// ---------------------------------------------------------------------------
//  Вкладка 2: план ППР (maintenance_plan)
// ---------------------------------------------------------------------------
QWidget* MaintenanceDialog::buildPlanTab()
{
    auto* page = new QWidget(this);
    auto* layout = new QVBoxLayout(page);

    layout->addWidget(new QLabel(QStringLiteral("План планово-предупредительных ремонтов (ППР)"), page));

    // --- Фильтр по году (этап 14А, не breaking) ---
    auto* filterRow = new QHBoxLayout;
    filterRow->addWidget(new QLabel(QStringLiteral("Год:"), page));
    m_planYearCombo = new QComboBox(page);
    const int baseYear = QDate::currentDate().year();
    for (int y = 0; y <= 10; ++y)
        m_planYearCombo->addItem(QString::number(baseYear + y));
    filterRow->addWidget(m_planYearCombo);
    m_planAllYears = new QCheckBox(QStringLiteral("все годы"), page);
    filterRow->addWidget(m_planAllYears);
    auto* yearRefreshBtn = new QPushButton(QStringLiteral("🔄 Обновить"), page);
    filterRow->addWidget(yearRefreshBtn);
    auto* graphBtn = new QPushButton(QStringLiteral("🖨 График..."), page);
    filterRow->addWidget(graphBtn);
    filterRow->addStretch(1);
    layout->addLayout(filterRow);

    m_planTable = new QTableWidget(page);
    m_planTable->setColumnCount(6);
    m_planTable->setHorizontalHeaderLabels({
        QStringLiteral("Оборудование"),
        QStringLiteral("Тип ТО"),
        QStringLiteral("Дата ТО"),
        QStringLiteral("Квартал"),
        QStringLiteral("Год"),
        QStringLiteral("Примечания")
    });
    m_planTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_planTable->setSelectionMode(QAbstractItemView::SingleSelection);
    m_planTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_planTable->verticalHeader()->setVisible(false);
    m_planTable->horizontalHeader()->setStretchLastSection(true);
    layout->addWidget(m_planTable, 1);

    auto* buttons = new QHBoxLayout;
    auto* addBtn    = new QPushButton(QStringLiteral("Добавить"), page);
    auto* delBtn    = new QPushButton(QStringLiteral("Удалить"), page);
    auto* refreshBtn= new QPushButton(QStringLiteral("Обновить"), page);
    buttons->addWidget(addBtn);
    buttons->addWidget(delBtn);
    buttons->addWidget(refreshBtn);
    buttons->addStretch(1);
    layout->addLayout(buttons);

    connect(addBtn, &QPushButton::clicked, this, &MaintenanceDialog::onAddPlan);
    connect(delBtn, &QPushButton::clicked, this, &MaintenanceDialog::onDeletePlan);
    connect(refreshBtn, &QPushButton::clicked, this, &MaintenanceDialog::refreshPlan);
    connect(m_planYearCombo, &QComboBox::currentIndexChanged,
            this, &MaintenanceDialog::refreshPlan);
    connect(m_planAllYears, &QCheckBox::toggled,
            this, &MaintenanceDialog::refreshPlan);
    connect(yearRefreshBtn, &QPushButton::clicked, this, &MaintenanceDialog::refreshPlan);
    connect(graphBtn, &QPushButton::clicked, this, &MaintenanceDialog::onPlanGraph);

    return page;
}

void MaintenanceDialog::refreshPlan()
{
    // Этап 21 (доработка п.3): в отчёте видны ДАТЫ ТО (plan_date,
    // миграция 18), а не только кварталы.
    QString sql = QStringLiteral(
        "SELECT p.id, %1 AS eq, p.tip_to, p.plan_date, p.kvartal, "
        "       p.year, p.notes "
        "FROM maintenance_plan p "
        "LEFT JOIN equipment e ON e.id = p.equipment_id")
        .arg(equipmentExpr(QStringLiteral("e")));
    QVariantList bind;

    // Фильтр по году (этап 14А): чекбокс все годы снимает ограничение.
    if (m_planAllYears && !m_planAllYears->isChecked() && m_planYearCombo) {
        sql += QStringLiteral(" WHERE p.year = ?");
        bind << m_planYearCombo->currentText();
    }

    sql += QStringLiteral(" ORDER BY p.year DESC, p.kvartal DESC, eq");

    DbQuery q = dbu::select(sql, bind);

    m_planTable->setRowCount(0);
    int row = 0;
    while (q.next()) {
        m_planTable->insertRow(row);
        auto* idItem = new QTableWidgetItem(q.value(1).toString());
        idItem->setData(Qt::UserRole, q.value(0).toString());
        m_planTable->setItem(row, 0, idItem);
        m_planTable->setItem(row, 1, new QTableWidgetItem(q.value(2).toString()));
        // Дата ТО: из plan_date; для старых строк (только notes) -
        // разбор Дата ТО: dd.MM.yyyy.
        const QDate planDate = q.value(3).toDate();
        QString dateText;
        if (planDate.isValid())
            dateText = planDate.toString(QStringLiteral("dd.MM.yyyy"));
        else {
            const QString notes0 = q.value(6).toString();
            if (notes0.startsWith(QStringLiteral("Дата ТО: ")))
                dateText = notes0.mid(8).section(' ', 0, 0).trimmed();
        }
        m_planTable->setItem(row, 2, new QTableWidgetItem(dateText));
        m_planTable->setItem(row, 3, new QTableWidgetItem(q.value(4).toString()));
        m_planTable->setItem(row, 4, new QTableWidgetItem(q.value(5).toString()));
        m_planTable->setItem(row, 5, new QTableWidgetItem(q.value(6).toString()));
        ++row;
    }
    m_planTable->resizeColumnsToContents();
}

void MaintenanceDialog::onAddPlan()
{
    // Небольшой диалог добавления строки плана
    QDialog dlg(this);
    dlg.setWindowTitle(QStringLiteral("Строка плана ППР"));
    auto* form = new QFormLayout;

    auto* eqCombo = new QComboBox(&dlg);
    dbu::fillCombo(eqCombo,
        QStringLiteral("SELECT id, %1 FROM equipment ORDER BY 2").arg(equipmentExpr(QString())),
        {}, QStringLiteral("- не указано -"));

    auto* typeCombo = new QComboBox(&dlg);
    typeCombo->setEditable(true);
    DbQuery tq = dbu::select(QStringLiteral(
        "SELECT name FROM dictionaries WHERE dict_type='tip_to' "
        "AND COALESCE(is_archived,0)=0 ORDER BY name"));
    while (tq.next())
        typeCombo->addItem(tq.value(0).toString());

    auto* kvartalCombo = new QComboBox(&dlg);
    kvartalCombo->addItems({ QStringLiteral("1"), QStringLiteral("2"),
                             QStringLiteral("3"), QStringLiteral("4") });

    auto* yearCombo = new QComboBox(&dlg);
    const int baseYear = QDate::currentDate().year();
    for (int y = 0; y <= 10; ++y)
        yearCombo->addItem(QString::number(baseYear + y));

    auto* notesEdit = new QPlainTextEdit(&dlg);
    notesEdit->setMinimumHeight(60);

    form->addRow(QStringLiteral("Оборудование:"), eqCombo);
    form->addRow(QStringLiteral("Тип ТО:"), typeCombo);
    form->addRow(QStringLiteral("Квартал:"), kvartalCombo);
    form->addRow(QStringLiteral("Год:"), yearCombo);
    form->addRow(QStringLiteral("Примечания:"), notesEdit);

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
    buttons->button(QDialogButtonBox::Ok)->setText(QStringLiteral("Добавить"));
    buttons->button(QDialogButtonBox::Cancel)->setText(QStringLiteral("Отмена"));
    connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);

    auto* vbox = new QVBoxLayout(&dlg);
    vbox->addLayout(form);
    vbox->addWidget(buttons);

    if (dlg.exec() != QDialog::Accepted)
        return;

    const QString id = dbu::uuid();
    const QVariant eqId = eqCombo->currentData().toString().isEmpty()
        ? QVariant()
        : QVariant(eqCombo->currentData().toString());

    if (dbu::execute(QStringLiteral(
            "INSERT INTO maintenance_plan (id, equipment_id, tip_to, kvartal, year, notes) "
            "VALUES (?,?,?,?,?,?)"),
            { id, eqId, typeCombo->currentText().trimmed(),
              kvartalCombo->currentText(), yearCombo->currentText(),
              notesEdit->toPlainText() })) {
        DatabaseManager::instance().logAction(QStringLiteral("create"),
            QStringLiteral("maintenance_plan"), id, QStringLiteral("Строка плана ППР"));
        refreshPlan();
    } else {
        showError(QStringLiteral("Не удалось добавить строку плана ППР."));
    }
}

void MaintenanceDialog::onDeletePlan()
{
    const int row = m_planTable->currentRow();
    if (row < 0) {
        QMessageBox::information(this, QStringLiteral("Удаление"),
                                 QStringLiteral("Выберите строку плана для удаления."));
        return;
    }

    const QString id = m_planTable->item(row, 0)->data(Qt::UserRole).toString();
    if (QMessageBox::question(this, QStringLiteral("Удаление"),
            QStringLiteral("Удалить выбранную строку плана ППР?"),
            QMessageBox::Yes | QMessageBox::No) != QMessageBox::Yes)
        return;

    if (dbu::execute(QStringLiteral("DELETE FROM maintenance_plan WHERE id=?"), { id })) {
        DatabaseManager::instance().logAction(QStringLiteral("delete"),
            QStringLiteral("maintenance_plan"), id, QStringLiteral("Удаление строки плана ППР"));
        refreshPlan();
    } else {
        showError(QStringLiteral("Не удалось удалить строку плана ППР."));
    }
}

// Этап 14А: График ППР на год - HTML-отчёт по выбранному году фильтра.
void MaintenanceDialog::onPlanGraph()
{
    const QString year = m_planYearCombo ? m_planYearCombo->currentText() : QString();
    QString err;
    const QString html = DocumentGenerator::pprSchedule(year, &err);
    if (!err.isEmpty()) {
        showError(err);
        return;
    }
    PrintPreviewDialog dlg(QStringLiteral("График ППР на %1 год").arg(year), html, this);
    dlg.exec();
}

// ---------------------------------------------------------------------------
//  Вкладка 3: напоминания (reminders)
// ---------------------------------------------------------------------------
QWidget* MaintenanceDialog::buildRemindersTab()
{
    auto* page = new QWidget(this);
    auto* layout = new QVBoxLayout(page);

    layout->addWidget(new QLabel(QStringLiteral("Напоминания о необходимости обслуживания"), page));

    m_remindersTable = new QTableWidget(page);
    m_remindersTable->setColumnCount(5);
    m_remindersTable->setHorizontalHeaderLabels({
        QStringLiteral("Название"),
        QStringLiteral("Срок"),
        QStringLiteral("Оборудование"),
        QStringLiteral("Ответственный"),
        QStringLiteral("Статус")
    });
    m_remindersTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_remindersTable->setSelectionMode(QAbstractItemView::SingleSelection);
    m_remindersTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_remindersTable->verticalHeader()->setVisible(false);
    m_remindersTable->horizontalHeader()->setStretchLastSection(true);
    layout->addWidget(m_remindersTable, 1);

    auto* buttons = new QHBoxLayout;
    auto* addBtn     = new QPushButton(QStringLiteral("Добавить"), page);
    auto* toggleBtn  = new QPushButton(QStringLiteral("Отметить выполненным"), page);
    auto* delBtn     = new QPushButton(QStringLiteral("Удалить"), page);
    auto* refreshBtn = new QPushButton(QStringLiteral("Обновить"), page);
    buttons->addWidget(addBtn);
    buttons->addWidget(toggleBtn);
    buttons->addWidget(delBtn);
    buttons->addWidget(refreshBtn);
    buttons->addStretch(1);
    layout->addLayout(buttons);

    connect(addBtn, &QPushButton::clicked, this, &MaintenanceDialog::onAddReminder);
    connect(toggleBtn, &QPushButton::clicked, this, &MaintenanceDialog::onToggleReminderDone);
    connect(delBtn, &QPushButton::clicked, this, &MaintenanceDialog::onDeleteReminder);
    connect(refreshBtn, &QPushButton::clicked, this, &MaintenanceDialog::refreshReminders);

    return page;
}

void MaintenanceDialog::refreshReminders()
{
    DbQuery q = dbu::select(QStringLiteral(
        "SELECT r.id, r.title, r.due_date, %1 AS eq, COALESCE(rp.name,'') AS resp, "
        "COALESCE(r.is_done,0) AS done "
        "FROM reminders r "
        "LEFT JOIN equipment e ON e.id = r.equipment_id "
        "LEFT JOIN responsible_persons rp ON rp.id = r.responsible_id "
        "ORDER BY COALESCE(r.is_done,0), r.due_date")
        .arg(equipmentExpr(QStringLiteral("e"))));

    m_remindersTable->setRowCount(0);
    int row = 0;
    const QDate today = QDate::currentDate();
    while (q.next()) {
        const bool done = q.value(5).toBool();
        const QDate due = q.value(2).toDate();

        m_remindersTable->insertRow(row);
        auto* idItem = new QTableWidgetItem(q.value(1).toString());
        idItem->setData(Qt::UserRole, q.value(0).toString());
        m_remindersTable->setItem(row, 0, idItem);

        auto setItem = [&](int col, const QString& text) {
            auto* item = new QTableWidgetItem(text);
            if (done)
                item->setBackground(QColor(212, 237, 218));
            else if (due.isValid() && due < today)
                item->setBackground(QColor(248, 215, 218));   // просрочено - красный
            m_remindersTable->setItem(row, col, item);
        };

        setItem(1, due.isValid() ? due.toString(QStringLiteral("dd.MM.yyyy")) : QString());
        setItem(2, q.value(3).toString());
        setItem(3, q.value(4).toString());
        setItem(4, done ? QStringLiteral("Выполнено") : QStringLiteral("Активно"));
        ++row;
    }
    m_remindersTable->resizeColumnsToContents();
}

void MaintenanceDialog::onAddReminder()
{
    QDialog dlg(this);
    dlg.setWindowTitle(QStringLiteral("Новое напоминание"));
    auto* form = new QFormLayout;

    auto* titleEdit = new QLineEdit(&dlg);
    auto* dueEdit = new QDateEdit(QDate::currentDate().addDays(1), &dlg);
    dueEdit->setCalendarPopup(true);
    dueEdit->setDisplayFormat(QStringLiteral("dd.MM.yyyy"));

    auto* eqCombo = new QComboBox(&dlg);
    dbu::fillCombo(eqCombo,
        QStringLiteral("SELECT id, %1 FROM equipment ORDER BY 2").arg(equipmentExpr(QString())),
        {}, QStringLiteral("- не указано -"));

    auto* respCombo = new QComboBox(&dlg);
    dbu::fillCombo(respCombo,
        QStringLiteral("SELECT id, name FROM responsible_persons ORDER BY name"),
        {}, QStringLiteral("- не указан -"));

    auto* doneCheck = new QCheckBox(QStringLiteral("Выполнено"), &dlg);

    form->addRow(QStringLiteral("Название:"), titleEdit);
    form->addRow(QStringLiteral("Срок:"), dueEdit);
    form->addRow(QStringLiteral("Оборудование:"), eqCombo);
    form->addRow(QStringLiteral("Ответственный:"), respCombo);
    form->addRow(QString(), doneCheck);

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
    buttons->button(QDialogButtonBox::Ok)->setText(QStringLiteral("Добавить"));
    buttons->button(QDialogButtonBox::Cancel)->setText(QStringLiteral("Отмена"));
    connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);

    auto* vbox = new QVBoxLayout(&dlg);
    vbox->addLayout(form);
    vbox->addWidget(buttons);

    if (dlg.exec() != QDialog::Accepted)
        return;

    const QString title = titleEdit->text().trimmed();
    if (title.isEmpty()) {
        showError(QStringLiteral("Укажите название напоминания."));
        return;
    }

    const QString id = dbu::uuid();
    const QVariant eqId = eqCombo->currentData().toString().isEmpty()
        ? QVariant()
        : QVariant(eqCombo->currentData().toString());
    const QVariant respId = respCombo->currentData().toString().isEmpty()
        ? QVariant()
        : QVariant(respCombo->currentData().toString());

    if (dbu::execute(QStringLiteral(
            "INSERT INTO reminders (id, title, due_date, equipment_id, "
            "responsible_id, is_done) VALUES (?,?,?,?,?,?)"),
            { id, title, dueEdit->date().toString(Qt::ISODate), eqId,
              respId, doneCheck->isChecked() ? 1 : 0 })) {
        DatabaseManager::instance().logAction(QStringLiteral("create"),
            QStringLiteral("reminder"), id, title);
        refreshReminders();
    } else {
        showError(QStringLiteral("Не удалось добавить напоминание."));
    }
}

void MaintenanceDialog::onToggleReminderDone()
{
    const int row = m_remindersTable->currentRow();
    if (row < 0) {
        QMessageBox::information(this, QStringLiteral("Напоминания"),
                                 QStringLiteral("Выберите напоминание."));
        return;
    }

    const QString id = m_remindersTable->item(row, 0)->data(Qt::UserRole).toString();
    const bool done = dbu::scalar(QStringLiteral("SELECT COALESCE(is_done,0) FROM reminders WHERE id=?"),
                                  { id }).toBool();

    if (dbu::execute(QStringLiteral("UPDATE reminders SET is_done=? WHERE id=?"),
                     { done ? 0 : 1, id })) {
        DatabaseManager::instance().logAction(QStringLiteral("update"),
            QStringLiteral("reminder"), id,
            done ? QStringLiteral("Снята отметка выполнения")
                 : QStringLiteral("Отмечено выполненным"));
        refreshReminders();
    } else {
        showError(QStringLiteral("Не удалось изменить статус напоминания."));
    }
}

void MaintenanceDialog::onDeleteReminder()
{
    const int row = m_remindersTable->currentRow();
    if (row < 0) {
        QMessageBox::information(this, QStringLiteral("Удаление"),
                                 QStringLiteral("Выберите напоминание для удаления."));
        return;
    }

    const QString id = m_remindersTable->item(row, 0)->data(Qt::UserRole).toString();
    if (QMessageBox::question(this, QStringLiteral("Удаление"),
            QStringLiteral("Удалить выбранное напоминание?"),
            QMessageBox::Yes | QMessageBox::No) != QMessageBox::Yes)
        return;

    if (dbu::execute(QStringLiteral("DELETE FROM reminders WHERE id=?"), { id })) {
        DatabaseManager::instance().logAction(QStringLiteral("delete"),
            QStringLiteral("reminder"), id, QStringLiteral("Удаление напоминания"));
        refreshReminders();
    } else {
        showError(QStringLiteral("Не удалось удалить напоминание."));
    }
}

// ---------------------------------------------------------------------------
//  Экспорт активной вкладки в CSV
// ---------------------------------------------------------------------------
void MaintenanceDialog::exportActiveTableToCsv()
{
    QTableWidget* table = nullptr;
    switch (m_tabs->currentIndex()) {
        case 0: table = m_maintenanceTable; break;
        case 1: table = m_planTable;        break;
        case 2: table = m_remindersTable;   break;
        default: break;
    }
    if (!table || table->rowCount() == 0) {
        QMessageBox::information(this, QStringLiteral("Экспорт"),
                                 QStringLiteral("Нет данных для экспорта."));
        return;
    }

    const QString path = QFileDialog::getSaveFileName(this,
        QStringLiteral("Экспорт в CSV"), QStringLiteral("maintenance.csv"),
        QStringLiteral("CSV файлы (*.csv)"));
    if (path.isEmpty())
        return;

    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        showError(QStringLiteral("Не удалось открыть файл для записи:\n") + file.errorString());
        return;
    }

    QTextStream out(&file);
    out.setEncoding(QStringConverter::Utf8);

    // Заголовок
    QStringList headers;
    for (int c = 0; c < table->columnCount(); ++c)
        headers << csvField(table->horizontalHeaderItem(c)->text());
    out << headers.join(QLatin1Char(';')) << '\n';

    // Данные
    for (int r = 0; r < table->rowCount(); ++r) {
        QStringList cells;
        for (int c = 0; c < table->columnCount(); ++c) {
            const QTableWidgetItem* item = table->item(r, c);
            cells << csvField(item ? item->text() : QString());
        }
        out << cells.join(QLatin1Char(';')) << '\n';
    }

    file.close();
    QMessageBox::information(this, QStringLiteral("Экспорт"),
                             QStringLiteral("Данные экспортированы в файл:\n") + path);
}

void MaintenanceDialog::showError(const QString& message)
{
    QMessageBox::critical(this, QStringLiteral("Ошибка"), message);
}

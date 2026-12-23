#include "placeinfowidget.h"

#include "database/db_utils.h"
#include "database/databasemanager.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDate>
#include <QDoubleSpinBox>
#include <QFont>
#include <QFormLayout>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QSet>
#include <QSpinBox>
#include <QFrame>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QVBoxLayout>
#include <QVariant>
#include "database/dbquery.h"

namespace {

/** Чтение булева флага из БД (0/1, "-1" legacy Access, ...). */
inline bool dbBool(const QVariant &value)
{
    if (!value.isValid() || value.isNull())
        return false;
    if (value.typeId() == QMetaType::Bool)
        return value.toBool();
    const QString s = value.toString().trimmed().toLower();
    if (s.isEmpty() || s == QStringLiteral("0") || s == QStringLiteral("false"))
        return false;
    return true;
}

/** Русская подпись статуса заявки (как в RepairsDialog). */
inline QString repairStatusText(const QString &status)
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

// Колонки таблицы заявок объекта
enum RepairsColumn {
    RColNumber = 0,
    RColDate,
    RColDescription,
    RColStatus,
    RColCost,
    RColObject,   // этап 9Б: имя объекта для заявок уровня места
    RColCount
};

// Колонки таблицы заметок объекта
enum NotesColumn {
    NColDate = 0,
    NColAuthor,
    NColText,
    NColCount
};

} // namespace

// ---------------------------------------------------------------------
// Счётчики места (спека §24)
// ---------------------------------------------------------------------
PlaceInfoWidget::PlaceStats
PlaceInfoWidget::statsForLocation(const QString &locationId)
{
    PlaceStats st;
    if (locationId.isEmpty())
        return st;

    // Место и все вложенные локации (здание -> этаж -> кабинет).
    const QString scope = QStringLiteral(
        "WITH RECURSIVE sub(id) AS ( "
        "    SELECT ? "
        "    UNION ALL "
        "    SELECT l.id FROM locations l JOIN sub s ON l.parent_id = s.id ) ");

    // Всего / не на балансе / списано: Balans=-1 -> is_off_balance,
    // Spisan=-1 -> is_written_off (спека §24).
    DbQuery q = dbu::select(QStringLiteral(
        "SELECT COUNT(*), "
        "       COALESCE(SUM(CASE WHEN COALESCE(e.is_off_balance,0) <> 0 "
        "                         THEN 1 ELSE 0 END), 0), "
        "       COALESCE(SUM(CASE WHEN COALESCE(e.is_written_off,0) <> 0 "
        "                         THEN 1 ELSE 0 END), 0) "
        "FROM equipment e "
        "WHERE e.location_id IN (SELECT id FROM sub) "
        "   OR e.container_id IN "
        "      (SELECT id FROM containers WHERE location_id IN (SELECT id FROM sub))")
        .prepend(scope), {locationId});
    if (q.next()) {
        st.total      = q.value(0).toInt();
        st.offBalance = q.value(1).toInt();
        st.writtenOff = q.value(2).toInt();
    }

    // Открытые заявки по технике места.
    DbQuery rq = dbu::select(QStringLiteral(
        "SELECT COUNT(*) FROM repairs r "
        "LEFT JOIN equipment e ON e.id = r.equipment_id "
        "WHERE COALESCE(r.is_closed,0) = 0 AND r.status IN ('open','in_progress') "
        "  AND ((e.location_id IN (SELECT id FROM sub) "
        "   OR e.container_id IN "
        "      (SELECT id FROM containers WHERE location_id IN (SELECT id FROM sub))) "
        "   OR (COALESCE(r.prefix,'') IN ('G','O','K','OT') "
        "       AND r.equipment_id IN (SELECT id FROM sub)))")
        .prepend(scope), {locationId});
    if (rq.next())
        st.openRepairs = rq.value(0).toInt();

    return st;
}

// ---------------------------------------------------------------------
// Конструктор и построение интерфейса
// ---------------------------------------------------------------------
PlaceInfoWidget::PlaceInfoWidget(QWidget *parent)
    : QWidget(parent)
{
    setupUi();
    clearForm();
}

void PlaceInfoWidget::setupUi()
{
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(6, 6, 6, 6);

    // --- Заголовок страницы + Сохранить/Отменить -----------------
    m_titleLabel = new QLabel(QStringLiteral("Объект"), this);
    QFont titleFont = m_titleLabel->font();
    titleFont.setBold(true);
    titleFont.setPointSize(titleFont.pointSize() + 1);
    m_titleLabel->setFont(titleFont);

    auto *undoButton = new QPushButton(QStringLiteral("⟲ Отменить"), this);
    auto *saveButton = new QPushButton(QStringLiteral("💾 Сохранить объект"), this);
    // Этап 6: печать бланка объекта (спека §11, btnOfficeSend -> blanks_my_o).
    m_printBlancButton = new QPushButton(QStringLiteral("🖨 Бланк объекта"), this);
    m_printBlancButton->setToolTip(
        QStringLiteral("Печать бланка объекта (счётчики, техника по типам, "
                       "список техники, ПО)"));
    undoButton->setToolTip(QStringLiteral("Вернуть значения из базы данных"));
    saveButton->setToolTip(
        QStringLiteral("Сохранить свойства объекта в таблицу locations"));

    auto *header = new QHBoxLayout;
    header->addWidget(m_titleLabel);
    header->addStretch();
    header->addWidget(m_printBlancButton);
    header->addWidget(undoButton);
    header->addWidget(saveButton);
    root->addLayout(header);

    // --- Прокручиваемая область с группами (как в карточке техники) --
    auto *scroll = new QScrollArea(this);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);

    auto *content = new QWidget(scroll);
    auto *col = new QVBoxLayout(content);
    col->setContentsMargins(0, 0, 0, 0);

    // Группа Общие свойства (а) ------------------------------------
    auto *commonGroup = new QGroupBox(QStringLiteral("📦 Общие свойства      "), content);
    auto *commonForm = new QFormLayout(commonGroup);
    commonForm->setLabelAlignment(Qt::AlignRight);

    m_nameEdit = new QLineEdit(commonGroup);
    m_nameEdit->setObjectName(QStringLiteral("placeNameEdit"));
    m_nameEdit->setPlaceholderText(QStringLiteral("Наименование объекта"));
    commonForm->addRow(QStringLiteral("Наименование:"), m_nameEdit);

    m_typeCombo = new QComboBox(commonGroup);
    m_typeCombo->addItem(QStringLiteral("🌍 Территория"), QStringLiteral("territory"));
    m_typeCombo->addItem(QStringLiteral("🏢 Здание"),  QStringLiteral("building"));
    m_typeCombo->addItem(QStringLiteral("🪜 Этаж"),    QStringLiteral("floor"));
    m_typeCombo->addItem(QStringLiteral("🚪 Кабинет"), QStringLiteral("room"));
    m_typeCombo->addItem(QStringLiteral("🏬 Отдел"),   QStringLiteral("department"));
    m_typeCombo->addItem(QStringLiteral("🏭 Склад"),   QStringLiteral("warehouse"));
    // Тип задаётся только при создании (справочник Здания и кабинеты).
    m_typeCombo->setEnabled(false);
    m_typeCombo->setToolTip(
        QStringLiteral("Тип объекта задаётся при создании в справочнике"));
    commonForm->addRow(QStringLiteral("Тип:"), m_typeCombo);

    m_pathLabel = new QLabel(QStringLiteral("-"), commonGroup);
    m_pathLabel->setWordWrap(true);
    commonForm->addRow(QStringLiteral("Путь местности:"), m_pathLabel);

    m_addressEdit = new QLineEdit(commonGroup);
    m_addressEdit->setObjectName(QStringLiteral("placeAddressEdit"));
    m_addressEdit->setPlaceholderText(QStringLiteral("Адрес объекта"));
    commonForm->addRow(QStringLiteral("Адрес:"), m_addressEdit);

    m_phoneEdit = new QLineEdit(commonGroup);
    commonForm->addRow(QStringLiteral("Телефон:"), m_phoneEdit);

    m_responsibleCombo = new QComboBox(commonGroup);
    m_responsibleCombo->setToolTip(
        QStringLiteral("Ответственный за объект (responsible_id)"));
    commonForm->addRow(QStringLiteral("Ответственный:"), m_responsibleCombo);

    col->addWidget(commonGroup);

    // Группа Инвентарный номер локации (c) --------------------------
    auto *invGroup = new QGroupBox(QStringLiteral("🔢 Инвентарный номер локации      "), content);
    auto *invForm = new QFormLayout(invGroup);
    invForm->setLabelAlignment(Qt::AlignRight);
    m_inventoryEdit = new QLineEdit(invGroup);
    m_inventoryEdit->setPlaceholderText(
        QStringLiteral("Инвентарный номер места (locations.inventory_number)"));
    invForm->addRow(QStringLiteral("Инвентарный №:"), m_inventoryEdit);
    col->addWidget(invGroup);

    // Группа Свойства ППР (b, спека §11) ----------------------------
    auto *pprGroup = new QGroupBox(QStringLiteral("🧰 Свойства ППР      "), content);
    auto *pprGrid = new QGridLayout(pprGroup);
    pprGrid->setColumnStretch(1, 1);
    pprGrid->setColumnStretch(3, 1);

    auto makeLabel = [pprGroup](const QString &text) {
        return new QLabel(text, pprGroup);
    };

    // Строка 0: Площадь | Высота
    pprGrid->addWidget(makeLabel("Площадь, м²:"), 0, 0);
    m_areaSpin = new QDoubleSpinBox(pprGroup);
    m_areaSpin->setRange(0.0, 1000000.0);
    m_areaSpin->setDecimals(2);
    m_areaSpin->setGroupSeparatorShown(true);
    pprGrid->addWidget(m_areaSpin, 0, 1);

    pprGrid->addWidget(makeLabel("Высота потолка, м:"), 0, 2);
    m_heightSpin = new QDoubleSpinBox(pprGroup);
    m_heightSpin->setRange(0.0, 100.0);
    m_heightSpin->setDecimals(2);
    pprGrid->addWidget(m_heightSpin, 0, 3);

    // Строка 1: Рабочие места | Класс пожарной опасности
    pprGrid->addWidget(makeLabel("Рабочих мест:"), 1, 0);
    m_workplacesSpin = new QSpinBox(pprGroup);
    m_workplacesSpin->setRange(0, 1000000);
    pprGrid->addWidget(m_workplacesSpin, 1, 1);

    pprGrid->addWidget(makeLabel("Класс пожарной опасности:"), 1, 2);
    m_fireClassEdit = new QLineEdit(pprGroup);
    m_fireClassEdit->setPlaceholderText(QStringLiteral("напр. Ф1.1"));
    pprGrid->addWidget(m_fireClassEdit, 1, 3);

    // Строка 2: Канализация | Водоснабжение
    pprGrid->addWidget(makeLabel("Канализация:"), 2, 0);
    m_sewerCheck = new QCheckBox(QStringLiteral("имеется"), pprGroup);
    pprGrid->addWidget(m_sewerCheck, 2, 1);

    pprGrid->addWidget(makeLabel("Водоснабжение:"), 2, 2);
    m_waterCheck = new QCheckBox(QStringLiteral("имеется"), pprGroup);
    pprGrid->addWidget(m_waterCheck, 2, 3);

    // Строка 3: Защита питания | Вентиляция
    pprGrid->addWidget(makeLabel("Защита питания:"), 3, 0);
    m_powerCheck = new QCheckBox(QStringLiteral("имеется"), pprGroup);
    pprGrid->addWidget(m_powerCheck, 3, 1);

    pprGrid->addWidget(makeLabel("Вентиляция:"), 3, 2);
    m_ventCheck = new QCheckBox(QStringLiteral("имеется"), pprGroup);
    pprGrid->addWidget(m_ventCheck, 3, 3);

    // Строка 4: Кондиционирование | Пожаротушение
    pprGrid->addWidget(makeLabel("Кондиционирование:"), 4, 0);
    m_acCheck = new QCheckBox(QStringLiteral("имеется"), pprGroup);
    pprGrid->addWidget(m_acCheck, 4, 1);

    pprGrid->addWidget(makeLabel("Пожаротушение:"), 4, 2);
    m_fireSuppCheck = new QCheckBox(QStringLiteral("имеется"), pprGroup);
    pprGrid->addWidget(m_fireSuppCheck, 4, 3);

    auto makeMemoRow = [pprGrid, pprGroup](int row, const QString &caption,
                                           QPlainTextEdit **edit, int height) {
        pprGrid->addWidget(new QLabel(caption, pprGroup), row, 0, 1, 2);
        auto *memo = new QPlainTextEdit(pprGroup);
        memo->setFixedHeight(height);
        pprGrid->addWidget(memo, row, 2, 1, 2);
        *edit = memo;
    };

    // Строка 5-7: отделка | мебель | примечание (locations.notes, txtBRMemo)
    makeMemoRow(5, QStringLiteral("Отделка:"), &m_finishEdit, 54);
    makeMemoRow(6, QStringLiteral("Мебель:"), &m_furnitureEdit, 54);
    makeMemoRow(7, QStringLiteral("Примечание:"), &m_notesEdit, 54);
    if (m_notesEdit)
        m_notesEdit->setObjectName(QStringLiteral("placeNotesEdit"));

    col->addWidget(pprGroup);

    // Группа Статистика объекта (d) ---------------------------------
    auto *statGroup = new QGroupBox(QStringLiteral("📊 Статистика объекта      "), content);
    auto *statGrid = new QGridLayout(statGroup);
    statGrid->setColumnStretch(1, 1);
    statGrid->setColumnStretch(3, 1);

    QFont statFont;
    statFont.setBold(true);

    m_statTotalLabel = new QLabel(statGroup);
    m_statOffBalanceLabel = new QLabel(statGroup);
    m_statWrittenOffLabel = new QLabel(statGroup);
    m_statOpenRepairsLabel = new QLabel(statGroup);
    for (QLabel *lab : { m_statTotalLabel, m_statOffBalanceLabel,
                         m_statWrittenOffLabel, m_statOpenRepairsLabel })
        lab->setFont(statFont);

    statGrid->addWidget(m_statTotalLabel, 0, 0);
    statGrid->addWidget(m_statOffBalanceLabel, 0, 2);
    statGrid->addWidget(m_statWrittenOffLabel, 1, 0);
    statGrid->addWidget(m_statOpenRepairsLabel, 1, 2);
    col->addWidget(statGroup);

    // Группа Заявки по объекту (e) ----------------------------------
    auto *repairsGroup = new QGroupBox(QStringLiteral("🛠 Заявки по объекту      "), content);
    auto *repairsLayout = new QVBoxLayout(repairsGroup);

    auto *repairsHeader = new QHBoxLayout;
    m_repairsCountLabel = new QLabel(QStringLiteral("Заявок: 0"), repairsGroup);
    m_repairsCountLabel->setStyleSheet(QStringLiteral("color: #555;"));
    auto *refreshRepairsButton = new QPushButton(QStringLiteral("🔄 Обновить"), repairsGroup);
    repairsHeader->addWidget(m_repairsCountLabel);
    repairsHeader->addStretch();
    repairsHeader->addWidget(refreshRepairsButton);
    repairsLayout->addLayout(repairsHeader);

    m_repairsTable = new QTableWidget(repairsGroup);
    m_repairsTable->setColumnCount(RColCount);
    m_repairsTable->setHorizontalHeaderLabels(
        { QStringLiteral("№"), QStringLiteral("Дата"), QStringLiteral("Описание"),
          QStringLiteral("Статус"), QStringLiteral("Стоимость"),
          QStringLiteral("Объект") });
    m_repairsTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_repairsTable->setSelectionMode(QAbstractItemView::SingleSelection);
    m_repairsTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_repairsTable->setAlternatingRowColors(true);
    m_repairsTable->verticalHeader()->setVisible(false);
    m_repairsTable->setMinimumHeight(110);
    m_repairsTable->horizontalHeader()->setSectionResizeMode(
        RColDescription, QHeaderView::Stretch);
    m_repairsTable->setToolTip(
        QStringLiteral("Двойной клик - открыть модуль <b>Заявки и ремонты</b>"));
    repairsLayout->addWidget(m_repairsTable);
    col->addWidget(repairsGroup);

    // Группа Заметки объекта (f) ------------------------------------
    auto *notesGroup = new QGroupBox(QStringLiteral("📝 Заметки объекта      "), content);
    auto *notesLayout = new QVBoxLayout(notesGroup);

    m_newNoteEdit = new QPlainTextEdit(notesGroup);
    m_newNoteEdit->setFixedHeight(54);
    m_newNoteEdit->setPlaceholderText(
        QStringLiteral("Текст новой заметки (notes по локации)..."));
    notesLayout->addWidget(m_newNoteEdit);

    auto *noteButtons = new QHBoxLayout;
    m_addNoteButton = new QPushButton(QStringLiteral("➕ Добавить"), notesGroup);
    m_removeNoteButton = new QPushButton(QStringLiteral("➖ Удалить выбранную"), notesGroup);
    m_addNoteButton->setToolTip(
        QStringLiteral("Локальный журнал заметок объекта"));
    noteButtons->addWidget(m_addNoteButton);
    noteButtons->addWidget(m_removeNoteButton);
    noteButtons->addStretch();
    notesLayout->addLayout(noteButtons);

    m_notesTable = new QTableWidget(notesGroup);
    m_notesTable->setColumnCount(NColCount);
    m_notesTable->setHorizontalHeaderLabels(
        { QStringLiteral("Дата"), QStringLiteral("Автор"), QStringLiteral("Текст") });
    m_notesTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_notesTable->setSelectionMode(QAbstractItemView::SingleSelection);
    m_notesTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_notesTable->setAlternatingRowColors(true);
    m_notesTable->setWordWrap(true);
    m_notesTable->verticalHeader()->setVisible(false);
    m_notesTable->setMinimumHeight(110);
    m_notesTable->horizontalHeader()->setSectionResizeMode(
        NColDate, QHeaderView::ResizeToContents);
    m_notesTable->horizontalHeader()->setSectionResizeMode(
        NColAuthor, QHeaderView::ResizeToContents);
    m_notesTable->horizontalHeader()->setSectionResizeMode(NColText, QHeaderView::Stretch);
    notesLayout->addWidget(m_notesTable);
    col->addWidget(notesGroup);

    scroll->setWidget(content);
    root->addWidget(scroll, 1);

    // --- Соединения ---------------------------------------------------
    connect(saveButton, &QPushButton::clicked, this, &PlaceInfoWidget::save);
    connect(undoButton, &QPushButton::clicked, this, [this] { refresh(); });

    // Бланк объекта - печать выполняет MainWindow (этап 6).
    connect(m_printBlancButton, &QPushButton::clicked, this, [this] {
        if (!m_locationId.isEmpty())
            emit printBlancRequested(m_locationId);
    });

    connect(refreshRepairsButton, &QPushButton::clicked,
            this, [this] { loadStats(); loadRepairs(); });
    connect(m_repairsTable, &QTableWidget::cellDoubleClicked, this,
            [this](int, int) {
                if (!m_locationId.isEmpty())
                    emit openRepairsRequested();
            });

    connect(m_addNoteButton, &QPushButton::clicked, this, &PlaceInfoWidget::addNote);
    connect(m_removeNoteButton, &QPushButton::clicked, this, &PlaceInfoWidget::removeNote);
    connect(m_notesTable, &QTableWidget::itemSelectionChanged,
            this, &PlaceInfoWidget::updateNoteButtons);
}

void PlaceInfoWidget::setLocationId(const QString &id)
{
    m_locationId = id;
    refresh();
}

// ---------------------------------------------------------------------
// Контроль несохранённых изменений свойств объекта.
// Сравниваем значения полей, которые записывает save(), со снимком,
// сделанным после загрузки/очистки/успешного сохранения.
// ---------------------------------------------------------------------
QStringList PlaceInfoWidget::formStateSnapshot() const
{
    QStringList state;
    const auto add = [&state](const char *key, const QString &value) {
        state << QString::fromLatin1(key) << value;
    };
    const auto addText = [&add](const char *key, const QLineEdit *edit) {
        add(key, edit ? edit->text().trimmed() : QString());
    };
    const auto addPlain = [&add](const char *key, const QPlainTextEdit *edit) {
        add(key, edit ? edit->toPlainText() : QString());
    };
    const auto addBool = [&add](const char *key, const QCheckBox *check) {
        add(key, check && check->isChecked() ? QStringLiteral("1")
                                             : QStringLiteral("0"));
    };
    const auto addDouble = [&add](const char *key, const QDoubleSpinBox *spin) {
        add(key, spin ? QString::number(spin->value(), 'g', 17) : QString());
    };
    const auto addInt = [&add](const char *key, const QSpinBox *spin) {
        add(key, spin ? QString::number(spin->value()) : QString());
    };

    addText("name", m_nameEdit);
    addText("address", m_addressEdit);
    addText("phone", m_phoneEdit);
    add("responsible",
        m_responsibleCombo ? m_responsibleCombo->currentData().toString()
                           : QString());
    addText("inventory_number", m_inventoryEdit);
    addText("fire_hazard_class", m_fireClassEdit);
    addBool("has_fire_suppression", m_fireSuppCheck);
    addBool("has_ventilation", m_ventCheck);
    addBool("has_air_conditioning", m_acCheck);
    addBool("has_power_protection", m_powerCheck);
    addBool("has_water_supply", m_waterCheck);
    addBool("has_sewer", m_sewerCheck);
    addDouble("area", m_areaSpin);
    addDouble("height", m_heightSpin);
    addInt("workplaces", m_workplacesSpin);
    addPlain("finish_notes", m_finishEdit);
    addPlain("furniture_notes", m_furnitureEdit);
    addPlain("notes", m_notesEdit);
    return state;
}

void PlaceInfoWidget::capturePlaceBaseline()
{
    m_baseline = formStateSnapshot();
    m_baselineValid = true;
}

bool PlaceInfoWidget::hasUnsavedChanges() const
{
    if (!m_baselineValid)
        return false;
    return formStateSnapshot() != m_baseline;
}

void PlaceInfoWidget::refresh()
{
    clearForm();

    if (m_locationId.isEmpty()) {
        updateNoteButtons();
        capturePlaceBaseline();
        return;
    }

    // Основные свойства локации.
    DbQuery q = dbu::select(
        "SELECT name, type, address, phone, responsible_id, inventory_number, "
        "       fire_hazard_class, has_fire_suppression, has_ventilation, "
        "       has_air_conditioning, has_power_protection, notes, area, height, "
        "       workplaces, has_water_supply, has_sewer, finish_notes, "
        "       furniture_notes "
        "FROM locations WHERE id = ?", {m_locationId});
    if (!q.next()) {
        m_locationId.clear();
        updateNoteButtons();
        capturePlaceBaseline();
        return;
    }

    const QString name = q.value(0).toString();
    const QString type = q.value(1).toString();

    // Общие свойства
    m_nameEdit->setText(name);
    const int typeIndex = m_typeCombo->findData(type);
    m_typeCombo->setCurrentIndex(typeIndex >= 0 ? typeIndex : -1);
    m_pathLabel->setText(buildLocationPath(m_locationId));
    m_addressEdit->setText(q.value(2).toString());
    m_phoneEdit->setText(q.value(3).toString());

    reloadResponsibleCombo();
    const QString respId = q.value(4).toString();
    if (!respId.isEmpty()) {
        const int respIndex = m_responsibleCombo->findData(respId);
        m_responsibleCombo->setCurrentIndex(respIndex >= 0 ? respIndex : 0);
    } else {
        m_responsibleCombo->setCurrentIndex(0);
    }

    // Инвентарный номер локации
    m_inventoryEdit->setText(q.value(5).toString());

    // Свойства ППР
    m_areaSpin->setValue(q.value(12).toDouble());
    m_heightSpin->setValue(q.value(13).toDouble());
    m_workplacesSpin->setValue(q.value(14).toInt());
    m_sewerCheck->setChecked(dbBool(q.value(16)));
    m_waterCheck->setChecked(dbBool(q.value(15)));
    m_powerCheck->setChecked(dbBool(q.value(10)));
    m_ventCheck->setChecked(dbBool(q.value(8)));
    m_acCheck->setChecked(dbBool(q.value(9)));
    m_fireClassEdit->setText(q.value(6).toString());
    m_fireSuppCheck->setChecked(dbBool(q.value(7)));
    m_finishEdit->setPlainText(q.value(17).toString());
    m_furnitureEdit->setPlainText(q.value(18).toString());
    m_notesEdit->setPlainText(q.value(11).toString());

    m_titleLabel->setText(QStringLiteral("Объект: %1").arg(
        name.isEmpty() ? m_locationId : name));

    loadStats();
    loadRepairs();
    loadNotes();
    updateNoteButtons();
    capturePlaceBaseline();
}

void PlaceInfoWidget::clearForm()
{
    if (m_nameEdit)
        m_nameEdit->clear();
    if (m_typeCombo)
        m_typeCombo->setCurrentIndex(-1);
    if (m_pathLabel)
        m_pathLabel->setText(QStringLiteral("-"));
    if (m_addressEdit)
        m_addressEdit->clear();
    if (m_phoneEdit)
        m_phoneEdit->clear();
    if (m_responsibleCombo)
        m_responsibleCombo->clear();
    if (m_inventoryEdit)
        m_inventoryEdit->clear();

    if (m_areaSpin)        m_areaSpin->setValue(0.0);
    if (m_heightSpin)      m_heightSpin->setValue(0.0);
    if (m_workplacesSpin)  m_workplacesSpin->setValue(0);
    if (m_sewerCheck)      m_sewerCheck->setChecked(false);
    if (m_waterCheck)      m_waterCheck->setChecked(false);
    if (m_powerCheck)      m_powerCheck->setChecked(false);
    if (m_ventCheck)       m_ventCheck->setChecked(false);
    if (m_acCheck)         m_acCheck->setChecked(false);
    if (m_fireClassEdit)   m_fireClassEdit->clear();
    if (m_fireSuppCheck)   m_fireSuppCheck->setChecked(false);
    if (m_finishEdit)      m_finishEdit->clear();
    if (m_furnitureEdit)   m_furnitureEdit->clear();
    if (m_notesEdit)       m_notesEdit->clear();

    if (m_repairsTable)
        m_repairsTable->setRowCount(0);
    if (m_notesTable)
        m_notesTable->setRowCount(0);
    if (m_repairsCountLabel)
        m_repairsCountLabel->setText(QStringLiteral("Заявок: 0"));
    if (m_newNoteEdit)
        m_newNoteEdit->clear();

    m_titleLabel->setText(QStringLiteral("Объект"));

    m_statTotalLabel->setText(QStringLiteral("Всего техники на месте: -"));
    m_statOffBalanceLabel->setText(QStringLiteral("Не на балансе: -"));
    m_statWrittenOffLabel->setText(QStringLiteral("Списано: -"));
    m_statOpenRepairsLabel->setText(QStringLiteral("Открытые заявки: -"));

    capturePlaceBaseline();
}

// ---------------------------------------------------------------------
// Загрузка статистики / заявок / заметок
// ---------------------------------------------------------------------
void PlaceInfoWidget::loadStats()
{
    if (m_locationId.isEmpty())
        return;

    const PlaceStats st = statsForLocation(m_locationId);
    m_statTotalLabel->setText(
        QStringLiteral("Всего техники на месте: %1 шт.").arg(st.total));
    m_statOffBalanceLabel->setText(
        QStringLiteral("Не на балансе: %1").arg(st.offBalance));
    m_statWrittenOffLabel->setText(
        QStringLiteral("Списано: %1").arg(st.writtenOff));
    m_statOpenRepairsLabel->setText(
        QStringLiteral("Открытые заявки: %1").arg(st.openRepairs));
}

void PlaceInfoWidget::loadRepairs()
{
    if (!m_repairsTable)
        return;

    m_repairsTable->setRowCount(0);
    if (m_locationId.isEmpty())
        return;

    // Заявки места (спека §17.1 / этап 9Б):
    //   1) по всей технике места, включая технику в контейнерах места;
    //   2) заявки уровня места: prefix G/O/K/OT, в equipment_id - id
    //      локации места или вложенной (как Id_Comp+sPREF в legacy).
    DbQuery q = dbu::select(
        "SELECT r.id, r.number, r.request_date, r.description, r.status, r.cost, "
        "       COALESCE(r.prefix,''), "
        "       (SELECT name FROM locations WHERE id = r.equipment_id) "
        "FROM repairs r "
        "LEFT JOIN equipment e ON e.id = r.equipment_id "
        "WHERE e.location_id = ? "
        "   OR e.container_id IN (SELECT id FROM containers WHERE location_id = ?) "
        "   OR (COALESCE(r.prefix,'') IN ('G','O','K','OT') "
        "       AND r.equipment_id IN (WITH RECURSIVE sub(id) AS (SELECT ? UNION ALL "
        "           SELECT l.id FROM locations l JOIN sub s ON l.parent_id = s.id) "
        "           SELECT id FROM sub)) "
        "ORDER BY DATE(r.request_date) DESC, r.number DESC",
        {m_locationId, m_locationId, m_locationId});

    int rows = 0;
    while (q.next()) {
        const int row = m_repairsTable->rowCount();
        m_repairsTable->insertRow(row);

        const QString date     = q.value(2).toString();
        const QString status   = q.value(4).toString();
        const QVariant cost    = q.value(5);
        const QString prefix   = q.value(6).toString();
        const QString placeName = q.value(7).toString();
        const QDate requestDay = QDate::fromString(date.left(10), Qt::ISODate);
        const double costValue = cost.isValid() && !cost.isNull()
                                     ? cost.toDouble() : 0.0;

        const QStringList cells = {
            q.value(1).toString(),
            requestDay.isValid() ? requestDay.toString(QStringLiteral("dd.MM.yyyy"))
                                 : QString(),
            q.value(3).toString(),
            repairStatusText(status),
            QString::number(costValue, 'f', 2),
            // Объект: имя локации для заявок уровня места (§17.1).
            (prefix == QLatin1String("G") || prefix == QLatin1String("O")
             || prefix == QLatin1String("K") || prefix == QLatin1String("OT"))
                ? (placeName.isEmpty() ? QStringLiteral("(объект)") : placeName)
                : QString()
        };
        for (int col = 0; col < RColCount; ++col) {
            auto *item = new QTableWidgetItem(cells.value(col));
            if (col == RColDescription)
                item->setToolTip(cells.value(col));
            m_repairsTable->setItem(row, col, item);
        }
        // Id заявки храним в первом столбце.
        m_repairsTable->item(row, RColNumber)->setData(Qt::UserRole, q.value(0).toString());
        ++rows;
    }

    m_repairsCountLabel->setText(QStringLiteral("Заявок: %1").arg(rows));
}

void PlaceInfoWidget::loadNotes()
{
    if (!m_notesTable)
        return;

    m_notesTable->setRowCount(0);
    if (m_locationId.isEmpty())
        return;

    // Заметки объекта: notes.location_id (аналог legacy ZAM_OTD.ID_OTD).
    DbQuery q = dbu::select(
        "SELECT id, date, author, text FROM notes WHERE location_id = ? "
        "ORDER BY date DESC, created_at DESC", {m_locationId});

    while (q.next()) {
        const int row = m_notesTable->rowCount();
        m_notesTable->insertRow(row);

        auto *dateItem = new QTableWidgetItem;
        dateItem->setData(Qt::UserRole, q.value(0).toString()); // id заметки
        const QDate day = QDate::fromString(q.value(1).toString(), Qt::ISODate);
        dateItem->setText(day.isValid()
                              ? day.toString(QStringLiteral("dd.MM.yyyy"))
                              : QString());
        m_notesTable->setItem(row, NColDate, dateItem);
        m_notesTable->setItem(row, NColAuthor, new QTableWidgetItem(q.value(2).toString()));
        m_notesTable->setItem(row, NColText, new QTableWidgetItem(q.value(3).toString()));
    }
}

void PlaceInfoWidget::reloadResponsibleCombo()
{
    // Список ответственных лиц (responsible_persons); Не назначен = NULL.
    dbu::fillCombo(m_responsibleCombo,
                   "SELECT id, name FROM responsible_persons ORDER BY name",
                   {}, QStringLiteral("Не назначен"));
}

// ---------------------------------------------------------------------
// Полный путь местности: здание -> этаж -> кабинет
// ---------------------------------------------------------------------
QString PlaceInfoWidget::buildLocationPath(const QString &locationId) const
{
    QStringList parts;
    QSet<QString> visited;
    QString id = locationId;

    while (!id.isEmpty() && !visited.contains(id)) {
        visited.insert(id);
        DbQuery q = dbu::select(
            "SELECT COALESCE(parent_id, ''), name FROM locations WHERE id = ?", {id});
        if (!q.next())
            break;
        const QString name = q.value(1).toString();
        if (!name.isEmpty())
            parts.prepend(name);
        id = q.value(0).toString();
    }

    return parts.join(QStringLiteral(" / "));
}

// ---------------------------------------------------------------------
// Сохранение свойств объекта (UPDATE locations WHERE id = ?)
// ---------------------------------------------------------------------
void PlaceInfoWidget::save()
{
    saveChanges();
}

bool PlaceInfoWidget::saveChanges()
{
    if (m_locationId.isEmpty()) {
        QMessageBox::warning(this, QStringLiteral("Сохранение объекта"),
            QStringLiteral("Сначала выберите объект в дереве."));
        return false;
    }

    // Валидация: name NOT NULL в locations.
    if (m_nameEdit->text().trimmed().isEmpty()) {
        QMessageBox::warning(this, QStringLiteral("Сохранение объекта"),
            QStringLiteral("Укажите наименование объекта."));
        m_nameEdit->setFocus();
        return false;
    }

    // Не назначен -> NULL (иначе пустая строка не соответствует id).
    const QVariant responsible = m_responsibleCombo->currentData().isValid()
        && !m_responsibleCombo->currentData().toString().isEmpty()
            ? QVariant(m_responsibleCombo->currentData().toString())
            : QVariant();

    QSqlDatabase db = DatabaseManager::instance().database();
    const bool txStarted = db.transaction();

    bool ok = dbu::execute(
        "UPDATE locations SET "
        "   name = ?, "
        "   address = ?, "
        "   phone = ?, "
        "   responsible_id = ?, "
        "   inventory_number = ?, "
        "   fire_hazard_class = ?, "
        "   has_fire_suppression = ?, "
        "   has_ventilation = ?, "
        "   has_air_conditioning = ?, "
        "   has_power_protection = ?, "
        "   notes = ?, "
        "   area = ?, "
        "   height = ?, "
        "   workplaces = ?, "
        "   has_water_supply = ?, "
        "   has_sewer = ?, "
        "   finish_notes = ?, "
        "   furniture_notes = ?, "
        "   updated_at = CURRENT_TIMESTAMP "
        "WHERE id = ?",
        { m_nameEdit->text().trimmed(),
          m_addressEdit->text().trimmed(),
          m_phoneEdit->text().trimmed(),
          responsible,
          m_inventoryEdit->text().trimmed(),
          m_fireClassEdit->text().trimmed(),
          m_fireSuppCheck->isChecked() ? 1 : 0,
          m_ventCheck->isChecked() ? 1 : 0,
          m_acCheck->isChecked() ? 1 : 0,
          m_powerCheck->isChecked() ? 1 : 0,
          m_notesEdit->toPlainText(),
          m_areaSpin->value(),
          m_heightSpin->value(),
          m_workplacesSpin->value(),
          m_waterCheck->isChecked() ? 1 : 0,
          m_sewerCheck->isChecked() ? 1 : 0,
          m_finishEdit->toPlainText(),
          m_furnitureEdit->toPlainText(),
          m_locationId });

    if (ok) {
        DatabaseManager::instance().logAction(
            QStringLiteral("update"), QStringLiteral("locations"), m_locationId,
            QStringLiteral("Обновлены свойства объекта: %1")
                .arg(m_nameEdit->text().trimmed()));
    }

    if (txStarted) {
        if (ok)
            db.commit();
        else
            db.rollback();
    }

    if (!ok) {
        dbu::showError(this, QStringLiteral("Не удалось сохранить свойства объекта."));
        return false;
    }

    QMessageBox::information(this, QStringLiteral("Успех"),
        QStringLiteral("Свойства объекта сохранены."));
    capturePlaceBaseline();
    emit locationSaved(m_locationId);
    return true;
}

void PlaceInfoWidget::undoChanges()
{
    // Возвращаем значения из БД (перечитка).
    refresh();
}

// ---------------------------------------------------------------------
// Заметки объекта
// ---------------------------------------------------------------------
void PlaceInfoWidget::addNote()
{
    if (!requirePermission(QStringLiteral("notes_add")))
        return;

    if (m_locationId.isEmpty()) {
        QMessageBox::warning(this, QStringLiteral("Проверка"),
            QStringLiteral("Не выбран объект."));
        return;
    }

    const QString text = m_newNoteEdit->toPlainText().trimmed();
    if (text.isEmpty()) {
        QMessageBox::warning(this, QStringLiteral("Проверка"),
            QStringLiteral("Введите текст заметки."));
        m_newNoteEdit->setFocus();
        return;
    }

    const QString newId = dbu::uuid();
    QSqlDatabase db = DatabaseManager::instance().database();
    const bool txStarted = db.transaction();

    bool ok = dbu::execute(
        "INSERT INTO notes (id, location_id, date, author, text, created_at) "
        "VALUES (?, ?, ?, ?, ?, CURRENT_TIMESTAMP)",
        { newId, m_locationId, QDate::currentDate().toString(Qt::ISODate),
          DatabaseManager::instance().currentUserLogin(), text });

    if (ok) {
        DatabaseManager::instance().logAction(
            QStringLiteral("create"), QStringLiteral("note"), newId,
            QStringLiteral("Добавлена заметка объекта"));
    }

    if (txStarted) {
        if (ok)
            db.commit();
        else
            db.rollback();
    }

    if (!ok) {
        dbu::showError(this, QStringLiteral("Не удалось добавить заметку."));
        return;
    }

    m_newNoteEdit->clear();
    loadNotes();
}

void PlaceInfoWidget::removeNote()
{
    const QString id = selectedNoteId();
    if (id.isEmpty())
        return;

    if (!requirePermission(QStringLiteral("notes_del")))
        return;

    const auto answer = QMessageBox::question(
        this, QStringLiteral("Удаление заметки"),
        QStringLiteral("Удалить выбранную заметку объекта?"),
        QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
    if (answer != QMessageBox::Yes)
        return;

    QSqlDatabase db = DatabaseManager::instance().database();
    const bool txStarted = db.transaction();

    bool ok = dbu::execute("DELETE FROM notes WHERE id = ?", {id});
    if (ok) {
        DatabaseManager::instance().logAction(
            QStringLiteral("delete"), QStringLiteral("note"), id,
            QStringLiteral("Удалена заметка объекта"));
    }

    if (txStarted) {
        if (ok)
            db.commit();
        else
            db.rollback();
    }

    if (!ok) {
        dbu::showError(this, QStringLiteral("Не удалось удалить заметку."));
        return;
    }

    loadNotes();
}

QString PlaceInfoWidget::selectedNoteId() const
{
    if (!m_notesTable)
        return QString();
    const QList<QTableWidgetItem *> selected = m_notesTable->selectedItems();
    if (selected.isEmpty())
        return QString();
    const QTableWidgetItem *item =
        m_notesTable->item(selected.first()->row(), NColDate);
    return item ? item->data(Qt::UserRole).toString() : QString();
}

void PlaceInfoWidget::updateNoteButtons()
{
    const bool hasPlace = !m_locationId.isEmpty();
    const bool hasSelection = !selectedNoteId().isEmpty();
    if (m_addNoteButton)
        m_addNoteButton->setEnabled(hasPlace);
    if (m_removeNoteButton)
        m_removeNoteButton->setEnabled(hasPlace && hasSelection);
    // Печать бланка доступна только при выбранном объекте.
    if (m_printBlancButton)
        m_printBlancButton->setEnabled(hasPlace);
}

// ---------------------------------------------------------------------
// Проверка прав доступа (как requirePermission в MainWindow)
// ---------------------------------------------------------------------
bool PlaceInfoWidget::requirePermission(const QString &key)
{
    DatabaseManager &db = DatabaseManager::instance();
    if (db.hasPermission(key))
        return true;

    db.logAction(QStringLiteral("access_denied"), QStringLiteral("permission"), key,
                 QStringLiteral("Отказано в доступе: %1").arg(key));
    QMessageBox::warning(this, QStringLiteral("Доступ запрещён"),
        QStringLiteral("Недостаточно прав для выполнения этого действия.\n\n"
                       "Обратитесь к администратору."));
    return false;
}

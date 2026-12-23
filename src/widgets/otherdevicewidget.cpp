// Этап 3б: вкладка Состав ТС для прочего оборудования (аналог sSTAB3
// legacy-карточки, spec frmComputers §9, LOADot). Типы MONITOR/USB/IBP/SOUND/
// KEYB/MOUSE/SCANER/PHOTO/FAX/PHONE/ZIP/FS/OT (fallback: периферия/монитор/UPS/
// прочее).
// НЕ дублируем вкладку Информация (spec §7/§12): модель, производитель,
// серийник, инв.№ и флаг не работает (equipment.is_not_working, legacy
// notwork, chkNotWorkOTH) уже редактируются там - здесь только read-only
// подсказки. Содержательное: Подключено к ПК (parent_equipment_id, legacy
// PCL: UPDATE kompy … привязка периферии) и SNMP (chkSNMP + txtSNMP).

#include "otherdevicewidget.h"

#include "database/db_utils.h"
#include "database/databasemanager.h"
#include "modules/equipmentops/dictmodels.h"
#include "upsmonitorwidget.h"

#include <QCheckBox>
#include <QComboBox>
#include <QCompleter>
#include <QDialogButtonBox>
#include <QFont>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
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

namespace {

/** Компактный мини-диалог выбора ПК той же локации (QTableWidget + поиск). */
class SelectHostDialog : public QDialog
{
public:
    explicit SelectHostDialog(QWidget *parent = nullptr,
                              const QString &currentLocationId = QString(),
                              const QString &currentId = QString())
        : QDialog(parent)
        , m_locationId(currentLocationId)
        , m_currentId(currentId)
    {
        setWindowTitle(QStringLiteral("Выбор ПК для подключения"));
        resize(640, 420);

        auto *layout = new QVBoxLayout(this);

        auto *searchRow = new QHBoxLayout;
        searchRow->addWidget(new QLabel(QStringLiteral("Поиск:"), this));
        m_search = new QLineEdit(this);
        m_search->setPlaceholderText(
            QStringLiteral("инв. номер, сетевое имя, модель"));
        m_search->setClearButtonEnabled(true);
        searchRow->addWidget(m_search, 1);
        layout->addLayout(searchRow);

        // По умолчанию - только ПК с той же локацией; галочка расширяет поиск.
        m_sameLocationOnly = new QCheckBox(QStringLiteral("Только эта локация"), this);
        m_sameLocationOnly->setChecked(!currentLocationId.isEmpty());
        layout->addWidget(m_sameLocationOnly);

        m_table = new QTableWidget(this);
        m_table->setColumnCount(5);
        m_table->setHorizontalHeaderLabels({
            QStringLiteral("Инв. номер"), QStringLiteral("Сетевое имя"),
            QStringLiteral("Модель"), QStringLiteral("Тип"),
            QStringLiteral("Расположение")});
        m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
        m_table->setSelectionMode(QAbstractItemView::SingleSelection);
        m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
        m_table->setAlternatingRowColors(true);
        m_table->verticalHeader()->setVisible(false);
        m_table->horizontalHeader()->setStretchLastSection(true);
        layout->addWidget(m_table, 1);

        m_count = new QLabel(this);
        layout->addWidget(m_count);

        auto *buttons = new QDialogButtonBox(
            QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
        buttons->button(QDialogButtonBox::Ok)->setText(QStringLiteral("Подключить"));
        buttons->button(QDialogButtonBox::Cancel)->setText(QStringLiteral("Отмена"));
        connect(buttons, &QDialogButtonBox::accepted, this, &SelectHostDialog::acceptChoice);
        connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
        layout->addWidget(buttons);

        connect(m_search, &QLineEdit::textChanged, this, [this] { fill(); });
        connect(m_sameLocationOnly, &QCheckBox::toggled, this, [this] { fill(); });
        connect(m_table, &QTableWidget::cellDoubleClicked, this,
                [this](int, int) { acceptChoice(); });

        fill();
    }

    QString selectedId() const { return m_selectedId; }
    QString selectedTitle() const { return m_selectedTitle; }

private:
    void fill()
    {
        m_table->setRowCount(0);
        m_selectedId.clear();
        m_selectedTitle.clear();

        const QString needle = m_search->text().trimmed();

        // ПК той же локации (по умолчанию): category=pc/server либо
        // legacy_type_tag=PC; галочка снимает фильтр локации.
        // Только позиционные ? (dbu::select биндит значения по порядку).
        QString sql = QStringLiteral(
            "SELECT e.id, COALESCE(e.inventory_number, ''), "
            "COALESCE(e.network_name, ''), COALESCE(e.model, ''), "
            "COALESCE(et.name, e.category, ''), COALESCE(l.name, '') "
            "FROM equipment e "
            "LEFT JOIN equipment_types et ON et.id = e.type_id "
            "LEFT JOIN locations l ON l.id = e.location_id "
            "WHERE COALESCE(e.is_written_off, 0) = 0 AND e.id <> ? "
            "AND (et.category IN ('pc', 'server') OR e.category IN ('pc', 'server') "
            "     OR e.legacy_type_tag = 'PC')");

        QVariantList binds{m_currentId};

        if (m_sameLocationOnly->isChecked() && !m_locationId.isEmpty()) {
            sql += QStringLiteral(" AND COALESCE(e.location_id, '') = ?");
            binds << m_locationId;
        }
        if (!needle.isEmpty()) {
            sql += QStringLiteral(
                " AND (e.inventory_number LIKE ? OR e.network_name LIKE ? "
                "OR e.model LIKE ?)");
            const QString like = QLatin1Char('%') + needle + QLatin1Char('%');
            binds << like << like << like;
        }
        sql += QStringLiteral(
            " ORDER BY e.inventory_number COLLATE NOCASE, e.model COLLATE NOCASE");

        DbQuery q = dbu::select(sql, binds);
        int row = 0;
        while (q.next()) {
            const QString id = q.value(0).toString();
            m_table->insertRow(row);

            const QStringList cells = {
                q.value(1).toString(), q.value(2).toString(),
                q.value(3).toString(), q.value(4).toString(),
                q.value(5).toString()};
            for (int col = 0; col < 5; ++col) {
                auto *item = new QTableWidgetItem(cells.value(col));
                if (col == 0)
                    item->setData(Qt::UserRole, id);
                m_table->setItem(row, col, item);
            }
            ++row;
        }

        m_table->resizeColumnsToContents();
        for (int col = 0; col < 5; ++col) {
            if (m_table->columnWidth(col) > 220)
                m_table->setColumnWidth(col, 220);
        }

        m_count->setText(QStringLiteral("Найдено ПК: %1").arg(m_table->rowCount()));

        if (m_table->rowCount() > 0)
            m_table->selectRow(0);
    }

    void acceptChoice()
    {
        const QList<QTableWidgetItem *> items = m_table->selectedItems();
        if (items.isEmpty())
            return;
        const int row = items.first()->row();
        const QTableWidgetItem *cell = m_table->item(row, 0);
        if (!cell)
            return;

        m_selectedId = cell->data(Qt::UserRole).toString();
        m_selectedTitle = QStringLiteral("%1 / %2")
                              .arg(cell->text(),
                                   m_table->item(row, 2)
                                       ? m_table->item(row, 2)->text()
                                       : QString());
        accept();
    }

    QString m_locationId;
    QString m_currentId;
    QString m_selectedId;
    QString m_selectedTitle;

    QLineEdit    *m_search    = nullptr;
    QCheckBox    *m_sameLocationOnly = nullptr;
    QTableWidget *m_table     = nullptr;
    QLabel       *m_count     = nullptr;
};

} // namespace

OtherDeviceWidget::OtherDeviceWidget(QWidget *parent)
    : QWidget(parent)
{
    setupUi();
    updateButtons();
}

void OtherDeviceWidget::setupUi()
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(4, 4, 4, 4);

    m_contextLabel = new QLabel(QStringLiteral("🔧 Прочее оборудование"), this);
    QFont titleFont = m_contextLabel->font();
    titleFont.setBold(true);
    m_contextLabel->setFont(titleFont);
    layout->addWidget(m_contextLabel);

    // Read-only подсказка: модель/производитель/серийник/инв.№ и прочая
    // идентификация редактируются на вкладке Информация - не дублируем.
    m_identityHint = new QLabel(this);
    m_identityHint->setWordWrap(true);
    QFont hintFont = m_identityHint->font();
    hintFont.setPointSize(qMax(8, hintFont.pointSize() - 1));
    m_identityHint->setFont(hintFont);
    m_identityHint->setStyleSheet(QStringLiteral("color: #666;"));
    layout->addWidget(m_identityHint);

    // --- Модель (справочник класса + автодополнение, addEXISTTEH_) ------
    // БКО: sSTAB3 не редактировал модель, но и вкладка Информация поля
    // Модель не имеет - для ИБП/мониторов/мыши и пр. модель вводилась
    // только вручную вне справочников (багрепорт №10 п.4).
    auto *modelGroup = new QGroupBox(QStringLiteral("🏷 Модель"), this);
    auto *modelRow = new QHBoxLayout(modelGroup);
    m_modelCombo = new QComboBox(modelGroup);
    m_modelCombo->setEditable(true);
    m_modelCombo->setInsertPolicy(QComboBox::NoInsert);
    m_modelCombo->setToolTip(QStringLiteral(
        "Список - справочник моделей класса (dictionaries);  новую модель\n"
        "можно ввести вручную - она добавится в справочник при сохранении."));
    if (m_modelCombo->completer()) {
        m_modelCombo->completer()->setCompletionMode(QCompleter::PopupCompletion);
        m_modelCombo->completer()->setCaseSensitivity(Qt::CaseInsensitive);
        m_modelCombo->completer()->setFilterMode(Qt::MatchContains);
    }

    // Модель сохраняется глобальной кнопкой тулбара Сохранить
    // (saveEquipmentData) - отдельной кнопки рядом с полем нет.
    modelRow->addWidget(m_modelCombo, 1);
    layout->addWidget(modelGroup);
    // --- Подключено к ПК (parent_equipment_id, legacy PCL) --------------
    auto *parentGroup = new QGroupBox(QStringLiteral("🔗 Подключено к ПК      "), this);
    auto *parentLayout = new QVBoxLayout(parentGroup);

    m_parentLabel = new QLabel(QStringLiteral("Не подключено"), parentGroup);
    m_parentLabel->setWordWrap(true);
    parentLayout->addWidget(m_parentLabel);

    auto *parentButtons = new QHBoxLayout;
    m_btnAttach = new QPushButton(QStringLiteral("🔗 Подключить к ПК…"), parentGroup);
    m_btnAttach->setToolTip(QStringLiteral(
        "Привязка периферии к ПК.\n"
        "По умолчанию предлагаются ПК той же локации."));
    m_btnDetach = new QPushButton(QStringLiteral("⏏ Отключить"), parentGroup);
    m_btnDetach->setToolTip(QStringLiteral(
        "Снять привязку: UPDATE equipment SET parent_equipment_id = NULL"));
    parentButtons->addWidget(m_btnAttach);
    parentButtons->addWidget(m_btnDetach);
    parentButtons->addStretch();
    parentLayout->addLayout(parentButtons);
    layout->addWidget(parentGroup);

    connect(m_btnAttach, &QPushButton::clicked, this, &OtherDeviceWidget::attachToPc);
    connect(m_btnDetach, &QPushButton::clicked, this, &OtherDeviceWidget::detachFromPc);

    // --- Состояние (is_not_working - read-only; правится на Информация) ---
    auto *stateGroup = new QGroupBox(QStringLiteral("⚕️ Состояние      "), this);
    auto *stateLayout = new QVBoxLayout(stateGroup);
    m_stateLabel = new QLabel(stateGroup);
    m_stateLabel->setWordWrap(true);
    stateLayout->addWidget(m_stateLabel);
    auto *stateHint = new QLabel(QStringLiteral(
        "Изменение состояния - на вкладке Информация "
        "(статус и флажок <b>Не работает</b>)."), stateGroup);
    QFont shFont = stateHint->font();
    shFont.setPointSize(qMax(8, shFont.pointSize() - 1));
    stateHint->setFont(shFont);
    stateHint->setStyleSheet(QStringLiteral("color: #666;"));
    stateLayout->addWidget(stateHint);
    layout->addWidget(stateGroup);

    // --- SNMP (legacy chkSNMP/txtSNMP на sSTAB3) --------------------------
    // Карточка НЕ редактирует snmp_* на вкладке Информация, поэтому блок
    // живёт здесь (spec §9: UPDATE kompy SET SNMP_COMMUNITY/SNMP).
    // IP-адреса берутся из network_interfaces (вкладка Сеть); отдельного
    // поля IP и собственной кнопки сохранения нет - сохраняет глобальная
    // кнопка тулбара.
    auto *snmpGroup = new QGroupBox(QStringLiteral("📡 SNMP      "), this);
    auto *snmpLayout = new QVBoxLayout(snmpGroup);

    auto *snmpRow = new QHBoxLayout;
    m_snmpEnabled = new QCheckBox(QStringLiteral("Опрос включён"), snmpGroup);
    m_snmpEnabled->setObjectName(QStringLiteral("otherDeviceSnmpEnabled"));
    m_snmpEnabled->setToolTip(QStringLiteral("equipment.snmp_enabled (legacy SNMP)"));
    m_snmpCommunity = new QLineEdit(snmpGroup);
    m_snmpCommunity->setObjectName(QStringLiteral("otherDeviceSnmpCommunity"));
    m_snmpCommunity->setPlaceholderText(QStringLiteral("community (public)"));
    snmpRow->addWidget(m_snmpEnabled);
    snmpRow->addWidget(m_snmpCommunity, 1);
    snmpLayout->addLayout(snmpRow);

    auto *snmpHint = new QLabel(QStringLiteral(
        "IP-адреса - на вкладке <b>Сеть</b>; настройки сохраняет "
        "глобальная кнопка <b>💾 Сохранить</b>."), snmpGroup);
    QFont snmpHintFont = snmpHint->font();
    snmpHintFont.setPointSize(qMax(8, snmpHintFont.pointSize() - 1));
    snmpHint->setFont(snmpHintFont);
    snmpHint->setStyleSheet(QStringLiteral("color: #666;"));
    snmpHint->setWordWrap(true);
    snmpLayout->addWidget(snmpHint);
    layout->addWidget(snmpGroup);

    // --- Мониторинг ИБП (UPS MIB, RFC 1628) -------------------------------
    m_upsMonitor = new UpsMonitorWidget(this);
    m_upsMonitor->setVisible(false);
    layout->addWidget(m_upsMonitor);

    layout->addStretch();
}

void OtherDeviceWidget::setEquipmentId(const QString &id)
{
    m_equipmentId = id;
    if (m_upsMonitor && m_isUps)
        m_upsMonitor->setEquipmentId(id);
}

void OtherDeviceWidget::setUpsMode(bool ups)
{
    m_forcedUps = ups;
    applyUpsMode(ups);
}

void OtherDeviceWidget::applyUpsMode(bool ups)
{
    m_isUps = ups;
    if (m_upsMonitor) {
        m_upsMonitor->setEquipmentId(ups ? m_equipmentId : QString());
        m_upsMonitor->setVisible(ups);
    }
}

void OtherDeviceWidget::loadData()
{
    loadDeviceInfo();
    loadParentInfo();
    loadNotWorkingStatus();

    // SNMP-флаг + community: то же equipment-поле, что у всего
    // оборудования. IP-адреса берутся из network_interfaces.
    if (m_equipmentId.isEmpty()) {
        m_snmpEnabled->setChecked(false);
        m_snmpCommunity->clear();
        m_snmpEnabled->setEnabled(false);
        m_snmpCommunity->setEnabled(false);
    } else {
        DbQuery q = dbu::select(
            "SELECT COALESCE(snmp_enabled, 0), "
            "       COALESCE(snmp_community, '') "
            "FROM equipment WHERE id = ?", {m_equipmentId});
        if (q.next()) {
            m_snmpEnabled->setChecked(q.value(0).toInt() != 0);
            m_snmpCommunity->setText(q.value(1).toString());
        }
        m_snmpEnabled->setEnabled(true);
        m_snmpCommunity->setEnabled(true);
    }

    if (m_upsMonitor && m_isUps)
        m_upsMonitor->loadData();

    updateButtons();
}

void OtherDeviceWidget::loadDeviceInfo()
{
    if (m_equipmentId.isEmpty()) {
        m_contextLabel->setText(QStringLiteral("🔧 Прочее оборудование"));
        m_identityHint->setText(QStringLiteral("Оборудование не выбрано."));
        m_typeName.clear();
        m_modelDictTypes.clear();
        if (m_modelCombo) {
            m_modelCombo->clear();
            m_modelCombo->setEditText(QString());
        }
        applyUpsMode(m_forcedUps);
        return;
    }

    DbQuery q = dbu::select(
        "SELECT COALESCE(et.name, e.category, ''), COALESCE(e.model, ''), "
        "COALESCE(e.inventory_number, ''), COALESCE(e.serial_number, ''), "
        "COALESCE(m.name, ''), COALESCE(e.network_name, ''), "
        "COALESCE(e.alias, ''), COALESCE(e.category, ''), "
        "COALESCE(e.legacy_type_tag, '') "
        "FROM equipment e "
        "LEFT JOIN equipment_types et ON et.id = e.type_id "
        "LEFT JOIN manufacturers m ON m.id = e.manufacturer_id "
        "WHERE e.id = ?", {m_equipmentId});

    QString typeName, model, inventory, serial, manufacturer, netName, alias;
    QString category, legacyTag;
    if (q.next()) {
        typeName     = q.value(0).toString();
        model        = q.value(1).toString();
        inventory    = q.value(2).toString();
        serial       = q.value(3).toString();
        manufacturer = q.value(4).toString();
        netName      = q.value(5).toString();
        alias        = q.value(6).toString();
        category     = q.value(7).toString().trimmed().toLower();
        legacyTag    = q.value(8).toString();
    }

    // ИБП: категория/legacy-тег/название типа. MainWindow дополнительно
    // передаёт режим для новой карточки, когда данных в БД ещё нет.
    const bool nameLooksUps =
        typeName.contains(QStringLiteral("ибп"), Qt::CaseInsensitive)
        || typeName.contains(QStringLiteral("ups"), Qt::CaseInsensitive)
        || typeName.contains(QStringLiteral("бесперебой"), Qt::CaseInsensitive);
    const bool detectedUps = category == QLatin1String("ups")
                             || legacyTag == QLatin1String("IBP")
                             || nameLooksUps;
    applyUpsMode(m_forcedUps || detectedUps);

    // Источник моделей - справочник класса (Монитор -> monitor, ИБП -> ibp,
    // Мышь -> mouse, Сканер -> scaner …; сетевые классы обслуживает
    // NetDeviceWidget). Неизвестный тип - ручной ввод без подсказок.
    m_typeName = typeName;
    m_modelDictTypes.clear();
    const QString dictCode = dictmodels::codeForTypeName(typeName);
    if (!dictCode.isEmpty() && dictCode != QStringLiteral("net"))
        m_modelDictTypes << dictCode;
    if (m_modelCombo) {
        m_modelCombo->clear();
        m_modelCombo->addItems(dictmodels::listModels(m_modelDictTypes));
        if (m_modelCombo->completer())
            m_modelCombo->completer()->setModel(m_modelCombo->model());
        m_modelCombo->setEditText(model);
    }

    // Заголовок: сетевое имя -> псевдоним (модель/инв.№ - фолбэк),
    // единое правило именования.
    QString label = QStringLiteral("🔧 Прочее оборудование");
    if (!typeName.isEmpty())
        label += QStringLiteral(" (%1)").arg(typeName);
    if (!netName.trimmed().isEmpty())
        label += QStringLiteral(": %1").arg(netName.trimmed());
    else if (!alias.trimmed().isEmpty())
        label += QStringLiteral(": %1").arg(alias.trimmed());
    else if (!model.isEmpty())
        label += QStringLiteral(": %1").arg(model);
    else if (!inventory.isEmpty())
        label += QStringLiteral(" - инв. № %1").arg(inventory);
    m_contextLabel->setText(label);

    // Мелкая подсказка идентификации (правится на вкладке Информация).
    const auto dash = QStringLiteral("-");
    m_identityHint->setText(QStringLiteral(
        "Производитель: %1 · Серийный №: %2 · Инв. №: %3  "
        "(реквизиты - на вкладке <b>Информация</b>)")
        .arg(manufacturer.isEmpty() ? dash : manufacturer,
             serial.isEmpty() ? dash : serial,
             inventory.isEmpty() ? dash : inventory));
}

void OtherDeviceWidget::loadParentInfo()
{
    m_parentLabel->setText(QStringLiteral("Не подключено"));

    if (m_equipmentId.isEmpty())
        return;

    // Имя родителя: инв.№/модель -> сетевое имя -> псевдоним (alias).
    DbQuery q = dbu::select(
        "SELECT p.id, COALESCE(NULLIF(TRIM(COALESCE(p.inventory_number, '') || "
        "' ' || COALESCE(p.model, '')), ''), NULLIF(p.network_name, ''), "
        "NULLIF(p.alias, ''), p.id) AS parent_title, "
        "COALESCE(NULLIF(e.parent_equipment_id, '') <> '', 0) AS has_parent "
        "FROM equipment e LEFT JOIN equipment p ON p.id = e.parent_equipment_id "
        "WHERE e.id = ?", {m_equipmentId});

    if (q.next() && q.value(2).toInt() != 0)
        m_parentLabel->setText(QStringLiteral("Подключено к: %1")
                                   .arg(q.value(1).toString()));
}

void OtherDeviceWidget::loadNotWorkingStatus()
{
    if (m_equipmentId.isEmpty()) {
        m_stateLabel->setText(QStringLiteral("Оборудование не выбрано."));
        return;
    }

    DbQuery q = dbu::select(
        "SELECT COALESCE(is_not_working, 0), COALESCE(CAST(status AS TEXT), ''), "
        "COALESCE(et.name, e.category, '') "
        "FROM equipment e LEFT JOIN equipment_types et ON et.id = e.type_id "
        "WHERE e.id = ?", {m_equipmentId});

    if (!q.next())
        return;

    const bool notWorking = q.value(0).toInt() != 0;
    const QString status = q.value(1).toString();

    const auto statusTitle = [](const QString &value) -> QString {
        if (value == QLatin1String("working")) return QStringLiteral("исправен");
        if (value == QLatin1String("repair"))  return QStringLiteral("в ремонте");
        if (value == QLatin1String("storage")) return QStringLiteral("на хранении");
        if (value == QLatin1String("broken"))  return QStringLiteral("неисправен");
        return value;
    };

    // Флажок Не работает (notwork) редактируется на Информация.
    m_stateLabel->setTextFormat(Qt::RichText);
    m_stateLabel->setText(QStringLiteral("<span style=\"color: %1; font-weight: bold;\">%2</span> · Статус: %3")
        .arg(notWorking ? QStringLiteral("#b21c1c")
                        : QStringLiteral("#1b7a1b"),
             notWorking ? QStringLiteral("Не работает")
                        : QStringLiteral("Работает"),
             statusTitle(status)));
}

void OtherDeviceWidget::updateButtons()
{
    const bool hasEquipment = !m_equipmentId.isEmpty();
    const bool hasParent = m_parentLabel &&
        m_parentLabel->text().startsWith(QStringLiteral("Подключено к:"));

    m_btnAttach->setEnabled(hasEquipment);
    m_btnDetach->setEnabled(hasEquipment && hasParent);
    if (m_modelCombo)
        m_modelCombo->setEnabled(hasEquipment);
}

// ---------------------------------------------------------------------
// Привязка к ПК (право equipment_edit; дерево хранит PCL-связи)
// ---------------------------------------------------------------------
void OtherDeviceWidget::attachToPc()
{
    if (m_equipmentId.isEmpty())
        return;
    if (!hasEditPermission())
        return;

    const QVariant location = dbu::scalar(
        "SELECT location_id FROM equipment WHERE id = ?", {m_equipmentId});

    SelectHostDialog dlg(this, location.toString(), m_equipmentId);
    if (dlg.exec() != QDialog::Accepted)
        return;

    const QString parentId = dlg.selectedId();
    if (parentId.isEmpty())
        return;

    const bool ok = dbu::execute(
        "UPDATE equipment SET parent_equipment_id = ?, "
        "updated_at = CURRENT_TIMESTAMP WHERE id = ?", {parentId, m_equipmentId});
    if (!ok) {
        dbu::showError(this, QStringLiteral("Не удалось подключить к ПК."));
        return;
    }

    DatabaseManager::instance().logAction(
        QStringLiteral("edit"), QStringLiteral("equipment"), m_equipmentId,
        QStringLiteral("Подключено к ПК (PCL): %1").arg(dlg.selectedTitle()));

    loadParentInfo();
    updateButtons();
    emit structureChanged(); // дерево рисует PCL-связи - перечитать
}

void OtherDeviceWidget::detachFromPc()
{
    if (m_equipmentId.isEmpty())
        return;
    if (!hasEditPermission())
        return;

    const QVariant parent = dbu::scalar(
        "SELECT COALESCE(parent_equipment_id, '') FROM equipment WHERE id = ?",
        {m_equipmentId});
    if (parent.toString().isEmpty()) {
        QMessageBox::information(this, QStringLiteral("Отключение"),
                                 QStringLiteral("Устройство не подключено к ПК."));
        return;
    }

    const QMessageBox::StandardButton answer = QMessageBox::question(
        this, QStringLiteral("Отключение"),
        QStringLiteral("Отключить устройство от ПК <b>%1</b>?")
            .arg(m_parentLabel->text().mid(QStringLiteral("Подключено к:").size()).trimmed()));
    if (answer != QMessageBox::Yes)
        return;

    const bool ok = dbu::execute(
        "UPDATE equipment SET parent_equipment_id = NULL, "
        "updated_at = CURRENT_TIMESTAMP WHERE id = ?", {m_equipmentId});
    if (!ok) {
        dbu::showError(this, QStringLiteral("Не удалось отключить устройство."));
        return;
    }

    DatabaseManager::instance().logAction(
        QStringLiteral("edit"), QStringLiteral("equipment"), m_equipmentId,
        QStringLiteral("Отключено от ПК (PCL): %1").arg(parent.toString()));

    loadParentInfo();
    updateButtons();
    emit structureChanged();
}

// ---------------------------------------------------------------------
// SNMP
// ---------------------------------------------------------------------
bool OtherDeviceWidget::snmpEnabled() const
{
    return m_snmpEnabled && m_snmpEnabled->isChecked();
}

QString OtherDeviceWidget::snmpCommunity() const
{
    return m_snmpCommunity ? m_snmpCommunity->text().trimmed() : QString();
}

void OtherDeviceWidget::refreshAfterSave()
{
    updateButtons();
    if (m_upsMonitor && m_isUps) {
        m_upsMonitor->setEquipmentId(m_equipmentId);
        // refresh сам решит, опрашивать ли устройство: только если
        // SNMP включён и на вкладке Сеть есть хотя бы один IPv4.
        m_upsMonitor->refresh();
    }
}

// ---------------------------------------------------------------------
// Модель - значение комбо читает глобальное сохранение
// (MainWindow::saveEquipmentData: колонка model + ensureEntry в
// справочник класса). Отдельный UPDATE здесь не нужен.
// ---------------------------------------------------------------------
QString OtherDeviceWidget::currentModelText() const
{
    return m_modelCombo ? m_modelCombo->currentText().trimmed() : QString();
}

void OtherDeviceWidget::setModelDictTypes(const QStringList &codes)
{
    const QString prev = m_modelCombo ? m_modelCombo->currentText() : QString();
    m_modelDictTypes = codes;
    if (!m_modelCombo)
        return;
    m_modelCombo->clear();
    m_modelCombo->addItems(dictmodels::listModels(m_modelDictTypes));
    if (m_modelCombo->completer())
        m_modelCombo->completer()->setModel(m_modelCombo->model());
    m_modelCombo->setEditText(prev);
}

// ---------------------------------------------------------------------
// Сервисное
// ---------------------------------------------------------------------
bool OtherDeviceWidget::hasEditPermission()
{
    DatabaseManager &db = DatabaseManager::instance();
    if (db.hasPermission(QStringLiteral("equipment_edit")))
        return true;

    db.logAction(QStringLiteral("access_denied"), QStringLiteral("permission"),
                 QStringLiteral("equipment_edit"),
                 QStringLiteral("Отказано в доступе: equipment_edit"));
    QMessageBox::warning(this, QStringLiteral("Доступ запрещён"),
        QStringLiteral("Недостаточно прав для выполнения этого действия.\n\n"
                       "Обратитесь к администратору."));
    return false;
}

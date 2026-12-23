#include "equipmentinfowidget.h"

#include "database/db_utils.h"
#include "database/databasemanager.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDate>
#include <QDateEdit>
#include <QDebug>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QScrollArea>
#include <QSet>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QSqlError>
#include <QSqlQuery>
#include <QSqlRecord>
#include <QTime>
#include <QVBoxLayout>
#include <QVariant>
#include "database/dbquery.h"
#include "database/sqldialect.h"

namespace {

// Пустая дата: значение ниже реальных дат, отображается как не указана.
QDate emptyDate() { return QDate(1900, 1, 1); }

QDate dateFromVariant(const QVariant &value)
{
    if (!value.isValid() || value.isNull())
        return emptyDate();
    const QDate date = QDate::fromString(value.toString(), Qt::ISODate);
    return date.isValid() ? date : emptyDate();
}

QVariant dateToVariant(const QDateEdit *edit)
{
    if (!edit || edit->date() == emptyDate())
        return QVariant();
    return edit->date().toString(Qt::ISODate);
}

QVariant checkedDateToVariant(const QCheckBox *check, const QDateEdit *edit)
{
    if (!check || !check->isChecked())
        return QVariant();
    return dateToVariant(edit);
}

QDateEdit *createDateEdit(QWidget *parent)
{
    auto *edit = new QDateEdit(parent);
    edit->setCalendarPopup(true);
    edit->setDisplayFormat(QStringLiteral("dd.MM.yyyy"));
    edit->setMinimumDate(emptyDate());
    edit->setSpecialValueText(QStringLiteral("не указана"));
    edit->setDate(emptyDate());
    return edit;
}

QWidget *createDateRow(QCheckBox *check, QDateEdit *edit, QWidget *parent)
{
    auto *container = new QWidget(parent);
    auto *layout = new QHBoxLayout(container);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(8);
    layout->addWidget(check);
    layout->addWidget(edit, 1);
    QObject::connect(check, &QCheckBox::toggled, edit, &QWidget::setEnabled);
    edit->setEnabled(check->isChecked());
    return container;
}

void setDateValue(QDateEdit *edit, const QVariant &value)
{
    if (edit)
        edit->setDate(dateFromVariant(value));
}

void setCheckedDateValue(QCheckBox *check, QDateEdit *edit, const QVariant &value)
{
    if (!check || !edit)
        return;
    const QDate date = dateFromVariant(value);
    const bool valid = date != emptyDate();
    edit->setDate(date);
    check->setChecked(valid);
    edit->setEnabled(valid);
}

QString comboValue(const QComboBox *combo)
{
    if (!combo)
        return QString();
    const QVariant data = combo->currentData();
    if (data.isValid() && !data.toString().isEmpty())
        return data.toString();
    return QString();
}

QVariant editableComboTextValue(const QComboBox *combo)
{
    if (!combo)
        return QVariant();
    const QString text = combo->currentText().trimmed();
    if (text.isEmpty())
        return QVariant();

    const int index = combo->currentIndex();
    if (index >= 0 && combo->itemText(index).trimmed() == text
        && combo->currentData().toString().isEmpty()) {
        return QVariant(); // пункт-заглушка Не указано
    }
    return text;
}

void setEditableComboValue(QComboBox *combo, const QString &text)
{
    if (!combo)
        return;
    const QString trimmed = text.trimmed();
    if (trimmed.isEmpty()) {
        combo->setCurrentIndex(0);
        return;
    }
    const int index = combo->findText(trimmed, Qt::MatchFixedString);
    if (index >= 0) {
        combo->setCurrentIndex(index);
    } else {
        combo->setCurrentIndex(-1);
        combo->setEditText(trimmed);
    }
}

void setNdsValue(QComboBox *combo, const QVariant &value)
{
    if (!combo)
        return;
    const double rate = value.isValid() && !value.isNull() ? value.toDouble() : 0.0;
    const QString text = QString::number(rate, 'g', 10);
    const int index = combo->findText(text);
    if (index >= 0) {
        combo->setCurrentIndex(index);
    } else {
        combo->setCurrentIndex(-1);
        combo->setEditText(text);
    }
}

// Имя записи справочника по id. SQL берётся из фиксированного набора,
// поэтому значения в текст запроса не подставляются.
QString referenceName(const QString &table, const QString &id)
{
    static const QHash<QString, QString> queries = {
        { QStringLiteral("manufacturers"),
          QStringLiteral("SELECT name FROM manufacturers WHERE id = ?") },
        { QStringLiteral("responsible_persons"),
          QStringLiteral("SELECT name FROM responsible_persons WHERE id = ?") },
        { QStringLiteral("suppliers"),
          QStringLiteral("SELECT name FROM suppliers WHERE id = ?") }
    };
    const auto it = queries.constFind(table);
    if (it == queries.constEnd() || id.isEmpty())
        return QString();
    const QVariant name = dbu::scalar(it.value(), { id });
    return name.isValid() ? name.toString() : QString();
}

void selectReference(QComboBox *combo, const QString &id, const QString &table)
{
    if (!combo)
        return;
    if (id.isEmpty()) {
        combo->setCurrentIndex(0);
        return;
    }

    int index = combo->findData(id);
    if (index < 0) {
        const QString name = referenceName(table, id);
        const QSignalBlocker blocker(combo);
        combo->addItem(name.isEmpty() ? id : name, id);
        index = combo->count() - 1;
    }
    combo->setCurrentIndex(index);
}

QString categoryForTag(const QString &tag)
{
    const QString value = tag.trimmed();
    if (value.compare(QLatin1String("PC"), Qt::CaseInsensitive) == 0)
        return QStringLiteral("pc");
    if (value.compare(QLatin1String("Printer"), Qt::CaseInsensitive) == 0
        || value.compare(QLatin1String("MFU"), Qt::CaseInsensitive) == 0
        || value.compare(QLatin1String("KOpir"), Qt::CaseInsensitive) == 0) {
        return QStringLiteral("printer");
    }
    if (value.compare(QLatin1String("MONITOR"), Qt::CaseInsensitive) == 0)
        return QStringLiteral("monitor");
    if (value.compare(QLatin1String("NET"), Qt::CaseInsensitive) == 0)
        return QStringLiteral("network");
    if (value.compare(QLatin1String("IBP"), Qt::CaseInsensitive) == 0)
        return QStringLiteral("ups");
    if (value.compare(QLatin1String("SCANER"), Qt::CaseInsensitive) == 0)
        return QStringLiteral("scanner");
    return QStringLiteral("other");
}

QString normalizedCategory(const QString &category)
{
    const QString value = category.trimmed().toLower();
    if (value == QLatin1String("pc") || value == QLatin1String("printer")
        || value == QLatin1String("monitor") || value == QLatin1String("network")
        || value == QLatin1String("ups") || value == QLatin1String("scanner")) {
        return value;
    }
    return QStringLiteral("other");
}

void resolveLocationChain(const QString &locationId, QString *buildingId,
                          QString *floorId, QString *roomId)
{
    if (buildingId)
        buildingId->clear();
    if (floorId)
        floorId->clear();
    if (roomId)
        roomId->clear();

    QString current = locationId;
    QSet<QString> visited;
    while (!current.isEmpty() && !visited.contains(current)) {
        visited.insert(current);
        DbQuery query = dbu::select(
            "SELECT type, COALESCE(parent_id, '') FROM locations WHERE id = ?",
            { current });
        if (!query.next())
            break;

        const QString type = query.value(0).toString();
        if (type == QLatin1String("building") && buildingId)
            *buildingId = current;
        else if (type == QLatin1String("floor") && floorId)
            *floorId = current;
        else if (type == QLatin1String("room") && roomId)
            *roomId = current;

        current = query.value(1).toString();
    }
}

QVariant locationNameVariant(const QString &id)
{
    if (id.isEmpty())
        return QVariant();
    const QVariant name = dbu::scalar("SELECT name FROM locations WHERE id = ?", { id });
    return name.isValid() ? name : QVariant();
}

void setRowVisible(QFormLayout *form, QWidget *field, bool visible)
{
    if (!form || !field)
        return;
    field->setVisible(visible);
    if (QWidget *label = form->labelForField(field))
        label->setVisible(visible);
}

} // namespace

EquipmentInfoWidget::EquipmentInfoWidget(QWidget *parent)
    : QWidget(parent)
{
    setupUi();
}

void EquipmentInfoWidget::setupUi()
{
    auto *outerLayout = new QVBoxLayout(this);
    outerLayout->setContentsMargins(4, 4, 4, 4);

    auto *scrollArea = new QScrollArea(this);
    scrollArea->setWidgetResizable(true);
    scrollArea->setFrameShape(QFrame::NoFrame);

    auto *content = new QWidget(scrollArea);
    auto *contentLayout = new QVBoxLayout(content);
    contentLayout->setContentsMargins(0, 0, 8, 0);
    contentLayout->setSpacing(8);

    contentLayout->addWidget(createObjectGroup());
    contentLayout->addWidget(createLocationGroup());
    contentLayout->addWidget(createDimensionsGroup());
    contentLayout->addWidget(createResponsibleGroup());
    contentLayout->addWidget(createAccountingGroup());
    m_systemGroup = createSystemGroup();
    contentLayout->addWidget(m_systemGroup);
    contentLayout->addStretch();

    scrollArea->setWidget(content);
    outerLayout->addWidget(scrollArea);

    fillStaticCombos();
    applyCategoryVisibility();

    connect(m_buildingCombo, &QComboBox::currentIndexChanged,
            this, &EquipmentInfoWidget::onBuildingChanged);
    connect(m_floorCombo, &QComboBox::currentIndexChanged,
            this, &EquipmentInfoWidget::onFloorChanged);
    connect(m_roomCombo, &QComboBox::currentIndexChanged,
            this, &EquipmentInfoWidget::onRoomChanged);
    connect(m_legacyTypeCombo, &QComboBox::currentIndexChanged,
            this, &EquipmentInfoWidget::onLegacyTypeChanged);
    connect(m_typeCombo, &QComboBox::currentIndexChanged,
            this, &EquipmentInfoWidget::onTypeChanged);

    connectDirtyTracking();

    m_loading = true;
    resetForm();
    m_loading = false;
    setDirty(false);
    applyCategoryVisibility();
}

QGroupBox *EquipmentInfoWidget::createObjectGroup()
{
    auto *group = new QGroupBox(QStringLiteral("Информация об объекте"), this);
    m_objectForm = new QFormLayout(group);
    m_objectForm->setLabelAlignment(Qt::AlignRight);
    m_objectForm->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);

    m_idLabel = new QLabel(QStringLiteral("-"), group);
    m_idLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);

    m_typeCombo = new QComboBox(group);
    m_legacyTypeCombo = new QComboBox(group);

    m_inventoryEdit = new QLineEdit(group);
    m_nomenclatureEdit = new QLineEdit(group);
    m_modelEdit = new QLineEdit(group);

    m_manufacturerCombo = new QComboBox(group);
    m_manufacturerCombo->setEditable(true);
    m_manufacturerCombo->setInsertPolicy(QComboBox::NoInsert);

    m_serialEdit = new QLineEdit(group);
    m_partNumberEdit = new QLineEdit(group);
    m_networkNameEdit = new QLineEdit(group);
    m_aliasEdit = new QLineEdit(group);

    m_purposeCombo = new QComboBox(group);
    m_purposeCombo->setEditable(true);
    m_purposeCombo->setInsertPolicy(QComboBox::NoInsert);

    m_barcodeEdit = new QLineEdit(group);
    m_sealEdit = new QLineEdit(group);

    m_sealDateCheck = new QCheckBox(QStringLiteral("указана"), group);
    m_sealDateEdit = createDateEdit(group);

    m_notWorkingCheck = new QCheckBox(QStringLiteral("Не в работе"), group);

    m_objectForm->addRow(QStringLiteral("№ в базе:"), m_idLabel);
    m_objectForm->addRow(QStringLiteral("Тип техники:"), m_typeCombo);
    m_objectForm->addRow(QStringLiteral("Тег типа:"), m_legacyTypeCombo);
    m_objectForm->addRow(QStringLiteral("Инвентарный номер:"), m_inventoryEdit);
    m_objectForm->addRow(QStringLiteral("Номенклатурный номер:"), m_nomenclatureEdit);
    m_objectForm->addRow(QStringLiteral("Модель:"), m_modelEdit);
    m_objectForm->addRow(QStringLiteral("Производитель:"), m_manufacturerCombo);
    m_objectForm->addRow(QStringLiteral("Серийный номер:"), m_serialEdit);
    m_objectForm->addRow(QStringLiteral("Парт-номер:"), m_partNumberEdit);
    m_objectForm->addRow(QStringLiteral("Сетевое имя:"), m_networkNameEdit);
    m_objectForm->addRow(QStringLiteral("Псевдоним:"), m_aliasEdit);
    m_objectForm->addRow(QStringLiteral("Назначение:"), m_purposeCombo);
    m_objectForm->addRow(QStringLiteral("Штрихкод/QR:"), m_barcodeEdit);
    m_objectForm->addRow(QStringLiteral("№ пломбы:"), m_sealEdit);
    m_objectForm->addRow(QStringLiteral("Дата пломбы:"),
                         createDateRow(m_sealDateCheck, m_sealDateEdit, group));
    m_objectForm->addRow(m_notWorkingCheck);

    return group;
}

QGroupBox *EquipmentInfoWidget::createLocationGroup()
{
    auto *group = new QGroupBox(QStringLiteral("Местонахождение"), this);
    m_locationForm = new QFormLayout(group);
    m_locationForm->setLabelAlignment(Qt::AlignRight);
    m_locationForm->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);

    m_buildingCombo = new QComboBox(group);
    m_floorCombo = new QComboBox(group);
    m_roomCombo = new QComboBox(group);
    m_containerCombo = new QComboBox(group);
    m_parentEquipmentCombo = new QComboBox(group);
    m_socketEdit = new QLineEdit(group);

    m_locationForm->addRow(QStringLiteral("Здание:"), m_buildingCombo);
    m_locationForm->addRow(QStringLiteral("Этаж:"), m_floorCombo);
    m_locationForm->addRow(QStringLiteral("Кабинет:"), m_roomCombo);
    m_locationForm->addRow(QStringLiteral("Контейнер:"), m_containerCombo);
    m_locationForm->addRow(QStringLiteral("В составе:"), m_parentEquipmentCombo);
    m_locationForm->addRow(QStringLiteral("№ розетки:"), m_socketEdit);

    return group;
}

QGroupBox *EquipmentInfoWidget::createResponsibleGroup()
{
    auto *group = new QGroupBox(QStringLiteral("Ответственные"), this);
    auto *form = new QFormLayout(group);
    form->setLabelAlignment(Qt::AlignRight);
    form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);

    m_responsibleCombo = new QComboBox(group);
    m_matResponsibleCombo = new QComboBox(group);
    m_telephoneEdit = new QLineEdit(group);

    form->addRow(QStringLiteral("Ответственный:"), m_responsibleCombo);
    form->addRow(QStringLiteral("МОЛ:"), m_matResponsibleCombo);
    form->addRow(QStringLiteral("Телефон:"), m_telephoneEdit);

    return group;
}

QGroupBox *EquipmentInfoWidget::createAccountingGroup()
{
    auto *group = new QGroupBox(QStringLiteral("Учёт и эксплуатация"), this);
    m_accountingForm = new QFormLayout(group);
    m_accountingForm->setLabelAlignment(Qt::AlignRight);
    m_accountingForm->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);

    m_statusCombo = new QComboBox(group);
    m_conditionCombo = new QComboBox(group);
    m_conditionCombo->setEditable(true);
    m_conditionCombo->setInsertPolicy(QComboBox::NoInsert);

    m_osCombo = new QComboBox(group);
    m_osCombo->setEditable(true);
    m_osCombo->setInsertPolicy(QComboBox::NoInsert);

    m_antivirusEdit = new QLineEdit(group);

    m_priceSpin = new QDoubleSpinBox(group);
    m_priceSpin->setRange(0.0, 1000000000000.0);
    m_priceSpin->setDecimals(2);
    m_priceSpin->setSuffix(QStringLiteral(" руб."));

    m_bookValueSpin = new QDoubleSpinBox(group);
    m_bookValueSpin->setRange(0.0, 1000000000000.0);
    m_bookValueSpin->setDecimals(2);
    m_bookValueSpin->setSuffix(QStringLiteral(" руб."));

    m_ndsCombo = new QComboBox(group);
    m_ndsCombo->setEditable(true);
    m_ndsCombo->setInsertPolicy(QComboBox::NoInsert);

    m_arrivalDateEdit = createDateEdit(group);
    m_invoiceNumberEdit = new QLineEdit(group);
    m_invoiceDateEdit = createDateEdit(group);
    m_requestRefEdit = new QLineEdit(group);
    m_supplierCombo = new QComboBox(group);

    m_warrantyCheck = new QCheckBox(QStringLiteral("указана"), group);
    m_warrantyDateEdit = createDateEdit(group);
    m_warrantyScopeCombo = new QComboBox(group);

    m_writtenOffCheck = new QCheckBox(QStringLiteral("Списано"), group);
    m_writeOffDateCheck = new QCheckBox(QStringLiteral("указана"), group);
    m_writeOffDateEdit = createDateEdit(group);

    m_offBalanceCheck = new QCheckBox(QStringLiteral("Не на балансе"), group);
    m_offBalanceDateEdit = createDateEdit(group);

    m_lastInventoryCheck = new QCheckBox(QStringLiteral("указана"), group);
    m_lastInventoryDateEdit = createDateEdit(group);

    m_pageCounterSpin = new QSpinBox(group);
    m_pageCounterSpin->setRange(0, 1000000000);
    m_pagesPrintedSpin = new QSpinBox(group);
    m_pagesPrintedSpin->setRange(0, 1000000000);

    m_notesEdit = new QPlainTextEdit(group);
    m_notesEdit->setFixedHeight(80);

    m_accountingForm->addRow(QStringLiteral("Статус:"), m_statusCombo);
    m_accountingForm->addRow(QStringLiteral("Состояние:"), m_conditionCombo);
    m_accountingForm->addRow(QStringLiteral("ОС:"), m_osCombo);
    m_accountingForm->addRow(QStringLiteral("Антивирус:"), m_antivirusEdit);
    m_accountingForm->addRow(QStringLiteral("Цена, руб.:"), m_priceSpin);
    m_accountingForm->addRow(QStringLiteral("Балансовая стоимость, руб.:"), m_bookValueSpin);
    m_accountingForm->addRow(QStringLiteral("Ставка НДС:"), m_ndsCombo);
    m_accountingForm->addRow(QStringLiteral("Дата поступления:"), m_arrivalDateEdit);
    m_accountingForm->addRow(QStringLiteral("Счёт-фактура №:"), m_invoiceNumberEdit);
    m_accountingForm->addRow(QStringLiteral("Дата счёта:"), m_invoiceDateEdit);
    m_accountingForm->addRow(QStringLiteral("Заявка №:"), m_requestRefEdit);
    m_accountingForm->addRow(QStringLiteral("Поставщик:"), m_supplierCombo);
    m_accountingForm->addRow(QStringLiteral("Гарантия до:"),
                             createDateRow(m_warrantyCheck, m_warrantyDateEdit, group));
    m_accountingForm->addRow(QStringLiteral("Область гарантии:"), m_warrantyScopeCombo);
    m_accountingForm->addRow(m_writtenOffCheck);
    m_accountingForm->addRow(QStringLiteral("Дата списания:"),
                             createDateRow(m_writeOffDateCheck, m_writeOffDateEdit, group));
    m_accountingForm->addRow(m_offBalanceCheck);
    m_accountingForm->addRow(QStringLiteral("Дата снятия с баланса:"), m_offBalanceDateEdit);
    m_accountingForm->addRow(QStringLiteral("Дата последней инвентаризации:"),
                             createDateRow(m_lastInventoryCheck,
                                           m_lastInventoryDateEdit, group));
    m_accountingForm->addRow(QStringLiteral("Счётчик страниц:"), m_pageCounterSpin);
    m_accountingForm->addRow(QStringLiteral("Напечатано страниц:"), m_pagesPrintedSpin);
    m_accountingForm->addRow(QStringLiteral("Примечания:"), m_notesEdit);

    return group;
}

QGroupBox *EquipmentInfoWidget::createDimensionsGroup()
{
    auto *group = new QGroupBox(QStringLiteral("Габариты и монтаж"), this);
    group->setObjectName(QStringLiteral("dimensionsGroup"));
    auto *form = new QFormLayout(group);
    form->setLabelAlignment(Qt::AlignRight);
    form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);

    const auto makeSpin = [&](const QString &objectName,
                              const QString &tooltip) {
        auto *spin = new QSpinBox(group);
        spin->setObjectName(objectName);
        spin->setRange(0, 5000);
        spin->setSuffix(QStringLiteral(" мм"));
        spin->setSpecialValueText(QStringLiteral("не задана"));
        spin->setToolTip(tooltip);
        return spin;
    };
    m_widthMmSpin = makeSpin(
        QStringLiteral("rackWidthMmSpin"),
        QStringLiteral("Ширина оборудования, мм (0 — размер не задан)."));
    m_heightMmSpin = makeSpin(
        QStringLiteral("rackHeightMmSpin"),
        QStringLiteral("Высота оборудования, мм (1U = 44,45 мм)."));
    m_depthMmSpin = makeSpin(
        QStringLiteral("rackDepthMmSpin"),
        QStringLiteral("Глубина оборудования, мм."));

    m_mountTypeCombo = new QComboBox(group);
    m_mountTypeCombo->setObjectName(QStringLiteral("rackMountTypeCombo"));
    m_mountTypeCombo->addItem(QStringLiteral("Не указан"), QString());
    m_mountTypeCombo->addItem(QStringLiteral("19\" стойка (стандарт)"),
                              QStringLiteral("rack19"));
    m_mountTypeCombo->addItem(QStringLiteral("DIN-рейка"), QStringLiteral("din"));
    m_mountTypeCombo->addItem(QStringLiteral("Полка / горизонтально"),
                              QStringLiteral("shelf"));
    m_mountTypeCombo->addItem(QStringLiteral("Вертикально"),
                              QStringLiteral("vertical"));
    m_mountTypeCombo->addItem(QStringLiteral("Прочее"), QStringLiteral("other"));

    form->addRow(QStringLiteral("Ширина:"), m_widthMmSpin);
    form->addRow(QStringLiteral("Высота:"), m_heightMmSpin);
    form->addRow(QStringLiteral("Глубина:"), m_depthMmSpin);
    form->addRow(QStringLiteral("Монтаж:"), m_mountTypeCombo);
    return group;
}

QGroupBox *EquipmentInfoWidget::createSystemGroup()
{
    auto *group = new QGroupBox(QStringLiteral("Идентификация системного блока"), this);
    auto *form = new QFormLayout(group);
    form->setLabelAlignment(Qt::AlignRight);
    form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);

    m_systemModelEdit = new QLineEdit(group);
    m_systemManufacturerEdit = new QLineEdit(group);
    m_biosVersionEdit = new QLineEdit(group);
    m_biosDateCheck = new QCheckBox(QStringLiteral("указана"), group);
    m_biosDateEdit = createDateEdit(group);

    form->addRow(QStringLiteral("Модель системного блока:"), m_systemModelEdit);
    form->addRow(QStringLiteral("Производитель СБ:"), m_systemManufacturerEdit);
    form->addRow(QStringLiteral("BIOS версия:"), m_biosVersionEdit);
    form->addRow(QStringLiteral("Дата BIOS:"),
                 createDateRow(m_biosDateCheck, m_biosDateEdit, group));

    return group;
}

void EquipmentInfoWidget::fillStaticCombos()
{
    dbu::fillCombo(
        m_typeCombo,
        "SELECT id, name FROM equipment_types ORDER BY sort_order, name COLLATE NOCASE",
        {}, QStringLiteral("Не указан"));

    DbQuery typeQuery = dbu::select("SELECT id, category FROM equipment_types");
    while (typeQuery.next())
        m_typeCategories.insert(typeQuery.value(0).toString(),
                                typeQuery.value(1).toString());

    m_legacyTypeCombo->clear();
    m_legacyTypeCombo->addItem(QStringLiteral("Не указан"), QString());
    const char *tags[] = {
        "PC", "Printer", "MFU", "KOpir", "MONITOR", "NET", "OT", "PHOTO",
        "FAX", "PHONE", "ZIP", "SCANER", "USB", "SOUND", "IBP", "FS",
        "KEYB", "MOUSE", "CNT"
    };
    for (const char *tag : tags) {
        const QString value = QString::fromLatin1(tag);
        m_legacyTypeCombo->addItem(value, value);
    }

    dbu::fillCombo(
        m_manufacturerCombo,
        "SELECT id, name FROM manufacturers ORDER BY name COLLATE NOCASE",
        {}, QStringLiteral("Не указан"));
    m_manufacturerCombo->setEditable(true);
    m_manufacturerCombo->setInsertPolicy(QComboBox::NoInsert);

    m_purposeCombo->clear();
    m_purposeCombo->addItem(QStringLiteral("Не указано"), QString());
    const QStringList purposes = {
        QStringLiteral("Рабочая станция"), QStringLiteral("Сервер"),
        QStringLiteral("АРМ"), QStringLiteral("Принтер"), QStringLiteral("МФУ"),
        QStringLiteral("Копир"), QStringLiteral("Сканер"), QStringLiteral("Монитор"),
        QStringLiteral("Сетевое оборудование"), QStringLiteral("ИБП"),
        QStringLiteral("Телефон"), QStringLiteral("Прочее")
    };
    for (const QString &purpose : purposes)
        m_purposeCombo->addItem(purpose, purpose);

    m_statusCombo->clear();
    m_statusCombo->addItem(QStringLiteral("В работе"), QStringLiteral("working"));
    m_statusCombo->addItem(QStringLiteral("В ремонте"), QStringLiteral("repair"));
    m_statusCombo->addItem(QStringLiteral("На складе"), QStringLiteral("storage"));
    m_statusCombo->addItem(QStringLiteral("Неисправно"), QStringLiteral("broken"));

    m_conditionCombo->clear();
    m_conditionCombo->addItem(QStringLiteral("Не указано"), QString());
    const QStringList conditions = {
        QStringLiteral("Рабочее"), QStringLiteral("Требует ремонта"),
        QStringLiteral("Неисправно"), QStringLiteral("Списанное")
    };
    for (const QString &condition : conditions)
        m_conditionCombo->addItem(condition, condition);

    dbu::fillCombo(
        m_osCombo,
        "SELECT name, name FROM dictionaries "
        "WHERE dict_type = 'os' AND COALESCE(is_archived, 0) = 0 "
        "ORDER BY name COLLATE NOCASE",
        {}, QStringLiteral("Не указана"));
    m_osCombo->setEditable(true);
    m_osCombo->setInsertPolicy(QComboBox::NoInsert);

    m_ndsCombo->clear();
    for (int rate : { 0, 10, 18, 20 })
        m_ndsCombo->addItem(QString::number(rate), rate);

    m_warrantyScopeCombo->clear();
    m_warrantyScopeCombo->addItem(QStringLiteral("Не указана"), QString());
    m_warrantyScopeCombo->addItem(QStringLiteral("Компьютер целиком"),
                                  QStringLiteral("system"));
    m_warrantyScopeCombo->addItem(QStringLiteral("Комплектующие"),
                                  QStringLiteral("components"));

    dbu::fillCombo(
        m_responsibleCombo,
        "SELECT id, name FROM responsible_persons ORDER BY name COLLATE NOCASE",
        {}, QStringLiteral("Не указан"));
    dbu::fillCombo(
        m_matResponsibleCombo,
        "SELECT id, name FROM responsible_persons ORDER BY name COLLATE NOCASE",
        {}, QStringLiteral("Не указан"));
    dbu::fillCombo(
        m_supplierCombo,
        "SELECT id, name FROM suppliers ORDER BY name COLLATE NOCASE",
        {}, QStringLiteral("Не указан"));

    reloadBuildings(QString());
    reloadFloors(QString(), QString());
    reloadRooms(QString(), QString());
    reloadContainers(QString());
    reloadParentEquipment(QString());
}

void EquipmentInfoWidget::connectDirtyTracking()
{
    const QList<QLineEdit *> lineEdits = {
        m_inventoryEdit, m_nomenclatureEdit, m_modelEdit, m_serialEdit,
        m_partNumberEdit, m_networkNameEdit, m_aliasEdit, m_barcodeEdit,
        m_sealEdit, m_socketEdit, m_telephoneEdit, m_antivirusEdit,
        m_invoiceNumberEdit, m_requestRefEdit, m_systemModelEdit,
        m_systemManufacturerEdit, m_biosVersionEdit
    };
    for (QLineEdit *edit : lineEdits) {
        connect(edit, &QLineEdit::textChanged,
                this, [this]() { markDirty(); });
    }

    const QList<QComboBox *> combos = {
        m_typeCombo, m_legacyTypeCombo, m_manufacturerCombo, m_purposeCombo,
        m_buildingCombo, m_floorCombo, m_roomCombo, m_containerCombo,
        m_parentEquipmentCombo, m_responsibleCombo, m_matResponsibleCombo,
        m_statusCombo, m_conditionCombo, m_osCombo, m_ndsCombo,
        m_supplierCombo, m_warrantyScopeCombo, m_mountTypeCombo
    };
    for (QComboBox *combo : combos) {
        connect(combo, QOverload<int>::of(&QComboBox::currentIndexChanged),
                this, [this]() { markDirty(); });
        connect(combo, &QComboBox::currentTextChanged,
                this, [this]() { markDirty(); });
    }

    const QList<QCheckBox *> checks = {
        m_sealDateCheck, m_notWorkingCheck, m_warrantyCheck,
        m_writtenOffCheck, m_writeOffDateCheck, m_offBalanceCheck,
        m_lastInventoryCheck, m_biosDateCheck
    };
    for (QCheckBox *check : checks) {
        connect(check, &QCheckBox::toggled, this, [this]() { markDirty(); });
    }

    const QList<QDateEdit *> dateEdits = {
        m_sealDateEdit, m_arrivalDateEdit, m_invoiceDateEdit, m_warrantyDateEdit,
        m_writeOffDateEdit, m_offBalanceDateEdit, m_lastInventoryDateEdit,
        m_biosDateEdit
    };
    for (QDateEdit *edit : dateEdits) {
        connect(edit, &QDateEdit::dateChanged, this, [this]() { markDirty(); });
    }

    connect(m_priceSpin, QOverload<double>::of(&QDoubleSpinBox::valueChanged),
            this, [this]() { markDirty(); });
    connect(m_bookValueSpin, QOverload<double>::of(&QDoubleSpinBox::valueChanged),
            this, [this]() { markDirty(); });
    connect(m_pageCounterSpin, QOverload<int>::of(&QSpinBox::valueChanged),
            this, [this]() { markDirty(); });
    connect(m_pagesPrintedSpin, QOverload<int>::of(&QSpinBox::valueChanged),
            this, [this]() { markDirty(); });
    for (QSpinBox *spin : { m_widthMmSpin, m_heightMmSpin, m_depthMmSpin }) {
        connect(spin, QOverload<int>::of(&QSpinBox::valueChanged),
                this, [this]() { markDirty(); });
    }
    connect(m_notesEdit, &QPlainTextEdit::textChanged,
            this, [this]() { markDirty(); });
}

void EquipmentInfoWidget::reloadBuildings(const QString &selectedId)
{
    const QSignalBlocker blocker(m_buildingCombo);
    m_buildingCombo->clear();
    m_buildingCombo->addItem(QStringLiteral("Не указано"), QString());

    DbQuery query = dbu::select(
        "SELECT id, name FROM locations "
        "WHERE type = 'building' "
        "ORDER BY name COLLATE NOCASE");
    while (query.next())
        m_buildingCombo->addItem(query.value(1).toString(), query.value(0));

    const int index = selectedId.isEmpty() ? 0 : m_buildingCombo->findData(selectedId);
    m_buildingCombo->setCurrentIndex(index >= 0 ? index : 0);
}

void EquipmentInfoWidget::reloadFloors(const QString &buildingId, const QString &selectedId)
{
    const QSignalBlocker blocker(m_floorCombo);
    m_floorCombo->clear();
    m_floorCombo->addItem(QStringLiteral("Не указано"), QString());

    if (!buildingId.isEmpty()) {
        DbQuery query = dbu::select(
            "SELECT id, name FROM locations "
            "WHERE type = 'floor' AND parent_id = ? ORDER BY name COLLATE NOCASE",
            { buildingId });
        while (query.next())
            m_floorCombo->addItem(query.value(1).toString(), query.value(0));
    }

    const int index = selectedId.isEmpty() ? 0 : m_floorCombo->findData(selectedId);
    m_floorCombo->setCurrentIndex(index >= 0 ? index : 0);
}

void EquipmentInfoWidget::reloadRooms(const QString &floorId, const QString &selectedId)
{
    const QSignalBlocker blocker(m_roomCombo);
    m_roomCombo->clear();
    m_roomCombo->addItem(QStringLiteral("Не указано"), QString());

    if (!floorId.isEmpty()) {
        DbQuery query = dbu::select(
            "SELECT id, name FROM locations "
            "WHERE type = 'room' AND parent_id = ? ORDER BY name COLLATE NOCASE",
            { floorId });
        while (query.next())
            m_roomCombo->addItem(query.value(1).toString(), query.value(0));
    }

    const int index = selectedId.isEmpty() ? 0 : m_roomCombo->findData(selectedId);
    m_roomCombo->setCurrentIndex(index >= 0 ? index : 0);
}

void EquipmentInfoWidget::reloadContainers(const QString &selectedId)
{
    const QSignalBlocker blocker(m_containerCombo);
    m_containerCombo->clear();
    m_containerCombo->addItem(QStringLiteral("Не указано"), QString());

    const QString locationId = currentLocationId();
    DbQuery query;
    if (locationId.isEmpty()) {
        query = dbu::select(
            "SELECT id, name FROM containers ORDER BY name COLLATE NOCASE");
    } else {
        query = dbu::select(
            "SELECT id, name FROM containers WHERE location_id = ? "
            "ORDER BY name COLLATE NOCASE", { locationId });
    }
    while (query.next())
        m_containerCombo->addItem(query.value(1).toString(), query.value(0));

    const int index = selectedId.isEmpty() ? 0 : m_containerCombo->findData(selectedId);
    m_containerCombo->setCurrentIndex(index >= 0 ? index : 0);
}

void EquipmentInfoWidget::reloadParentEquipment(const QString &selectedId)
{
    const QSignalBlocker blocker(m_parentEquipmentCombo);
    m_parentEquipmentCombo->clear();
    m_parentEquipmentCombo->addItem(QStringLiteral("Не выбрано"), QString());

    DbQuery query = dbu::select(
        "SELECT id, TRIM(COALESCE(inventory_number, '') || "
        "CASE WHEN COALESCE(inventory_number, '') <> '' "
        "          AND COALESCE(model, '') <> '' THEN ' - ' ELSE '' END || "
        "COALESCE(model, '')) AS title "
        "FROM equipment WHERE (? = '' OR id <> ?) "
        "ORDER BY title COLLATE NOCASE",
        { m_equipmentId, m_equipmentId });
    while (query.next()) {
        const QString id = query.value(0).toString();
        QString title = query.value(1).toString();
        if (title.isEmpty())
            title = id;
        m_parentEquipmentCombo->addItem(title, id);
    }

    int index = selectedId.isEmpty() ? 0 : m_parentEquipmentCombo->findData(selectedId);
    if (index < 0 && !selectedId.isEmpty()) {
        const QVariant title = dbu::scalar(
            "SELECT TRIM(COALESCE(inventory_number, '') || "
            "CASE WHEN COALESCE(inventory_number, '') <> '' "
            "          AND COALESCE(model, '') <> '' THEN ' - ' ELSE '' END || "
            "COALESCE(model, '')) FROM equipment WHERE id = ?", { selectedId });
        m_parentEquipmentCombo->addItem(
            title.isValid() && !title.toString().isEmpty() ? title.toString() : selectedId,
            selectedId);
        index = m_parentEquipmentCombo->count() - 1;
    }
    m_parentEquipmentCombo->setCurrentIndex(index >= 0 ? index : 0);
}

void EquipmentInfoWidget::onBuildingChanged()
{
    if (m_loading)
        return;
    m_unmappedLocationId.clear();
    const QString buildingId = comboValue(m_buildingCombo);
    reloadFloors(buildingId, QString());
    reloadRooms(QString(), QString());
    reloadContainers(QString());
}

void EquipmentInfoWidget::onFloorChanged()
{
    if (m_loading)
        return;
    m_unmappedLocationId.clear();
    reloadRooms(comboValue(m_floorCombo), QString());
    reloadContainers(QString());
}

void EquipmentInfoWidget::onRoomChanged()
{
    if (m_loading)
        return;
    m_unmappedLocationId.clear();
    reloadContainers(QString());
}

void EquipmentInfoWidget::onLegacyTypeChanged()
{
    if (m_loading)
        return;
    applyCategoryVisibility();
    emit legacyTypeChanged(legacyType(), category());
}

void EquipmentInfoWidget::onTypeChanged()
{
    if (m_loading)
        return;
    applyCategoryVisibility();
    emit legacyTypeChanged(legacyType(), category());
}

void EquipmentInfoWidget::markDirty()
{
    if (m_loading)
        return;
    setDirty(true);
}

void EquipmentInfoWidget::setDirty(bool dirty)
{
    if (m_dirty == dirty)
        return;
    m_dirty = dirty;
    emit dirtyChanged(m_dirty);
}

void EquipmentInfoWidget::applyCategoryVisibility()
{
    const QString currentCategory = category();
    const bool isPc = currentCategory == QLatin1String("pc");
    const bool isPrinter = currentCategory == QLatin1String("printer");
    const bool showCounters = isPc || isPrinter;

    if (m_systemGroup)
        m_systemGroup->setVisible(isPc);

    setRowVisible(m_accountingForm, m_pageCounterSpin, showCounters);
    setRowVisible(m_accountingForm, m_pagesPrintedSpin, showCounters);

    setRowVisible(m_locationForm, m_containerCombo, !isPrinter);
    setRowVisible(m_locationForm, m_parentEquipmentCombo, !isPrinter);
    setRowVisible(m_locationForm, m_socketEdit, !isPrinter);
}

void EquipmentInfoWidget::resetForm()
{
    m_idLabel->setText(m_equipmentId.isEmpty() ? QStringLiteral("-") : m_equipmentId);

    const QList<QLineEdit *> lineEdits = {
        m_inventoryEdit, m_nomenclatureEdit, m_modelEdit, m_serialEdit,
        m_partNumberEdit, m_networkNameEdit, m_aliasEdit, m_barcodeEdit,
        m_sealEdit, m_socketEdit, m_telephoneEdit, m_antivirusEdit,
        m_invoiceNumberEdit, m_requestRefEdit, m_systemModelEdit,
        m_systemManufacturerEdit, m_biosVersionEdit
    };
    for (QLineEdit *edit : lineEdits)
        edit->clear();

    m_notesEdit->clear();

    m_manufacturerCombo->setCurrentIndex(0);
    m_purposeCombo->setCurrentIndex(0);
    m_statusCombo->setCurrentIndex(0);
    m_conditionCombo->setCurrentIndex(0);
    m_osCombo->setCurrentIndex(0);
    setNdsValue(m_ndsCombo, 0);
    m_warrantyScopeCombo->setCurrentIndex(0);
    m_responsibleCombo->setCurrentIndex(0);
    m_matResponsibleCombo->setCurrentIndex(0);
    m_supplierCombo->setCurrentIndex(0);

    m_notWorkingCheck->setChecked(false);
    m_writtenOffCheck->setChecked(false);
    m_offBalanceCheck->setChecked(false);

    setCheckedDateValue(m_sealDateCheck, m_sealDateEdit, QVariant());
    setDateValue(m_arrivalDateEdit, QVariant());
    setDateValue(m_invoiceDateEdit, QVariant());
    setCheckedDateValue(m_warrantyCheck, m_warrantyDateEdit, QVariant());
    setCheckedDateValue(m_writeOffDateCheck, m_writeOffDateEdit, QVariant());
    setDateValue(m_offBalanceDateEdit, QVariant());
    setCheckedDateValue(m_lastInventoryCheck, m_lastInventoryDateEdit, QVariant());
    setCheckedDateValue(m_biosDateCheck, m_biosDateEdit, QVariant());

    m_priceSpin->setValue(0.0);
    m_bookValueSpin->setValue(0.0);
    m_pageCounterSpin->setValue(0);
    m_pagesPrintedSpin->setValue(0);
    m_widthMmSpin->setValue(0);
    m_heightMmSpin->setValue(0);
    m_depthMmSpin->setValue(0);
    m_mountTypeCombo->setCurrentIndex(0);

    // Тип и тег не сбрасываются: новая карточка наследует контекст текущей.
    m_unmappedLocationId.clear();
    reloadBuildings(QString());
    reloadFloors(QString(), QString());
    reloadRooms(QString(), QString());
    reloadContainers(QString());
    reloadParentEquipment(QString());

    m_loadedLocationId.clear();
    m_loadedContainerId.clear();

    applyCategoryVisibility();
}

void EquipmentInfoWidget::setLegacyTypeValue(const QString &tag)
{
    const QString wanted = tag.trimmed();
    const QSignalBlocker blocker(m_legacyTypeCombo);

    int index = wanted.isEmpty() ? 0 : m_legacyTypeCombo->findData(wanted);
    if (index < 0 && !wanted.isEmpty()) {
        m_legacyTypeCombo->addItem(wanted, wanted);
        index = m_legacyTypeCombo->count() - 1;
    }
    m_legacyTypeCombo->setCurrentIndex(index >= 0 ? index : 0);
}

QString EquipmentInfoWidget::currentLocationId() const
{
    const QString roomId = comboValue(m_roomCombo);
    if (!roomId.isEmpty())
        return roomId;

    const QString floorId = comboValue(m_floorCombo);
    if (!floorId.isEmpty())
        return floorId;

    const QString buildingId = comboValue(m_buildingCombo);
    if (!buildingId.isEmpty())
        return buildingId;

    return m_unmappedLocationId;
}

QString EquipmentInfoWidget::selectedManufacturerName() const
{
    const QString name = m_manufacturerCombo->currentText().trimmed();
    if (name.isEmpty() || name == QStringLiteral("Не указан"))
        return QString();
    return name;
}

QString EquipmentInfoWidget::ensureManufacturer(const QString &name)
{
    if (name.isEmpty())
        return QString();

    const int index = m_manufacturerCombo->findText(name, Qt::MatchFixedString);
    if (index >= 0) {
        const QString id = m_manufacturerCombo->itemData(index).toString();
        if (!id.isEmpty())
            return id;
    }

    const QVariant existing = dbu::scalar(
        "SELECT id FROM manufacturers WHERE name = ? COLLATE NOCASE", { name });
    if (existing.isValid())
        return existing.toString();

    const QString id = DatabaseManager::generateUuid();
    if (!dbu::execute("INSERT INTO manufacturers (id, name) VALUES (?, ?)",
                      { id, name })) {
        return QString();
    }
    return id;
}

QString EquipmentInfoWidget::legacyType() const
{
    const QVariant data = m_legacyTypeCombo->currentData();
    if (data.isValid() && !data.toString().isEmpty())
        return data.toString();
    return QString();
}

QString EquipmentInfoWidget::category() const
{
    const QString tag = legacyType();
    if (!tag.isEmpty())
        return categoryForTag(tag);

    const QString typeId = comboValue(m_typeCombo);
    if (!typeId.isEmpty() && m_typeCategories.contains(typeId))
        return normalizedCategory(m_typeCategories.value(typeId));

    return QStringLiteral("other");
}

void EquipmentInfoWidget::setEquipmentId(const QString &id)
{
    m_equipmentId = id;
    m_idLabel->setText(id.isEmpty() ? QStringLiteral("-") : id);
    m_loadedLocationId.clear();
    m_loadedContainerId.clear();
    m_unmappedLocationId.clear();
    reloadParentEquipment(QString());
    setDirty(false);
}

void EquipmentInfoWidget::setLegacyType(const QString &tag)
{
    const QString oldTag = legacyType();
    const QString oldCategory = category();

    setLegacyTypeValue(tag);
    applyCategoryVisibility();

    if (oldTag != legacyType() || oldCategory != category())
        emit legacyTypeChanged(legacyType(), category());
}

void EquipmentInfoWidget::load()
{
    if (m_equipmentId.isEmpty()) {
        m_loading = true;
        resetForm();
        m_loading = false;
        setDirty(false);
        return;
    }

    DbQuery query = dbu::select(
        "SELECT type_id, legacy_type_tag, inventory_number, nomenclature_number, "
        "       model, manufacturer_id, serial_number, part_number, network_name, "
        "       alias, purpose, barcode, seal_number, seal_date, is_not_working, "
        "       location_id, container_id, parent_equipment_id, socket, "
        "       responsible_id, mat_responsible_id, telephone, status, `condition`, "
        "       os, antivirus, price, book_value, nds_rate, arrival_date, "
        "       invoice_number, invoice_date, request_ref, supplier_id, "
        "       warranty_until, warranty_scope, is_written_off, write_off_date, "
        "       is_off_balance, off_balance_date, last_inventory_date, "
        "       page_counter, pages_printed, notes, system_model, "
        "       system_manufacturer, bios_version, bios_date, "
        "       width_mm, height_mm, depth_mm, mount_type "
        "FROM equipment WHERE id = ?",
        { m_equipmentId });

    if (!query.next()) {
        qWarning() << "EquipmentInfoWidget: карточка не найдена:" << m_equipmentId;
        m_loading = true;
        resetForm();
        m_loading = false;
        setDirty(false);
        return;
    }

    const QSqlRecord record = query.record();
    const auto value = [&query, &record](const char *name) -> QVariant {
        const int index = record.indexOf(QString::fromLatin1(name));
        return index >= 0 ? query.value(index) : QVariant();
    };

    const QString oldTag = legacyType();
    const QString oldCategory = category();

    m_loading = true;
    m_idLabel->setText(m_equipmentId);

    const QString typeId = value("type_id").toString();
    int typeIndex = typeId.isEmpty() ? 0 : m_typeCombo->findData(typeId);
    if (typeIndex < 0) {
        m_typeCombo->addItem(typeId, typeId);
        typeIndex = m_typeCombo->count() - 1;
    }
    m_typeCombo->setCurrentIndex(typeIndex >= 0 ? typeIndex : 0);

    setLegacyTypeValue(value("legacy_type_tag").toString());

    m_inventoryEdit->setText(value("inventory_number").toString());
    m_nomenclatureEdit->setText(value("nomenclature_number").toString());
    m_modelEdit->setText(value("model").toString());

    selectReference(m_manufacturerCombo, value("manufacturer_id").toString(),
                    QStringLiteral("manufacturers"));

    m_serialEdit->setText(value("serial_number").toString());
    m_partNumberEdit->setText(value("part_number").toString());
    m_networkNameEdit->setText(value("network_name").toString());
    m_aliasEdit->setText(value("alias").toString());

    setEditableComboValue(m_purposeCombo, value("purpose").toString());

    m_barcodeEdit->setText(value("barcode").toString());
    m_sealEdit->setText(value("seal_number").toString());
    setCheckedDateValue(m_sealDateCheck, m_sealDateEdit, value("seal_date"));
    m_notWorkingCheck->setChecked(value("is_not_working").toBool());

    selectReference(m_responsibleCombo, value("responsible_id").toString(),
                    QStringLiteral("responsible_persons"));
    selectReference(m_matResponsibleCombo, value("mat_responsible_id").toString(),
                    QStringLiteral("responsible_persons"));
    m_telephoneEdit->setText(value("telephone").toString());

    const QString status = value("status").toString();
    int statusIndex = m_statusCombo->findData(status);
    if (statusIndex < 0 && !status.isEmpty()) {
        m_statusCombo->addItem(status, status);
        statusIndex = m_statusCombo->count() - 1;
    }
    m_statusCombo->setCurrentIndex(statusIndex >= 0 ? statusIndex : 0);

    setEditableComboValue(m_conditionCombo, value("condition").toString());
    setEditableComboValue(m_osCombo, value("os").toString());
    m_antivirusEdit->setText(value("antivirus").toString());
    m_priceSpin->setValue(value("price").toDouble());
    m_bookValueSpin->setValue(value("book_value").toDouble());
    setNdsValue(m_ndsCombo, value("nds_rate"));
    setDateValue(m_arrivalDateEdit, value("arrival_date"));
    m_invoiceNumberEdit->setText(value("invoice_number").toString());
    setDateValue(m_invoiceDateEdit, value("invoice_date"));
    m_requestRefEdit->setText(value("request_ref").toString());

    selectReference(m_supplierCombo, value("supplier_id").toString(),
                    QStringLiteral("suppliers"));

    setCheckedDateValue(m_warrantyCheck, m_warrantyDateEdit, value("warranty_until"));

    const QString scope = value("warranty_scope").toString();
    const int scopeIndex = scope.isEmpty() ? 0 : m_warrantyScopeCombo->findData(scope);
    m_warrantyScopeCombo->setCurrentIndex(scopeIndex >= 0 ? scopeIndex : 0);

    m_writtenOffCheck->setChecked(value("is_written_off").toBool());
    setCheckedDateValue(m_writeOffDateCheck, m_writeOffDateEdit,
                        value("write_off_date"));
    m_offBalanceCheck->setChecked(value("is_off_balance").toBool());
    setDateValue(m_offBalanceDateEdit, value("off_balance_date"));
    setCheckedDateValue(m_lastInventoryCheck, m_lastInventoryDateEdit,
                        value("last_inventory_date"));

    m_pageCounterSpin->setValue(value("page_counter").toInt());
    m_pagesPrintedSpin->setValue(value("pages_printed").toInt());
    m_notesEdit->setPlainText(value("notes").toString());

    m_systemModelEdit->setText(value("system_model").toString());
    m_systemManufacturerEdit->setText(value("system_manufacturer").toString());
    m_biosVersionEdit->setText(value("bios_version").toString());
    setCheckedDateValue(m_biosDateCheck, m_biosDateEdit, value("bios_date"));

    m_widthMmSpin->setValue(value("width_mm").toInt());
    m_heightMmSpin->setValue(value("height_mm").toInt());
    m_depthMmSpin->setValue(value("depth_mm").toInt());
    {
        const QString mountType = value("mount_type").toString().trimmed();
        int mountIdx = mountType.isEmpty()
            ? 0 : m_mountTypeCombo->findData(mountType);
        if (mountIdx < 0) {
            m_mountTypeCombo->addItem(mountType, mountType);
            mountIdx = m_mountTypeCombo->count() - 1;
        }
        m_mountTypeCombo->setCurrentIndex(mountIdx);
    }

    const QString locationId = value("location_id").toString();
    const QString containerId = value("container_id").toString();

    QString buildingId;
    QString floorId;
    QString roomId;
    resolveLocationChain(locationId, &buildingId, &floorId, &roomId);

    m_unmappedLocationId.clear();
    if (buildingId.isEmpty() && floorId.isEmpty() && roomId.isEmpty()
        && !locationId.isEmpty()) {
        m_unmappedLocationId = locationId;
    }

    reloadBuildings(buildingId);
    reloadFloors(buildingId, floorId);
    reloadRooms(floorId, roomId);
    reloadContainers(containerId);

    if (!containerId.isEmpty() && m_containerCombo->findData(containerId) < 0) {
        const QVariant name = dbu::scalar(
            "SELECT name FROM containers WHERE id = ?", { containerId });
        const QSignalBlocker blocker(m_containerCombo);
        m_containerCombo->addItem(name.isValid() ? name.toString() : containerId,
                                  containerId);
        m_containerCombo->setCurrentIndex(m_containerCombo->count() - 1);
    }

    reloadParentEquipment(value("parent_equipment_id").toString());

    m_loadedLocationId = currentLocationId();
    m_loadedContainerId = comboValue(m_containerCombo);

    applyCategoryVisibility();
    m_loading = false;
    setDirty(false);

    if (oldTag != legacyType() || oldCategory != category())
        emit legacyTypeChanged(legacyType(), category());
}

bool EquipmentInfoWidget::validate(QStringList *errors) const
{
    QStringList found;

    const QString currentCategory = category();

    // V1: для ПК обязательны сетевое имя, псевдоним и хотя бы один уровень локации.
    if (currentCategory == QLatin1String("pc")) {
        if (m_networkNameEdit->text().trimmed().isEmpty()
            || m_aliasEdit->text().trimmed().isEmpty()
            || currentLocationId().isEmpty()) {
            found << QStringLiteral("Заполните сетевое имя/псевдоним/филиал.");
        }
    }

    // V2: кабинет без этажа или этаж без здания недопустимы.
    const QString buildingId = comboValue(m_buildingCombo);
    const QString floorId = comboValue(m_floorCombo);
    const QString roomId = comboValue(m_roomCombo);
    if ((!roomId.isEmpty() && floorId.isEmpty())
        || (!floorId.isEmpty() && buildingId.isEmpty())) {
        found << QStringLiteral("Заполните вышестоящий уровень размещения.");
    }

    // V3: модель обязательна для ПК, сетевого оборудования и печатающей техники.
    if ((currentCategory == QLatin1String("pc")
         || currentCategory == QLatin1String("network")
         || currentCategory == QLatin1String("printer"))
        && m_modelEdit->text().trimmed().isEmpty()) {
        found << QStringLiteral("Укажите модель техники.");
    }

    // V4: инвентарный номер не должен повторяться.
    const QString inventory = m_inventoryEdit->text().trimmed();
    if (!inventory.isEmpty()) {
        DbQuery query = dbu::select(
            "SELECT 1 FROM equipment WHERE inventory_number = ? "
            "AND (? = '' OR id <> ?) LIMIT 1",
            { inventory, m_equipmentId, m_equipmentId });
        if (query.next())
            found << QStringLiteral("Инвентарный номер уже используется другой карточкой.");
    }

    // V5: дата списания без флага Списано допускается намеренно.

    if (errors)
        *errors = found;
    return found.isEmpty();
}

bool EquipmentInfoWidget::save(QString *errorOut)
{
    if (errorOut)
        errorOut->clear();

    QStringList errors;
    if (!validate(&errors)) {
        if (errorOut)
            *errorOut = errors.join(QLatin1Char('\n'));
        return false;
    }

    const auto nullableId = [](const QString &value) -> QVariant {
        return value.isEmpty() ? QVariant() : QVariant(value);
    };
    const auto textValue = [](const QLineEdit *edit) -> QVariant {
        const QString text = edit ? edit->text().trimmed() : QString();
        return text.isEmpty() ? QVariant() : QVariant(text);
    };
    const auto comboRef = [](const QComboBox *combo) -> QVariant {
        const QString value = comboValue(combo);
        return value.isEmpty() ? QVariant() : QVariant(value);
    };

    const bool isNew = m_equipmentId.isEmpty();
    const QString newLocationId = currentLocationId();
    const QString newContainerId = comboValue(m_containerCombo);
    const bool placementChanged = (newLocationId != m_loadedLocationId)
                                  || (newContainerId != m_loadedContainerId);

    QString reason;
    if (!isNew && placementChanged) {
        bool accepted = false;
        reason = QInputDialog::getText(
            this, QStringLiteral("Перемещение техники"),
            QStringLiteral("Причина перемещения:"), QLineEdit::Normal,
            QStringLiteral("Перемещение техники"), &accepted).trimmed();
        if (!accepted) {
            if (errorOut)
                *errorOut = QStringLiteral("Сохранение отменено пользователем.");
            return false;
        }
        if (reason.isEmpty())
            reason = QStringLiteral("Перемещение техники");
    }

    const QString inventory = m_inventoryEdit->text().trimmed();
    const QString model = m_modelEdit->text().trimmed();
    const QString manufacturerName = selectedManufacturerName();
    const QString ndsText = QString(m_ndsCombo->currentText())
                                .replace(QLatin1Char(','), QLatin1Char('.')).trimmed();
    bool ndsOk = false;
    const double ndsRate = ndsText.toDouble(&ndsOk);

    QString status = comboValue(m_statusCombo);
    if (status.isEmpty())
        status = QStringLiteral("working");

    QSqlDatabase db = DatabaseManager::instance().database();
    if (!db.transaction()) {
        if (errorOut)
            *errorOut = QStringLiteral("Не удалось начать транзакцию.");
        return false;
    }

    const QString id = isNew ? DatabaseManager::generateUuid() : m_equipmentId;
    const QString now = dbu::nowIso();

    // Новый производитель создаётся внутри транзакции, чтобы откатиться
    // вместе с основным INSERT/UPDATE.
    const QString manufacturerId = ensureManufacturer(manufacturerName);
    if (!manufacturerName.isEmpty() && manufacturerId.isEmpty()) {
        db.rollback();
        if (errorOut)
            *errorOut = QStringLiteral("Не удалось сохранить производителя.");
        return false;
    }

    QStringList columns;
    QVariantList values;
    const auto add = [&columns, &values](const char *column, const QVariant &value) {
        columns << SqlDialect::instance().quoteIdentifier(QString::fromLatin1(column));
        values << value;
    };

    add("type_id", comboRef(m_typeCombo));
    add("category", category());
    add("legacy_type_tag", comboRef(m_legacyTypeCombo));
    add("inventory_number", textValue(m_inventoryEdit));
    add("nomenclature_number", textValue(m_nomenclatureEdit));
    add("model", textValue(m_modelEdit));
    add("manufacturer_id", nullableId(manufacturerId));
    add("serial_number", textValue(m_serialEdit));
    add("part_number", textValue(m_partNumberEdit));
    add("network_name", textValue(m_networkNameEdit));
    add("alias", textValue(m_aliasEdit));
    add("purpose", editableComboTextValue(m_purposeCombo));
    add("barcode", textValue(m_barcodeEdit));
    add("seal_number", textValue(m_sealEdit));
    add("seal_date", checkedDateToVariant(m_sealDateCheck, m_sealDateEdit));
    add("is_not_working", m_notWorkingCheck->isChecked());
    add("location_id", nullableId(newLocationId));
    add("container_id", nullableId(newContainerId));
    add("parent_equipment_id", comboRef(m_parentEquipmentCombo));
    add("socket", textValue(m_socketEdit));
    add("responsible_id", comboRef(m_responsibleCombo));
    add("mat_responsible_id", comboRef(m_matResponsibleCombo));
    add("telephone", textValue(m_telephoneEdit));
    add("status", status);
    add("condition", editableComboTextValue(m_conditionCombo));
    add("os", editableComboTextValue(m_osCombo));
    add("antivirus", textValue(m_antivirusEdit));
    add("price", m_priceSpin->value());
    add("book_value", m_bookValueSpin->value());
    add("nds_rate", ndsOk ? QVariant(ndsRate) : QVariant(0.0));
    add("arrival_date", dateToVariant(m_arrivalDateEdit));
    add("invoice_number", textValue(m_invoiceNumberEdit));
    add("invoice_date", dateToVariant(m_invoiceDateEdit));
    add("request_ref", textValue(m_requestRefEdit));
    add("supplier_id", comboRef(m_supplierCombo));
    add("warranty_until", checkedDateToVariant(m_warrantyCheck, m_warrantyDateEdit));
    add("warranty_scope", comboRef(m_warrantyScopeCombo));
    add("is_written_off", m_writtenOffCheck->isChecked());
    add("write_off_date", checkedDateToVariant(m_writeOffDateCheck, m_writeOffDateEdit));
    add("is_off_balance", m_offBalanceCheck->isChecked());
    add("off_balance_date", dateToVariant(m_offBalanceDateEdit));
    add("last_inventory_date",
        checkedDateToVariant(m_lastInventoryCheck, m_lastInventoryDateEdit));
    add("page_counter", m_pageCounterSpin->value());
    add("pages_printed", m_pagesPrintedSpin->value());
    {
        const QString notes = m_notesEdit->toPlainText().trimmed();
        add("notes", notes.isEmpty() ? QVariant() : QVariant(notes));
    }
    add("system_model", textValue(m_systemModelEdit));
    add("system_manufacturer", textValue(m_systemManufacturerEdit));
    add("bios_version", textValue(m_biosVersionEdit));
    add("bios_date", checkedDateToVariant(m_biosDateCheck, m_biosDateEdit));
    add("width_mm", m_widthMmSpin->value());
    add("height_mm", m_heightMmSpin->value());
    add("depth_mm", m_depthMmSpin->value());
    add("mount_type", comboValue(m_mountTypeCombo));

    bool ok = true;
    QString error;

    if (isNew) {
        QStringList insertColumns = columns;
        QVariantList insertValues = values;
        insertColumns.prepend(QStringLiteral("id"));
        insertValues.prepend(id);
        insertColumns.append(QStringLiteral("created_at"));
        insertValues.append(now);
        insertColumns.append(QStringLiteral("updated_at"));
        insertValues.append(now);

        QStringList placeholders;
        for (int i = 0; i < insertColumns.size(); ++i)
            placeholders << QStringLiteral("?");

        DbQuery query(db);
        query.prepare(QStringLiteral("INSERT INTO equipment (%1) VALUES (%2)")
                          .arg(insertColumns.join(QStringLiteral(", ")),
                               placeholders.join(QStringLiteral(", "))));
        for (const QVariant &value : insertValues)
            query.addBindValue(value);
        if (!query.exec()) {
            ok = false;
            error = query.lastError().text();
        }
    } else {
        QStringList assignments;
        for (const QString &column : columns)
            assignments << column + QStringLiteral(" = ?");
        assignments << QStringLiteral("updated_at = ?");

        DbQuery query(db);
        query.prepare(QStringLiteral("UPDATE equipment SET %1 WHERE id = ?")
                          .arg(assignments.join(QStringLiteral(", "))));
        for (const QVariant &value : values)
            query.addBindValue(value);
        query.addBindValue(now);
        query.addBindValue(id);
        if (!query.exec()) {
            ok = false;
            error = query.lastError().text();
        }
    }

    if (ok && !isNew && placementChanged) {
        DbQuery movement(db);
        movement.prepare(
            "INSERT INTO movements (id, equipment_id, from_location_id, "
            "to_location_id, from_container_id, to_container_id, reason, date, "
            "time, user_login, from_location_text, to_location_text) "
            "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)");
        movement.addBindValue(DatabaseManager::generateUuid());
        movement.addBindValue(id);
        movement.addBindValue(nullableId(m_loadedLocationId));
        movement.addBindValue(nullableId(newLocationId));
        movement.addBindValue(nullableId(m_loadedContainerId));
        movement.addBindValue(nullableId(newContainerId));
        movement.addBindValue(reason);
        movement.addBindValue(QDate::currentDate().toString(Qt::ISODate));
        movement.addBindValue(QTime::currentTime().toString(QStringLiteral("HH:mm:ss")));
        movement.addBindValue(DatabaseManager::instance().currentUserLogin());
        movement.addBindValue(locationNameVariant(m_loadedLocationId));
        movement.addBindValue(locationNameVariant(newLocationId));
        if (!movement.exec()) {
            ok = false;
            error = movement.lastError().text();
        }
    }

    if (!ok) {
        db.rollback();
        if (errorOut) {
            *errorOut = error.isEmpty()
                            ? QStringLiteral("Не удалось сохранить карточку техники.")
                            : error;
        }
        return false;
    }

    if (!db.commit()) {
        const QString commitError = db.lastError().text();
        db.rollback();
        if (errorOut) {
            *errorOut = commitError.isEmpty()
                            ? QStringLiteral("Не удалось зафиксировать транзакцию.")
                            : commitError;
        }
        return false;
    }

    m_equipmentId = id;
    m_idLabel->setText(id);
    m_loadedLocationId = newLocationId;
    m_loadedContainerId = newContainerId;

    if (!manufacturerId.isEmpty() && m_manufacturerCombo->findData(manufacturerId) < 0) {
        const QSignalBlocker blocker(m_manufacturerCombo);
        m_manufacturerCombo->addItem(manufacturerName, manufacturerId);
        m_manufacturerCombo->setCurrentIndex(m_manufacturerCombo->count() - 1);
    }
    reloadParentEquipment(comboValue(m_parentEquipmentCombo));

    setDirty(false);

    const QString cardName = !inventory.isEmpty() ? inventory
                                                  : (!model.isEmpty() ? model : id);
    DatabaseManager::instance().logAction(
        isNew ? QStringLiteral("create") : QStringLiteral("update"),
        QStringLiteral("equipment"), id,
        isNew ? QStringLiteral("Создана карточка техники: %1").arg(cardName)
              : QStringLiteral("Изменена карточка техники: %1").arg(cardName));

    emit saved(id);
    return true;
}

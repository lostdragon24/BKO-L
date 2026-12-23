#include "componenteditordialog.h"
#include "componenttypes.h"
#include "modules/equipmentops/uniquechecks.h"   // этап 21 п.1
#include "modules/equipmentops/dictmodels.h"     // обратная связь: словари моделей

#include "database/db_utils.h"
#include "database/databasemanager.h"

#include <QComboBox>
#include <QCompleter>
#include <QDate>
#include <QDateEdit>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHash>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRegularExpression>
#include <QSet>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QVBoxLayout>
#include <QVariant>
#include "database/dbquery.h"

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

// ---------------------------------------------------------------------
// Справочник моделей -> характеристики карточки комплектующего
// ---------------------------------------------------------------------
// В BKO поля A/B/C справочника означали конкретные параметры модели
// (частота, сокет, объём…). При выборе модели раскладываем их по своим
// полям карточки, а не по порядку слотов (обратная связь пользователя:
// сокет попадал в Частоту, частота - в TDP).
struct DictExtraTarget {
    int slot = -1;                  // 0..3 = spec1..4, 4 = числовое поле
    bool megabytesToGigabytes = false;
};

struct DictExtraTargets {
    DictExtraTarget a;
    DictExtraTarget b;
    DictExtraTarget c;
};

DictExtraTargets dictExtraTargets(const QString &typeCode)
{
    if (typeCode == QLatin1String("cpu"))
        return { { 0 }, { 1 }, {} };            // частота, сокет
    if (typeCode == QLatin1String("ram"))
        return { { 1 }, {}, {} };               // частота, МГц
    if (typeCode == QLatin1String("storage"))
        return { { 0 }, {}, {} };               // объём, ГБ
    if (typeCode == QLatin1String("gpu"))
        return { { 0, true }, {}, {} };         // объём, МБ -> ГБ
    if (typeCode == QLatin1String("motherboard"))
        return { { 1 }, {}, {} };               // чипсет
    if (typeCode == QLatin1String("optical"))
        return { { 2 }, { 3 }, {} };            // чтение, запись
    if (typeCode == QLatin1String("usb"))
        return { { 1 }, {}, {} };               // версия USB -> интерфейс
    if (typeCode == QLatin1String("printer"))
        return { { 1 }, {}, {} };               // формат бумаги
    if (typeCode == QLatin1String("ups"))
        return { { 1 }, {}, {} };               // мощность, Вт
    return {};
}

QString normalizedValue(const QString &value)
{
    return value.simplified().toLower();
}

bool sameTextValue(const QString &left, const QString &right)
{
    const QString a = normalizedValue(left);
    return !a.isEmpty() && a == normalizedValue(right);
}

/** Первое число из текста (3700, 3.7 ГГц, 3700 МГц). */
bool numberFromText(const QString &text, double *out)
{
    static const QRegularExpression re(QStringLiteral("(\\d+(?:[.,]\\d+)?)"));
    const QRegularExpressionMatch match = re.match(text);
    if (!match.hasMatch())
        return false;
    bool ok = false;
    const double value =
        match.captured(1).replace(QLatin1Char(','), QLatin1Char('.')).toDouble(&ok);
    if (ok && out)
        *out = value;
    return ok;
}

bool numberMatches(double number, const QString &text)
{
    if (number == 0.0)
        return false;
    double parsed = 0.0;
    if (!numberFromText(text, &parsed))
        return false;
    return qFuzzyCompare(1.0 + number, 1.0 + parsed);
}

/** Объём из справочника видеокарт хранится в МБ, в карточке - в ГБ. */
QString megabytesToGigabytes(const QString &text)
{
    bool ok = false;
    const double megabytes =
        text.trimmed().replace(QLatin1Char(','), QLatin1Char('.')).toDouble(&ok);
    if (!ok || megabytes <= 0.0)
        return text;
    return QString::number(megabytes / 1024.0, 'g', 6);
}
} // namespace

ComponentEditorDialog::ComponentEditorDialog(const QString &equipmentId,
                                             const QString &componentId,
                                             QWidget *parent,
                                             const QString &initialType)
    : QDialog(parent)
    , m_equipmentId(equipmentId)
    , m_id(componentId)
{
    setupUi();
    // Добавить в секции комплектующих открывает форму с типом этой
    // секции. Тип фиксируется: из блока Память нельзя случайно
    // добавить процессор.
    if (!initialType.isEmpty()) {
        const int index = m_type->findData(initialType);
        if (index >= 0) {
            const QSignalBlocker blocker(m_type);
            m_type->setCurrentIndex(index);
            m_type->setEnabled(false);
        }
    }
    loadModels();
    applyTypeLabels();
    if (!m_id.isEmpty())
        loadData();
}

QString ComponentEditorDialog::statusTitle(const QString &status)
{
    if (status == QLatin1String("installed"))
        return QStringLiteral("Установлен");
    if (status == QLatin1String("storage"))
        return QStringLiteral("На складе");
    if (status == QLatin1String("repair"))
        return QStringLiteral("В ремонте");
    if (status == QLatin1String("written_off"))
        return QStringLiteral("Списан");
    return status.isEmpty() ? QStringLiteral("Установлен") : status;
}

QString ComponentEditorDialog::statusCode(int index)
{
    switch (index) {
    case 0: return QStringLiteral("installed");
    case 1: return QStringLiteral("storage");
    case 2: return QStringLiteral("repair");
    case 3: return QStringLiteral("written_off");
    default: return QStringLiteral("installed");
    }
}

// Обратная связь пользователя: автозаполнение Модели комплектующего
// должно видеть не только component_models, но и класс-справочники
// dictionaries (mb/cpu/hdd/ram/svga/…, засеянные миграцией v21 из
// легаси-справочников BKO). Маппинг кода компонента -> dict_type.
namespace {

QString dictCodeForComponentType(const QString &code)
{
    static const QHash<QString, QString> map = {
        { QStringLiteral("cpu"),         QStringLiteral("cpu") },
        { QStringLiteral("ram"),         QStringLiteral("ram") },
        { QStringLiteral("storage"),     QStringLiteral("hdd") },
        { QStringLiteral("gpu"),         QStringLiteral("svga") },
        { QStringLiteral("motherboard"), QStringLiteral("mb") },
        { QStringLiteral("optical"),     QStringLiteral("optical") },
        { QStringLiteral("sound"),       QStringLiteral("sound") },
        { QStringLiteral("network"),     QStringLiteral("net") },
        { QStringLiteral("modem"),       QStringLiteral("modem") },
        { QStringLiteral("usb"),         QStringLiteral("usb") },
        { QStringLiteral("monitor"),     QStringLiteral("monitor") },
        { QStringLiteral("keyboard"),    QStringLiteral("keyboard") },
        { QStringLiteral("mouse"),       QStringLiteral("mouse") },
        { QStringLiteral("printer"),     QStringLiteral("printer") },
        { QStringLiteral("scanner"),     QStringLiteral("scaner") },
        { QStringLiteral("ups"),         QStringLiteral("ibp") },
        // Типы без легаси-класс-справочника: dict_type = коду компонента
        // (миграция 22 переносит модели в dictionaries, редактор
        // показывает их в Универсальных справочниках).
        { QStringLiteral("psu"),         QStringLiteral("psu") },
        { QStringLiteral("case"),        QStringLiteral("case") },
        { QStringLiteral("cardreader"),  QStringLiteral("cardreader") },
        { QStringLiteral("pci"),         QStringLiteral("pci") },
    };
    return map.value(code, QString());
}

} // namespace

void ComponentEditorDialog::setupUi()
{
    setWindowTitle(m_id.isEmpty() ? QStringLiteral("Добавление комплектующего")
                                  : QStringLiteral("Редактирование комплектующего"));
    resize(560, 620);

    m_type = new QComboBox(this);
    m_type->setObjectName(QStringLiteral("componentTypeCombo"));
    for (const ComponentTypeInfo &info : componenttypes::all())
        m_type->addItem(info.title, info.code);
    m_type->setEnabled(m_id.isEmpty());

    m_model = new QComboBox(this);
    m_model->setEditable(true);
    m_model->setInsertPolicy(QComboBox::NoInsert);
    m_model->setMinimumWidth(280);
    // Автодополнение справочника моделей (addEXISTTEH_): ввод фильтрует
    // список по любой части слова, новая строка добавляется в
    // component_models (и в класс-справочник) при сохранении.
    if (m_model->completer()) {
        m_model->completer()->setCompletionMode(QCompleter::PopupCompletion);
        m_model->completer()->setCaseSensitivity(Qt::CaseInsensitive);
        m_model->completer()->setFilterMode(Qt::MatchContains);
    }

    m_manufacturer = new QComboBox(this);
    m_manufacturer->setEditable(true);
    m_manufacturer->setInsertPolicy(QComboBox::NoInsert);
    if (m_manufacturer->completer()) {
        m_manufacturer->completer()->setCompletionMode(QCompleter::PopupCompletion);
        m_manufacturer->completer()->setCaseSensitivity(Qt::CaseInsensitive);
        m_manufacturer->completer()->setFilterMode(Qt::MatchContains);
    }
    m_manufacturer->addItem(QStringLiteral("Не указан"), QString());
    {
        DbQuery q = dbu::select("SELECT id, name FROM manufacturers "
                                  "ORDER BY name COLLATE NOCASE");
        while (q.next())
            m_manufacturer->addItem(q.value(1).toString(), q.value(0));
    }

    m_serial = new QLineEdit(this);
    m_inventory = new QLineEdit(this);

    m_position = new QSpinBox(this);
    m_position->setRange(1, 99);
    m_position->setValue(1);

    for (int i = 0; i < 4; ++i) {
        m_specLabel[i] = new QLabel(this);
        m_spec[i] = new QLineEdit(this);
    }

    m_num1Label = new QLabel(this);
    m_num1 = new QDoubleSpinBox(this);
    m_num1->setRange(0, 100000000);
    m_num1->setDecimals(2);

    m_price = new QDoubleSpinBox(this);
    m_price->setRange(0, 100000000);
    m_price->setDecimals(2);
    m_price->setSuffix(QStringLiteral(" \u20BD"));

    m_purchaseDate = new QDateEdit(this);
    m_purchaseDate->setCalendarPopup(true);
    m_purchaseDate->setDisplayFormat(QStringLiteral("dd.MM.yyyy"));
    m_purchaseDate->setMinimumDate(emptyDate());
    m_purchaseDate->setSpecialValueText(QStringLiteral("не указана"));
    m_purchaseDate->setDate(emptyDate());

    m_warrantyDate = new QDateEdit(this);
    m_warrantyDate->setCalendarPopup(true);
    m_warrantyDate->setDisplayFormat(QStringLiteral("dd.MM.yyyy"));
    m_warrantyDate->setMinimumDate(emptyDate());
    m_warrantyDate->setSpecialValueText(QStringLiteral("не указана"));
    m_warrantyDate->setDate(emptyDate());

    m_supplier = new QComboBox(this);
    dbu::fillCombo(m_supplier,
                   "SELECT id, name FROM suppliers ORDER BY name COLLATE NOCASE",
                   {}, QStringLiteral("Не указан"));

    m_status = new QComboBox(this);
    m_status->addItem(statusTitle(QStringLiteral("installed")), QStringLiteral("installed"));
    m_status->addItem(statusTitle(QStringLiteral("storage")), QStringLiteral("storage"));
    m_status->addItem(statusTitle(QStringLiteral("repair")), QStringLiteral("repair"));
    m_status->addItem(statusTitle(QStringLiteral("written_off")), QStringLiteral("written_off"));

    m_notes = new QPlainTextEdit(this);
    m_notes->setFixedHeight(80);

    auto *form = new QFormLayout;
    form->setLabelAlignment(Qt::AlignRight);
    form->addRow(QStringLiteral("Тип:"), m_type);
    form->addRow(QStringLiteral("Модель:"), m_model);
    form->addRow(QStringLiteral("Производитель:"), m_manufacturer);
    form->addRow(QStringLiteral("Серийный №:"), m_serial);
    form->addRow(QStringLiteral("Инвентарный №:"), m_inventory);
    m_inventoryLabel =
        qobject_cast<QLabel *>(form->labelForField(m_inventory));
    form->addRow(QStringLiteral("Позиция:"), m_position);
    for (int i = 0; i < 4; ++i)
        form->addRow(m_specLabel[i], m_spec[i]);
    form->addRow(m_num1Label, m_num1);
    form->addRow(QStringLiteral("Цена:"), m_price);
    form->addRow(QStringLiteral("Дата покупки:"), m_purchaseDate);
    form->addRow(QStringLiteral("Гарантия до:"), m_warrantyDate);
    form->addRow(QStringLiteral("Поставщик:"), m_supplier);
    form->addRow(QStringLiteral("Статус:"), m_status);
    form->addRow(QStringLiteral("Примечания:"), m_notes);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel, this);
    buttons->button(QDialogButtonBox::Save)->setText(QStringLiteral("Сохранить"));
    buttons->button(QDialogButtonBox::Cancel)->setText(QStringLiteral("Отмена"));
    connect(buttons, &QDialogButtonBox::accepted, this, &ComponentEditorDialog::save);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

    connect(m_type, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &ComponentEditorDialog::onTypeChanged);
    // activated() срабатывает ТОЛЬКО при выборе строки из выпадающего
    // списка (не при программном заполнении и не при ручном вводе).
    connect(m_model, QOverload<int>::of(&QComboBox::activated),
            this, &ComponentEditorDialog::onModelActivated);

    auto *layout = new QVBoxLayout(this);
    layout->addLayout(form);
    layout->addStretch();
    layout->addWidget(buttons);

    applyTypeLabels();
}

void ComponentEditorDialog::onTypeChanged()
{
    loadModels();
    applyTypeLabels();
}

void ComponentEditorDialog::onModelActivated(int index)
{
    // Этап 21 (доработка): выбор модели из справочника component_models
    // подтягивает производителя и все характеристики (как в БКО).
    if (index < 0 || index >= m_model->count())
        return;
    const QString typeCode = m_type->currentData().toString();
    const QString modelName = m_model->itemText(index).trimmed();
    const QString modelId = m_model->itemData(index).toString();

    if (!modelId.isEmpty()) {
        DbQuery q = dbu::select(
            "SELECT manufacturer_id, spec1, spec2, spec3, spec4, num1 "
            "FROM component_models WHERE id = ?", {modelId});
        if (q.next()) {
            // Производитель: выбрать из списка по id; если записи нет в
            // списке - вписать имя текстом (комбо редактируемый,
            // ensureManufacturer подхватит при сохранении).
            const QString mfrId = q.value(0).toString();
            if (!mfrId.isEmpty()) {
                const int mfrIndex = m_manufacturer->findData(mfrId);
                if (mfrIndex >= 0)
                    m_manufacturer->setCurrentIndex(mfrIndex);
                else {
                    const QString mfrName = dbu::scalar(
                        "SELECT name FROM manufacturers WHERE id = ?",
                        {mfrId}).toString();
                    if (!mfrName.isEmpty())
                        m_manufacturer->setCurrentText(mfrName);
                }
            }

            // Характеристики: словарь определяет значения (пустые - очищают).
            for (int i = 0; i < 4; ++i)
                m_spec[i]->setText(q.value(1 + i).toString());

            const QVariant num1 = q.value(5);
            if (num1.isValid() && !num1.isNull())
                m_num1->setValue(num1.toDouble());
        }
    }

    // Обратная связь пользователя: модель могла быть отредактирована в
    // Справочниках (производитель, сокет, частота…). Значения класс-
    // справочника важнее устаревшей записи component_models и кладутся в
    // СВОИ поля карточки.
    applyDictionaryModel(typeCode, modelName);
}

void ComponentEditorDialog::applyDictionaryModel(const QString &typeCode,
                                                 const QString &modelName)
{
    const QString dictCode = dictCodeForComponentType(typeCode);
    const QString model = modelName.trimmed();
    if (dictCode.isEmpty() || model.isEmpty())
        return;

    DbQuery q = dbu::select(
        "SELECT proizv, a, b, c FROM dictionaries "
        "WHERE dict_type = ? AND name = ? COLLATE NOCASE "
        "  AND COALESCE(is_archived, 0) = 0",
        { dictCode, model });
    if (!q.next())
        return;

    // Снимок текущих значений (уже заполненных из component_models).
    QString specs[4];
    for (int i = 0; i < 4; ++i)
        specs[i] = m_spec[i]->text().trimmed();
    double num1 = m_num1->value();

    // Производитель из справочника.
    const QString proizv = q.value(0).toString().trimmed();
    if (!proizv.isEmpty()) {
        const int index = m_manufacturer->findText(proizv, Qt::MatchFixedString);
        if (index >= 0)
            m_manufacturer->setCurrentIndex(index);
        else
            m_manufacturer->setEditText(proizv);
    }

    const DictExtraTargets targets = dictExtraTargets(typeCode);
    const DictExtraTarget target[3] = { targets.a, targets.b, targets.c };
    for (int i = 0; i < 3; ++i) {
        const QString raw = q.value(1 + i).toString().trimmed();
        if (raw.isEmpty() || target[i].slot < 0)
            continue;
        const QString value = target[i].megabytesToGigabytes
                                  ? megabytesToGigabytes(raw)
                                  : raw;

        // Убираем сдвинутые копии этого значения из чужих слотов:
        // старые карточки хранили сокет в Частоте, частоту - в TDP.
        for (int slot = 0; slot < 4; ++slot) {
            if (slot == target[i].slot)
                continue;
            if (sameTextValue(specs[slot], raw)
                || sameTextValue(specs[slot], value)) {
                specs[slot].clear();
            }
        }
        if (numberMatches(num1, raw) || numberMatches(num1, value))
            num1 = 0.0;

        if (target[i].slot == 4) {
            double number = 0.0;
            if (numberFromText(value, &number))
                num1 = number;
        } else {
            specs[target[i].slot] = value;
        }
    }

    for (int i = 0; i < 4; ++i)
        m_spec[i]->setText(specs[i]);
    m_num1->setValue(num1);
}

void ComponentEditorDialog::applyTypeLabels()
{
    const QString code = m_type->currentData().toString();
    ComponentTypeInfo info;
    bool found = false;
    for (const ComponentTypeInfo &candidate : componenttypes::all()) {
        if (candidate.code == code) {
            info = candidate;
            found = true;
            break;
        }
    }
    if (!found) {
        for (int i = 0; i < 4; ++i) {
            m_specLabel[i]->setText(QStringLiteral("Характеристика %1:").arg(i + 1));
            m_specLabel[i]->setVisible(true);
            m_spec[i]->setVisible(true);
        }
        m_num1Label->setText(QStringLiteral("Числовое значение:"));
        m_num1Label->setVisible(true);
        m_num1->setVisible(true);
        m_num1->setSuffix(QString());
        if (m_inventoryLabel)
            m_inventoryLabel->setVisible(true);
        m_inventory->setVisible(true);
        return;
    }

    const QString labels[4] = { info.spec1Label, info.spec2Label,
                                info.spec3Label, info.spec4Label };
    for (int i = 0; i < 4; ++i) {
        m_specLabel[i]->setText(labels[i] + QStringLiteral(":"));
        // Обратная связь: неиспользуемые типом слоты скрываются
        // (ЦП - Производитель-дубль, Видеокарта - Разъём);
        // значения при сохранении не теряются (loadData/save).
        const bool specVisible = (i != 2 || info.spec3) && (i != 3 || info.spec4);
        m_specLabel[i]->setVisible(specVisible);
        m_spec[i]->setVisible(specVisible);
    }

    m_num1Label->setText(info.num1Label + QStringLiteral(":"));
    m_num1Label->setVisible(info.num1);
    m_num1->setVisible(info.num1);
    m_num1->setSuffix(info.unit.isEmpty() ? QString()
                                          : QStringLiteral(" %1").arg(info.unit));
    // Инвентарный № - только у отдельных устройств (монитор/принтер/
    // сканер/ИБП/модем), у встраиваемых комплектующих поле излишне.
    if (m_inventoryLabel)
        m_inventoryLabel->setVisible(info.inventory);
    m_inventory->setVisible(info.inventory);
}

void ComponentEditorDialog::loadModels(const QString &preselect)
{
    const QString typeCode = m_type->currentData().toString();
    m_model->clear();

    // 1) собственные модели комплектующих (component_models);
    // 2) класс-справочники dictionaries (mb/cpu/hdd/ram/svga/… -
    //    легаси-импорт BKO, засеян миграцией v21) - объединение без
    //    повторов, чтобы автозаполнение видело весь каталог.
    QSet<QString> seen;
    DbQuery q = dbu::select("SELECT id, name FROM component_models "
                              "WHERE component_type = ? ORDER BY name COLLATE NOCASE",
                              {typeCode});
    while (q.next()) {
        const QString name = q.value(1).toString();
        seen.insert(name.toLower());
        m_model->addItem(name, q.value(0));
    }
    const QString dictCode = dictCodeForComponentType(typeCode);
    if (!dictCode.isEmpty()) {
        const QStringList dictModels = dictmodels::listModels({dictCode});
        for (const QString &name : dictModels) {
            if (seen.contains(name.toLower()))
                continue;
            seen.insert(name.toLower());
            m_model->addItem(name, QString());
        }
    }

    if (!preselect.isEmpty())
        m_model->setEditText(preselect);
}

void ComponentEditorDialog::loadData()
{
    DbQuery q = dbu::select(
        "SELECT c.component_type, c.model, c.manufacturer_id, c.serial_number, "
        "c.position, c.spec1, c.spec2, c.spec3, c.spec4, c.num1, c.notes, "
        "c.inventory_number, c.purchase_date, c.price, c.warranty_until, "
        "c.supplier_id, c.status, COALESCE(m.name, '') "
        "FROM equipment_components c "
        "LEFT JOIN manufacturers m ON m.id = c.manufacturer_id "
        "WHERE c.id = ?",
        {m_id});
    if (!q.next())
        return;

    {
        const QString typeCode = q.value(0).toString();
        int typeIndex = m_type->findData(typeCode);
        if (typeIndex < 0 && !typeCode.isEmpty()) {
            // Неизвестный/устаревший тип: сохраняем исходное значение без потери.
            m_type->addItem(componenttypes::title(typeCode), typeCode);
            typeIndex = m_type->count() - 1;
        }
        const QSignalBlocker blocker(m_type);
        if (typeIndex >= 0)
            m_type->setCurrentIndex(typeIndex);
    }
    applyTypeLabels();
    loadModels(q.value(1).toString());

    const QString manufacturerId = q.value(2).toString();
    int manufacturerIndex = m_manufacturer->findData(manufacturerId);
    if (manufacturerIndex >= 0) {
        m_manufacturer->setCurrentIndex(manufacturerIndex);
    } else if (!q.value(17).toString().isEmpty()) {
        m_manufacturer->setEditText(q.value(17).toString());
    } else {
        m_manufacturer->setCurrentIndex(0);
    }

    m_serial->setText(q.value(3).toString());
    m_position->setValue(q.value(4).toInt() > 0 ? q.value(4).toInt() : 1);
    m_spec[0]->setText(q.value(5).toString());
    m_spec[1]->setText(q.value(6).toString());
    m_spec[2]->setText(q.value(7).toString());
    m_spec[3]->setText(q.value(8).toString());
    m_num1->setValue(q.value(9).toDouble());
    m_notes->setPlainText(q.value(10).toString());
    m_inventory->setText(q.value(11).toString());
    m_purchaseDate->setDate(dateFromVariant(q.value(12)));
    m_price->setValue(q.value(13).toDouble());
    m_warrantyDate->setDate(dateFromVariant(q.value(14)));

    const int supplierIndex = m_supplier->findData(q.value(15).toString());
    m_supplier->setCurrentIndex(supplierIndex >= 0 ? supplierIndex : 0);

    const QString statusCode = q.value(16).toString();
    int statusIndex = m_status->findData(statusCode);
    if (statusIndex < 0 && !statusCode.isEmpty()) {
        m_status->addItem(statusTitle(statusCode), statusCode);
        statusIndex = m_status->count() - 1;
    }
    m_status->setCurrentIndex(statusIndex >= 0 ? statusIndex : 0);
}

QString ComponentEditorDialog::ensureManufacturer()
{
    const QString name = m_manufacturer->currentText().trimmed();
    if (name.isEmpty() || name == QStringLiteral("Не указан"))
        return QString();

    const QVariant existing = dbu::scalar(
        "SELECT id FROM manufacturers WHERE name = ? COLLATE NOCASE", {name});
    if (existing.isValid())
        return existing.toString();

    const QString id = dbu::uuid();
    if (!dbu::execute("INSERT INTO manufacturers (id, name) VALUES (?, ?)", {id, name}))
        return QString();
    return id;
}

QString ComponentEditorDialog::ensureModel(const QString &modelName,
                                           const QString &manufacturerId)
{
    if (modelName.isEmpty())
        return QString();

    const QString typeCode = m_type->currentData().toString();
    const QVariant existing = dbu::scalar(
        "SELECT id FROM component_models WHERE component_type = ? "
        "AND name = ? COLLATE NOCASE", {typeCode, modelName});
    if (existing.isValid())
        return existing.toString();

    const QString id = dbu::uuid();
    const QVariant manufacturer = manufacturerId.isEmpty() ? QVariant()
                                                           : QVariant(manufacturerId);
    const bool ok = dbu::execute(
        "INSERT INTO component_models "
        "(id, component_type, name, manufacturer_id, spec1, spec2, spec3, spec4, num1) "
        "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?)",
        {id, typeCode, modelName, manufacturer,
         m_spec[0]->text().trimmed(), m_spec[1]->text().trimmed(),
         m_spec[2]->text().trimmed(), m_spec[3]->text().trimmed(),
         m_num1->value()});

    // Новая модель попадает и в класс-справочник dictionaries
    // (addEXISTTEH_) - как у карточек техники: автозаполнение и
    // редактор справочников видят её сразу.
    const QString dictCode = dictCodeForComponentType(typeCode);
    if (ok && !dictCode.isEmpty())
        dictmodels::ensureEntry(dictCode, modelName);

    return ok ? id : QString();
}

void ComponentEditorDialog::save()
{
    if (m_equipmentId.isEmpty()) {
        QMessageBox::warning(this, QStringLiteral("Проверка"),
                             QStringLiteral("Не выбрано оборудование."));
        return;
    }

    const QString typeCode = m_type->currentData().toString();
    const QString modelName = m_model->currentText().trimmed();
    if (modelName.isEmpty()) {
        QMessageBox::warning(this, QStringLiteral("Проверка"),
                             QStringLiteral("Укажите модель комплектующего."));
        m_model->setFocus();
        return;
    }

    const QString manufacturerId = ensureManufacturer();
    ensureModel(modelName, manufacturerId);

    // Этап 21 п.1: уникальность серийных/инвентарных номеров
    // распространяется на комплектующие (настройка из app_config).
    const auto cfgBool = [](const QString &key, bool def) {
        const QString v = dbu::scalar(QStringLiteral(
            "SELECT value FROM app_config WHERE `key` = ?"), { key })
            .toString().trimmed();
        return v.isEmpty() ? def
                           : (v == QLatin1String("1")
                              || v.compare(QLatin1String("true"),
                                           Qt::CaseInsensitive) == 0);
    };
    uniquechecks::Check chk;
    chk.serial        = m_serial->text();
    chk.inventory     = m_inventory->text();
    chk.excludeId     = m_id;
    chk.checkSerial    = cfgBool(QStringLiteral("serial_unique"), true);
    chk.checkInventory = cfgBool(QStringLiteral("inventory_unique"), false);
    const QStringList conflicts = uniquechecks::checkComponents(chk);
    if (!conflicts.isEmpty()) {
        QMessageBox::critical(this, QStringLiteral("Уникальность номеров"),
            QStringLiteral("Сохранение невозможно - номера уже заняты:\n")
                + conflicts.join(QLatin1Char('\n')));
        return;
    }

    const QVariant manufacturerVar = manufacturerId.isEmpty() ? QVariant()
                                                              : QVariant(manufacturerId);
    const QString supplierId = m_supplier->currentData().toString();
    const QVariant supplierVar = supplierId.isEmpty() ? QVariant() : QVariant(supplierId);
    const QVariant purchaseDate = dateToVariant(m_purchaseDate);
    const QVariant warrantyDate = dateToVariant(m_warrantyDate);
    const QString notes = m_notes->toPlainText().trimmed();
    const QString status = m_status->currentData().toString();

    bool ok = false;
    if (m_id.isEmpty()) {
        m_id = dbu::uuid();
        ok = dbu::execute(
            "INSERT INTO equipment_components "
            "(id, equipment_id, component_type, model, manufacturer_id, serial_number, "
            "position, spec1, spec2, spec3, spec4, num1, notes, inventory_number, "
            "purchase_date, price, warranty_until, supplier_id, status, created_at) "
            "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, CURRENT_TIMESTAMP)",
            {m_id, m_equipmentId, typeCode, modelName, manufacturerVar,
             m_serial->text().trimmed(), m_position->value(),
             m_spec[0]->text().trimmed(), m_spec[1]->text().trimmed(),
             m_spec[2]->text().trimmed(), m_spec[3]->text().trimmed(),
             m_num1->value(), notes, m_inventory->text().trimmed(),
             purchaseDate, m_price->value(), warrantyDate, supplierVar, status});
        if (ok) {
            DatabaseManager::instance().logAction(
                QStringLiteral("create"), QStringLiteral("equipment_component"), m_id,
                QStringLiteral("Добавлено комплектующее: %1 %2").arg(typeCode, modelName));
        }
    } else {
        ok = dbu::execute(
            "UPDATE equipment_components SET component_type = ?, model = ?, "
            "manufacturer_id = ?, serial_number = ?, position = ?, spec1 = ?, spec2 = ?, "
            "spec3 = ?, spec4 = ?, num1 = ?, notes = ?, inventory_number = ?, "
            "purchase_date = ?, price = ?, warranty_until = ?, supplier_id = ?, status = ? "
            "WHERE id = ?",
            {typeCode, modelName, manufacturerVar, m_serial->text().trimmed(),
             m_position->value(), m_spec[0]->text().trimmed(), m_spec[1]->text().trimmed(),
             m_spec[2]->text().trimmed(), m_spec[3]->text().trimmed(), m_num1->value(),
             notes, m_inventory->text().trimmed(), purchaseDate, m_price->value(),
             warrantyDate, supplierVar, status, m_id});
        if (ok) {
            DatabaseManager::instance().logAction(
                QStringLiteral("update"), QStringLiteral("equipment_component"), m_id,
                QStringLiteral("Изменено комплектующее: %1 %2").arg(typeCode, modelName));
        }
    }

    if (!ok) {
        dbu::showError(this, QStringLiteral("Не удалось сохранить комплектующее."));
        return;
    }
    accept();
}

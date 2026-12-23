#include "zipstoredialog.h"

#include "database/db_utils.h"
#include "modules/reports/csv_exporter.h"
#include "modules/zipstore/zipstore.h"

#include <QAbstractButton>
#include <QBrush>
#include <QCheckBox>
#include <QColor>
#include <QComboBox>
#include <QDate>
#include <QDateEdit>
#include <QDialogButtonBox>
#include <QFont>
#include <QFormLayout>
#include <QGroupBox>
#include <QHash>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMessageBox>
#include <QPoint>
#include <QPushButton>
#include <QRadioButton>
#include <QSpinBox>
#include <QStringList>
#include <QTabWidget>
#include <QTableWidget>
#include <QVBoxLayout>
#include <QVariantMap>
#include "database/dbquery.h"

// Этап 20 (пп. 2): UI универсального склада - порт mainwindow.cpp из ZIP
// + вкладки картриджей/отчётов (20Б): справочник моделей картриджей,
// совместимость 'принтер -> картриджи', журнал движений и отчёты
// Приход\Расход\Заправка за месяц/квартал/год.
namespace {

// Колонки таблицы склада (порядок соответствует ZIP).
enum Column
{
    ColType = 0,
    ColManufacturer,
    ColModel,
    ColPartNumber,
    ColSerial,
    ColCapacity,
    ColInterface,
    ColArrival,
    ColInvoice,
    ColStatus,
    ColKind,
    ColCount
};

// Колонки таблицы моделей картриджей (20Б).
enum CartridgeColumn
{
    CarColName = 0,
    CarColManufacturer,
    CarColType,
    CarColColor,
    CarColYield,
    CarColRefillable,
    CarColStock,
    CarColUsed,
    CarColCount
};

// Колонки журнала движений картриджей.
enum LedgerColumn
{
    LedDate = 0,
    LedOperation,
    LedQty,
    LedEquipment,
    LedComments,
    LedCount
};

QString cardStatusLabel(const QString &status)
{
    if (status == QLatin1String("storage"))    return QStringLiteral("На складе");
    if (status == QLatin1String("working"))    return QStringLiteral("В работе");
    if (status == QLatin1String("repair"))     return QStringLiteral("В ремонте");
    if (status == QLatin1String("broken"))     return QStringLiteral("Неисправно");
    if (status == QLatin1String("written_off"))
        return QStringLiteral("Списано/выдано");
    if (status == QLatin1String("available"))  return QStringLiteral("В наличии");
    if (status == QLatin1String("returned"))
        return QStringLiteral("Возвращено в учёт");
    return status;
}

QString restoreStatusLabel(const QVariantMap &item)
{
    const QString status = item.value(QStringLiteral("return_status")).toString();
    if (status == QLatin1String("working")
        || status == QLatin1String("repair")
        || status == QLatin1String("broken"))
        return cardStatusLabel(status);
    return cardStatusLabel(QStringLiteral("working"));
}

// Колонки отчёта П/Р/З.
enum ReportColumn
{
    RepPeriod = 0,
    RepReceipt,
    RepIssue,
    RepRefill,
    RepCount
};

void fillRow(QTableWidget *table, int row, const QVariantMap &it)
{
    auto *cType = new QTableWidgetItem(it.value("material_type").toString());
    cType->setData(Qt::UserRole, it.value("id").toInt());
    table->setItem(row, ColType, cType);
    table->setItem(row, ColManufacturer,
                   new QTableWidgetItem(it.value("manufacturer").toString()));
    table->setItem(row, ColModel,
                   new QTableWidgetItem(it.value("model_name").toString()));
    table->setItem(row, ColPartNumber,
                   new QTableWidgetItem(it.value("part_number").toString()));
    table->setItem(row, ColSerial,
                   new QTableWidgetItem(it.value("serial_number").toString()));
    table->setItem(row, ColCapacity,
                   new QTableWidgetItem(it.value("capacity").toString()));
    table->setItem(row, ColInterface,
                   new QTableWidgetItem(it.value("interface_type").toString()));
    table->setItem(row, ColArrival,
                   new QTableWidgetItem(it.value("arrival_date").toString()));
    table->setItem(row, ColInvoice,
                   new QTableWidgetItem(it.value("invoice_number").toString()));
    const QString kind = it.value("item_kind").toString();
    const QString status = it.value("status").toString();
    QString statusText;
    if (status == QLatin1String("written_off"))
        statusText = QStringLiteral("❌ выдан/списан");
    else if (status == QLatin1String("returned"))
        statusText = QStringLiteral("↩ возвращён в учёт");
    else
        statusText = kind == QLatin1String("device")
            ? QStringLiteral("🏭 на складе")
            : QStringLiteral("в наличии");
    table->setItem(row, ColStatus, new QTableWidgetItem(statusText));
    table->setItem(row, ColKind, new QTableWidgetItem(
        kind == QLatin1String("device")
            ? QStringLiteral("🖥 Устройство")
            : QStringLiteral("🔩 Комплектующее")));
}

QString operationLabel(const QString &op, bool hasEquipment)
{
    if (op == QLatin1String("receipt"))
        return hasEquipment ? QStringLiteral("Возврат (отработанный)")
                            : QStringLiteral("Приход");
    if (op == QLatin1String("issue"))
        return QStringLiteral("Расход (установлен)");
    if (op == QLatin1String("refill"))
        return QStringLiteral("Заправка (в новые)");
    return op;
}

// ---------------------------------------------------------------------
// Диалог добавления/правки единицы склада (порт формы ZIP; справочники -
// редактируемые комбо, при вводе нового типа/производителя/модели они
// пополняются автоматически через zipstore::addItem).
// ---------------------------------------------------------------------
struct ItemFields
{
    QString materialType;
    QString manufacturer;
    QString modelName;
    QString partNumber;
    QString serialNumber;
    QString capacity;
    QString interfaceType;
    QString notes;
    QDate   arrivalDate;
    QString invoiceNumber;
    QString kind = QStringLiteral("component");
    int     qty = 1;
};

bool askItemFields(QWidget *parent, ItemFields &f, bool editMode)
{
    QDialog dlg(parent);
    dlg.setWindowTitle(editMode ? "Изменение позиции склада"
                                : "Добавление позиций на склад");
    dlg.setMinimumWidth(430);

    auto *form = new QFormLayout(&dlg);

    auto *kind = new QComboBox(&dlg);
    kind->addItem(QStringLiteral("🔩 Комплектующее"), QStringLiteral("component"));
    kind->addItem(QStringLiteral("🖥 Устройство"), QStringLiteral("device"));
    const int kindIdx = kind->findData(f.kind);
    kind->setCurrentIndex(kindIdx >= 0 ? kindIdx : 0);
    kind->setToolTip("Устройство - самостоятельная единица учёта; "
                     "комплектующее устанавливается в карточку техники");
    form->addRow("Раздел:", kind);

    auto *type = new QComboBox(&dlg);
    type->setEditable(true);
    type->addItems(zipstore::materialTypes());
    type->setCurrentText(f.materialType);
    type->setToolTip("Тип материала (HDD, ОЗУ, …); новая строка станет "
                     "новым типом справочника");
    form->addRow("Тип материала:", type);

    auto *firm = new QComboBox(&dlg);
    firm->setEditable(true);
    firm->addItems(zipstore::manufacturers());
    firm->setCurrentText(f.manufacturer);
    form->addRow("Производитель:", firm);

    auto *model = new QComboBox(&dlg);
    model->setEditable(true);
    form->addRow("Модель:", model);

    auto *part = new QLineEdit(f.partNumber, &dlg);
    form->addRow("Part Number:", part);

    auto *serial = new QLineEdit(f.serialNumber, &dlg);
    serial->setToolTip("Необязателен: расходники часто без серийника");
    form->addRow("Серийный номер:", serial);

    auto *capacity = new QLineEdit(f.capacity, &dlg);
    capacity->setPlaceholderText("объём/характеристика (необязательно)");
    form->addRow("Объём:", capacity);

    auto *iface = new QLineEdit(f.interfaceType, &dlg);
    iface->setPlaceholderText("интерфейс (необязательно)");
    form->addRow("Интерфейс:", iface);

    auto *qty = new QSpinBox(&dlg);
    qty->setRange(1, 10000);
    qty->setValue(f.qty);
    qty->setToolTip("Количество однотипных позиций (создадутся отдельные "
                    "карточки)");
    auto *qtyRow = new QHBoxLayout();
    qtyRow->addWidget(qty);
    form->addRow("Количество:", qtyRow);

    auto *date = new QDateEdit(f.arrivalDate.isValid()
                                   ? f.arrivalDate : QDate::currentDate(), &dlg);
    date->setCalendarPopup(true);
    form->addRow("Дата поступления:", date);

    auto *invoice = new QLineEdit(f.invoiceNumber, &dlg);
    form->addRow("Номер накладной:", invoice);

    auto *notes = new QLineEdit(f.notes, &dlg);
    form->addRow("Примечания:", notes);

    const QString modelPrefill = f.modelName;
    auto refreshModels = [type, firm, model, modelPrefill]() {
        const QString cur = model->currentText();
        model->clear();
        model->addItems(zipstore::modelsByTypeAndManufacturer(
            type->currentText().trimmed(), firm->currentText().trimmed()));
        // В режиме правки модель приходит из карточки (f.modelName);
        // сохраняем её, пока поле пустое (currentText() пуст до ввода).
        if (cur.trimmed().isEmpty())
            model->setCurrentText(modelPrefill);
        else
            model->setCurrentText(cur);
    };
    QObject::connect(type, &QComboBox::currentTextChanged, &dlg, refreshModels);
    QObject::connect(firm, &QComboBox::currentTextChanged, &dlg, refreshModels);
    refreshModels();

    auto *btns = new QDialogButtonBox(QDialogButtonBox::Ok
                                      | QDialogButtonBox::Cancel, &dlg);
    QObject::connect(btns, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    QObject::connect(btns, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    form->addRow(btns);

    if (editMode) {
        qty->setEnabled(false);
        qty->setToolTip("При правке количество не меняется: "
                        "добавьте недостающие позиции отдельной записью");
        kind->setEnabled(false);
        kind->setToolTip("Раздел позиции при правке не меняется");
    }

    if (dlg.exec() != QDialog::Accepted)
        return false;

    if (type->currentText().trimmed().isEmpty()
        || firm->currentText().trimmed().isEmpty()
        || model->currentText().trimmed().isEmpty()) {
        QMessageBox::warning(parent, "Склад",
                             "Тип, производитель и модель обязательны");
        return false;
    }

    f.materialType  = type->currentText().trimmed();
    f.manufacturer  = firm->currentText().trimmed();
    f.modelName     = model->currentText().trimmed();
    f.partNumber    = part->text().trimmed();
    f.serialNumber  = serial->text().trimmed();
    f.capacity      = capacity->text().trimmed();
    f.interfaceType = iface->text().trimmed();
    f.notes         = notes->text().trimmed();
    f.arrivalDate   = date->date();
    f.invoiceNumber = invoice->text().trimmed();
    f.kind          = kind->currentData().toString();
    f.qty           = qty->value();
    return true;
}

// ---------------------------------------------------------------------
// Выдача склада: на объект учёта (combo техники) либо свободное
// списание (запрашиваем получателя/причину) - задача пп. 2 пользователя.
// ---------------------------------------------------------------------
bool askIssueFields(QWidget *parent, const QString &unitLabel,
                    zipstore::Issue &issue, bool allowEquipment = true)
{
    QDialog dlg(parent);
    dlg.setWindowTitle(QStringLiteral("Выдача: %1").arg(unitLabel));
    dlg.setMinimumWidth(430);

    auto *form = new QFormLayout(&dlg);

    auto *toEquip = new QRadioButton("Выдать на объект учёта:", &dlg);
    auto *equip = new QComboBox(&dlg);
    auto *toFree = new QRadioButton("Свободное списание:", &dlg);
    auto *receiver = new QLineEdit(&dlg);
    receiver->setPlaceholderText("кому/куда выдано (подразделение, ФИО…)");

    if (allowEquipment) {
        {
            DbQuery q = dbu::select(QStringLiteral(
                "SELECT e.id, COALESCE(e.network_name, e.model, e.id), "
                "       COALESCE(t.name, '') "
                "FROM equipment e LEFT JOIN equipment_types t ON t.id = e.type_id "
                "WHERE COALESCE(e.is_written_off, 0) = 0 "
                "ORDER BY COALESCE(e.network_name, e.model, e.id)"));
            while (q.next())
                equip->addItem(
                    q.value(2).toString().isEmpty()
                        ? q.value(1).toString()
                        : QStringLiteral("%1 (%2)")
                              .arg(q.value(1).toString(), q.value(2).toString()),
                    q.value(0).toString());
        }
        form->addRow(toEquip, equip);
        form->addRow(toFree, receiver);

        toEquip->setChecked(true);
        QObject::connect(toEquip, &QRadioButton::toggled, equip, &QWidget::setEnabled);
        QObject::connect(toFree,  &QRadioButton::toggled, receiver, &QWidget::setEnabled);
        equip->setEnabled(true);
        receiver->setEnabled(false);
        if (equip->count() == 0) {          // нет техники - только списание
            toEquip->setEnabled(false);
            toFree->setChecked(true);
        }
    } else {
        // Свободное устройство: только получатель, без выдачи в ПК.
        form->addRow("Кому/куда выдано:", receiver);
    }

    auto *date = new QDateEdit(QDate::currentDate(), &dlg);
    date->setCalendarPopup(true);
    form->addRow("Дата:", date);

    auto *comments = new QLineEdit(&dlg);
    comments->setPlaceholderText("причина/комментарий (необязательно)");
    form->addRow("Комментарий:", comments);

    auto *btns = new QDialogButtonBox(QDialogButtonBox::Ok
                                      | QDialogButtonBox::Cancel, &dlg);
    QObject::connect(btns, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    QObject::connect(btns, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    form->addRow(btns);

    if (dlg.exec() != QDialog::Accepted)
        return false;

    issue.issueDate = date->date();
    issue.comments  = comments->text().trimmed();
    if (allowEquipment && toEquip->isChecked()) {
        issue.equipmentId = equip->currentData().toString();
        issue.issuedTo    = equip->currentText();   // имя объекта учёта
    } else {
        issue.equipmentId.clear();
        issue.issuedTo = receiver->text().trimmed();
        if (issue.issuedTo.isEmpty()) {
            QMessageBox::warning(parent, "Выдача",
                                 "Укажите, кому/куда выдано");
            return false;
        }
    }
    return true;
}

// ---------------------------------------------------------------------
// Диалог модели картриджа (20Б): производитель (комбо), модель, цвет,
// ресурс страниц, заправляемость, примечания.
// ---------------------------------------------------------------------
struct CartridgeFields
{
    QString manufacturer;
    QString name;
    QString color = QStringLiteral("black");
    QString cartridgeType;
    int     yieldPages = 0;
    bool    isRefillable = true;
    QString notes;
};

bool askCartridgeFields(QWidget *parent, CartridgeFields &f)
{
    QDialog dlg(parent);
    dlg.setWindowTitle("Модель картриджа");
    dlg.setMinimumWidth(380);

    auto *form = new QFormLayout(&dlg);

    auto *firm = new QComboBox(&dlg);
    firm->setEditable(true);
    firm->addItems(zipstore::manufacturers());
    firm->setCurrentText(f.manufacturer);
    firm->setToolTip("Производитель картриджа (обычно совпадает с "
                     "производителем печатающего устройства)");
    form->addRow("Производитель:", firm);

    auto *name = new QLineEdit(f.name, &dlg);
    name->setPlaceholderText("например, CF283A");
    form->addRow("Модель:", name);

    auto *color = new QComboBox(&dlg);
    for (const zipstore::CartridgeColor &c : zipstore::cartridgeColors()) {
        color->addItem(QString::fromUtf8(c.label), QString::fromUtf8(c.key));
        if (f.color == QLatin1String(c.key))
            color->setCurrentIndex(color->count() - 1);
    }
    form->addRow("Цвет:", color);

    // Этап 21 (доработка п.2): тип картриджа из справочника
    // (стандартные значения + то, что уже введено в моделях).
    auto *cartType = new QComboBox(&dlg);
    cartType->setEditable(true);
    cartType->addItems(zipstore::cartridgeTypes());
    cartType->setCurrentText(f.cartridgeType);
    if (cartType->lineEdit())
        cartType->lineEdit()->setPlaceholderText(
            QStringLiteral("лазерный / струйный / …"));
    cartType->setToolTip("Технология печати картриджа; можно выбрать из "
                         "списка или ввести своё значение");
    form->addRow("Тип картриджа:", cartType);

    auto *yield = new QSpinBox(&dlg);
    yield->setRange(0, 999999);
    yield->setValue(f.yieldPages);
    yield->setToolTip("Ресурс, страниц");
    form->addRow("Ресурс, стр.:", yield);

    auto *refillable = new QCheckBox("Заправляемый", &dlg);
    refillable->setChecked(f.isRefillable);
    form->addRow(QString(), refillable);

    auto *notes = new QLineEdit(f.notes, &dlg);
    form->addRow("Примечания:", notes);

    auto *btns = new QDialogButtonBox(QDialogButtonBox::Ok
                                      | QDialogButtonBox::Cancel, &dlg);
    QObject::connect(btns, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    QObject::connect(btns, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    form->addRow(btns);

    if (dlg.exec() != QDialog::Accepted)
        return false;
    if (name->text().trimmed().isEmpty()) {
        QMessageBox::warning(parent, "Модель картриджа",
                             "Укажите модель картриджа");
        return false;
    }
    f.manufacturer  = firm->currentText().trimmed();
    f.name          = name->text().trimmed();
    f.color         = color->currentData().toString();
    f.cartridgeType = cartType->currentText().trimmed();
    f.yieldPages    = yield->value();
    f.isRefillable  = refillable->isChecked();
    f.notes         = notes->text().trimmed();
    return true;
}

// ---------------------------------------------------------------------
// Общие поля движения картриджа (количество, дата, комментарий); для
// расхода дополнительно устройство учёта (объекты category='printer').
// ---------------------------------------------------------------------
struct LedgerFields
{
    int     qty = 1;
    QDate   date;
    QString comments;
    QString equipmentId;    // расход (пусто для прихода/заправки)
    QString equipmentLabel; // подпись выбранного устройства для сообщений
};

bool askLedgerFields(QWidget *parent, const QString &title, bool withEquipment,
                     LedgerFields &f, int cartridgeModelId = 0,
                     int qtyMax = -1)
{
    // Для расхода сначала отбираем реально совместимые устройства:
    // модель должна быть заполнена, входить в справочник печатающих
    // устройств и иметь связь с выбранной моделью картриджа.
    QList<QVariantMap> devices;
    if (withEquipment) {
        devices = zipstore::compatibleEquipmentForCartridge(cartridgeModelId);
        if (devices.isEmpty()) {
            QMessageBox::warning(parent, title,
                QStringLiteral(
                    "Нет доступных устройств печати с совместимой моделью.\n\n"
                    "Совместимость задаётся по моделям из справочника "
                    "<b>Принтеры</b>, <b>МФУ</b>, <b>Копиры</b> (блок <b>Совместимость</b>). "
                    "Проверьте, что у устройства заполнена модель из "
                    "справочника и для него добавлена связь с картриджем."));
            return false;
        }
    }

    QDialog dlg(parent);
    dlg.setObjectName(QStringLiteral("ledgerFieldsDialog"));
    dlg.setWindowTitle(title);
    dlg.setMinimumWidth(420);

    auto *form = new QFormLayout(&dlg);

    auto *qty = new QSpinBox(&dlg);
    qty->setObjectName(QStringLiteral("ledgerQtySpin"));
    qty->setRange(1, 9999);
    if (qtyMax >= 0)
        qty->setMaximum(qMax(1, qtyMax));
    qty->setValue(f.qty > 0 ? f.qty : 1);
    if (qtyMax >= 0)
        form->addRow(QStringLiteral("Количество (не более %1):").arg(qtyMax),
                     qty);
    else
        form->addRow("Количество:", qty);

    // Комбобокс устройства нужен только для расхода. Для прихода и
    // заправки не создаём его вовсе: виджет с родителем, но без
    // компоновки, иначе остаётся висеть в левом верхнем углу пустым.
    QComboBox *equip = nullptr;
    if (withEquipment) {
        equip = new QComboBox(&dlg);
        equip->setObjectName(QStringLiteral("ledgerEquipmentCombo"));
        for (const QVariantMap &row : devices) {
            const QString id = row.value(QStringLiteral("id")).toString();
            const QString model =
                row.value(QStringLiteral("model")).toString();
            QString label =
                row.value(QStringLiteral("equipment_name")).toString();
            if (label.isEmpty())
                label = model;
            // Сетевое имя помогает различить одинаковые устройства;
            // модель показываем рядом, чтобы была видна совместимость.
            if (!model.isEmpty()
                && label.compare(model, Qt::CaseInsensitive) != 0)
                label += QStringLiteral(" - %1").arg(model);
            equip->addItem(label, id);
            equip->setItemData(equip->count() - 1,
                               QStringLiteral("Модель: %1").arg(model),
                               Qt::ToolTipRole);
        }
        form->addRow(QStringLiteral("Устройство учёта:"), equip);
    }

    auto *date = new QDateEdit(f.date.isValid() ? f.date : QDate::currentDate(),
                               &dlg);
    date->setObjectName(QStringLiteral("ledgerDateEdit"));
    date->setCalendarPopup(true);
    form->addRow("Дата:", date);

    auto *comments = new QLineEdit(f.comments, &dlg);
    comments->setObjectName(QStringLiteral("ledgerCommentEdit"));
    form->addRow("Комментарий:", comments);

    auto *btns = new QDialogButtonBox(QDialogButtonBox::Ok
                                      | QDialogButtonBox::Cancel, &dlg);
    QObject::connect(btns, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    QObject::connect(btns, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    form->addRow(btns);

    if (dlg.exec() != QDialog::Accepted)
        return false;
    f.qty      = qty->value();
    f.date     = date->date();
    f.comments = comments->text().trimmed();
    f.equipmentId.clear();
    f.equipmentLabel.clear();
    if (withEquipment && equip) {
        f.equipmentId = equip->currentData().toString();
        f.equipmentLabel = equip->currentText();
    }
    return true;
}

} // namespace

// =====================================================================
ZipStoreDialog::ZipStoreDialog(QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle("📦 Склад (ЗИП) - универсальный учёт");
    setMinimumSize(980, 620);
    m_tabs = new QTabWidget(this);
    auto *storePage = new QWidget(this);
    auto *cartPage = new QWidget(this);
    auto *repPage = new QWidget(this);
    buildStorePage(storePage);
    buildCartridgePage(cartPage);
    buildReportPage(repPage);
    m_tabs->addTab(storePage, "📦 Склад");
    m_tabs->addTab(cartPage, "🖨 Картриджи");
    m_tabs->addTab(repPage, "📑 Отчёты П/Р/З");
    auto *main = new QVBoxLayout(this);
    main->addWidget(m_tabs);
    loadTypes();
    reloadTable();
    reloadCartridgeTable();
    onCartridgeSelectionChanged();
    onReportGenerate();
}

// =====================================================================
// Вкладка 1: склад (по ZIP)
// =====================================================================
void ZipStoreDialog::buildStorePage(QWidget *page)
{
    auto *lay = new QVBoxLayout(page);

    m_headerLabel = new QLabel(page);
    lay->addWidget(m_headerLabel);

    auto *top = new QHBoxLayout();
    m_searchEdit = new QLineEdit(page);
    m_searchEdit->setPlaceholderText("🔍 Поиск по любому полю…");
    m_searchEdit->setClearButtonEnabled(true);
    top->addWidget(m_searchEdit, 1);
    m_kindCombo = new QComboBox(page);
    m_kindCombo->setObjectName(QStringLiteral("storeKindCombo"));
    m_kindCombo->addItem(QStringLiteral("Все разделы"), QStringLiteral("all"));
    m_kindCombo->addItem(QStringLiteral("🖥 Устройства"), QStringLiteral("device"));
    m_kindCombo->addItem(QStringLiteral("🔩 Комплектующие"),
                         QStringLiteral("component"));
    top->addWidget(m_kindCombo);
    m_statusCombo = new QComboBox(page);
    m_statusCombo->addItem("Все", "all");
    m_statusCombo->addItem("В наличии", "available");
    m_statusCombo->addItem("Выданные/списанные", "written_off");
    m_statusCombo->addItem("Возвращённые в учёт", "returned");
    top->addWidget(m_statusCombo);
    lay->addLayout(top);

    m_table = new QTableWidget(0, ColCount, page);
    m_table->setObjectName(QStringLiteral("storeTable"));
    m_table->setHorizontalHeaderLabels(QStringList()
        << "Тип" << "Производитель" << "Модель" << "Part No" << "Серийный №"
        << "Объём" << "Интерфейс" << "Поступил" << "Накладная" << "Статус"
        << "Раздел");
    m_table->horizontalHeader()->setSectionResizeMode(
        QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setStretchLastSection(true);
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::SingleSelection);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->setContextMenuPolicy(Qt::CustomContextMenu);
    lay->addWidget(m_table, 1);

    auto *btns = new QHBoxLayout();
    auto *addBtn = new QPushButton("➕ Добавить", page);
    m_editBtn = new QPushButton("✏️ Изменить", page);
    m_editBtn->setObjectName(QStringLiteral("storeEditButton"));
    m_deleteBtn = new QPushButton("🗑 Удалить", page);
    m_deleteBtn->setObjectName(QStringLiteral("storeDeleteButton"));
    m_issueBtn = new QPushButton("📤 Выдать/списать", page);
    m_issueBtn->setObjectName(QStringLiteral("storeIssueButton"));
    m_returnBtn = new QPushButton("↩️ Возврат", page);
    m_returnBtn->setObjectName(QStringLiteral("storeReturnButton"));
    m_historyBtn = new QPushButton("📜 История", page);
    m_historyBtn->setObjectName(QStringLiteral("storeHistoryButton"));
    auto *csvBtn = new QPushButton("💾 Экспорт CSV", page);
    btns->addWidget(addBtn);
    btns->addWidget(m_editBtn);
    btns->addWidget(m_deleteBtn);
    btns->addWidget(m_issueBtn);
    btns->addWidget(m_returnBtn);
    btns->addWidget(m_historyBtn);
    btns->addWidget(csvBtn);
    btns->addStretch(1);
    lay->addLayout(btns);

    connect(addBtn, &QPushButton::clicked, this, &ZipStoreDialog::onAddItem);
    connect(m_editBtn, &QPushButton::clicked, this, &ZipStoreDialog::onEditItem);
    connect(m_deleteBtn, &QPushButton::clicked, this, &ZipStoreDialog::onDeleteItem);
    connect(m_issueBtn, &QPushButton::clicked, this, &ZipStoreDialog::onIssueItem);
    connect(m_returnBtn, &QPushButton::clicked, this, &ZipStoreDialog::onReturnItem);
    connect(m_historyBtn, &QPushButton::clicked, this, &ZipStoreDialog::onShowHistory);
    connect(csvBtn, &QPushButton::clicked, this, &ZipStoreDialog::onExportCsv);
    connect(m_searchEdit, &QLineEdit::textChanged,
            this, &ZipStoreDialog::onFilterChanged);
    connect(m_statusCombo, &QComboBox::currentIndexChanged,
            this, &ZipStoreDialog::onFilterChanged);
    connect(m_kindCombo, &QComboBox::currentIndexChanged,
            this, &ZipStoreDialog::onFilterChanged);
    connect(m_table, &QTableWidget::customContextMenuRequested,
            this, &ZipStoreDialog::onContextMenu);
    connect(m_table, &QTableWidget::itemSelectionChanged,
            this, &ZipStoreDialog::updateStoreButtons);
}

void ZipStoreDialog::loadTypes()
{
    // Справочники сейчас редактируются через комбо формы добавления; здесь
    // пусто (заготовка будущего справочника типов).
}

void ZipStoreDialog::onFilterChanged()
{
    reloadTable();
}

void ZipStoreDialog::updateHeaderLabel()
{
    const zipstore::Stat s = zipstore::stat();
    m_headerLabel->setText(
        QStringLiteral("Позиций: %1   •   в наличии: %2   •   выдано/списано: %3")
            .arg(s.totalItems).arg(s.availableItems).arg(s.writtenOffItems));
}

void ZipStoreDialog::reloadTable()
{
    QVariantMap filters;
    filters.insert(QStringLiteral("text"), m_searchEdit->text());
    const QString status = m_statusCombo->currentData().toString();
    if (status != QLatin1String("all"))
        filters.insert(QStringLiteral("status"), status);
    const QString kind = m_kindCombo->currentData().toString();
    if (kind != QLatin1String("all"))
        filters.insert(QStringLiteral("item_kind"), kind);
    const QList<QVariantMap> items = zipstore::filterItems(filters);

    m_table->setRowCount(items.size());
    for (int r = 0; r < items.size(); ++r) {
        fillRow(m_table, r, items.at(r));
        if (items.at(r).value("status").toString() == QLatin1String("written_off"))
            styleWrittenOffRow(r);
    }
    updateHeaderLabel();
    updateStoreButtons();
}

void ZipStoreDialog::updateStoreButtons()
{
    if (!m_issueBtn || !m_returnBtn)
        return;
    const int id = currentItemId();
    const QVariantMap item = id > 0 ? zipstore::itemById(id) : QVariantMap();
    const QString kind = item.value(QStringLiteral("item_kind")).toString();
    const QString status = item.value(QStringLiteral("status")).toString();
    const bool available = status == QLatin1String("available");
    const bool linkedDevice = kind == QLatin1String("device")
        && !item.value(QStringLiteral("equipment_id")).toString().isEmpty();

    if (m_editBtn) {
        m_editBtn->setEnabled(id > 0 && !linkedDevice);
        m_editBtn->setToolTip(linkedDevice
            ? QStringLiteral("Позиция связана с карточкой устройства: пока "
                             "устройство на складе, карточка и складская "
                             "позиция доступны только для просмотра. "
                             "Удалить запись можно с подтверждением.")
            : QString());
    }
    if (m_deleteBtn) {
        m_deleteBtn->setEnabled(id > 0);
        m_deleteBtn->setToolTip(linkedDevice
            ? QStringLiteral("Удалить запись склада. Если карточка на складе, "
                             "она будет возвращена в учёт.")
            : QString());
    }
    if (m_historyBtn) {
        m_historyBtn->setText(kind == QLatin1String("device")
            ? QStringLiteral("📜 История устройства")
            : QStringLiteral("📜 История"));
    }

    if (kind == QLatin1String("device")) {
        m_issueBtn->setText(linkedDevice
            ? QStringLiteral("↩ Вернуть в учёт")
            : QStringLiteral("📤 Выдать устройство"));
        m_issueBtn->setToolTip(linkedDevice
            ? QStringLiteral("Вернуть устройство из склада в его карточку "
                             "учёта (без выдачи в другой компьютер)")
            : QStringLiteral("Выдать свободное устройство получателю"));
        m_issueBtn->setEnabled(available);
        // Для устройства, связанного с карточкой, обычный Возврат в
        // наличие не используется - возврат меняет статус карточки.
        m_returnBtn->setEnabled(!linkedDevice && status == QLatin1String("written_off"));
    } else {
        m_issueBtn->setText(QStringLiteral("📤 Выдать/списать"));
        m_issueBtn->setToolTip(QString());
        m_issueBtn->setEnabled(available);
        m_returnBtn->setEnabled(status == QLatin1String("written_off"));
    }
}

void ZipStoreDialog::styleWrittenOffRow(int row)
{
    // Визуальное выделение списанных позиций (как в ZIP: красный текст
    // с зачёркиванием - данные по-прежнему читаются).
    for (int c = 0; c < ColCount; ++c) {
        if (auto *it = m_table->item(row, c)) {
            it->setForeground(QBrush(QColor(150, 0, 0)));
            QFont f = it->font();
            f.setStrikeOut(true);
            it->setFont(f);
        }
    }
}

int ZipStoreDialog::currentItemId() const
{
    if (!m_table || m_table->currentRow() < 0)
        return -1;
    const QTableWidgetItem *it = m_table->item(m_table->currentRow(), ColType);
    return it ? it->data(Qt::UserRole).toInt() : -1;
}

void ZipStoreDialog::onAddItem()
{
    ItemFields f;                       // новые поля по умолчанию
    if (!askItemFields(this, f, false))
        return;
    const int id = zipstore::addItem(
        f.materialType, f.manufacturer, f.modelName, f.partNumber,
        f.serialNumber, f.capacity, f.interfaceType, f.notes,
        f.arrivalDate, f.invoiceNumber, f.qty, QString(), f.kind);
    if (id < 0) {
        QMessageBox::critical(this, "Склад", "Не удалось добавить позицию");
        return;
    }
    reloadTable();
}

void ZipStoreDialog::onEditItem()
{
    const int id = currentItemId();
    if (id < 0)
        return;
    const QVariantMap it = zipstore::itemById(id);
    if (it.isEmpty())
        return;
    if (it.value(QStringLiteral("item_kind")).toString()
            == QLatin1String("device")
        && !it.value(QStringLiteral("equipment_id")).toString().isEmpty()) {
        QMessageBox::information(
            this, QStringLiteral("Склад"),
            QStringLiteral("Позиция связана с карточкой устройства и "
                           "заблокирована до возврата в учёт."));
        return;
    }
    ItemFields f;
    f.materialType  = it.value(QStringLiteral("material_type")).toString();
    f.manufacturer  = it.value(QStringLiteral("manufacturer")).toString();
    f.modelName     = it.value(QStringLiteral("model_name")).toString();
    f.partNumber    = it.value(QStringLiteral("part_number")).toString();
    f.serialNumber  = it.value(QStringLiteral("serial_number")).toString();
    f.capacity      = it.value(QStringLiteral("capacity")).toString();
    f.interfaceType = it.value(QStringLiteral("interface_type")).toString();
    f.notes         = it.value(QStringLiteral("notes")).toString();
    f.arrivalDate   = QDate::fromString(
        it.value(QStringLiteral("arrival_date")).toString(), Qt::ISODate);
    f.invoiceNumber = it.value(QStringLiteral("invoice_number")).toString();
    f.kind          = it.value(QStringLiteral("item_kind")).toString();
    if (!askItemFields(this, f, true))
        return;
    if (!zipstore::updateItem(id, f.materialType, f.manufacturer, f.modelName,
                              f.partNumber, f.serialNumber, f.capacity,
                              f.interfaceType, f.notes, f.arrivalDate,
                              f.invoiceNumber)) {
        QMessageBox::critical(this, "Склад", "Не удалось изменить позицию");
        return;
    }
    reloadTable();
}

void ZipStoreDialog::onDeleteItem()
{
    const int id = currentItemId();
    if (id < 0)
        return;
    const QVariantMap it = zipstore::itemById(id);
    if (it.isEmpty())
        return;

    const QString kind = it.value(QStringLiteral("item_kind")).toString();
    const QString equipmentId =
        it.value(QStringLiteral("equipment_id")).toString();
    const bool linkedDevice = kind == QLatin1String("device")
        && !equipmentId.isEmpty();

    QString text = QStringLiteral("Удалить позицию <b>%1 %2 %3</b> со склада?")
        .arg(it.value(QStringLiteral("material_type")).toString(),
             it.value(QStringLiteral("manufacturer")).toString(),
             it.value(QStringLiteral("model_name")).toString());
    if (linkedDevice) {
        text += QStringLiteral("\n\nПозиция связана с карточкой учёта.");
        const QString cardStatus = dbu::scalar(QStringLiteral(
            "SELECT COALESCE(status, '') FROM equipment WHERE id = ?"),
            { equipmentId }).toString();
        const int otherActive = dbu::scalar(QStringLiteral(
            "SELECT COUNT(*) FROM zi_items "
            "WHERE equipment_id = ? AND id <> ? AND status = 'available' "
            "  AND COALESCE(item_kind, 'component') = 'device'"),
            { equipmentId, id }).toInt();
        const bool willRestore = cardStatus == QLatin1String("storage")
                                 && otherActive == 0;
        if (willRestore) {
            text += QStringLiteral(
                " При удалении карточка будет возвращена в учёт "
                "(состояние <b>%1</b>) и разблокирована.")
                .arg(restoreStatusLabel(it));
            const int writtenOff = dbu::scalar(QStringLiteral(
                "SELECT COALESCE(is_written_off, 0) FROM equipment "
                "WHERE id = ?"), { equipmentId }).toInt();
            if (writtenOff != 0)
                text += QStringLiteral(
                    " Признак списания карточки сохранится.");
        } else {
            text += QStringLiteral(
                " Будет удалена только запись склада; состояние карточки "
                "не изменится.");
        }
    }
    text += kind == QLatin1String("device")
        ? QStringLiteral("\n\nИстория операций устройства сохранится. "
                         "Продолжить?")
        : QStringLiteral("\n\nИстория выдач при этом тоже удалится.");
    if (QMessageBox::warning(this, QStringLiteral("Удаление"), text,
                             QMessageBox::Yes | QMessageBox::No,
                             QMessageBox::No) != QMessageBox::Yes)
        return;
    if (!zipstore::deleteItem(id)) {
        QMessageBox::critical(this, QStringLiteral("Удаление"),
                              QStringLiteral("Не удалось удалить позицию "
                                             "склада"));
        return;
    }
    reloadTable();
}

void ZipStoreDialog::returnDeviceToAccounting(int itemId,
                                              const QVariantMap &item)
{
    const QString equipmentId =
        item.value(QStringLiteral("equipment_id")).toString();
    if (equipmentId.isEmpty()) {
        QMessageBox::information(
            this, "Возврат устройства",
            QStringLiteral("Свободная складская позиция не связана с "
                           "карточкой учёта. Используйте <b>Выдать устройство</b>."));
        return;
    }

    QString cardLabel = equipmentId;
    {
        DbQuery q = dbu::select(QStringLiteral(
            "SELECT COALESCE(NULLIF(TRIM(e.network_name), ''), "
            "                NULLIF(TRIM(e.alias), ''), "
            "                NULLIF(TRIM(e.model), ''), e.id) "
            "FROM equipment e WHERE e.id = ?"), { equipmentId });
        if (q.next())
            cardLabel = q.value(0).toString();
    }

    QDialog dlg(this);
    dlg.setObjectName(QStringLiteral("deviceReturnDialog"));
    dlg.setWindowTitle(QStringLiteral("Вернуть устройство в учёт"));
    dlg.setMinimumWidth(460);
    auto *form = new QFormLayout(&dlg);

    auto *hint = new QLabel(QStringLiteral(
        "Устройство <b>%1</b> будет возвращено из склада в свою карточку учёта. "
        "Выдача в другой компьютер/принтер для целого устройства не "
        "выполняется.").arg(cardLabel), &dlg);
    hint->setWordWrap(true);
    form->addRow(hint);

    auto *state = new QComboBox(&dlg);
    state->addItem(QStringLiteral("В работе"), QStringLiteral("working"));
    state->addItem(QStringLiteral("В ремонте"), QStringLiteral("repair"));
    state->addItem(QStringLiteral("Неисправно"), QStringLiteral("broken"));
    QString defaultState = item.value(QStringLiteral("return_status")).toString();
    if (defaultState != QLatin1String("working")
        && defaultState != QLatin1String("repair")
        && defaultState != QLatin1String("broken")) {
        defaultState = QLatin1String("working");
    }
    state->setCurrentIndex(qMax(0, state->findData(defaultState)));
    form->addRow(QStringLiteral("Состояние после возврата:"), state);

    auto *btns = new QDialogButtonBox(QDialogButtonBox::Ok
                                      | QDialogButtonBox::Cancel, &dlg);
    QObject::connect(btns, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    QObject::connect(btns, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    form->addRow(btns);
    if (dlg.exec() != QDialog::Accepted)
        return;

    QString error;
    if (!zipstore::returnEquipmentFromStore(
            itemId, state->currentData().toString(), &error)) {
        QMessageBox::critical(this, QStringLiteral("Возврат устройства"),
                              error.isEmpty()
                                  ? QStringLiteral("Не удалось вернуть устройство.")
                                  : error);
        return;
    }
    reloadTable();
    QMessageBox::information(
        this, QStringLiteral("Возврат устройства"),
        QStringLiteral("Устройство <b>%1</b> возвращено в учёт. Состояние "
                       "карточки: %2.").arg(cardLabel,
                                           state->currentText()));
}

void ZipStoreDialog::onIssueItem()
{
    const int id = currentItemId();
    if (id < 0)
        return;
    const QVariantMap it = zipstore::itemById(id);
    if (it.isEmpty())
        return;
    const QString status = it.value(QStringLiteral("status")).toString();
    if (status == QLatin1String("written_off")) {
        QMessageBox::information(this, "Выдача",
                                 "Позиция уже выдана/списана - сначала "
                                 "оформите возврат");
        return;
    }
    if (status != QLatin1String("available")) {
        QMessageBox::information(this, "Выдача",
                                 "Позиция уже снята с наличия.");
        return;
    }

    const QString kind = it.value(QStringLiteral("item_kind")).toString();
    if (kind == QLatin1String("device")) {
        // Полноценное устройство нельзя выписать в другой компьютер:
        // у него есть собственная карточка учёта. Возврат - только в неё.
        if (!it.value(QStringLiteral("equipment_id")).toString().isEmpty()) {
            returnDeviceToAccounting(id, it);
            return;
        }
        const QString unit =
            QStringLiteral("%1 %2 %3 (с/н: %4)")
                .arg(it.value(QStringLiteral("material_type")).toString(),
                     it.value(QStringLiteral("manufacturer")).toString(),
                     it.value(QStringLiteral("model_name")).toString(),
                     it.value(QStringLiteral("serial_number"))
                         .toString().isEmpty()
                         ? QStringLiteral("-")
                         : it.value(QStringLiteral("serial_number")).toString());
        zipstore::Issue issue;
        issue.itemId = id;
        if (!askIssueFields(this, unit, issue, false))
            return;
        if (!zipstore::issueItem(issue)) {
            QMessageBox::critical(
                this, "Выдача устройства",
                "Не удалось оформить выдачу свободного устройства");
            return;
        }
        reloadTable();
        return;
    }

    const QString unit =
        QStringLiteral("%1 %2 %3 (с/н: %4)")
            .arg(it.value(QStringLiteral("material_type")).toString(),
                 it.value(QStringLiteral("manufacturer")).toString(),
                 it.value(QStringLiteral("model_name")).toString(),
                 it.value(QStringLiteral("serial_number"))
                     .toString().isEmpty()
                     ? QStringLiteral("-")
                     : it.value(QStringLiteral("serial_number")).toString());
    zipstore::Issue issue;
    issue.itemId = id;
    if (!askIssueFields(this, unit, issue))
        return;
    if (!zipstore::issueItem(issue)) {
        QMessageBox::critical(this, "Выдача",
                              "Не удалось оформить выдачу/списание");
        return;
    }
    reloadTable();
}

void ZipStoreDialog::onReturnItem()
{
    const int id = currentItemId();
    if (id < 0)
        return;
    const QVariantMap it = zipstore::itemById(id);
    if (it.value(QStringLiteral("item_kind")).toString()
            == QLatin1String("device")
        && !it.value(QStringLiteral("equipment_id")).toString().isEmpty()) {
        QMessageBox::information(
            this, "Возврат устройства",
            QStringLiteral("Для устройства, связанного с карточкой учёта, "
                           "используйте <b>Вернуть в учёт</b>: обычный возврат "
                           "в наличие не меняет состояние карточки."));
        return;
    }
    if (QMessageBox::question(this, "Возврат",
                              "Вернуть позицию в наличие?")
        != QMessageBox::Yes)
        return;
    if (!zipstore::returnItem(id)) {
        QMessageBox::critical(this, "Возврат", "Не удалось выполнить возврат");
        return;
    }
    reloadTable();
}

void ZipStoreDialog::onShowHistory()
{
    const int id = currentItemId();     // 0 = вся история
    const QVariantMap selected = id > 0 ? zipstore::itemById(id)
                                        : QVariantMap();
    if (selected.value(QStringLiteral("item_kind")).toString()
            == QLatin1String("device")) {
        showDeviceHistory(id, selected);
        return;
    }
    const QList<QVariantMap> rows = zipstore::issueHistory(id);

    QDialog dlg(this);
    dlg.setWindowTitle(id > 0 ? "История выдачи позиции"
                              : "История выдач (весь склад)");
    dlg.setMinimumSize(id > 0 ? 760 : 900, 500);
    auto *lay = new QVBoxLayout(&dlg);
    auto *table = new QTableWidget(0, 6, &dlg);
    table->setHorizontalHeaderLabels(QStringList()
        << "Дата" << "Тип/производитель/модель" << "Серийный №"
        << "Кому выдано" << "Объект учёта" << "Комментарий");
    table->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    table->horizontalHeader()->setStretchLastSection(true);
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    lay->addWidget(table, 1);
    for (const QVariantMap &r : rows) {
        const int row = table->rowCount();
        table->insertRow(row);
        table->setItem(row, 0, new QTableWidgetItem(
            r.value(QStringLiteral("issue_date")).toString()));
        table->setItem(row, 1, new QTableWidgetItem(
            QStringLiteral("%1 %2 %3")
                .arg(r.value(QStringLiteral("material_type")).toString(),
                     r.value(QStringLiteral("manufacturer")).toString(),
                     r.value(QStringLiteral("model_name")).toString())));
        table->setItem(row, 2, new QTableWidgetItem(
            r.value(QStringLiteral("serial_number")).toString()));
        table->setItem(row, 3, new QTableWidgetItem(
            r.value(QStringLiteral("issued_to")).toString()));
        table->setItem(row, 4, new QTableWidgetItem(
            r.value(QStringLiteral("equipment_id")).toString().isEmpty()
                ? QStringLiteral("-")
                : r.value(QStringLiteral("equipment_name")).toString()));
        table->setItem(row, 5, new QTableWidgetItem(
            r.value(QStringLiteral("comments")).toString()));
    }
    auto *btns = new QDialogButtonBox(QDialogButtonBox::Close, &dlg);
    connect(btns, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    lay->addWidget(btns);
    dlg.exec();
}

void ZipStoreDialog::showDeviceHistory(int itemId, const QVariantMap &item)
{
    const QList<QVariantMap> rows = zipstore::deviceHistory(itemId);

    QDialog dlg(this);
    dlg.setObjectName(QStringLiteral("deviceHistoryDialog"));
    dlg.setWindowTitle(QStringLiteral("История складской позиции устройства"));
    dlg.setMinimumSize(860, 480);
    auto *lay = new QVBoxLayout(&dlg);

    const QString serial =
        item.value(QStringLiteral("serial_number")).toString().trimmed();
    auto *title = new QLabel(
        QStringLiteral("Позиция #%1: %2 %3 %4 (с/н: %5)")
            .arg(itemId)
            .arg(item.value(QStringLiteral("material_type")).toString())
            .arg(item.value(QStringLiteral("manufacturer")).toString())
            .arg(item.value(QStringLiteral("model_name")).toString())
            .arg(serial.isEmpty() ? QStringLiteral("-") : serial),
        &dlg);
    title->setWordWrap(true);
    lay->addWidget(title);

    if (rows.isEmpty()) {
        auto *empty = new QLabel(
            QStringLiteral("История этой складской позиции пока пуста."), &dlg);
        empty->setWordWrap(true);
        lay->addWidget(empty, 1);
    } else {
        auto *table = new QTableWidget(0, 5, &dlg);
        table->setObjectName(QStringLiteral("deviceHistoryTable"));
        table->setHorizontalHeaderLabels(QStringList()
            << "Дата" << "Событие" << "Состояние"
            << "Пользователь" << "Комментарий");
        table->horizontalHeader()->setSectionResizeMode(
            QHeaderView::ResizeToContents);
        table->horizontalHeader()->setStretchLastSection(true);
        table->setSelectionBehavior(QAbstractItemView::SelectRows);
        table->setEditTriggers(QAbstractItemView::NoEditTriggers);
        lay->addWidget(table, 1);
        for (const QVariantMap &r : rows) {
            const int row = table->rowCount();
            table->insertRow(row);
            table->setItem(row, 0, new QTableWidgetItem(
                r.value(QStringLiteral("created_at")).toString()));
            table->setItem(row, 1, new QTableWidgetItem(
                r.value(QStringLiteral("event_label")).toString()));
            table->setItem(row, 2, new QTableWidgetItem(
                r.value(QStringLiteral("status_label")).toString()));
            const QString user =
                r.value(QStringLiteral("user_login")).toString().trimmed();
            table->setItem(row, 3, new QTableWidgetItem(
                user.isEmpty() ? QStringLiteral("-") : user));
            table->setItem(row, 4, new QTableWidgetItem(
                r.value(QStringLiteral("comment")).toString()));
        }
    }

    auto *btns = new QDialogButtonBox(QDialogButtonBox::Close, &dlg);
    connect(btns, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    lay->addWidget(btns);
    dlg.exec();
}

void ZipStoreDialog::onExportCsv()
{
    const QString path = askCsvPath(this, QStringLiteral("sklad_zip.csv"));
    if (path.isEmpty())
        return;
    if (!exportTableWidgetToCsv(m_table, path))
        QMessageBox::warning(this, "Экспорт", "Не удалось сохранить файл");
}

void ZipStoreDialog::onContextMenu(const QPoint &pos)
{
    QTableWidgetItem *clicked = m_table->itemAt(pos);
    if (!clicked)
        return;
    m_table->setCurrentCell(clicked->row(), clicked->column());

    const QVariantMap item = zipstore::itemById(currentItemId());
    const QString kind = item.value(QStringLiteral("item_kind")).toString();
    const QString status = item.value(QStringLiteral("status")).toString();
    const bool available = status == QLatin1String("available");
    const bool linkedDevice = kind == QLatin1String("device")
        && !item.value(QStringLiteral("equipment_id")).toString().isEmpty();

    QMenu menu(this);
    QAction *editAct = menu.addAction("✏️ Изменить");
    editAct->setEnabled(!linkedDevice);
    QAction *issueAct = menu.addAction(
        kind == QLatin1String("device")
            ? (linkedDevice ? QStringLiteral("↩ Вернуть в учёт")
                            : QStringLiteral("📤 Выдать устройство"))
            : QStringLiteral("📤 Выдать/списать"));
    issueAct->setEnabled(available);
    QAction *returnAct = menu.addAction("↩️ Возврат в наличие");
    returnAct->setEnabled(!linkedDevice
                          && status == QLatin1String("written_off"));
    QAction *histAct = menu.addAction("📜 История");
    menu.addSeparator();
    QAction *delAct = menu.addAction("🗑 Удалить");
    delAct->setEnabled(true);
    delAct->setToolTip(linkedDevice
        ? QStringLiteral("Удалить запись склада с подтверждением; карточка "
                         "на складе будет возвращена в учёт")
        : QString());
    QAction *act = menu.exec(m_table->viewport()->mapToGlobal(pos));
    if (act == nullptr)
        return;
    if (act == editAct)
        onEditItem();
    else if (act == issueAct)
        onIssueItem();
    else if (act == returnAct)
        onReturnItem();
    else if (act == histAct)
        onShowHistory();
    else if (act == delAct)
        onDeleteItem();
}

// =====================================================================
// Вкладка 2: картриджи (20Б) - модели, совместимость, журнал движений
// =====================================================================
void ZipStoreDialog::buildCartridgePage(QWidget *page)
{
    auto *main = new QVBoxLayout(page);

    auto *btns = new QHBoxLayout();
    auto *addBtn = new QPushButton("➕ Модель", page);
    m_cartridgeEditBtn = new QPushButton("✏️ Изменить", page);
    m_cartridgeDeleteBtn = new QPushButton("🗑 Удалить", page);
    auto *receiptBtn = new QPushButton("📥 Приход", page);
    m_ledgerIssueBtn = new QPushButton("📤 Расход (установить)", page);
    m_ledgerIssueBtn->setObjectName(QStringLiteral("cartridgeIssueButton"));
    m_ledgerReturnBtn = new QPushButton("↩ Возврат", page);
    m_ledgerReturnBtn->setObjectName(QStringLiteral("cartridgeReturnButton"));
    auto *refillBtn = new QPushButton("🔧 Заправка", page);
    refillBtn->setObjectName(QStringLiteral("cartridgeRefillButton"));
    auto *allLedgerBtn = new QPushButton("📜 Весь журнал", page);
    btns->addWidget(addBtn);
    btns->addWidget(m_cartridgeEditBtn);
    btns->addWidget(m_cartridgeDeleteBtn);
    btns->addWidget(receiptBtn);
    btns->addWidget(m_ledgerIssueBtn);
    btns->addWidget(m_ledgerReturnBtn);
    btns->addWidget(refillBtn);
    btns->addWidget(allLedgerBtn);
    btns->addStretch(1);
    main->addLayout(btns);

    m_cartridgeTable = new QTableWidget(0, CarColCount, page);
    m_cartridgeTable->setObjectName(QStringLiteral("cartridgeTable"));
    m_cartridgeTable->setHorizontalHeaderLabels(QStringList()
        << "Модель" << "Производитель" << "Тип" << "Цвет" << "Ресурс, стр."
        << "Заправляемый" << "Новые" << "Отработано");
    m_cartridgeTable->horizontalHeader()->setSectionResizeMode(
        QHeaderView::ResizeToContents);
    m_cartridgeTable->horizontalHeader()->setStretchLastSection(true);
    m_cartridgeTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_cartridgeTable->setSelectionMode(QAbstractItemView::SingleSelection);
    m_cartridgeTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    main->addWidget(m_cartridgeTable, 3);

    // Совместимость: жёсткая привязка модель из справочника печатающих
    // устройств (Принтеры/МФУ/Копиры) -> картриджи. Свободный ввод и
    // устройства из карточек техники не используются.
    auto *compatBox = new QGroupBox(
        "🖨 Совместимость с моделями устройств печати", page);
    auto *compatLay = new QHBoxLayout(compatBox);
    m_compatList = new QListWidget(compatBox);
    m_compatList->setObjectName(QStringLiteral("compatList"));
    m_compatList->setMaximumHeight(96);
    compatLay->addWidget(m_compatList, 1);
    auto *compatCtrls = new QVBoxLayout();
    compatLay->addLayout(compatCtrls);
    auto *compatCaption = new QLabel(
        QStringLiteral("Модель из справочника (принтеры, МФУ, копиры):"),
        compatBox);
    compatCtrls->addWidget(compatCaption);
    m_compatPrinterCombo = new QComboBox(compatBox);
    m_compatPrinterCombo->setObjectName(
        QStringLiteral("compatPrinterCombo"));
    m_compatPrinterCombo->setEditable(false);
    m_compatPrinterCombo->setToolTip(
        "Источник - справочник печатающих устройств: <b>Принтеры</b>, <b>МФУ</b>, "
        "<b>Копиры</b>. Новую модель добавьте в карточке устройства или в "
        "редакторе справочников.");
    compatCtrls->addWidget(m_compatPrinterCombo);
    auto *addCompatBtn = new QPushButton("➕ Связать", compatBox);
    addCompatBtn->setObjectName(QStringLiteral("addCompatButton"));
    auto *delCompatBtn = new QPushButton("➖ Отвязать", compatBox);
    delCompatBtn->setObjectName(QStringLiteral("removeCompatButton"));
    compatCtrls->addWidget(addCompatBtn);
    compatCtrls->addWidget(delCompatBtn);
    main->addWidget(compatBox);

    m_ledgerTable = new QTableWidget(0, LedCount, page);
    m_ledgerTable->setObjectName(QStringLiteral("cartridgeLedgerTable"));
    m_ledgerTable->setHorizontalHeaderLabels(QStringList()
        << "Дата" << "Операция" << "Кол-во" << "Устройство учёта"
        << "Комментарий");
    m_ledgerTable->horizontalHeader()->setSectionResizeMode(
        QHeaderView::ResizeToContents);
    m_ledgerTable->horizontalHeader()->setStretchLastSection(true);
    m_ledgerTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    main->addWidget(m_ledgerTable, 2);

    connect(addBtn, &QPushButton::clicked,
            this, &ZipStoreDialog::onAddCartridgeModel);
    connect(m_cartridgeEditBtn, &QPushButton::clicked,
            this, &ZipStoreDialog::onEditCartridgeModel);
    connect(m_cartridgeDeleteBtn, &QPushButton::clicked,
            this, &ZipStoreDialog::onDeleteCartridgeModel);
    connect(receiptBtn, &QPushButton::clicked,
            this, &ZipStoreDialog::onLedgerReceipt);
    connect(m_ledgerIssueBtn, &QPushButton::clicked,
            this, &ZipStoreDialog::onLedgerIssue);
    connect(m_ledgerReturnBtn, &QPushButton::clicked,
            this, &ZipStoreDialog::onLedgerReturn);
    connect(refillBtn, &QPushButton::clicked,
            this, &ZipStoreDialog::onLedgerRefill);
    connect(allLedgerBtn, &QPushButton::clicked,
            this, &ZipStoreDialog::onLedgerShowAll);
    connect(m_cartridgeTable, &QTableWidget::itemSelectionChanged,
            this, &ZipStoreDialog::onCartridgeSelectionChanged);
    connect(addCompatBtn, &QPushButton::clicked,
            this, &ZipStoreDialog::onAddCompat);
    connect(delCompatBtn, &QPushButton::clicked,
            this, &ZipStoreDialog::onRemoveCompat);
}

int ZipStoreDialog::selectedCartridgeId() const
{
    if (!m_cartridgeTable || m_cartridgeTable->currentRow() < 0)
        return -1;
    const QTableWidgetItem *it =
        m_cartridgeTable->item(m_cartridgeTable->currentRow(), CarColName);
    return it ? it->data(Qt::UserRole).toInt() : -1;
}

void ZipStoreDialog::reloadCartridgeTable()
{
    if (!m_cartridgeTable)
        return;
    const QList<QVariantMap> models = zipstore::cartridgeModels();
    m_cartridgeTable->setRowCount(models.size());
    for (int r = 0; r < models.size(); ++r) {
        const QVariantMap &m = models.at(r);
        auto *name = new QTableWidgetItem(m.value("name").toString());
        name->setData(Qt::UserRole, m.value("id").toInt());
        m_cartridgeTable->setItem(r, CarColName, name);
        m_cartridgeTable->setItem(r, CarColManufacturer,
            new QTableWidgetItem(m.value("manufacturer").toString()));
        m_cartridgeTable->setItem(r, CarColType,
            new QTableWidgetItem(m.value("cartridge_type").toString().isEmpty()
                                 ? QStringLiteral("-")
                                 : m.value("cartridge_type").toString()));
        m_cartridgeTable->setItem(r, CarColColor,
            new QTableWidgetItem(zipstore::cartridgeColorLabel(
                m.value("color").toString())));
        m_cartridgeTable->setItem(r, CarColYield,
            new QTableWidgetItem(m.value("yield_pages").toInt() > 0
                                 ? QString::number(
                                       m.value("yield_pages").toInt())
                                 : QStringLiteral("-")));
        m_cartridgeTable->setItem(r, CarColRefillable,
            new QTableWidgetItem(m.value("is_refillable").toBool()
                                 ? QStringLiteral("да")
                                 : QStringLiteral("нет")));
        const int modelId = m.value("id").toInt();
        const int stock = zipstore::cartridgeStock(modelId);
        auto *stockItem = new QTableWidgetItem(
            stock > 0 ? QString::number(stock) : QStringLiteral("0"));
        stockItem->setToolTip(
            QStringLiteral("Новые/заправленные картриджи, готовые к выдаче"));
        if (stock <= 0)
            stockItem->setForeground(QBrush(QColor(170, 60, 0)));
        m_cartridgeTable->setItem(r, CarColStock, stockItem);

        const int used = zipstore::cartridgeUsed(modelId);
        auto *usedItem = new QTableWidgetItem(
            used > 0 ? QString::number(used) : QStringLiteral("0"));
        usedItem->setToolTip(
            QStringLiteral("Отработанные картриджи; после заправки "
                           "переходят в <b>Новые</b>"));
        if (used > 0)
            usedItem->setForeground(QBrush(QColor(170, 90, 0)));
        m_cartridgeTable->setItem(r, CarColUsed, usedItem);
    }
    m_cartridgeTable->resizeColumnsToContents();
}

void ZipStoreDialog::reloadCompatList()
{
    if (!m_compatList)
        return;
    m_compatList->clear();
    m_compatPrinterCombo->clear();
    // Единственный источник - справочник печатающих устройств
    // (dictionaries: printer / mfu / kopir).
    const QStringList models = zipstore::printerModels();
    if (models.isEmpty()) {
        m_compatPrinterCombo->addItem(
            QStringLiteral("- в справочнике нет моделей -"), QString());
        m_compatPrinterCombo->setEnabled(false);
    } else {
        for (const QString &model : models)
            m_compatPrinterCombo->addItem(model, model);
        m_compatPrinterCombo->setEnabled(true);
    }

    const int modelId = selectedCartridgeId();
    if (modelId < 0)
        return;
    for (const QString &p : zipstore::printerModelsForCartridge(modelId))
        m_compatList->addItem(p);
}

void ZipStoreDialog::reloadLedgerTable()
{
    if (!m_ledgerTable)
        return;
    const int modelId = m_ledgerAllModel ? 0 : selectedCartridgeId();
    const QList<QVariantMap> rows = zipstore::ledger(modelId);
    m_ledgerTable->setRowCount(rows.size());
    for (int r = 0; r < rows.size(); ++r) {
        const QVariantMap &l = rows.at(r);
        m_ledgerTable->setItem(r, LedDate, new QTableWidgetItem(
            l.value(QStringLiteral("d_date")).toString()));
        const QString equipmentId =
            l.value(QStringLiteral("equipment_id")).toString();
        m_ledgerTable->setItem(r, LedOperation, new QTableWidgetItem(
            operationLabel(l.value(QStringLiteral("operation")).toString(),
                           !equipmentId.isEmpty())));
        m_ledgerTable->setItem(r, LedQty, new QTableWidgetItem(
            QString::number(l.value(QStringLiteral("qty")).toInt())));
        m_ledgerTable->setItem(r, LedEquipment, new QTableWidgetItem(
            equipmentId.isEmpty()
                ? QStringLiteral("-")
                : l.value(QStringLiteral("equipment_name")).toString()));
        m_ledgerTable->setItem(r, LedComments, new QTableWidgetItem(
            l.value(QStringLiteral("comments")).toString()));
    }
}

void ZipStoreDialog::onCartridgeSelectionChanged()
{
    const int id = selectedCartridgeId();
    const bool has = id >= 0;
    m_cartridgeEditBtn->setEnabled(has);
    m_cartridgeDeleteBtn->setEnabled(has);
    m_ledgerIssueBtn->setEnabled(has);
    m_ledgerReturnBtn->setEnabled(has);
    reloadCompatList();
    reloadLedgerTable();
}

void ZipStoreDialog::onAddCartridgeModel()
{
    CartridgeFields f;
    if (!askCartridgeFields(this, f))
        return;
    const int id = zipstore::addCartridgeModel(
        f.manufacturer, f.name, f.color, f.yieldPages, f.isRefillable,
        f.notes, f.cartridgeType);
    if (id < 0) {
        QMessageBox::critical(this, "Картриджи",
                              "Не удалось добавить модель");
        return;
    }
    reloadCartridgeTable();
    onCartridgeSelectionChanged();
}

void ZipStoreDialog::onEditCartridgeModel()
{
    const int id = selectedCartridgeId();
    if (id < 0)
        return;
    const QVariantMap m = zipstore::cartridgeModelById(id);
    if (m.isEmpty())
        return;
    CartridgeFields f;
    f.manufacturer  = m.value(QStringLiteral("manufacturer")).toString();
    f.name          = m.value(QStringLiteral("name")).toString();
    f.color         = m.value(QStringLiteral("color")).toString();
    f.cartridgeType = m.value(QStringLiteral("cartridge_type")).toString();
    f.yieldPages    = m.value(QStringLiteral("yield_pages")).toInt();
    f.isRefillable  = m.value(QStringLiteral("is_refillable")).toBool();
    f.notes         = m.value(QStringLiteral("notes")).toString();
    if (!askCartridgeFields(this, f))
        return;
    if (!zipstore::updateCartridgeModel(id, f.manufacturer, f.name, f.color,
                                        f.yieldPages, f.isRefillable, f.notes,
                                        f.cartridgeType)) {
        QMessageBox::critical(this, "Картриджи", "Не удалось изменить модель");
        return;
    }
    reloadCartridgeTable();
    onCartridgeSelectionChanged();
}

void ZipStoreDialog::onDeleteCartridgeModel()
{
    const int id = selectedCartridgeId();
    if (id < 0)
        return;
    if (zipstore::cartridgeModelUsageCount(id) > 0) {
        QMessageBox::information(
            this, "Картриджи",
            "Модель используется (совместимость/журнал движений) - "
            "сначала удалите соответствующие записи");
        return;
    }
    if (QMessageBox::question(this, "Картриджи",
                              "Удалить модель картриджа?")
        != QMessageBox::Yes)
        return;
    zipstore::deleteCartridgeModel(id);
    reloadCartridgeTable();
    onCartridgeSelectionChanged();
}

void ZipStoreDialog::onAddCompat()
{
    const int id = selectedCartridgeId();
    if (id < 0)
        return;
    const QString printer = m_compatPrinterCombo->currentData().toString();
    if (printer.isEmpty()) {
        QMessageBox::information(
            this, "Совместимость",
            "В справочнике печатающих устройств нет моделей.\n"
            "Добавьте модель в карточке принтера/МФУ/копира или в "
            "редакторе справочников (<b>Принтеры</b>, <b>МФУ</b>, <b>Копиры</b>).");
        return;
    }
    if (!zipstore::addCompat(printer, id)) {
        QMessageBox::critical(
            this, "Совместимость",
            "Не удалось добавить связь: модель отсутствует в активном "
            "справочнике печатающих устройств.");
        return;
    }
    reloadCompatList();
}

void ZipStoreDialog::onRemoveCompat()
{
    const int id = selectedCartridgeId();
    if (id < 0)
        return;
    QListWidgetItem *it = m_compatList->currentItem();
    if (it == nullptr)
        return;
    if (!zipstore::removeCompat(it->text(), id)) {
        QMessageBox::critical(this, "Совместимость",
                              "Не удалось удалить связь");
        return;
    }
    reloadCompatList();
}

void ZipStoreDialog::onLedgerReceipt()
{
    const int id = selectedCartridgeId();
    if (id < 0)
        return;
    LedgerFields f;
    f.date = QDate::currentDate();
    if (!askLedgerFields(this,
                         QStringLiteral("Приход: %1")
                             .arg(zipstore::cartridgeModelById(id)
                                      .value(QStringLiteral("name"))
                                      .toString()),
                         false, f))
        return;
    zipstore::LedgerEntry e;
    e.cartridgeModelId = id;
    e.operation = QStringLiteral("receipt");
    e.qty = f.qty;
    e.date = f.date;
    e.comments = f.comments;
    if (!zipstore::addLedger(e)) {
        QMessageBox::critical(this, "Картриджи", "Не удалось записать приход");
        return;
    }
    reloadCartridgeTable();
    reloadLedgerTable();
}

void ZipStoreDialog::onLedgerIssue()
{
    const int id = selectedCartridgeId();
    if (id < 0)
        return;
    const QVariantMap cm = zipstore::cartridgeModelById(id);
    const QString cartName = cm.value(QStringLiteral("name")).toString();

    // Выдавать можно только новые/заправленные картриджи.
    const int stock = zipstore::cartridgeStock(id);
    if (stock <= 0) {
        const int used = zipstore::cartridgeUsed(id);
        const QString hint = used > 0
            ? QStringLiteral(
                  "На складе есть отработанные картриджи: %1 шт.\n"
                  "Выполните <b>Заправка</b>, чтобы перевести их в новые.")
                  .arg(used)
            : QStringLiteral("Выполните <b>Приход</b> на складе.");
        QMessageBox::information(this, QStringLiteral("Расход: %1").arg(cartName),
            QStringLiteral(
                "Новых картриджей модели <b>%1</b> на складе нет - "
                "расход невозможен.\n%2").arg(cartName, hint));
        return;
    }
    // Привязка к моделям из справочника печатающих устройств
    // обязательна: без неё списать некуда.
    const QStringList compat =
        zipstore::printerModelsForCartridge(id);
    if (compat.isEmpty()) {
        QMessageBox::information(this, QStringLiteral("Расход: %1").arg(cartName),
            QStringLiteral(
                "Для модели <b>%1</b> не задана привязка к моделям "
                "устройств печати.\nДобавьте её в блоке "
                "<b>🖨 Совместимость</b> ниже, выбрав модель из справочника "
                "<b>Принтеры</b>, <b>МФУ</b>, <b>Копиры</b>. Расход возможен только "
                "на совместимую модель.").arg(cartName));
        return;
    }

    LedgerFields f;
    f.date = QDate::currentDate();
    // Физически в устройстве может быть только один картридж этой
    // модели, поэтому количество выдачи всегда 1.
    if (!askLedgerFields(this,
                         QStringLiteral("Расход: %1")
                             .arg(cartName),
                         true, f, id, 1))
        return;

    const int installed =
        zipstore::cartridgeInstalled(id, f.equipmentId);
    if (installed > 0) {
        const QString deviceLabel = f.equipmentLabel.isEmpty()
            ? f.equipmentId : f.equipmentLabel;
        const QString action = installed > 1
            ? QStringLiteral(
                  "Изъять все установленные по учёту картриджи (%1 шт.) "
                  "на склад с пометкой <b>отработанный</b> и установить новый?")
                  .arg(installed)
            : QStringLiteral(
                  "Изъять текущий картридж на склад с пометкой "
                  "<b>отработанный</b> и установить новый?");
        QMessageBox box(QMessageBox::Warning,
            QStringLiteral("Замена: %1").arg(cartName),
            QStringLiteral(
                "В устройстве <b>%1</b> уже установлен картридж этой модели "
                "(по учёту: %2 шт.).\n\n"
                "Физически в одном устройстве может находиться не более "
                "одного картриджа одного типа.\n\n%3")
                .arg(deviceLabel).arg(installed).arg(action),
            QMessageBox::NoButton, this);
        box.setStandardButtons(QMessageBox::Yes | QMessageBox::No);
        box.setDefaultButton(QMessageBox::No);
        if (auto *yes = box.button(QMessageBox::Yes))
            yes->setText(QStringLiteral("Изъять и установить"));
        if (auto *no = box.button(QMessageBox::No))
            no->setText(QStringLiteral("Отмена"));
        if (box.exec() != QMessageBox::Yes)
            return;

        QString error;
        const QString issueComments = f.comments.isEmpty()
            ? QStringLiteral("Установка нового картриджа после изъятия "
                             "отработанного")
            : f.comments;
        if (!zipstore::replaceCartridge(id, f.equipmentId, f.date,
                                        issueComments, &error)) {
            QMessageBox::critical(this, "Картриджи",
                error.isEmpty()
                    ? QStringLiteral("Не удалось заменить картридж.")
                    : error);
            return;
        }
    } else {
        zipstore::LedgerEntry e;
        e.cartridgeModelId = id;
        e.operation = QStringLiteral("issue");
        e.qty = 1;
        e.date = f.date;
        e.equipmentId = f.equipmentId;
        e.comments = f.comments;
        if (!zipstore::addLedger(e)) {
            QMessageBox::critical(this, "Картриджи",
                "Не удалось записать расход: проверьте наличие нового "
                "картриджа, принадлежность устройства категории "
                "<b>printer</b>, наличие его модели в справочнике печатающих "
                "устройств и привязку к этой модели (блок "
                "<b>Совместимость</b>)");
            return;
        }
    }
    reloadCartridgeTable();
    reloadLedgerTable();
    onReportGenerate();
}

// Возврат ранее выданного картриджа: приход с устройством означает
// снят и отработан. Он не попадает в новые, пока его не заправят.
void ZipStoreDialog::onLedgerReturn()
{
    const int id = selectedCartridgeId();
    if (id < 0)
        return;
    const QVariantMap cm = zipstore::cartridgeModelById(id);
    const QString cartName = cm.value(QStringLiteral("name")).toString();

    // Установленные (расход − возвраты) по каждому устройству:
    // возвращать можно только то, что фактически установлено.
    const QList<QVariantMap> rows = zipstore::ledger(id);
    QHash<QString, QString> hosts;    // id -> имя (цепочка имёнования)
    QHash<QString, int> hostNet;      // id -> установлено, шт
    for (const QVariantMap &l : rows) {
        const QString eid = l.value(QStringLiteral("equipment_id"))
                                .toString().trimmed();
        if (eid.isEmpty())
            continue;
        const QString op =
            l.value(QStringLiteral("operation")).toString();
        if (!hosts.contains(eid))
            hosts.insert(eid,
                l.value(QStringLiteral("equipment_name")).toString());
        // Расход растит счётчик установки, приход с устройством
        // (возврат) снижает.
        if (op == QLatin1String("issue"))
            hostNet[eid] += l.value(QStringLiteral("qty")).toInt();
        else if (op == QLatin1String("receipt"))
            hostNet[eid] -= l.value(QStringLiteral("qty")).toInt();
    }
    // Возвращать можно только реально установленное.
    for (auto it = hosts.constBegin(); it != hosts.constEnd();)
        if (hostNet.value(it.key(), 0) > 0)
            ++it;
        else
            it = hosts.erase(it);
    if (hosts.isEmpty()) {
        QMessageBox::information(this,
            QStringLiteral("Возврат: %1").arg(cartName),
            QStringLiteral(
                "По модели <b>%1</b> нет установленных в устройствах "
                "картриджей - возвращать нечего. Возврат выполняется "
                "по устройству, на которое картридж был выдан "
                "(<b>Расход (установить)</b>).").arg(cartName));
        return;
    }

    // Диалог возврата: устройство + количество + дата + комментарий.
    LedgerFields f;
    f.qty = 1;
    f.date = QDate::currentDate();
    QDialog dlg(this);
    dlg.setWindowTitle(
        QStringLiteral("Возврат (отработанный): %1").arg(cartName));
    dlg.setMinimumWidth(380);
    auto *form = new QFormLayout(&dlg);
    auto *host = new QComboBox(&dlg);
    for (auto it = hosts.constBegin(); it != hosts.constEnd(); ++it)
        host->addItem(it.value(), it.key());
    form->addRow("Снят с устройства:", host);
    auto *qty = new QSpinBox(&dlg);
    qty->setRange(1, 9999);
    // Количество не более фактически установленного в выбранном
    // устройстве (ядро addLedger проверяет то же самое).
    auto *installedLabel = new QLabel(&dlg);
    const auto applyLimit = [&]() {
        const int inst = hostNet.value(host->currentData().toString(), 0);
        installedLabel->setText(
            QStringLiteral("установлено: %1 шт.").arg(inst));
        qty->setMaximum(inst > 0 ? inst : 1);
        if (qty->value() > inst)
            qty->setValue(inst > 0 ? inst : 1);
    };
    form->addRow("Количество:", qty);
    form->addRow("Установлено в устройстве:", installedLabel);
    auto *date = new QDateEdit(f.date, &dlg);
    date->setCalendarPopup(true);
    date->setDisplayFormat("dd.MM.yyyy");
    form->addRow("Дата возврата:", date);
    const QString firstHost = host->currentText();
    auto *notes = new QLineEdit(
        QStringLiteral("Возврат с %1 (отработанный)").arg(firstHost),
        &dlg);
    form->addRow("Комментарий:", notes);
    auto *bb = new QDialogButtonBox(
        QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
    form->addRow(bb);
    connect(host, &QComboBox::currentIndexChanged, &dlg, applyLimit);
    connect(host, &QComboBox::currentTextChanged, notes,
            [notes](const QString &text) {
                notes->setText(
                    QStringLiteral("Возврат с %1 (отработанный)").arg(text));
            });
    connect(bb, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(bb, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    applyLimit();
    if (dlg.exec() != QDialog::Accepted)
        return;
    f.qty = qty->value();
    f.date = date->date();
    f.comments = notes->text().trimmed();
    if (f.comments.isEmpty())
        f.comments = QStringLiteral("Возврат с %1 (отработанный)")
                         .arg(host->currentText());

    zipstore::LedgerEntry e;
    e.cartridgeModelId = id;
    e.operation = QStringLiteral("receipt");   // возврат -> отработанные
    e.qty = f.qty;
    e.date = f.date;
    e.equipmentId = host->currentData().toString();
    e.comments = f.comments;
    if (!zipstore::addLedger(e)) {
        QMessageBox::critical(this, "Картриджи",
                              "Не удалось записать возврат: число "
                              "возвращаемых не должно превышать "
                              "установленное в устройстве");
        return;
    }
    reloadCartridgeTable();
    reloadLedgerTable();
    onReportGenerate();
}

void ZipStoreDialog::onLedgerRefill()
{
    const int id = selectedCartridgeId();
    if (id < 0)
        return;
    const QVariantMap m = zipstore::cartridgeModelById(id);
    const QString cartName =
        m.value(QStringLiteral("name")).toString();
    if (!m.value(QStringLiteral("is_refillable")).toBool()) {
        QMessageBox::information(this, "Заправка",
                                 "Модель отмечена как незаправляемая");
        return;
    }
    const int used = zipstore::cartridgeUsed(id);
    if (used <= 0) {
        QMessageBox::information(this,
            QStringLiteral("Заправка: %1").arg(cartName),
            QStringLiteral(
                "Отработанных картриджей модели <b>%1</b> на складе нет.\n"
                "Сначала верните снятый картридж с устройства "
                "(<b>Возврат</b>).").arg(cartName));
        return;
    }
    LedgerFields f;
    f.date = QDate::currentDate();
    f.comments = QStringLiteral("Заправка отработанного картриджа");
    if (!askLedgerFields(this,
                         QStringLiteral("Заправка: %1").arg(cartName),
                         false, f, 0, used))
        return;
    zipstore::LedgerEntry e;
    e.cartridgeModelId = id;
    e.operation = QStringLiteral("refill");
    e.qty = f.qty;
    e.date = f.date;
    e.comments = f.comments;
    if (!zipstore::addLedger(e)) {
        QMessageBox::critical(this, "Картриджи",
            "Не удалось записать заправку: проверьте количество "
            "отработанных картриджей и признак <b>Заправляемый</b>");
        return;
    }
    // Заправка переводит отработанные в новые - обновляем обе колонки.
    reloadCartridgeTable();
    reloadLedgerTable();
    onReportGenerate();
}

void ZipStoreDialog::onLedgerShowAll()
{
    m_ledgerAllModel = !m_ledgerAllModel;
    reloadLedgerTable();
}

// =====================================================================
// Вкладка 3: отчёты П/Р/З (20Б) - по модели картриджа за месяц, квартал
// или год (задание пп. 2: по каждому картриджу (модели картриджа)
// отчёт - Приход\Расход\Заправка, в месяц, квартал, в год).
// =====================================================================
void ZipStoreDialog::buildReportPage(QWidget *page)
{
    auto *main = new QVBoxLayout(page);

    auto *filterBox = new QGroupBox("Параметры отчёта", page);
    auto *lay = new QHBoxLayout(filterBox);

    m_reportModelCombo = new QComboBox(page);
    m_reportPeriodCombo = new QComboBox(page);
    m_reportPeriodCombo->addItem("Месяц", "month");
    m_reportPeriodCombo->addItem("Квартал", "quarter");
    m_reportPeriodCombo->addItem("Год", "year");
    m_reportMonthCombo = new QComboBox(page);
    for (int i = 1; i <= 12; ++i)
        m_reportMonthCombo->addItem(
            QStringLiteral("%1").arg(i, 2, 10, QLatin1Char('0')));
    m_reportMonthCombo->setCurrentIndex(QDate::currentDate().month() - 1);
    m_reportQuarterCombo = new QComboBox(page);
    m_reportQuarterCombo->addItems(QStringList()
        << "К1 (1–3)" << "К2 (4–6)" << "К3 (7–9)" << "К4 (10–12)");
    m_reportYearSpin = new QSpinBox(page);
    m_reportYearSpin->setRange(2000, 2100);
    m_reportYearSpin->setValue(QDate::currentDate().year());
    auto *genBtn = new QPushButton("📑 Сформировать", page);
    auto *csvBtn = new QPushButton("💾 CSV", page);

    lay->addWidget(new QLabel("Модель:", page));
    lay->addWidget(m_reportModelCombo, 1);
    lay->addWidget(new QLabel("Период:", page));
    lay->addWidget(m_reportPeriodCombo);
    lay->addWidget(m_reportMonthCombo);
    lay->addWidget(m_reportQuarterCombo);
    lay->addWidget(new QLabel("Год:", page));
    lay->addWidget(m_reportYearSpin);
    lay->addWidget(genBtn);
    lay->addWidget(csvBtn);
    main->addWidget(filterBox);

    m_reportTable = new QTableWidget(0, RepCount, page);
    m_reportTable->setHorizontalHeaderLabels(QStringList()
        << "Период" << "Приход" << "Расход" << "Заправка");
    m_reportTable->horizontalHeader()->setSectionResizeMode(
        QHeaderView::ResizeToContents);
    m_reportTable->horizontalHeader()->setStretchLastSection(true);
    m_reportTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    main->addWidget(m_reportTable, 1);

    m_reportTotalLabel = new QLabel(page);
    main->addWidget(m_reportTotalLabel);

    connect(m_reportPeriodCombo, &QComboBox::currentIndexChanged, this, [this]() {
        const QString period = m_reportPeriodCombo->currentData().toString();
        m_reportMonthCombo->setVisible(period == QLatin1String("month"));
        m_reportQuarterCombo->setVisible(period == QLatin1String("quarter"));
        onReportGenerate();
    });
    connect(m_reportModelCombo, &QComboBox::currentIndexChanged,
            this, &ZipStoreDialog::onReportGenerate);
    connect(m_reportMonthCombo, &QComboBox::currentIndexChanged,
            this, &ZipStoreDialog::onReportGenerate);
    connect(m_reportQuarterCombo, &QComboBox::currentIndexChanged,
            this, &ZipStoreDialog::onReportGenerate);
    connect(m_reportYearSpin, &QSpinBox::valueChanged,
            this, &ZipStoreDialog::onReportGenerate);
    connect(genBtn, &QPushButton::clicked,
            this, &ZipStoreDialog::onReportGenerate);
    connect(csvBtn, &QPushButton::clicked,
            this, &ZipStoreDialog::onReportCsv);

    reloadReportModelCombo();
}

void ZipStoreDialog::reloadReportModelCombo()
{
    if (!m_reportModelCombo)
        return;
    const QString cur = m_reportModelCombo->currentData().toString();
    m_reportModelCombo->blockSignals(true);
    m_reportModelCombo->clear();
    m_reportModelCombo->addItem("Все модели", QVariant(QStringLiteral("")));
    for (const QVariantMap &m : zipstore::cartridgeModels())
        m_reportModelCombo->addItem(
            QStringLiteral("%1 (%2)").arg(
                m.value(QStringLiteral("name")).toString(),
                m.value(QStringLiteral("manufacturer")).toString()),
            QString::number(m.value(QStringLiteral("id")).toInt()));
    m_reportModelCombo->blockSignals(false);
    const int idx = m_reportModelCombo->findData(cur);
    m_reportModelCombo->setCurrentIndex(idx >= 0 ? idx : 0);
}

void ZipStoreDialog::onReportGenerate()
{
    if (!m_reportTable || !m_reportModelCombo)
        return;

    int modelId = 0;
    const QString modelData = m_reportModelCombo->currentData().toString();
    if (!modelData.isEmpty())
        modelId = modelData.toInt();

    const QString period = m_reportPeriodCombo
                               ? m_reportPeriodCombo->currentData().toString()
                               : QStringLiteral("month");
    const int year = m_reportYearSpin ? m_reportYearSpin->value()
                                      : QDate::currentDate().year();
    const int month = m_reportMonthCombo ? m_reportMonthCombo->currentIndex() + 1
                                         : 1;
    const int quarter =
        m_reportQuarterCombo ? m_reportQuarterCombo->currentIndex() + 1 : 1;

    // Движения из журнала (для месяца - как запрос; для квартала/года -
    // группировка по месяцам уже внутри cartridgeReport).
    int mFrom = 1, mTo = 12;
    if (period == QLatin1String("month"))
        mFrom = mTo = month;
    else if (period == QLatin1String("quarter")) {
        mFrom = (quarter - 1) * 3 + 1;
        mTo = quarter * 3;
    }
    const QList<zipstore::ReportRow> rep =
        zipstore::cartridgeReport(modelId, year,
                                  period == QLatin1String("month") ? month : 0,
                                  period == QLatin1String("quarter")
                                      ? quarter : 0);
    QHash<QString, zipstore::ReportRow> byPeriod;
    for (const zipstore::ReportRow &r : rep)
        byPeriod.insert(r.period, r);

    m_reportTable->setRowCount(0);
    int tR = 0, tI = 0, tF = 0;
    for (int m = mFrom; m <= mTo; ++m) {
        const QString key = QStringLiteral("%1-%2")
            .arg(year, 4, 10, QLatin1Char('0'))
            .arg(m, 2, 10, QLatin1Char('0'));
        const zipstore::ReportRow r = byPeriod.value(key, zipstore::ReportRow());
        const int row = m_reportTable->rowCount();
        m_reportTable->insertRow(row);
        auto *periodItem = new QTableWidgetItem(
            QStringLiteral("%1.%2").arg(
                QString::number(m).rightJustified(2, QLatin1Char('0')),
                QString::number(year)));
        periodItem->setData(Qt::UserRole, key);
        m_reportTable->setItem(row, RepPeriod, periodItem);
        m_reportTable->setItem(row, RepReceipt,
            new QTableWidgetItem(QString::number(r.receipt)));
        m_reportTable->setItem(row, RepIssue,
            new QTableWidgetItem(QString::number(r.issue)));
        m_reportTable->setItem(row, RepRefill,
            new QTableWidgetItem(QString::number(r.refill)));
        tR += r.receipt;
        tI += r.issue;
        tF += r.refill;
    }

    // Итоговая строка.
    const int row = m_reportTable->rowCount();
    m_reportTable->insertRow(row);
    auto *totalItem = new QTableWidgetItem(
        QStringLiteral("Итого"));
    QFont bold = totalItem->font();
    bold.setBold(true);
    totalItem->setFont(bold);
    m_reportTable->setItem(row, RepPeriod, totalItem);
    auto *itR = new QTableWidgetItem(QString::number(tR));
    itR->setFont(bold);
    m_reportTable->setItem(row, RepReceipt, itR);
    auto *itI = new QTableWidgetItem(QString::number(tI));
    itI->setFont(bold);
    m_reportTable->setItem(row, RepIssue, itI);
    auto *itF = new QTableWidgetItem(QString::number(tF));
    itF->setFont(bold);
    m_reportTable->setItem(row, RepRefill, itF);

    const QString modelName =
        m_reportModelCombo->currentText();
    m_reportTotalLabel->setText(
        QStringLiteral("Итог (%1): приход %2 • расход %3 • заправка %4")
            .arg(modelName.isEmpty() ? QStringLiteral("Все модели") : modelName)
            .arg(tR).arg(tI).arg(tF));
}

void ZipStoreDialog::onReportCsv()
{
    const QString path = askCsvPath(this, QStringLiteral("otchet_kartridzh.csv"));
    if (path.isEmpty())
        return;
    if (!exportTableWidgetToCsv(m_reportTable, path))
        QMessageBox::warning(this, "Экспорт", "Не удалось сохранить файл");
}

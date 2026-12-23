#include "repaireditdialog.h"

#include "database/db_utils.h"
#include "database/databasemanager.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDateEdit>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSet>
#include <QSqlQuery>
#include <QVBoxLayout>
#include "database/dbquery.h"

namespace {

/** Заявка уровня места (§17.1): PREF не C и не пустой. */
inline bool isPlacePrefix(const QString &prefix)
{
    const QString p = prefix.trimmed().toUpper();
    return p == QLatin1String("G") || p == QLatin1String("O")
        || p == QLatin1String("K") || p == QLatin1String("OT");
}

/** Полный путь местности: здание -> этаж -> кабинет (как в PlaceInfoWidget). */
QString locationPath(const QString &locationId)
{
    QStringList parts;
    QSet<QString> visited;
    QString id = locationId;
    while (!id.isEmpty() && !visited.contains(id) && parts.size() < 10) {
        visited.insert(id);
        DbQuery q = dbu::select(
            "SELECT COALESCE(parent_id,''), name FROM locations WHERE id = ?", {id});
        if (!q.next())
            break;
        const QString name = q.value(1).toString();
        if (!name.isEmpty())
            parts.prepend(name);
        id = q.value(0).toString();
    }
    return parts.join(QStringLiteral(" / "));
}

} // namespace

RepairEditDialog::RepairEditDialog(QWidget *parent)
    : QDialog(parent)
{
    setupUi();
    fillCombos();
}

RepairEditDialog::~RepairEditDialog() = default;

void RepairEditDialog::setupUi()
{
    m_equipmentCombo = new QComboBox(this);
    m_equipmentCombo->setEditable(false);

    m_numberEdit = new QLineEdit(this);
    m_numberEdit->setPlaceholderText(QStringLiteral("Номер заявки"));

    m_requestDateEdit = new QDateEdit(QDate::currentDate(), this);
    m_requestDateEdit->setCalendarPopup(true);
    m_requestDateEdit->setDisplayFormat(QStringLiteral("dd.MM.yyyy"));

    m_descriptionEdit = new QPlainTextEdit(this);
    m_descriptionEdit->setPlaceholderText(QStringLiteral("Описание неисправности / работ…"));

    m_levelCombo = new QComboBox(this);
    m_levelCombo->setEditable(true);

    // Критичность (crit_rem, спецификация §17.2: поле cmbKrit).
    // Значения legacy - текст из справочника; комбо редактируемое,
    // встречные значения из БД добавляются при загрузке заявки.
    m_criticalCombo = new QComboBox(this);
    m_criticalCombo->setEditable(true);
    m_criticalCombo->addItem(QString(), QString());
    m_criticalCombo->addItem(QStringLiteral("Обычная"), QStringLiteral("Обычная"));
    m_criticalCombo->addItem(QStringLiteral("Повышенная"), QStringLiteral("Повышенная"));
    m_criticalCombo->addItem(QStringLiteral("Высокая"), QStringLiteral("Высокая"));
    m_criticalCombo->addItem(QStringLiteral("Критическая"), QStringLiteral("Критическая"));
    for (const auto &row : [&]() -> QStringList {
             QStringList result;
             DbQuery q = dbu::select(
                 "SELECT DISTINCT crit_rem FROM repairs "
                 "WHERE crit_rem IS NOT NULL AND TRIM(crit_rem) <> '' ORDER BY 1");
             while (q.next())
                 result << q.value(0).toString();
             return result;
         }()) {
        if (m_criticalCombo->findText(row) < 0)
            m_criticalCombo->addItem(row, row);
    }

    // Тип заявки (tip, §17.2: поле cmbTip, справочник spr_tip_z).
    // Редактируемое комбо; список значений - dictionaries(dict_type=tip),
    // данные из БД дополнены в fillTipCombo().
    m_tipCombo = new QComboBox(this);
    m_tipCombo->setEditable(true);

    m_masterCombo = new QComboBox(this);
    m_masterCombo->setEditable(true);

    m_statusCombo = new QComboBox(this);
    m_statusCombo->addItem(QStringLiteral("Открыта"), QStringLiteral("open"));
    m_statusCombo->addItem(QStringLiteral("В работе"), QStringLiteral("in_progress"));
    m_statusCombo->addItem(QStringLiteral("Закрыта"), QStringLiteral("done"));
    m_statusCombo->addItem(QStringLiteral("Отклонена"), QStringLiteral("rejected"));

    m_responsibleCombo = new QComboBox(this);
    m_responsibleCombo->setEditable(false);

    m_sourceEdit = new QLineEdit(this);
    m_sourceEdit->setPlaceholderText(QStringLiteral("Источник заявки"));

    m_phoneEdit = new QLineEdit(this);
    m_phoneEdit->setPlaceholderText(QStringLiteral("Телефон"));

    m_deadlineCheck = new QCheckBox(QStringLiteral("Указан"), this);
    m_deadlineCheck->setChecked(true);
    m_deadlineEdit = new QDateEdit(QDate::currentDate().addDays(7), this);
    m_deadlineEdit->setCalendarPopup(true);
    m_deadlineEdit->setDisplayFormat(QStringLiteral("dd.MM.yyyy"));

    m_costSpin = new QDoubleSpinBox(this);
    m_costSpin->setRange(0.0, 1000000000.0);
    m_costSpin->setDecimals(2);
    m_costSpin->setSuffix(QStringLiteral(" ₽"));

    m_answerEdit = new QPlainTextEdit(this);
    m_answerEdit->setPlaceholderText(QStringLiteral("Ответное решение по заявке…"));

    m_notesEdit = new QPlainTextEdit(this);
    m_notesEdit->setPlaceholderText(
        QStringLiteral("Памятка по заявке (PAMIATKA)…"));

    QFormLayout *form = new QFormLayout;
    form->addRow(QStringLiteral("Оборудование:"), m_equipmentCombo);
    form->addRow(QStringLiteral("Номер:"), m_numberEdit);
    form->addRow(QStringLiteral("Дата заявки:"), m_requestDateEdit);
    form->addRow(QStringLiteral("Описание:"), m_descriptionEdit);
    form->addRow(QStringLiteral("Уровень:"), m_levelCombo);
    form->addRow(QStringLiteral("Критичность:"), m_criticalCombo);
    form->addRow(QStringLiteral("Тип заявки:"), m_tipCombo);
    form->addRow(QStringLiteral("Мастер:"), m_masterCombo);
    form->addRow(QStringLiteral("Статус:"), m_statusCombo);
    form->addRow(QStringLiteral("Ответственный:"), m_responsibleCombo);
    form->addRow(QStringLiteral("Источник:"), m_sourceEdit);
    form->addRow(QStringLiteral("Телефон:"), m_phoneEdit);
    form->addRow(QStringLiteral("Срок:"), m_deadlineCheck);
    form->addRow(QString(), m_deadlineEdit);
    form->addRow(QStringLiteral("Стоимость:"), m_costSpin);
    form->addRow(QStringLiteral("Ответное решение:"), m_answerEdit);
    // Памятка (legacy frmService_add: txtComent -> Remont.PAMIATKA, §17.2);
    // в порту хранится в repairs.notes (импортируется из MeMo/PAMIATKA).
    form->addRow(QStringLiteral("Памятка:"), m_notesEdit);

    QDialogButtonBox *box = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel, this);
    box->button(QDialogButtonBox::Save)->setText(QStringLiteral("Сохранить"));
    box->button(QDialogButtonBox::Cancel)->setText(QStringLiteral("Отмена"));
    connect(box, &QDialogButtonBox::accepted, this, &RepairEditDialog::save);
    connect(box, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(m_deadlineCheck, &QCheckBox::toggled, m_deadlineEdit, &QDateEdit::setEnabled);

    // Обратная связь: закрытая заявка - только просмотр; разблокировка
    // выполняется переключением статуса на Открыта/В работе.
    m_closedHint = new QLabel(
        QStringLiteral("Заявка закрыта - поля заблокированы. Чтобы изменить "
                       "данные, переключите статус на <b>Открыта</b>."), this);
    m_closedHint->setWordWrap(true);
    m_closedHint->setStyleSheet(QStringLiteral(
        "QLabel { color: #8a6d3b; background: #fcf8e3; "
        "border: 1px solid #faebcc; border-radius: 4px; padding: 6px; }"));
    m_closedHint->setVisible(false);
    connect(m_statusCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, [this](int) { updateClosedLock(); });

    QVBoxLayout *layout = new QVBoxLayout(this);
    layout->addWidget(m_closedHint);
    layout->addLayout(form);
    layout->addWidget(box);
    resize(560, 680);
}

// ---------------------------------------------------------------------------
// Заполнение комбобоксов справочными данными
// ---------------------------------------------------------------------------
void RepairEditDialog::fillCombos()
{
    // Оборудование (этап 21 п.5): в списке показываем псевдоним или
    // сетевое имя (как в BKO наименование узла), fallback - инв.№+модель.
    dbu::fillCombo(m_equipmentCombo,
        QStringLiteral(
            "SELECT id, CASE "
            "  WHEN TRIM(COALESCE(alias,'')) <> '' THEN alias "
            "  WHEN TRIM(COALESCE(network_name,'')) <> '' THEN network_name "
            "  ELSE TRIM(COALESCE(inventory_number,'') || ' ' "
            "             || COALESCE(model,'')) END "
            "FROM equipment WHERE COALESCE(is_written_off,0)=0 "
            "ORDER BY 2"),
        {}, QStringLiteral("- не указано -"));

    // Уровень: словарь dict_type=uroven
    m_levelCombo->clear();
    {
        DbQuery q = dbu::select(QStringLiteral(
            "SELECT name FROM dictionaries WHERE dict_type='uroven' "
            "AND COALESCE(is_archived,0)=0 ORDER BY name"));
        while (q.next()) {
            const QString name = q.value(0).toString();
            m_levelCombo->addItem(name, name);
        }
    }

    // Мастер: словарь dict_type=master, при пустоте - ответственные лица
    m_masterCombo->clear();
    {
        DbQuery q = dbu::select(QStringLiteral(
            "SELECT name FROM dictionaries WHERE dict_type='master' "
            "AND COALESCE(is_archived,0)=0 ORDER BY name"));
        while (q.next())
            m_masterCombo->addItem(q.value(0).toString());
        if (m_masterCombo->count() == 0) {
            DbQuery q2 = dbu::select(QStringLiteral(
                "SELECT name FROM responsible_persons ORDER BY name"));
            while (q2.next())
                m_masterCombo->addItem(q2.value(0).toString());
        }
    }

    // Ответственный: справочник ответственных лиц
    dbu::fillCombo(m_responsibleCombo,
        QStringLiteral("SELECT id, name FROM responsible_persons ORDER BY name"),
        {}, QStringLiteral("- не указано -"));

    fillTipCombo();
}

// Тип заявки (tip, §17.2): справочник dict_type=tip (spr_tip_z).
QString RepairEditDialog::tip() const
{
    return m_tipCombo->currentText().trimmed();
}

void RepairEditDialog::setTip(const QString &tip)
{
    selectComboText(m_tipCombo, tip.trimmed());
}

void RepairEditDialog::fillTipCombo()
{
    const QString current = m_tipCombo->currentData().toString();
    m_tipCombo->clear();
    DbQuery q = dbu::select(QStringLiteral(
        "SELECT name FROM dictionaries WHERE dict_type='tip' "
        "AND COALESCE(is_archived,0)=0 ORDER BY name"));
    while (q.next())
        m_tipCombo->addItem(q.value(0).toString(), q.value(0).toString());
    if (!current.isEmpty())
        selectComboText(m_tipCombo, current);
}

void RepairEditDialog::ensureTipInDictionary(const QString &tip)
{
    const QString value = tip.trimmed();
    if (value.isEmpty())
        return;
    const QVariant existing = dbu::scalar(QStringLiteral(
        "SELECT id FROM dictionaries WHERE dict_type='tip' "
        "AND name = ? COLLATE NOCASE"), {value});
    if (!existing.isNull())
        return;
    // Актуализируем список: значение введено вручную (unknown) - как в
    // legacy, сохраняем в справочник для повторного выбора.
    if (dbu::execute(QStringLiteral(
            "INSERT INTO dictionaries(id, dict_type, name) VALUES(?,?,?)"),
            {dbu::uuid(), QStringLiteral("tip"), value})) {
        fillTipCombo();
    }
}

QString RepairEditDialog::suggestNumber() const
{
    const QVariant maxNumber = dbu::scalar(QStringLiteral(
        "SELECT COALESCE(MAX(CAST(number AS INTEGER)), 0) FROM repairs "
        "WHERE number GLOB '[0-9]*'"));
    return QString::number(maxNumber.toInt() + 1);
}

void RepairEditDialog::selectComboText(QComboBox *combo, const QString &text)
{
    if (!combo || text.isEmpty())
        return;
    const int index = combo->findText(text, Qt::MatchFixedString);
    if (index >= 0)
        combo->setCurrentIndex(index);
    else
        combo->setEditText(text);
}

// ---------------------------------------------------------------------------
// Режимы
// ---------------------------------------------------------------------------
void RepairEditDialog::setNew()
{
    m_isNew = true;
    m_repairId.clear();
    m_placeId.clear();
    m_placeName.clear();
    m_placeText.clear();
    m_loadedEquipmentId.clear();
    setWindowTitle(QStringLiteral("Новая заявка на ремонт"));

    m_statusCombo->setCurrentIndex(0);       // Открыта
    m_requestDateEdit->setDate(QDate::currentDate());
    m_deadlineCheck->setChecked(true);
    m_deadlineEdit->setDate(QDate::currentDate().addDays(7));
    m_numberEdit->setText(suggestNumber());
    m_descriptionEdit->clear();
    m_answerEdit->clear();
    m_notesEdit->clear();
    m_sourceEdit->clear();
    m_phoneEdit->clear();
    m_costSpin->setValue(0.0);
    m_criticalCombo->setCurrentIndex(0);
    m_criticalCombo->setEditText(QString());
    m_tipCombo->setCurrentIndex(-1);
    m_equipmentCombo->setCurrentIndex(0);
    m_responsibleCombo->setCurrentIndex(0);
    m_levelCombo->setCurrentIndex(-1);
    m_levelCombo->setEditText(QString());
    m_masterCombo->setCurrentIndex(-1);
    m_masterCombo->setEditText(QString());
    m_numberEdit->setFocus();
    m_loadedClosed = false;
    m_loadedCloseDate.clear();
    updateClosedLock();
}

// ---------------------------------------------------------------------------
// Преднастройка заявки (этап 9Б, спецификация §17.1)
// ---------------------------------------------------------------------------
// Заявка на технику (addRem, контекстное меню cmMENU / вкладка Сервис):
// выбранное оборудование + PREF=C.
void RepairEditDialog::setEquipment(const QString &equipmentId)
{
    if (equipmentId.isEmpty())
        return;

    const int index = m_equipmentCombo->findData(equipmentId);
    m_equipmentCombo->setCurrentIndex(index >= 0 ? index : 0);
    if (index < 0) {
        // Техники нет в списке (удалена/скрыта) - сохраняем ссылку,
        // чтобы правка не потеряла привязку.
        m_loadedEquipmentId = equipmentId;
        return;
    }
    const QString name = m_equipmentCombo->currentText().trimmed();
    if (!name.isEmpty())
        setWindowTitle(QStringLiteral("Новая заявка на технику: %1").arg(name));
}

// Заявка по объекту (RepAddBr, cmBmenu): id локации пишется в equipment_id
// (в legacy - Id_Comp узла филиала/отдела/кабинета), PREF задаёт setPrefix.
void RepairEditDialog::setPlace(const QString &locationId)
{
    if (locationId.isEmpty())
        return;

    m_placeId = locationId;
    DbQuery q = dbu::select(
        "SELECT name FROM locations WHERE id = ?", {locationId});
    if (q.next())
        m_placeName = q.value(0).toString();
    m_placeText = locationPath(locationId);

    // Оборудование не выбирается - объект заявки это место.
    m_equipmentCombo->setCurrentIndex(0);
    if (!m_placeName.isEmpty())
        setWindowTitle(QStringLiteral("Новая заявка по объекту: %1")
                           .arg(m_placeName));
}

void RepairEditDialog::load(const QString &repairId)
{
    m_isNew = false;
    m_repairId = repairId;
    setWindowTitle(QStringLiteral("Редактирование заявки"));

    DbQuery q = dbu::select(QStringLiteral(
        "SELECT equipment_id, number, request_date, description, level, master, "
        "status, responsible_id, source, phone, deadline, cost, answer, notes, "
        "crit_rem, prefix, tip, COALESCE(is_closed, 0), close_date "
        "FROM repairs WHERE id = ?"), {repairId});
    if (!q.next()) {
        dbu::showError(this, QStringLiteral("Заявка не найдена."));
        return;
    }

    // Оборудование
    const QString equipmentId = q.value(0).toString();
    m_loadedEquipmentId = equipmentId;
    const int equipmentIndex = m_equipmentCombo->findData(equipmentId);
    m_equipmentCombo->setCurrentIndex(equipmentIndex >= 0 ? equipmentIndex : 0);

    m_numberEdit->setText(q.value(1).toString());

    const QDate requestDate = QDate::fromString(q.value(2).toString().left(10), Qt::ISODate);
    m_requestDateEdit->setDate(requestDate.isValid() ? requestDate : QDate::currentDate());

    m_descriptionEdit->setPlainText(q.value(3).toString());

    selectComboText(m_levelCombo, q.value(4).toString());
    selectComboText(m_masterCombo, q.value(5).toString());

    const QString status = q.value(6).toString();
    const int statusIndex = m_statusCombo->findData(status);
    m_statusCombo->setCurrentIndex(statusIndex >= 0 ? statusIndex : 0);

    const QString responsibleId = q.value(7).toString();
    const int respIndex = m_responsibleCombo->findData(responsibleId);
    m_responsibleCombo->setCurrentIndex(respIndex >= 0 ? respIndex : 0);

    m_sourceEdit->setText(q.value(8).toString());
    m_phoneEdit->setText(q.value(9).toString());

    const QDate deadline = QDate::fromString(q.value(10).toString().left(10), Qt::ISODate);
    if (deadline.isValid()) {
        m_deadlineCheck->setChecked(true);
        m_deadlineEdit->setDate(deadline);
    } else {
        m_deadlineCheck->setChecked(false);
    }

    m_costSpin->setValue(q.value(11).toDouble());
    m_answerEdit->setPlainText(q.value(12).toString());
    m_notesEdit->setPlainText(q.value(13).toString());

    selectComboText(m_criticalCombo, q.value(14).toString());
    m_prefix = q.value(15).toString();   // сохраняем узловой уровень заявки
    selectComboText(m_tipCombo, q.value(16).toString());   // тип заявки (tip)

    // Обратная связь: закрытая заявка открывается только для просмотра -
    // все поля, кроме статуса, блокируются (updateClosedLock). Флаг
    // is_closed считаем закрытием наравне со статусами done/rejected;
    // legacy-строку с is_closed=1 и открытым статусом показываем как
    // Закрыта, чтобы её можно было осознанно переоткрыть.
    m_loadedClosed = q.value(17).toInt() != 0
        || status == QLatin1String("done") || status == QLatin1String("rejected");
    m_loadedCloseDate = q.value(18).toString().left(10);
    if (q.value(17).toInt() != 0 && statusIndex >= 0
        && status != QLatin1String("done") && status != QLatin1String("rejected")) {
        const int doneIndex = m_statusCombo->findData(QStringLiteral("done"));
        if (doneIndex >= 0)
            m_statusCombo->setCurrentIndex(doneIndex);
    }

    // Заявка уровня места (§17.1): в equipment_id хранится id локации -
    // показываем её в заголовке и держим контекст для правки.
    m_placeId.clear();
    m_placeName.clear();
    m_placeText.clear();
    if (isPlacePrefix(m_prefix)) {
        if (!equipmentId.isEmpty()) {
            m_placeId = equipmentId;
            DbQuery pq = dbu::select(
                "SELECT name FROM locations WHERE id = ?", {equipmentId});
            if (pq.next())
                m_placeName = pq.value(0).toString();
            m_placeText = locationPath(equipmentId);
        }
        if (!m_placeName.isEmpty())
            setWindowTitle(QStringLiteral("Заявка по объекту %1")
                               .arg(m_placeName));
        else
            setWindowTitle(QStringLiteral("Заявка по объекту"));
    } else {
        setWindowTitle(QStringLiteral("Редактирование заявки"));
    }

    updateClosedLock();
}

/** Блокировка полей закрытой заявки (обратная связь). Активным остаётся
 *  только статус: чтобы отредактировать закрытую заявку, её переоткрывают
 *  (Открыта/В работе), после чего поля разблокируются. Повторный
 *  выбор Закрыта/Отклонена снова блокирует форму (значения сохраняются
 *  до нажатия Сохранить). */
void RepairEditDialog::updateClosedLock()
{
    const QString status = m_statusCombo->currentData().toString();
    const bool closed = (status == QLatin1String("done")
                         || status == QLatin1String("rejected"));

    const QList<QWidget *> fields = {
        m_equipmentCombo, m_numberEdit, m_requestDateEdit, m_descriptionEdit,
        m_levelCombo, m_criticalCombo, m_tipCombo, m_masterCombo,
        m_responsibleCombo, m_sourceEdit, m_phoneEdit, m_deadlineCheck,
        m_costSpin, m_answerEdit, m_notesEdit
    };
    for (QWidget *w : fields)
        w->setEnabled(!closed);
    // Срок: дата активна, только если отмечено Указан и заявка не закрыта.
    m_deadlineEdit->setEnabled(!closed && m_deadlineCheck->isChecked());
    if (m_closedHint)
        m_closedHint->setVisible(closed);
}

// ---------------------------------------------------------------------------
// Сохранение
// ---------------------------------------------------------------------------
void RepairEditDialog::save()
{
    const QString description = m_descriptionEdit->toPlainText().trimmed();
    if (description.isEmpty()) {
        QMessageBox::warning(this, QStringLiteral("Проверка данных"),
                             QStringLiteral("Не указано описание заявки."));
        m_descriptionEdit->setFocus();
        return;
    }

    const QString status = m_statusCombo->currentData().toString();
    const bool closed = (status == QLatin1String("done") || status == QLatin1String("rejected"));
    const QString now = dbu::nowIso();

    QVariant closeDate;
    if (closed) {
        // У уже закрытой заявки исходная дата закрытия сохраняется при
        // простом пересохранении (открыли посмотреть и нажали
        // Сохранить); сегодняшняя - только при новом закрытии.
        if (!m_isNew && m_loadedClosed && !m_loadedCloseDate.isEmpty())
            closeDate = m_loadedCloseDate;
        else
            closeDate = dbu::todayIso();
    }

    QVariant deadline;
    if (m_deadlineCheck->isChecked())
        deadline = m_deadlineEdit->date().toString(Qt::ISODate);

    const QVariant equipmentId = m_equipmentCombo->currentData();
    const QVariant responsibleId = m_responsibleCombo->currentData();

    // Тип заявки (§17.2, cmbTip): свободный ввод - новое значение
    // автодобавляется в dictionaries(dict_type=tip).
    const QString tipValue = m_tipCombo->currentText().trimmed();
    if (!tipValue.isEmpty())
        ensureTipInDictionary(tipValue);

    // Объект заявки (§17.1): для заявки на технику - выбранное оборудование
    // (PREF=C); для заявки по объекту (G/O/K/OT) equipment_id хранит id
    // локации (как Id_Comp+sPREF в legacy). Если техника недоступна в
    // списке - сохраняем исходную ссылку, чтобы правка не теряла объект.
    QVariant objectId = equipmentId;
    if (objectId.toString().isEmpty()) {
        if (isPlacePrefix(m_prefix) && !m_placeId.isEmpty())
            objectId = QVariant(m_placeId);
        else if (!m_loadedEquipmentId.isEmpty())
            objectId = QVariant(m_loadedEquipmentId);
    }
    const bool placeLevel = isPlacePrefix(m_prefix)
                            && !m_placeId.isEmpty();

    if (m_isNew) {
        m_repairId = dbu::uuid();
        // Узловой уровень заявки (§17.1): явно заданный setPrefix(C/
        // G/O/K/OT), иначе по наличию оборудования - C
        // (заявка с карточки/узла техники, как sPREF в legacy).
        const QString prefix = !m_prefix.isEmpty()
            ? m_prefix
            : (objectId.toString().isEmpty()
                   ? QString() : QStringLiteral("C"));
        const QVariantList bindings = {
            m_repairId,
            objectId,
            m_numberEdit->text().trimmed(),
            m_requestDateEdit->date().toString(Qt::ISODate),
            description,
            m_levelCombo->currentText().trimmed(),
            m_criticalCombo->currentText().trimmed(),
            m_masterCombo->currentText().trimmed(),
            status,
            responsibleId,
            m_sourceEdit->text().trimmed(),
            m_phoneEdit->text().trimmed(),
            deadline,
            m_costSpin->value(),
            m_answerEdit->toPlainText(),
            m_notesEdit->toPlainText(),
            closed ? 1 : 0,
            closeDate,
            prefix.isEmpty() ? QVariant() : QVariant(prefix),
            // Место заявки: для объекта - имя и путь локации (legacy
            // Comp_Name / Mesto_Compa); для техники - пусто.
            placeLevel ? QVariant(m_placeName) : QVariant(),
            placeLevel ? QVariant(m_placeText) : QVariant(),
            tipValue.isEmpty() ? QVariant() : QVariant(tipValue),
            now,
            now
        };
        const bool ok = dbu::execute(QStringLiteral(
            "INSERT INTO repairs (id, equipment_id, number, request_date, description, "
            "level, crit_rem, master, status, responsible_id, source, phone, deadline, "
            "cost, answer, notes, is_closed, close_date, prefix, comp_name, place_text, "
            "tip, created_at, updated_at) "
            "VALUES (?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?)"), bindings);
        if (!ok) {
            dbu::showError(this, QStringLiteral("Не удалось добавить заявку."));
            return;
        }
        DatabaseManager::instance().logAction(
            QStringLiteral("create"), QStringLiteral("repair"), m_repairId,
            QStringLiteral("Создана заявка №%1").arg(m_numberEdit->text().trimmed()));
    } else {
        const QVariantList bindings = {
            objectId,
            m_numberEdit->text().trimmed(),
            m_requestDateEdit->date().toString(Qt::ISODate),
            description,
            m_levelCombo->currentText().trimmed(),
            m_criticalCombo->currentText().trimmed(),
            m_masterCombo->currentText().trimmed(),
            status,
            responsibleId,
            m_sourceEdit->text().trimmed(),
            m_phoneEdit->text().trimmed(),
            deadline,
            m_costSpin->value(),
            m_answerEdit->toPlainText(),
            m_notesEdit->toPlainText(),
            closed ? 1 : 0,
            closeDate,
            m_prefix.isEmpty() ? QVariant() : QVariant(m_prefix),
            placeLevel ? QVariant(m_placeName) : QVariant(),
            placeLevel ? QVariant(m_placeText) : QVariant(),
            now,
            m_repairId
        };
        const bool ok = dbu::execute(QStringLiteral(
            "UPDATE repairs SET equipment_id = ?, number = ?, request_date = ?, "
            "description = ?, level = ?, crit_rem = ?, master = ?, status = ?, "
            "responsible_id = ?, source = ?, phone = ?, deadline = ?, cost = ?, "
            "answer = ?, notes = ?, is_closed = ?, close_date = ?, prefix = ?, "
            "comp_name = ?, place_text = ?, "
            "updated_at = ? WHERE id = ?"), bindings);
        if (!ok) {
            dbu::showError(this, QStringLiteral("Не удалось сохранить заявку."));
            return;
        }
        DatabaseManager::instance().logAction(
            QStringLiteral("update"), QStringLiteral("repair"), m_repairId,
            QStringLiteral("Изменена заявка №%1").arg(m_numberEdit->text().trimmed()));
    }

    accept();
}

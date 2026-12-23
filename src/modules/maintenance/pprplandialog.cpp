#include "pprplandialog.h"

#include "database/db_utils.h"
#include "database/databasemanager.h"

#include <QDateEdit>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QMessageBox>
#include <QPushButton>
#include <QVBoxLayout>

AddPPRDialog::AddPPRDialog(const QString &equipmentId, const QString &tipTo,
                           QWidget *parent)
    : QDialog(parent)
    , m_equipmentId(equipmentId)
{
    setWindowTitle(QStringLiteral("ТО (ППР): строка плана"));
    setModal(true);

    m_tipCombo = new QComboBox(this);
    // Легаси frmPPR: TIP_TO = TO1..TO6 (латиница, как в TBL_PPR).
    // Этап 21 п.8: добавлен TO7 (внеплановое), расшифровка периодичности
    // в подписи; в БД пишется латинский код (данные itemData).
    const struct { const char *code; const QString label; } kTips[] = {
        { "TO1", QStringLiteral("TO1 - ежедневное") },
        { "TO2", QStringLiteral("TO2 - еженедельное") },
        { "TO3", QStringLiteral("TO3 - ежемесячное") },
        { "TO4", QStringLiteral("TO4 - ежеквартальное") },
        { "TO5", QStringLiteral("TO5 - раз в полгода") },
        { "TO6", QStringLiteral("TO6 - раз в год") },
        { "TO7", QStringLiteral("TO7 - внеплановое") },
    };
    for (const auto &t : kTips) {
        m_tipCombo->addItem(t.label, QString::fromLatin1(t.code));
    }
    // Предвыбор: код допускается латиницей (TO1) или кириллицей (ТО1).
    QString tipWant = tipTo.trimmed();
    tipWant.replace(QStringLiteral("ТО"), QLatin1String("TO")); // кириллица -> латиница
    const int tipIndex = m_tipCombo->findData(tipWant);
    if (tipIndex >= 0)
        m_tipCombo->setCurrentIndex(tipIndex);

    // Этап 21 п.8: дата ТО выбирается в календаре (QCalendarWidget);
    // квартал и год вычисляются из даты при сохранении.
    m_dateEdit = new QDateEdit(QDate::currentDate(), this);
    m_dateEdit->setCalendarPopup(true);
    m_dateEdit->setDisplayFormat(QStringLiteral("dd.MM.yyyy"));
    m_dateEdit->setToolTip(QStringLiteral(
        "Выберите дату планового ТО в календаре: квартал и год "
        "подставятся автоматически"));

    auto *form = new QFormLayout;
    form->addRow(QStringLiteral("Тип ТО:"), m_tipCombo);
    form->addRow(QStringLiteral("Дата ТО:"), m_dateEdit);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok
                                         | QDialogButtonBox::Cancel, this);
    buttons->button(QDialogButtonBox::Ok)->setText(QStringLiteral("ОК"));
    buttons->button(QDialogButtonBox::Cancel)->setText(QStringLiteral("Отмена"));
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

    auto *layout = new QVBoxLayout(this);
    layout->addLayout(form);
    layout->addWidget(buttons);
}

QString AddPPRDialog::kvartalForDate(const QDate &date)
{
    if (!date.isValid())
        return QStringLiteral("I");
    const int month = date.month();
    return month <= 3  ? QStringLiteral("I")
         : month <= 6  ? QStringLiteral("II")
         : month <= 9  ? QStringLiteral("III")
                       : QStringLiteral("IV");
}

bool AddPPRDialog::planExists(const QString &tipTo, const QString &year,
                              const QString &kvartal) const
{
    return dbu::scalar(QStringLiteral(
        "SELECT COUNT(*) FROM maintenance_plan "
        "WHERE equipment_id = ? AND tip_to = ? AND year = ? AND kvartal = ?"),
        { m_equipmentId, tipTo.trimmed(), year.trimmed(), kvartal.trimmed() })
        .toInt() > 0;
}

bool AddPPRDialog::insertPlan()
{
    m_lastError.clear();
    // Этап 21 п.8: kvartal/year - из календарной даты ТО; сама дата -
    // в notes (легаси-структура maintenance_plan сохранена).
    const QDate date = m_dateEdit->date();
    const QString tipCode = m_tipCombo->currentData().toString();
    const QString kvartal = kvartalForDate(date);
    const QString year = QString::number(date.year());
    const QString notes = QStringLiteral("Дата ТО: %1")
                              .arg(date.toString(QStringLiteral("dd.MM.yyyy")));

    const QString id = dbu::uuid();
    if (!dbu::execute(QStringLiteral(
            "INSERT INTO maintenance_plan (id, equipment_id, tip_to, "
            "kvartal, year, notes, plan_date) VALUES (?,?,?,?,?,?,?)"),
            { id, m_equipmentId, tipCode, kvartal, year, notes,
              date.toString(Qt::ISODate) })) {
        m_lastError = QStringLiteral("Не удалось добавить строку плана ППР.");
        return false;
    }
    DatabaseManager::instance().logAction(QStringLiteral("maintenance_plan_add"),
        QStringLiteral("equipment"), m_equipmentId,
        QStringLiteral("План ППР: %1, дата %2 (квартал %3, %4 год)")
            .arg(tipCode, notes, kvartal, year));
    return true;
}

void AddPPRDialog::accept()
{
    const QString tip = m_tipCombo->currentData().toString();
    const QDate date = m_dateEdit->date();
    const QString year = QString::number(date.year());
    const QString kvart = kvartalForDate(date);

    // Дубли-проверка frmPPR: такое ТО уже запланировано - диалог открыт.
    if (planExists(tip, year, kvart)) {
        notifyDuplicate();
        return;
    }
    if (!insertPlan()) {
        QMessageBox::critical(this, QStringLiteral("Ошибка"), m_lastError);
        return;
    }
    QDialog::accept();
}

void AddPPRDialog::notifyDuplicate()
{
    QMessageBox::information(this, QStringLiteral("План ППР"),
        QStringLiteral("ТО для данного оборудования уже запланировано "
                       "на выбранный год - смените год, квартал или тип ТО."));
}

#ifndef PPRPLANDIALOG_H
#define PPRPLANDIALOG_H

// Этап 14А: добавление строки плана ППР из контекстного меню карточки.
// Паритет: frmComputers (контекстное меню ТО1..ТО6) -> frmPPR.vb
// (выбор cmbKvartal + год, дубли-проверка TBL_PPR, INSERT).
//
// Этап 21 п.8: типы ТО TO1..TO7 (TO7 - внеплановое) с расшифровкой
// периодичности; дата ТО выбирается в календаре (QCalendarWidget),
// квартал и год вычисляются из даты автоматически (легаси-поля
// kvartal/year сохраняются для паритетных видов).
//
// Дубли-проверка (spec оригинала): SELECT count(*) FROM maintenance_plan
// WHERE equipment_id=? AND year=? AND tip_to=? AND kvartal=? -> если >0,
// ТО для данного оборудования уже запланировано на выбранный год…,
// диалог не закрывается; иначе INSERT + запись в журнал.

#include <QDate>
#include <QDialog>
#include <QString>

class QComboBox;
class QDateEdit;

class AddPPRDialog : public QDialog
{
    Q_OBJECT

public:
    /**
     * @param equipmentId карточка техники (не пустая)
     * @param tipTo       предвыбранный тип ТО (TO1…TO6, латиница/кириллица),
     *                    пусто - TO1
     * @param parent      родительское окно
     */
    explicit AddPPRDialog(const QString &equipmentId,
                          const QString &tipTo = QString(),
                          QWidget *parent = nullptr);

    /** Запланировано ли уже такое ТО (equipment_id + tip_to + год + квартал). */
    bool planExists(const QString &tipTo, const QString &year,
                    const QString &kvartal) const;

    /** INSERT строки плана + logAction; false при ошибке БД (m_lastError). */
    bool insertPlan();

    QString lastError() const { return m_lastError; }

    /** ОК: дубли-проверка -> информ/INSERT; дубликат диалог не закрывает. */
    void accept() override;

protected:
    /** Сообщение о дубликате (перегрузка в тестах; QMessageBox::information). */
    virtual void notifyDuplicate();

private:
    /** Квартал римскими цифрами (легаси-формат kvartal) по дате ТО. */
    static QString kvartalForDate(const QDate &date);

    QString m_equipmentId;
    QString m_lastError;
    QComboBox *m_tipCombo    = nullptr; // Тип ТО (TO1..TO7 + расшифровка)
    QDateEdit *m_dateEdit    = nullptr; // Дата ТО (календарь, этап 21 п.8)
};

#endif // PPRPLANDIALOG_H

#ifndef PRINTERSUPPLIESSTORE_H
#define PRINTERSUPPLIESSTORE_H

// Сохранение/чтение телеметрии расходников. Все функции работают с
// текущим соединением DatabaseManager и вызываются только из GUI-потока.

#include "printersnmp.h"

#include <QString>
#include <QVector>

struct PrinterSupplyState {
    QString lastPoll;
    QString lastSuccess;
    QString lastError;
};

class PrinterSuppliesStore
{
public:
    static QVector<PrinterSupply> load(const QString &equipmentId,
                                       PrinterSupplyState *state = nullptr);

    /** Успешный опрос: заменяет набор расходников и обновляет отметки.
     *  Ошибка БД не должна скрывать уже полученные данные - возвращает false. */
    static bool saveSuccess(const QString &equipmentId,
                            const PrinterPollResult &result,
                            QString *error = nullptr);

    /** Неудачный опрос: сохраняет текст ошибки, но НЕ удаляет последние
     *  известные значения расходников. */
    static bool saveError(const QString &equipmentId, const QString &errorText,
                          QString *error = nullptr);
};

#endif // PRINTERSUPPLIESSTORE_H

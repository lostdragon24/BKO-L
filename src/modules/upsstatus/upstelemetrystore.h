#ifndef UPSTELEMETRYSTORE_H
#define UPSTELEMETRYSTORE_H

// Сохранение/чтение телеметрии ИБП (UPS MIB). Все функции работают с
// текущим соединением DatabaseManager и вызываются только из GUI-потока.
// Телеметрия отдельная от картриджей и складского учёта.

#include "upssnmp.h"

#include <QString>

struct UpsTelemetryState {
    QString lastPoll;
    QString lastSuccess;
    QString lastError;
};

class UpsTelemetryStore
{
public:
    /** Последние известные показания. ok=true, если строка в ups_status
     *  существует; ошибки SNMP при этом лежат в state.lastError. */
    static UpsSnapshot load(const QString &equipmentId,
                            UpsTelemetryState *state = nullptr);

    /** Успешный опрос: заменяет показания и обновляет отметки в equipment. */
    static bool saveSuccess(const QString &equipmentId,
                            const UpsSnapshot &snapshot,
                            QString *error = nullptr);

    /** Неудачный опрос: сохраняет текст ошибки, но НЕ удаляет последние
     *  известные показания ИБП. */
    static bool saveError(const QString &equipmentId, const QString &errorText,
                          QString *error = nullptr);
};

#endif // UPSTELEMETRYSTORE_H

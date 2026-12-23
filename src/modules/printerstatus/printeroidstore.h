#ifndef PRINTEROIDSTORE_H
#define PRINTEROIDSTORE_H

// Пользовательские OID-правила устройства. Хранятся отдельно от
// телеметрии printer_supplies и складского учёта картриджей; читаются
// в GUI-потоке и передаются в PrinterSnmp::poll как значение.

#include "printersnmp.h"

#include <QString>
#include <QVector>

class PrinterOidStore
{
public:
    /** Все правила устройства в порядке отображения (включая выключенные). */
    static QVector<PrinterOidRule> load(const QString &equipmentId);

    /** Полностью заменить набор правил устройства. Пустой список означает
     *  возврат к стандартному Printer MIB. Проверяет формат OID и
     *  дубликаты; при ошибке БД/проверки возвращает false. */
    static bool save(const QString &equipmentId,
                     const QVector<PrinterOidRule> &rules,
                     QString *error = nullptr);
};

#endif // PRINTEROIDSTORE_H

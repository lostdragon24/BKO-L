#ifndef REPORT_FORMAT_H
#define REPORT_FORMAT_H

// Единое форматирование чисел в отчётах и CSV-выгрузках.
//
// Qt по умолчанию показывает double через QLocale::toString() с форматом
// 'g' и 6 значащими цифрами: 7 458 199 превращается в 7,4582e+06,
// а 1065457 - в 1,06546e+06. Для денежных сумм это недопустимо.
// Здесь числа всегда выводятся в обычной записи с двумя знаками после
// запятой, без группировки разрядов и без экспоненты.
//
// Функции header-only: модуль reports подключают и отдельные смоуки,
// которые перечисляют исходники вручную, без reports.pri.

#include <QLocale>
#include <QMetaType>
#include <QString>
#include <QVariant>

/** Число для отчёта: фиксированные 2 знака, без пробелов-разделителей
 *  и без экспоненциальной записи. Десятичный разделитель берётся из
 *  locale (по умолчанию - системный, в ru_RU это запятая). */
inline QString formatReportNumber(double value, const QLocale& locale = QLocale())
{
    QLocale fixed(locale);
    fixed.setNumberOptions(fixed.numberOptions() | QLocale::OmitGroupSeparator);
    return fixed.toString(value, 'f', 2);
}

/** Текст ячейки отчёта: double/float форматируются через
 *  formatReportNumber(), остальные значения - обычный toString(). */
inline QString reportCellText(const QVariant& value)
{
    const int type = value.userType();
    if (type == QMetaType::Double || type == QMetaType::Float)
        return formatReportNumber(value.toDouble());
    return value.toString();
}

#endif // REPORT_FORMAT_H

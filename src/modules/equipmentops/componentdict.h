#ifndef COMPONENTDICT_H
#define COMPONENTDICT_H

#include <QString>

/** Автопополнение справочников комплектующих (как в БКО для Windows):
 *  при добавлении комплектующего проверяется наличие его модели в
 *  справочнике component_models; если модели нет - она добавляется
 *  вместе с производителем и всеми указанными характеристиками.
 *  Используется из редактора карточки, выдачи со склада ЗИП и
 *  импорта BKO. */
namespace componentdict {

/** Производитель по имени: возвращает id; если справочника нет -
 *  добавляет. Пустое имя/Не указан -> пустая строка (без автора). */
QString ensureManufacturer(const QString &name);

/** Модель комплектующего в справочнике component_models: возвращает id
 *  существующей (component_type + name, без учёта регистра) или
 *  добавляет новую - с производителем (id, а при пустом id -
 *  автодобавление по manufacturerName) и характеристиками
 *  spec1..spec4/num1. */
QString ensureModel(const QString &componentType, const QString &modelName,
                    const QString &manufacturerId,
                    const QString &manufacturerName,
                    const QString &spec1 = QString(),
                    const QString &spec2 = QString(),
                    const QString &spec3 = QString(),
                    const QString &spec4 = QString(),
                    double num1 = 0.0,
                    const QString &notes = QString());

} // namespace componentdict

#endif // COMPONENTDICT_H

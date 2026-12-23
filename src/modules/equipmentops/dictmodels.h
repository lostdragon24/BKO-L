#ifndef DICTMODELS_H
#define DICTMODELS_H

#include <QString>
#include <QStringList>

/** ---------------------------------------------------------------------
 *  Модели техники по классам - источник: справочник dictionaries
 *  (легаси BKO-таблицы SPR_PRINTER / SPR_MFU / SPR_KOpir / SPR_SCANER /
 *  SPR_MONITOR / SPR_IBP / SPR_MOUSE / ... импортированы как
 *  dict_type=printer / mfu / ...).
 *
 *  Поведение addEXISTTEH_ (эталонная функция БКО): при сохранении
 *  карточки введённая модель отсутствует в справочнике - добавляется
 *  туда автоматически (ensureEntry).
 *  ------------------------------------------------------------------ */
namespace dictmodels {

/** Список моделей по одному или нескольким кодам справочника
 *  (dedup, без архивных, порядок по имени без учёта регистра). */
QStringList listModels(const QStringList &dictTypes);

/** Есть ли такое имя (без учёта регистра, архивное тоже считается
 *  известным). */
bool contains(const QString &dictType, const QString &name);

/** addEXISTTEH_: добавить в справочник, если нет (INSERT OR IGNORE),
 *  не пусто; архивная строка сбрасывает архив, чтобы модель снова
 *  показывалась в списках. */
bool ensureEntry(const QString &dictType, const QString &name);

/** Код справочника моделей по названию типа техники / категории
 *  (монитор -> monitor; ИБП -> ibp; МФУ -> mfu; сканер -> scaner …;
 *  сетевые классы - объединение net + net_dev + dev_net). */
QString codeForTypeName(const QString &typeName,
                        const QString &category = QString());

} // namespace dictmodels

#endif // DICTMODELS_H

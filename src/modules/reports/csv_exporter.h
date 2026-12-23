#ifndef CSV_EXPORTER_H
#define CSV_EXPORTER_H

// Утилиты экспорта табличных данных в CSV.
// Формат: разделитель ;, кодировка UTF-8 с BOM, поля с ;, кавычками
// и переводами строк экранируются двойными кавычками.

#include <QString>

class QAbstractItemModel;
class QTableWidget;
class QWidget;

/** Экранировать одно значение для записи в CSV. */
QString csvEscapeField(const QString& value);

/**
 * Экспортировать произвольную модель (QSqlQueryModel, QStandardItemModel и т.п.)
 * вместе с горизонтальными заголовками.
 */
bool exportModelToCsv(QAbstractItemModel* model, const QString& filePath);

/** Экспортировать содержимое QTableWidget вместе с заголовками столбцов. */
bool exportTableWidgetToCsv(QTableWidget* table, const QString& filePath);

/**
 * Запросить у пользователя путь для сохранения CSV.
 * @param parent      родительское окно
 * @param defaultName имя файла по умолчанию (расширение .csv добавится автоматически)
 * @return выбранный путь или пустая строка при отмене
 */
QString askCsvPath(QWidget* parent, const QString& defaultName);

#endif // CSV_EXPORTER_H

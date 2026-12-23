#include "csv_exporter.h"
#include "report_format.h"

#include <QAbstractItemModel>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QFile>
#include <QFileInfo>
#include <QFileDialog>
#include <QStringList>
#include <QVector>

namespace {

// Собрать и записать CSV-файл: UTF-8 с BOM, разделитель ;.
bool writeCsvFile(const QString& filePath,
                  const QStringList& headers,
                  const QVector<QStringList>& rows)
{
    QString csv;
    csv.reserve((rows.size() + 1) * (headers.size() + 1) * 16);

    auto appendLine = [&csv](const QStringList& values) {
        QStringList escaped;
        escaped.reserve(values.size());
        for (const QString& v : values)
            escaped << csvEscapeField(v);
        csv += escaped.join(QLatin1Char(';'));
        csv += QLatin1String("\r\n");
    };

    if (!headers.isEmpty())
        appendLine(headers);

    for (const QStringList& row : rows)
        appendLine(row);

    QFile file(filePath);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return false;

    // BOM нужен, чтобы Excel корректно распознавал UTF-8.
    const char bom[] = "\xEF\xBB\xBF";
    if (file.write(bom, 3) != 3) {
        file.close();
        return false;
    }

    const QByteArray data = csv.toUtf8();
    const bool ok = (file.write(data) == data.size());
    file.close();
    return ok;
}

} // namespace

QString csvEscapeField(const QString& value)
{
    // Кавычки, разделитель и переводы строк требуют обрамления.
    const bool needQuotes = value.contains(QLatin1Char(';'))
                         || value.contains(QLatin1Char('"'))
                         || value.contains(QLatin1Char('\n'))
                         || value.contains(QLatin1Char('\r'));

    if (!needQuotes)
        return value;

    QString escaped = value;
    escaped.replace(QLatin1Char('"'), QLatin1String("\"\""));
    return QLatin1Char('"') + escaped + QLatin1Char('"');
}

bool exportModelToCsv(QAbstractItemModel* model, const QString& filePath)
{
    if (!model || filePath.isEmpty())
        return false;

    const int columns = model->columnCount();

    QStringList headers;
    headers.reserve(columns);
    for (int c = 0; c < columns; ++c)
        headers << model->headerData(c, Qt::Horizontal, Qt::DisplayRole).toString();

    QVector<QStringList> rows;
    rows.reserve(model->rowCount());
    for (int r = 0; r < model->rowCount(); ++r) {
        QStringList row;
        row.reserve(columns);
        for (int c = 0; c < columns; ++c)
            row << reportCellText(model->index(r, c).data(Qt::DisplayRole));
        rows.append(row);
    }

    return writeCsvFile(filePath, headers, rows);
}

bool exportTableWidgetToCsv(QTableWidget* table, const QString& filePath)
{
    if (!table || filePath.isEmpty())
        return false;

    const int columns = table->columnCount();

    QStringList headers;
    headers.reserve(columns);
    for (int c = 0; c < columns; ++c) {
        QTableWidgetItem* item = table->horizontalHeaderItem(c);
        headers << (item ? item->text() : QString());
    }

    QVector<QStringList> rows;
    rows.reserve(table->rowCount());
    for (int r = 0; r < table->rowCount(); ++r) {
        QStringList row;
        row.reserve(columns);
        for (int c = 0; c < columns; ++c) {
            QTableWidgetItem* item = table->item(r, c);
            row << (item ? item->text() : QString());
        }
        rows.append(row);
    }

    return writeCsvFile(filePath, headers, rows);
}

QString askCsvPath(QWidget* parent, const QString& defaultName)
{
    QString suggested = defaultName.trimmed();
    if (suggested.isEmpty())
        suggested = QStringLiteral("report");
    if (!suggested.endsWith(QLatin1String(".csv"), Qt::CaseInsensitive))
        suggested += QLatin1String(".csv");

    QString path = QFileDialog::getSaveFileName(
        parent,
        QStringLiteral("Экспорт в CSV"),
        suggested,
        QStringLiteral("CSV файлы (*.csv);;Все файлы (*)"));

    if (path.isEmpty())
        return QString();

    if (!path.endsWith(QLatin1String(".csv"), Qt::CaseInsensitive))
        path += QLatin1String(".csv");

    return path;
}

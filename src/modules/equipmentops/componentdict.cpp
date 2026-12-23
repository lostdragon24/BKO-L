#include "componentdict.h"

#include "database/db_utils.h"
#include "database/databasemanager.h"

namespace componentdict {

QString ensureManufacturer(const QString &name)
{
    const QString n = name.trimmed();
    if (n.isEmpty() || n == QStringLiteral("Не указан"))
        return QString();

    const QVariant existing = dbu::scalar(
        QStringLiteral("SELECT id FROM manufacturers WHERE name = ? "
                       "COLLATE NOCASE"), { n });
    if (existing.isValid())
        return existing.toString();

    const QString id = DatabaseManager::generateUuid();
    if (!dbu::execute(QStringLiteral(
            "INSERT INTO manufacturers (id, name) VALUES (?, ?)"), { id, n }))
        return QString();
    DatabaseManager::instance().logAction(
        QStringLiteral("create"), QStringLiteral("manufacturer"), id,
        QStringLiteral("Автопополнение справочника: производитель %1").arg(n));
    return id;
}

QString ensureModel(const QString &componentType, const QString &modelName,
                    const QString &manufacturerId,
                    const QString &manufacturerName,
                    const QString &spec1, const QString &spec2,
                    const QString &spec3, const QString &spec4,
                    double num1, const QString &notes)
{
    const QString model = modelName.trimmed();
    if (componentType.trimmed().isEmpty() || model.isEmpty())
        return QString();

    // Есть ли такая модель уже (тип + имя, регистр не важен)?
    const QVariant existing = dbu::scalar(
        QStringLiteral("SELECT id FROM component_models "
                       "WHERE component_type = ? AND name = ? COLLATE NOCASE"),
        { componentType.trimmed(), model });
    if (existing.isValid())
        return existing.toString();

    // Производитель: из переданного id, иначе автодобавление по имени.
    QString mfrId = manufacturerId.trimmed();
    if (mfrId.isEmpty())
        mfrId = ensureManufacturer(manufacturerName);

    const QString id = DatabaseManager::generateUuid();
    const QVariant mfrVar = mfrId.isEmpty() ? QVariant()
                                            : QVariant(mfrId);
    if (!dbu::execute(QStringLiteral(
            "INSERT INTO component_models "
            "(id, component_type, name, manufacturer_id, spec1, spec2, "
            " spec3, spec4, num1, notes) "
            "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?)"),
            { id, componentType.trimmed(), model, mfrVar,
              spec1.trimmed().isEmpty() ? QVariant() : QVariant(spec1.trimmed()),
              spec2.trimmed().isEmpty() ? QVariant() : QVariant(spec2.trimmed()),
              spec3.trimmed().isEmpty() ? QVariant() : QVariant(spec3.trimmed()),
              spec4.trimmed().isEmpty() ? QVariant() : QVariant(spec4.trimmed()),
              num1,
              notes.trimmed().isEmpty() ? QVariant() : QVariant(notes.trimmed()) }))
        return QString();
    DatabaseManager::instance().logAction(
        QStringLiteral("create"), QStringLiteral("component_model"), id,
        QStringLiteral("Автопополнение справочника: модель %1 (%2)")
            .arg(model, componentType));
    return id;
}

} // namespace componentdict

#include "equipmentfilterproxymodel.h"
#include "equipmenttreemodel.h"

#include <QModelIndex>

EquipmentFilterProxyModel::EquipmentFilterProxyModel(QObject *parent)
    : QSortFilterProxyModel(parent)
{
    setDynamicSortFilter(true);
}

void EquipmentFilterProxyModel::setFilterText(const QString &text)
{
    const QString trimmed = text.trimmed();
    if (m_filterText == trimmed)
        return;
    applyFilterChange([this, trimmed]() { m_filterText = trimmed; });
}

void EquipmentFilterProxyModel::setNodeTypes(const QStringList &types)
{
    if (m_nodeTypes == types)
        return;
    applyFilterChange([this, types]() { m_nodeTypes = types; });
}

void EquipmentFilterProxyModel::setCategoryFilter(const QString &category)
{
    if (m_category == category)
        return;
    applyFilterChange([this, category]() { m_category = category; });
}

void EquipmentFilterProxyModel::setStatusFilter(const QString &status)
{
    if (m_status == status)
        return;
    applyFilterChange([this, status]() { m_status = status; });
}

void EquipmentFilterProxyModel::setWrittenOffFilter(int state)
{
    if (m_writtenOff == state)
        return;
    applyFilterChange([this, state]() { m_writtenOff = state; });
}

bool EquipmentFilterProxyModel::hasActiveFilter() const
{
    return !m_filterText.isEmpty() || !m_nodeTypes.isEmpty() ||
           !m_category.isEmpty() || !m_status.isEmpty() || m_writtenOff >= 0;
}

bool EquipmentFilterProxyModel::nodePassesOwnFilters(const QModelIndex &index) const
{
    if (!index.isValid())
        return false;

    const QString nodeType = index.data(EquipmentTreeModel::NodeTypeRole).toString();

    if (nodeType == QLatin1String("equipment")) {
        if (m_writtenOff >= 0) {
            const bool writtenOff =
                index.data(EquipmentTreeModel::WrittenOffRole).toBool();
            if ((m_writtenOff == 1) != writtenOff)
                return false;
        }
        if (!m_category.isEmpty() &&
            index.data(EquipmentTreeModel::CategoryRole).toString()
                    .compare(m_category, Qt::CaseInsensitive) != 0) {
            return false;
        }
        if (!m_status.isEmpty() &&
            index.data(EquipmentTreeModel::StatusRole).toString()
                    .compare(m_status, Qt::CaseInsensitive) != 0) {
            return false;
        }
        if (!m_nodeTypes.isEmpty() && !m_nodeTypes.contains(QLatin1String("equipment")))
            return false;
        if (!m_filterText.isEmpty()) {
            const QString text = index.data(EquipmentTreeModel::SearchTextRole).toString();
            if (!text.contains(m_filterText, Qt::CaseInsensitive))
                return false;
        }
        return true;
    }

    // Структурные узлы (здания/этажи/кабинеты/контейнеры/группы).
    if (!m_nodeTypes.isEmpty() && !m_nodeTypes.contains(nodeType))
        return false;
    if (!m_filterText.isEmpty()) {
        const QString display = index.data(Qt::DisplayRole).toString();
        if (display.contains(m_filterText, Qt::CaseInsensitive))
            return true;
        // иначе узел может остаться видимым из-за потомков (см. filterAcceptsRow).
    }
    // Если фильтры не заданы - показываем все структурные узлы.
    return !hasActiveFilter();
}

bool EquipmentFilterProxyModel::filterAcceptsRow(int sourceRow,
                                                 const QModelIndex &sourceParent) const
{
    QAbstractItemModel *src = sourceModel();
    if (!src)
        return false;

    const QModelIndex index = src->index(sourceRow, 0, sourceParent);
    if (!index.isValid())
        return false;

    if (nodePassesOwnFilters(index))
        return true;

    // Рекурсия: узел виден, если виден любой его потомок.
    const int children = src->rowCount(index);
    for (int row = 0; row < children; ++row) {
        if (filterAcceptsRow(row, index))
            return true;
    }
    return false;
}

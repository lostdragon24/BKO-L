#include "equipmentitem.h"

EquipmentItem::EquipmentItem(const QList<QVariant> &data, EquipmentItem *parentItem)
    : m_itemData(data)
    , m_parentItem(parentItem)
    , m_isWrittenOff(false)
    , m_isNotWorking(false)
    , m_isContainer(false)
    , m_childrenLoaded(true)
{
    if (parentItem) {
        parentItem->appendChild(this);
    }
}

EquipmentItem::~EquipmentItem()
{
    qDeleteAll(m_childItems);
}

void EquipmentItem::appendChild(EquipmentItem *child)
{
    m_childItems.append(child);
}

void EquipmentItem::removeChild(int row)
{
    if (row >= 0 && row < m_childItems.size()) {
        delete m_childItems.takeAt(row);
    }
}

EquipmentItem *EquipmentItem::child(int row)
{
    return m_childItems.value(row);
}

int EquipmentItem::childCount() const
{
    return m_childItems.count();
}

int EquipmentItem::columnCount() const
{
    return m_itemData.count();
}

QVariant EquipmentItem::data(int column) const
{
    return m_itemData.value(column);
}

void EquipmentItem::setData(int column, const QVariant &value)
{
    while (m_itemData.size() <= column)
        m_itemData.append(QVariant());
    m_itemData[column] = value;
}

int EquipmentItem::row() const
{
    if (m_parentItem)
        return m_parentItem->m_childItems.indexOf(const_cast<EquipmentItem*>(this));

    return 0;
}

EquipmentItem *EquipmentItem::parentItem()
{
    return m_parentItem;
}

void EquipmentItem::setParent(EquipmentItem *parent)
{
    m_parentItem = parent;
}

void EquipmentItem::appendChildCount(int count)
{
    if (count <= 0 || m_itemData.isEmpty())
        return;
    // Спецификация §24.3 (MSG13): результат счётчика - <N> шт..
    m_itemData[0] = QString("%1 (%2 шт.)")
                        .arg(m_itemData.value(0).toString())
                        .arg(count);
}

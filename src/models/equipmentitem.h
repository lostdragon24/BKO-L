#ifndef EQUIPMENTITEM_H
#define EQUIPMENTITEM_H

#include <QList>
#include <QVariant>
#include <QVector>
#include <QString>
#include <algorithm>

/**
 * Узел дерева техники.
 *
 * Помимо отображаемого текста хранит сырые атрибуты, которые модель
 * отдаёт через роли (IdRole, NodeTypeRole, StatusRole и т.д.).
 */
class EquipmentItem
{
public:
    explicit EquipmentItem(const QList<QVariant> &data, EquipmentItem *parentItem = nullptr);
    ~EquipmentItem();

    void appendChild(EquipmentItem *child);
    void removeChild(int row);
    EquipmentItem *child(int row);
    int childCount() const;
    int columnCount() const;
    QVariant data(int column) const;
    void setData(int column, const QVariant &value);
    int row() const;
    EquipmentItem *parentItem();
    void setParent(EquipmentItem *parent);

    // --- Идентификация и тип узла -------------------------------------
    QString id() const { return m_id; }
    void setId(const QString &id) { m_id = id; }

    /** Тип узла: building, floor, room, container, equipment,
     *  ungrouped, group. */
    QString type() const { return m_nodeType; }
    void setType(const QString &type) { m_nodeType = type; }

    /** Человекочитаемый тип техники (equipment_types.name) либо тип контейнера. */
    QString equipmentType() const { return m_equipmentType; }
    void setEquipmentType(const QString &type) { m_equipmentType = type; }

    /** Псевдоним (equipment.alias - PSEVDONIM), ключ сортировки детей ПК. */
    QString alias() const { return m_alias; }
    void setAlias(const QString &alias) { m_alias = alias; }

    /** legacy_type_tag (TipTehn) с откатом на категорию. */
    QString legacyTypeTag() const { return m_legacyTypeTag; }
    void setLegacyTypeTag(const QString &tag) { m_legacyTypeTag = tag; }

    QString category() const { return m_category; }
    void setCategory(const QString &category) { m_category = category; }

    QString status() const { return m_status; }
    void setStatus(const QString &status) { m_status = status; }

    bool isWrittenOff() const { return m_isWrittenOff; }
    void setWrittenOff(bool value) { m_isWrittenOff = value; }

    bool isNotWorking() const { return m_isNotWorking; }
    void setNotWorking(bool value) { m_isNotWorking = value; }

    QString searchText() const { return m_searchText; }
    void setSearchText(const QString &text) { m_searchText = text; }

    QString toolTip() const { return m_toolTip; }
    void setToolTip(const QString &text) { m_toolTip = text; }

    bool isContainer() const { return m_isContainer; }
    void setIsContainer(bool isContainer) { m_isContainer = isContainer; }

    /** Один раз дописать (N) к отображаемому тексту (кол-во техники). */
    void appendChildCount(int count);

    /** Ленивая загрузка: у узла есть ещё не созданные дети. */
    bool childrenLoaded() const { return m_childrenLoaded; }
    void setChildrenLoaded(bool loaded) { m_childrenLoaded = loaded; }

    /** Ключ, по которому модель находит отложенных детей узла
     *  (root, loc:<id>, cont:<id>, group:<key>, ungrouped,
     *  eq:<id>). Нужен только при ленивой загрузке. */
    QString loadKey() const { return m_loadKey; }
    void setLoadKey(const QString &key) { m_loadKey = key; }

    /** Стабильная сортировка детей (сортировка периферии под ПК, Tree_S). */
    template <typename Compare>
    void sortChildren(Compare compare)
    {
        std::stable_sort(m_childItems.begin(), m_childItems.end(), compare);
    }

private:
    QList<EquipmentItem*> m_childItems;
    QList<QVariant> m_itemData;
    EquipmentItem *m_parentItem;

    QString m_id;
    QString m_nodeType;
    QString m_equipmentType;
    QString m_alias;
    QString m_legacyTypeTag;
    QString m_category;
    QString m_status;
    QString m_searchText;
    QString m_toolTip;
    bool m_isWrittenOff;
    bool m_isNotWorking;
    bool m_isContainer;
    bool m_childrenLoaded;
    QString m_loadKey;
};

#endif // EQUIPMENTITEM_H

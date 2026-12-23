#ifndef EQUIPMENTFILTERPROXYMODEL_H
#define EQUIPMENTFILTERPROXYMODEL_H

#include <QSortFilterProxyModel>
#include <QString>
#include <QStringList>

/**
 * Прокси фильтрации дерева техники (EquipmentTreeModel).
 *
 * Узел виден, если он сам удовлетворяет фильтрам ИЛИ удовлетворяет им
 * любой его потомок (рекурсивная фильтрация по иерархии).
 */
class EquipmentFilterProxyModel : public QSortFilterProxyModel
{
    Q_OBJECT

public:
    explicit EquipmentFilterProxyModel(QObject *parent = nullptr);

    /** Полнотекстовый фильтр по SearchTextRole техники; для структурных
     *  узлов допускается совпадение по отображаемому имени. */
    void setFilterText(const QString &text);
    QString filterText() const { return m_filterText; }

    /** Показывать только указанные типы узлов (пустой список - все).
     *  Например, {"equipment"} для режима поиска. */
    void setNodeTypes(const QStringList &types);
    QStringList nodeTypes() const { return m_nodeTypes; }

    void setCategoryFilter(const QString &category);
    QString categoryFilter() const { return m_category; }

    void setStatusFilter(const QString &status);
    QString statusFilter() const { return m_status; }

    /** -1 - все, 0 - без списанных, 1 - только списанные. */
    void setWrittenOffFilter(int state);
    int writtenOffFilter() const { return m_writtenOff; }

protected:
    bool filterAcceptsRow(int sourceRow, const QModelIndex &sourceParent) const override;

private:
    bool hasActiveFilter() const;
    bool nodePassesOwnFilters(const QModelIndex &index) const;

    /** Применить изменение параметров фильтра с учётом версии Qt
     *  (begin/endFilterChange() появились в Qt 6.9). */
    template <typename Fn>
    void applyFilterChange(Fn &&change)
    {
        // Универсальный вариант, работающий на любых версиях Qt 6 (в
        // дистрибутиве RedOS 8 возникли трудности). invalidateFilter()
        // с Qt 6.9 помечен устаревшим - гасим предупреждение локально.
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wdeprecated-declarations"
        change();
        this->invalidateFilter();
#pragma GCC diagnostic pop
    }

    QString m_filterText;
    QStringList m_nodeTypes;
    QString m_category;
    QString m_status;
    int m_writtenOff = -1;
};

#endif // EQUIPMENTFILTERPROXYMODEL_H

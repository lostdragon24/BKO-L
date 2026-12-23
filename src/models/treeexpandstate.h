#pragma once
// ---------------------------------------------------------------
// Сохранение состояния QTreeView между
// перезагрузками модели. beginResetModel()/endResetModel() в
// EquipmentTreeModel::loadFromDatabase() сбрасывает раскрытие узлов
// и текущий выбор; на сигналах reloadStarted/reloadFinished
// MainWindow вызывает captureExpanded()/restore(), и вид дерева
// (с учётом прокси) восстанавливает раскрытые узлы (по IdRole,
// Qt::UserRole) и выбор. Используется также смок-тестом 18.
// ---------------------------------------------------------------

#include <QAbstractItemModel>
#include <QSet>
#include <QString>
#include <QTreeView>
#include <functional>

namespace TreeExpandState {

/** Собрать id раскрытых узлов (по Qt::UserRole) и id текущего узла. */
inline QSet<QString> captureExpanded(const QTreeView *tv,
                                     QString *currentIdOut = nullptr)
{
    QSet<QString> ids;
    if (currentIdOut)
        currentIdOut->clear();
    const QAbstractItemModel *m = tv ? tv->model() : nullptr;
    if (!m)
        return ids;

    const QModelIndex cur = tv->currentIndex();
    if (cur.isValid() && currentIdOut)
        *currentIdOut = cur.data(Qt::UserRole).toString();

    const QAbstractItemModel *model = m;
    std::function<void(const QModelIndex &)> walk =
        [&](const QModelIndex &parent) {
        const int rows = model->rowCount(parent);
        for (int i = 0; i < rows; ++i) {
            const QModelIndex idx = model->index(i, 0, parent);
            if (!idx.isValid())
                continue;
            if (tv->isExpanded(idx))
                ids.insert(idx.data(Qt::UserRole).toString());
            walk(idx);
        }
    };
    walk(QModelIndex());
    return ids;
}

// Раскрыть цепочку предков узла в дереве (для видимости выборв).
inline void expandAncestors(QTreeView *tv, const QModelIndex &idx)
{
    for (QModelIndex p = idx.parent(); p.isValid(); p = p.parent())
        tv->expand(p);
}

/** Восстановить раскрытие; selectId (если найдётся) становится текущим
 *  узлом (с раскрытием предков и прокруткой). */
inline void restore(QTreeView *tv, const QSet<QString> &expanded,
                    const QString &selectId = QString())
{
    const QAbstractItemModel *m = tv ? tv->model() : nullptr;
    if (!m)
        return;

    // 1. Раскрытие узлов, раскрытых до перезагрузки.
    const QAbstractItemModel *model = m;
    std::function<void(const QModelIndex &)> walk =
        [&](const QModelIndex &parent) {
        const int rows = model->rowCount(parent);
        for (int i = 0; i < rows; ++i) {
            const QModelIndex idx = model->index(i, 0, parent);
            if (!idx.isValid())
                continue;
            if (expanded.contains(idx.data(Qt::UserRole).toString()))
                tv->expand(idx);
            walk(idx);
        }
    };
    walk(QModelIndex());

    // 2. Выбор: selectId - если задан и существует.
    if (selectId.isEmpty())
        return;
    std::function<bool(const QModelIndex &)> find =
        [&](const QModelIndex &parent) -> bool {
        const int rows = model->rowCount(parent);
        for (int i = 0; i < rows; ++i) {
            const QModelIndex idx = model->index(i, 0, parent);
            if (!idx.isValid())
                continue;
            if (idx.data(Qt::UserRole).toString() == selectId) {
                expandAncestors(tv, idx);
                tv->setCurrentIndex(idx);
                tv->scrollTo(idx, QAbstractItemView::EnsureVisible);
                return true;
            }
            if (find(idx))
                return true;
        }
        return false;
    };
    find(QModelIndex());
}

} // namespace TreeExpandState

#ifndef EQUIPMENTTREEMODEL_H
#define EQUIPMENTTREEMODEL_H

#include <QAbstractItemModel>
#include <QModelIndex>
#include <QStringList>
#include <QVariant>

#include <memory>

class EquipmentItem;

/**
 * Модель дерева техники (аналог дерева frmComputers).
 *
 * Поддерживает:
 *  - иерархию размещения: здание -> этаж -> кабинет -> контейнер -> техника;
 *  - режимы группировки (по локации/типу/ответственному/статусу/категории,
 *    плоский список);
 *  - отображение списанной техники (setShowWrittenOff);
 *  - полнотекстовый поиск (search);
 *  - drag-n-drop перемещение техники между локациями/контейнерами;
 *  - DnD-подключение периферии к ПК (drop на ПК-узел -> PCL, spec §21,
 *    каскад наследования места детьми-периферией источника).
 */
class EquipmentTreeModel : public QAbstractItemModel
{
    Q_OBJECT

public:
    /** Роли данных. IdRole/NodeTypeRole сохраняют прежние значения
     *  (Qt::UserRole / Qt::UserRole+1), чтобы не ломать MainWindow. */
    enum Roles {
        IdRole = Qt::UserRole,   // id узла (техники/локации/контейнера)
        NodeTypeRole,            // building,floor,room,container,equipment,ungrouped,group
        LegacyTypeRole,          // legacy_type_tag
        CategoryRole,            // category
        StatusRole,              // status
        WrittenOffRole,          // bool is_written_off
        NotWorkRole,             // bool is_not_working
        SearchTextRole           // строка для поиска
    };

    /** Режим группировки верхнего уровня. */
    enum GroupMode {
        ByLocation,     // здание -> этаж -> кабинет -> контейнер -> техника
        ByType,         // тип техники -> техника
        ByResponsible,  // ответственный -> техника
        ByStatus,       // статус -> техника
        ByCategory,     // категория -> техника
        Flat            // плоский список техники
    };
    Q_ENUM(GroupMode)

    /** Режим имени узла техники (аналог ini-ключа sTREENAME/NETNAME).
     *  Соответствие значений app_config.tree_naming_mode:
     *  both -> NetAndAlias (NET_NAME (PSEVDONIM)), net -> NetOnly,
     *  alias -> AliasOnly. */
    enum NamingMode {
        NetAndAlias,    // NET_NAME (PSEVDONIM) - по умолчанию
        NetOnly,        // только сетевое имя
        AliasOnly       // только псевдоним (PSEVDONIM)
    };
    Q_ENUM(NamingMode)

    /** Порядок дочерней периферии под ПК (аналог ini-ключа Tree_S):
     *  app_config.tree_children_sort 0 -> AliasFirst (alias, тип),
     *  1 -> TypeFirst (тип, alias). */
    enum ChildrenSort {
        AliasFirst,     // PSEVDONIM, tiptehn - по умолчанию (Tree_S=0)
        TypeFirst       // tiptehn, PSEVDONIM (Tree_S=1)
    };
    Q_ENUM(ChildrenSort)

    /** Ключи app_config, управляющие видом дерева. */
    static QString namingModeKey()      { return QStringLiteral("tree_naming_mode"); }
    static QString childrenSortKey()    { return QStringLiteral("tree_children_sort"); }
    static QString showWrittenOffKey()  { return QStringLiteral("tree_show_written_off"); }
    static QString showInventoryKey()   { return QStringLiteral("tree_show_inventory"); }
    static QString showModelKey()       { return QStringLiteral("tree_show_model"); }

    explicit EquipmentTreeModel(QObject *parent = nullptr);
    ~EquipmentTreeModel();

    // QAbstractItemModel interface
    QVariant data(const QModelIndex &index, int role) const override;
    Qt::ItemFlags flags(const QModelIndex &index) const override;
    QVariant headerData(int section, Qt::Orientation orientation,
                        int role = Qt::DisplayRole) const override;
    QModelIndex index(int row, int column,
                      const QModelIndex &parent = QModelIndex()) const override;
    QModelIndex parent(const QModelIndex &index) const override;
    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    int columnCount(const QModelIndex &parent = QModelIndex()) const override;

    // --- Ленивая загрузка ветвей --------------------------------------
    // Верхний уровень (локации/контейнеры/группы) строится сразу, а
    // техника создаётся при раскрытии узла. Это сохраняет быстрый старт
    // на больших базах (2000+ единиц) и не разворачивает всё дерево.
    bool canFetchMore(const QModelIndex &parent) const override;
    void fetchMore(const QModelIndex &parent) override;
    bool hasChildren(const QModelIndex &parent = QModelIndex()) const override;

    /** Гарантировать загрузку узла (и цепочки его предков).
     *  Возвращает индекс узла в модели; недействителен, если узла нет.
     *  Нужен для восстановления курсора на последнем выбранном узле:
     *  грузится только одна ветка, а не всё дерево. */
    QModelIndex ensureItemLoaded(const QString &nodeId);

    /** Догрузить все отложенные ветви (для поиска/фильтра и явного
     *  развернуть всё). */
    void ensureAllLoaded();

    // --- Совместимость с MainWindow -----------------------------------
    void addEquipment(const QString &equipmentId);
    void updateEquipment(const QString &equipmentId);
    void removeEquipment(const QString &equipmentId);

    /** Полная загрузка модели из БД. */
    void loadFromDatabase();

    /** Поиск техники по SearchTextRole (регистронезависимо). */
    QModelIndexList search(const QString &text);

    // --- Отображение списанной техники -------------------------------
    void setShowWrittenOff(bool show);
    bool showWrittenOff() const { return m_showWrittenOff; }

    // --- Режим группировки -------------------------------------------
    void setGroupMode(GroupMode mode);
    GroupMode groupMode() const { return m_groupMode; }

    // --- Режим имени узла (NET_NAME / PSEVDONIM) ----------------------
    /** Установить режим (сохраняется в app_config) и перезагрузить модель. */
    void setNamingMode(NamingMode mode);
    NamingMode namingMode() const { return m_namingMode; }

    // --- Дополнения имени узла (обратная связь: громоздкие подписи) ---
    /** Дополнять имя узла (инв№) (app_config.tree_show_inventory,
     *  по умолчанию выключено - реквизиты и так в подсказке узла). */
    void setShowInventory(bool show);
    bool showInventory() const { return m_showInventory; }
    /** Дополнять имя узла - модель (app_config.tree_show_model,
     *  по умолчанию выключено). */
    void setShowModel(bool show);
    bool showModel() const { return m_showModel; }

    // --- Сортировка дочерней периферии под ПК (Tree_S) ---------------
    /** Установить порядок (сохраняется в app_config) и перезагрузить модель. */
    void setChildrenSort(ChildrenSort sort);
    ChildrenSort childrenSort() const { return m_childrenSort; }

    // --- Причина перемещения (DnD) -----------------------------------
    /** Причина для следующего перемещения; по умолчанию Перемещение.
     *  Явно заданная причина отключает запрос причины при следующем
     *  drop (spec §21.2). */
    void setPendingReason(const QString &reason);
    /** Псевдонимы для MainWindow: задать/исправить причину перемещения. */
    void setLastMovementReason(const QString &reason);
    void updateLastMovementReason(const QString &reason);

    // --- Drag-n-Drop (перемещение техники между локациями/контейнерами)
    Qt::DropActions supportedDropActions() const override;
    Qt::DropActions supportedDragActions() const override;
    QStringList mimeTypes() const override;
    QMimeData *mimeData(const QModelIndexList &indexes) const override;
    bool canDropMimeData(const QMimeData *data, Qt::DropAction action,
                         int row, int column, const QModelIndex &parent) const override;
    bool dropMimeData(const QMimeData *data, Qt::DropAction action,
                      int row, int column, const QModelIndex &parent) override;

signals:
    /** Точки до/после полной перезагрузки модели
     *  (loadFromDatabase -> begin/endResetModel). MainWindow сохраняет
     *  раскрытие узлов и выбор между перезагрузками. */
    void reloadStarted();
    void reloadFinished();

    /** Перемещение выполнено; MainWindow может уточнить причину. */
    void equipmentMoved(const QString &equipmentId,
                        const QString &newLocationId,
                        const QString &newContainerId);
    void groupModeChanged(EquipmentTreeModel::GroupMode mode);
    void showWrittenOffChanged(bool show);
    void namingModeChanged(EquipmentTreeModel::NamingMode mode);
    void childrenSortChanged(EquipmentTreeModel::ChildrenSort sort);
    void showInventoryChanged(bool show);
    void showModelChanged(bool show);

private:
    EquipmentItem *findEquipmentItem(EquipmentItem *root, const QString &id) const;
    EquipmentItem *findItemById(EquipmentItem *root, const QString &id) const;
    EquipmentItem *findItemByLoadKey(EquipmentItem *root, const QString &key) const;
    QModelIndex indexForItem(EquipmentItem *item) const;

    /** Создать узел техники из сохранённой записи (при ленивой загрузке
     *  ветви). Подпись/подсказка/поиск формируются здесь, а не на старте. */
    EquipmentItem *createEquipmentItem(const QString &equipmentId,
                                       EquipmentItem *parentItem) const;

    /** Отображаемое имя техники по режиму m_namingMode (§4 п.3).
     *  Пустые NET_NAME/PSEVDONIM -> NoName; при равных значениях
     *  дублирование не выводится. */
    QString equipmentDisplayName(const QString &netName, const QString &alias) const;

    /** Значение app_config.tree_naming_mode -> NameingMode. */
    static NamingMode namingModeFromConfig(const QString &value);

    /** Значение app_config.tree_children_sort (0/1, а также словесные
     *  варианты) -> ChildrenSort. Unknown/пустое -> AliasFirst (= Tree_S 0). */
    static ChildrenSort childrenSortFromConfig(const QString &value);

    EquipmentItem *rootItem;
    bool m_showWrittenOff;
    GroupMode m_groupMode;
    NamingMode m_namingMode;
    ChildrenSort m_childrenSort;
    /** Дополнения имени узла: (инв№) и - модель (по умолчанию
     *  выключены - компактный вид; полный набор реквизитов в tooltip). */
    bool m_showInventory = false;
    bool m_showModel = false;
    QString m_pendingReason;
    /** true, если причина задана внешним кодом через setPendingReason
     *  (диалог запроса причины при drop в этом случае не показывается). */
    bool m_pendingReasonSet = false;
    QString m_lastMovementId;

    /** Данные отложенной загрузки (записи техники, карта ключ узла ->
     *  дети, пути размещения, счётчики). Определены в .cpp. */
    struct LazyData;
    std::unique_ptr<LazyData> m_lazy;
};

#endif // EQUIPMENTTREEMODEL_H

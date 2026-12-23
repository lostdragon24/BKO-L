#include "containerselectordialog.h"
#include "containereditordialog.h"

#include <QHeaderView>
#include <QMap>
#include <QSqlQuery>
#include <QStandardItem>
#include <QVector>
#include "database/dbquery.h"

ContainerSelectorDialog::ContainerSelectorDialog(QWidget *parent)
    : QDialog(parent)
    , m_selectedId("")
    , m_selectedName("")
{
    setWindowTitle(QStringLiteral("Выбор контейнера"));
    setMinimumSize(520, 620);

    auto *mainLayout = new QVBoxLayout(this);

    auto *titleLabel = new QLabel(QStringLiteral("🗄️ Выберите контейнер:"));
    mainLayout->addWidget(titleLabel);

    m_treeView = new QTreeView();
    m_treeView->setHeaderHidden(true);
    m_treeView->setAnimated(true);
    m_treeView->setExpandsOnDoubleClick(true);

    m_model = new QStandardItemModel(this);
    m_treeView->setModel(m_model);

    mainLayout->addWidget(m_treeView);

    auto *buttonLayout = new QHBoxLayout();

    m_createButton = new QPushButton(QStringLiteral("➕ Создать новый"));
    buttonLayout->addWidget(m_createButton);

    buttonLayout->addStretch();

    m_selectButton = new QPushButton(QStringLiteral("Выбрать"));
    m_selectButton->setEnabled(false);
    m_cancelButton = new QPushButton(QStringLiteral("Отмена"));

    buttonLayout->addWidget(m_selectButton);
    buttonLayout->addWidget(m_cancelButton);

    mainLayout->addLayout(buttonLayout);

    connect(m_treeView, &QTreeView::clicked, this, &ContainerSelectorDialog::onTreeClicked);
    connect(m_treeView, &QTreeView::doubleClicked, this, &ContainerSelectorDialog::onSelect);
    connect(m_selectButton, &QPushButton::clicked, this, &ContainerSelectorDialog::onSelect);
    connect(m_cancelButton, &QPushButton::clicked, this, &ContainerSelectorDialog::onCancel);
    connect(m_createButton, &QPushButton::clicked, this, &ContainerSelectorDialog::onCreateNew);

    loadContainers();
}

ContainerSelectorDialog::~ContainerSelectorDialog() = default;

void ContainerSelectorDialog::onCreateNew()
{
    // Полноценный редактор контейнеров вместо универсального справочника.
    ContainerEditorDialog editor(this);
    editor.exec();

    const QString createdId = editor.createdContainerId();
    loadContainers();

    // Пытаемся выделить только что созданный контейнер.
    if (!createdId.isEmpty()) {
        QStandardItem *item = findItemById(createdId);
        if (item) {
            const QModelIndex index = item->index();
            m_treeView->setCurrentIndex(index);
            m_treeView->scrollTo(index);
            m_selectedId = createdId;
            m_selectedName = item->text();
            m_selectButton->setEnabled(true);
        }
    }
}

void ContainerSelectorDialog::loadContainers()
{
    m_model->clear();

    // Локации всех типов.
    DbQuery locationQuery(
        "SELECT id, name, type, parent_id FROM locations ORDER BY sort_order, name");

    QMap<QString, QStandardItem *> locationItems;
    QMap<QString, QString> locationParents;

    while (locationQuery.next()) {
        const QString id = locationQuery.value(0).toString();
        const QString name = locationQuery.value(1).toString();
        const QString type = locationQuery.value(2).toString();
        const QString parentId = locationQuery.value(3).toString();

        QString icon;
        if (type == "territory")       icon = "🌍 ";
        else if (type == "building")   icon = "🏢 ";
        else if (type == "floor")      icon = "🪜 ";
        else if (type == "room")       icon = "🚪 ";
        else if (type == "department") icon = "👥 ";
        else if (type == "warehouse")  icon = "📦 ";
        else                           icon = "📍 ";

        auto *item = new QStandardItem(icon + name);
        item->setData(id, Qt::UserRole);
        item->setData("location", Qt::UserRole + 1);
        item->setEditable(false);
        item->setSelectable(false); // локации нельзя выбрать как контейнер
        locationItems.insert(id, item);
        locationParents.insert(id, parentId);
    }

    // Привязка локаций к родителям.
    for (auto it = locationItems.constBegin(); it != locationItems.constEnd(); ++it) {
        const QString parentId = locationParents.value(it.key());
        if (!parentId.isEmpty() && locationItems.contains(parentId))
            locationItems.value(parentId)->appendRow(it.value());
        else
            m_model->appendRow(it.value());
    }

    // Контейнеры.
    DbQuery containerQuery(
        "SELECT id, name, type, location_id, parent_container_id "
        "FROM containers ORDER BY name");

    QMap<QString, QStandardItem *> containerItems;
    struct ContainerRow {
        QString id;
        QString locationId;
        QString parentContainerId;
    };
    QVector<ContainerRow> rows;

    while (containerQuery.next()) {
        const QString id = containerQuery.value(0).toString();
        const QString name = containerQuery.value(1).toString();
        const QString type = containerQuery.value(2).toString();
        const QString locationId = containerQuery.value(3).toString();
        const QString parentContainerId = containerQuery.value(4).toString();

        QString icon;
        if (type == "server_rack")     icon = "🗄️ ";
        else if (type == "cabinet")    icon = "🗃️ ";
        else if (type == "ups")        icon = "🔋 ";
        else if (type == "patch_panel")icon = "🔌 ";
        else                           icon = "📦 ";

        auto *item = new QStandardItem(icon + name);
        item->setData(id, Qt::UserRole);
        item->setData("container", Qt::UserRole + 1);
        item->setEditable(false);

        containerItems.insert(id, item);
        rows.append({id, locationId, parentContainerId});
    }

    // Сначала привязываем к локациям, затем вкладываем дочерние контейнеры.
    for (const ContainerRow &row : rows) {
        if (row.parentContainerId.isEmpty() || !containerItems.contains(row.parentContainerId)) {
            if (locationItems.contains(row.locationId))
                locationItems.value(row.locationId)->appendRow(containerItems.value(row.id));
            else
                m_model->appendRow(containerItems.value(row.id));
        }
    }
    for (const ContainerRow &row : rows) {
        if (!row.parentContainerId.isEmpty() && containerItems.contains(row.parentContainerId))
            containerItems.value(row.parentContainerId)->appendRow(containerItems.value(row.id));
    }

    m_treeView->expandAll();
}

QStandardItem *ContainerSelectorDialog::findItemById(const QString &id) const
{
    if (id.isEmpty())
        return nullptr;
    const QModelIndexList matches = m_model->match(
        m_model->index(0, 0), Qt::UserRole, id, 1,
        Qt::MatchExactly | Qt::MatchRecursive);
    if (!matches.isEmpty())
        return m_model->itemFromIndex(matches.first());
    return nullptr;
}

void ContainerSelectorDialog::onTreeClicked(const QModelIndex &index)
{
    if (!index.isValid())
        return;

    const QString kind = index.data(Qt::UserRole + 1).toString();
    if (kind != QLatin1String("container")) {
        // Локация выбрана быть не может.
        m_selectButton->setEnabled(false);
        return;
    }

    m_selectedId = index.data(Qt::UserRole).toString();
    m_selectedName = index.data(Qt::DisplayRole).toString();
    m_selectButton->setEnabled(!m_selectedId.isEmpty());
}

void ContainerSelectorDialog::onSelect()
{
    if (!m_selectedId.isEmpty())
        accept();
}

void ContainerSelectorDialog::onCancel()
{
    reject();
}

void ContainerSelectorDialog::addContainerToModel(const QString &id, const QString &name,
                                                 const QString &type, const QString &parentId,
                                                 QStandardItem *parentItem)
{
    // Резервный метод (оставлен для совместимости).
    Q_UNUSED(id);
    Q_UNUSED(name);
    Q_UNUSED(type);
    Q_UNUSED(parentId);
    Q_UNUSED(parentItem);
}

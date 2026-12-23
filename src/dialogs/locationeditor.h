#ifndef LOCATIONEDITOR_H
#define LOCATIONEDITOR_H

#include <QDialog>
#include <QHash>
#include <QModelIndex>
#include <QSet>
#include <QStandardItemModel>
#include <QString>
#include <QStringList>
#include <QVector>

QT_BEGIN_NAMESPACE
class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QPushButton;
class QSpinBox;
class QTreeView;
QT_END_NAMESPACE

/**
 * Редактор организационной структуры (локаций).
 *
 * Дерево объектов всех типов: территория -> здание -> этаж -> кабинет,
 * здание -> отдел, склад (верхний уровень, внутри здания или территории).
 * Территория - вышестоящая сущность для зданий (промплощадка, город и т.п.).
 * Поддерживает добавление,
 * редактирование, удаление, архивирование и перемещение узлов, а также
 * экспорт структуры в CSV.
 */
class LocationEditor : public QDialog
{
    Q_OBJECT

public:
    explicit LocationEditor(QWidget *parent = nullptr);
    ~LocationEditor() override;

private slots:
    void onAddTerritory();
    void onAddBuilding();
    void onAddFloor();
    void onAddRoom();
    void onAddDepartment();
    void onAddWarehouse();
    void onDelete();
    void onArchiveToggle();
    void onMove();
    void onRefresh();
    void onExportCsv();
    void onSave();
    void onShowArchivedChanged(bool checked);
    void onTreeSelectionChanged(const QModelIndex &current,
                                const QModelIndex &previous);

private:
    struct LocRow {
        QString id;
        QString parentId;
        QString name;
        QString type;
        bool archived = false;
        int ownEquipment = 0;
        int ownContainers = 0;
        int subtreeEquipment = 0;
    };

    void buildUi();
    void loadResponsiblePersons();
    void loadLocations(const QString &selectId = QString());
    void clearForm();
    void updateForm(const QString &id);

    void addLocation(const QString &type);
    void saveCurrent();
    void moveLocation(const QString &id, const QString &newParentId);

    // Правила иерархии
    static QStringList allowedParentTypes(const QString &type);
    static bool canBeRoot(const QString &type);
    static QString typeDisplay(const QString &type);
    static QString typeIcon(const QString &type);
    bool validateParent(const QString &type, const QString &parentId,
                        const QString &selfId, QString *errorOut) const;
    QSet<QString> descendantsOf(const QString &id) const;

    // Вспомогательные
    QString pathLabel(const QString &id) const;
    int rowIndex(const QString &id) const;
    QModelIndex findItem(const QString &id) const;
    void updateCountsLabel(const QString &id);
    void logAction(const QString &action, const QString &id,
                   const QString &details = QString());

    QTreeView *m_tree = nullptr;
    QStandardItemModel *m_treeModel = nullptr;
    QCheckBox *m_showArchivedCheck = nullptr;
    QLabel *m_countsLabel = nullptr;

    QLineEdit *m_nameEdit = nullptr;
    QLabel *m_typeLabel = nullptr;
    QComboBox *m_parentCombo = nullptr;
    QLineEdit *m_addressEdit = nullptr;
    QLineEdit *m_phoneEdit = nullptr;
    QComboBox *m_responsibleCombo = nullptr;
    QLineEdit *m_inventoryEdit = nullptr;
    QLineEdit *m_codeEdit = nullptr;
    QLineEdit *m_emailEdit = nullptr;
    QComboBox *m_fireClassCombo = nullptr;
    QCheckBox *m_fireSuppressionCheck = nullptr;
    QCheckBox *m_ventilationCheck = nullptr;
    QCheckBox *m_airConditioningCheck = nullptr;
    QCheckBox *m_powerProtectionCheck = nullptr;
    QPlainTextEdit *m_notesEdit = nullptr;
    QSpinBox *m_sortOrderSpin = nullptr;

    QPushButton *m_editButton = nullptr;
    QPushButton *m_deleteButton = nullptr;
    QPushButton *m_archiveButton = nullptr;
    QPushButton *m_moveButton = nullptr;
    QPushButton *m_saveButton = nullptr;

    QHash<QString, int> m_rowIndex;
    QVector<LocRow> m_rows;
    QString m_currentId;
    bool m_loading = false;
};

#endif // LOCATIONEDITOR_H

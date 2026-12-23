#ifndef DICTIONARYEDITOR_H
#define DICTIONARYEDITOR_H

#include <QDialog>
#include <QMap>
#include <QString>
#include <QStringList>
#include <QVariant>
#include <QVariantList>
#include <QVector>

QT_BEGIN_NAMESPACE
class QCheckBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QTableWidget;
class QTreeWidget;
class QTreeWidgetItem;
QT_END_NAMESPACE

/**
 * Полноценный менеджер справочников приложения.
 *
 * Слева - дерево групп (техника, универсальные справочники, комплектующие,
 * контейнеры), справа - таблица текущей группы с поиском и CRUD-операциями.
 * Поддерживаются экспорт и импорт CSV (UTF-8 с BOM, разделитель ;).
 */
class DictionaryEditor : public QDialog
{
    Q_OBJECT

public:
    explicit DictionaryEditor(QWidget *parent = nullptr);
    ~DictionaryEditor() override;

    /** Смоук-тест 20: доступ к дереву групп - проверка,
     *  что Типы ПО/Типы лицензий показаны одним листом (без дублей-алиасов),
     *  и число загруженных строк видно через visibleRowCount(). */
    QTreeWidget *treeWidget() const { return m_tree; }
    int visibleRowCount() const { return m_rows.size(); }

    /** Открыть редактор конкретного контейнера (из контекстного меню
     *  дерева или страницы серверной стойки). */
    void editContainerById(const QString &id);

private slots:
    void onGroupChanged();
    void onAddRecord();
    void onEditRecord();
    void onDeleteRecord();
    void onArchiveRecord();
    void onRefresh();
    void onSearchChanged(const QString &text);
    void onShowArchivedChanged();
    void onExportCsv();
    void onImportCsv();
    void onCurrentCellChanged(int currentRow, int currentColumn,
                              int previousRow, int previousColumn);

private:
    enum class Kind {
        None = 0,
        Dictionary,
        Manufacturer,
        Supplier,
        ResponsiblePerson,
        EquipmentType,
        Container
    };

    enum class Format {
        Text,
        Integer,
        Real,
        Boolean,
        Enum,
        ForeignKey
    };

    struct ColumnSpec {
        QString header;
        QString field;       // SQL-алиас в SELECT
        QString dbColumn;    // реальная колонка таблицы (для импорта)
        Format format = Format::Text;
        bool hidden = false; // колонка скрыта в таблице (легаси-поле не используется)
        QString fkTable;     // для ForeignKey
        QString fkDisplay;   // для ForeignKey
        QMap<QString, QString> enumLabels; // код -> русская подпись
    };

    struct GroupSpec {
        QString title;
        QString tableName;
        QString entityType;
        QString selectSql;
        QVariantList bindings;
        QVector<ColumnSpec> columns;
    };

    struct RowData {
        QString id;
        QStringList values;
        bool archived = false;
    };

    void buildUi();
    void rebuildTree();
    void updateGroupHeader();
    void updateActions();
    void updateStatus();
    void applyFilter();

    GroupSpec buildGroupSpec() const;
    bool loadData();
    void populateTable(const QVector<RowData> &rows);
    void refreshData(const QString &selectId = QString());
    void selectRowById(const QString &id);

    QString groupTitle() const;
    QString currentId() const;
    bool currentArchived() const;
    QString dictTypeDisplayName(const QString &type) const;
    QString containerTypeDisplayName(const QString &type) const;
    QString equipmentCategoryDisplayName(const QString &category) const;

    int countFor(Kind kind, const QString &subtype) const;
    QVariantMap fetchRecord(const QString &table, const QString &id) const;
    bool nameExists(const QString &table, const QString &name,
                    const QString &excludeId = QString(),
                    const QString &extraWhere = QString(),
                    const QVariantList &extraBindings = QVariantList()) const;
    QStringList usageFor(Kind kind, const QString &id, const QString &name) const;

    void editDictionary(const QString &id);
    void editManufacturer(const QString &id);
    void editSupplier(const QString &id);
    void editResponsiblePerson(const QString &id);
    void editEquipmentType(const QString &id);
    void editContainer(const QString &id);

    void deleteDictionary(const QString &id, const QString &name, bool archived);
    void deleteSimpleRecord(Kind kind, const QString &tableName,
                            const QString &entityType, const QString &id,
                            const QString &name);
    void setArchived(const QString &id, bool archived);
    void writeLog(const QString &action, const QString &entityType,
                  const QString &entityId, const QString &details);

    // --- CSV ---
    static QString csvEscape(const QString &value);
    static QVector<QStringList> parseCsv(const QString &text);
    static QString normalizedHeader(const QString &text);
    static QVariant nullIfEmpty(const QVariant &value);
    QVector<QPair<QString, QVariant>> manufacturerOptions(bool withEmpty) const;
    QVector<QPair<QString, QVariant>> userOptions(bool withEmpty) const;
    QVector<QPair<QString, QVariant>> locationOptions(bool withEmpty) const;
    QVector<QPair<QString, QVariant>> parentContainerOptions(const QString &excludeId) const;
    QVector<QPair<QString, QVariant>> equipmentCategoryOptions() const;
    QVector<QPair<QString, QVariant>> containerTypeOptions() const;

    QTreeWidget *m_tree = nullptr;
    QTableWidget *m_table = nullptr;
    QLineEdit *m_search = nullptr;
    QCheckBox *m_showArchived = nullptr;
    QLabel *m_titleLabel = nullptr;
    QLabel *m_countLabel = nullptr;
    QLabel *m_hintLabel = nullptr;
    QPushButton *m_addButton = nullptr;
    QPushButton *m_editButton = nullptr;
    QPushButton *m_deleteButton = nullptr;
    QPushButton *m_archiveButton = nullptr;
    QPushButton *m_refreshButton = nullptr;
    QPushButton *m_exportButton = nullptr;
    QPushButton *m_importButton = nullptr;

    Kind m_kind = Kind::None;
    QString m_subtype;
    QString m_currentTitle;
    QVector<RowData> m_rows;
    QVector<ColumnSpec> m_columns;
};

#endif // DICTIONARYEDITOR_H

#ifndef CONTAINEREDITORDIALOG_H
#define CONTAINEREDITORDIALOG_H

#include <QDialog>
#include <QHash>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QVector>

QT_BEGIN_NAMESPACE
class QComboBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QTableWidget;
QT_END_NAMESPACE

/**
 * Полноценный редактор контейнеров (стойки, шкафы, ИБП, патч-панели, корпуса).
 *
 * Таблица со всеми контейнерами, фильтр по локации и поиск по названию/модели/
 * серийному и инвентарному номерам. Поддерживает создание, редактирование и
 * удаление записей, а также экспорт списка в CSV.
 */
class ContainerEditorDialog : public QDialog
{
    Q_OBJECT

public:
    explicit ContainerEditorDialog(QWidget *parent = nullptr);
    ~ContainerEditorDialog() override;

    /** id последнего созданного контейнера (для выбора в вызывающем окне). */
    QString createdContainerId() const { return m_createdId; }

private slots:
    void onAdd();
    void onEdit();
    void onDelete();
    void onRefresh();
    void onFilterChanged();
    void onCurrentCellChanged(int currentRow, int currentColumn,
                              int previousRow, int previousColumn);
    void onExportCsv();

private:
    void buildUi();
    void loadLocations();
    void refreshTable();

    QString locationPath(const QString &id) const;
    QString locationDisplayName(const QString &id) const;
    QSet<QString> locationSubtree(const QString &id) const;

    static QString containerTypeDisplay(const QString &type);
    static QString containerTypeIcon(const QString &type);

    QString currentContainerId() const;
    int equipmentCount(const QString &containerId) const;
    int childContainerCount(const QString &containerId) const;
    void updateInfoLabel();
    void logAction(const QString &action, const QString &id,
                   const QString &details = QString());

    QTableWidget *m_table = nullptr;
    QComboBox *m_locationFilter = nullptr;
    QLineEdit *m_searchEdit = nullptr;
    QLabel *m_infoLabel = nullptr;
    QPushButton *m_editButton = nullptr;
    QPushButton *m_deleteButton = nullptr;

    QVector<QString> m_rowIds;

    // Кэш локаций для отображения пути иерархии.
    struct LocInfo {
        QString name;
        QString parentId;
        QString type;
    };
    QHash<QString, LocInfo> m_locations;

    QString m_createdId;
};

#endif // CONTAINEREDITORDIALOG_H

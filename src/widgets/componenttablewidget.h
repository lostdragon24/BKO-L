#ifndef COMPONENTTABLEWIDGET_H
#define COMPONENTTABLEWIDGET_H

#include <QStringList>
#include <QVariant>
#include <QVector>
#include <QWidget>

class QLabel;
class QPushButton;
class QTableWidget;

/** Одна строка таблицы комплектующих. Используется пакетной загрузкой
 *  (PCComponentsWidget/PeripheralsWidget), чтобы не делать отдельный
 *  SELECT на каждую секцию. */
struct ComponentTableRow
{
    QString id;
    QString type;
    QString model;
    QString manufacturer;
    QString serialNumber;
    QString inventoryNumber;
    int     position = 0;
    QString spec1;
    QString spec2;
    QVariant num1;
    QString status;
};

/**
 * Таблица комплектующих одного или нескольких типов для выбранного
 * оборудования. Содержит добавление/изменение/удаление, выдачу со
 * склада ЗИП и отправку на склад.
 */
class ComponentTableWidget : public QWidget
{
    Q_OBJECT

public:
    explicit ComponentTableWidget(const QStringList &componentTypes,
                                  const QString &title,
                                  QWidget *parent = nullptr);

    void setEquipmentId(const QString &id);
    QString equipmentId() const { return m_equipmentId; }
    QStringList componentTypes() const { return m_types; }

    void reload();
    void setRows(const QVector<ComponentTableRow> &rows);
    void saveData();

private slots:
    void addItem();
    void addFromStoreItem();
    void editItem();
    void removeItem();
    void sendToStoreItem();
    void updateButtons();

private:
    QString selectedId() const;
    void setupUi(const QString &title);
    void appendRow(const ComponentTableRow &row);
    void selectRow(const QString &id);
    QStringList placeholders() const;

    QStringList m_types;
    QString m_equipmentId;

    QLabel       *m_titleLabel = nullptr;
    QLabel       *m_emptyLabel = nullptr;
    QTableWidget *m_table = nullptr;
    QPushButton  *m_addButton = nullptr;
    QPushButton  *m_fromStoreButton = nullptr; // выдача со склада ЗИП
    QPushButton  *m_editButton = nullptr;
    QPushButton  *m_deleteButton = nullptr;
    QPushButton  *m_storeButton = nullptr;   // этап 20В: отправка на склад ЗИП
};

#endif // COMPONENTTABLEWIDGET_H

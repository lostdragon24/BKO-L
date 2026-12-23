#ifndef PERIPHERALSWIDGET_H
#define PERIPHERALSWIDGET_H

#include <QString>
#include <QVector>
#include <QWidget>

class QLabel;
class QTabWidget;
class QTableWidget;
class QPushButton;
class ComponentTableWidget;

/**
 * Периферия, привязанная к оборудованию: мониторы, клавиатуры, мыши,
 * принтеры, сканеры, ИБП и прочее. Вкладка на каждый тип.
 *
 * Этап 4 (Re_PRN/under_prn, spec frmComputers §23):
 *  - кнопка Отделить периферию - строки комплектующих выбранных
 *    типов становятся записями-детьми (PCL) с наследованием места;
 *  - кнопка Объединить периферию - дети возвращаются в родителя;
 *  - список подключённых устройств (parent_equipment_id) с кнопками
 *    Открыть / Отвязать / Списать.
 */
class PeripheralsWidget : public QWidget
{
    Q_OBJECT

public:
    explicit PeripheralsWidget(QWidget *parent = nullptr);

    void setEquipmentId(const QString &id);
    void loadData();
    void saveData();

signals:
    /** Структура (PCL-иерархия) изменилась - дерево надо перечитать. */
    void structureChanged();
    /** Открыть карточку устройства-ребёнка. */
    void requestOpenEquipment(const QString &equipmentId);

private slots:
    void splitPeriphery();    // Отделить периферию…
    void mergePeriphery();    // Объединить периферию
    void openChild();         // Открыть выбранное устройство
    void detachChild();       // Отвязать устройство от ПК
    void deleteChild();       // Списать устройство

private:
    void setupUi();
    void updateContextLabel();

    /** Таблица детей (parent_equipment_id = текущей техники). */
    void loadChildrenList();
    void updateActionButtons();
    QString selectedChildId() const;
    int childrenCount() const;   // impl. в .cpp (QTableWidget - forward decl)

    // Права: split создаёт записи (equipment_add), merge/списание -
    // удаляет (equipment_delete), отвязка - правит (equipment_edit).
    bool hasPermission(const QString &key);

    QString m_equipmentId;
    QLabel *m_contextLabel = nullptr;
    QTabWidget *m_tabs = nullptr;
    QVector<ComponentTableWidget *> m_tables;

    // Этап 4: операции Re_PRN / under_prn
    QPushButton *m_btnSplit = nullptr;
    QPushButton *m_btnMerge = nullptr;

    // Подключённые устройства (дети по parent_equipment_id)
    QLabel *m_devicesTitle = nullptr;
    QTableWidget *m_devicesTable = nullptr;
    QPushButton  *m_btnOpen   = nullptr;
    QPushButton  *m_btnDetach = nullptr;
    QPushButton  *m_btnDelete = nullptr;
};

#endif // PERIPHERALSWIDGET_H

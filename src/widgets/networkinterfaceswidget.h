#ifndef NETWORKINTERFACESWIDGET_H
#define NETWORKINTERFACESWIDGET_H

#include <QString>
#include <QWidget>

class QLabel;
class QPushButton;
class QTableWidget;

/**
 * Сетевые интерфейсы выбранного оборудования (таблица network_interfaces).
 */
class NetworkInterfacesWidget : public QWidget
{
    Q_OBJECT

public:
    explicit NetworkInterfacesWidget(QWidget *parent = nullptr);

    void setEquipmentId(const QString &id);
    void loadData();
    void saveData();

private slots:
    void addInterface();
    void editInterface();
    void removeInterface();
    void updateButtons();

private:
    void setupUi();
    QString selectedId() const;

    QString m_equipmentId;

    QLabel       *m_contextLabel = nullptr;
    QLabel       *m_emptyLabel = nullptr;
    QTableWidget *m_table = nullptr;
    QPushButton  *m_addButton = nullptr;
    QPushButton  *m_editButton = nullptr;
    QPushButton  *m_deleteButton = nullptr;
};

#endif // NETWORKINTERFACESWIDGET_H

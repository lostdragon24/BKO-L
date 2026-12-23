#ifndef GUARANTEEWIDGET_H
#define GUARANTEEWIDGET_H

#include <QString>
#include <QWidget>

class QLabel;
class QPushButton;
class QTableWidget;

/**
 * Гарантии на оборудование и его комплектующие (таблица guarantees).
 */
class GuaranteeWidget : public QWidget
{
    Q_OBJECT

public:
    explicit GuaranteeWidget(QWidget *parent = nullptr);

    void setEquipmentId(const QString &id);
    void loadData();
    void saveData();

private slots:
    void addGuarantee();
    void editGuarantee();
    void removeGuarantee();
    void openComponentGuarantees();
    void updateButtons();

private:
    void setupUi();
    QString selectedId() const;
    bool hasPermission(const QString &key);

    QString m_equipmentId;

    QLabel       *m_contextLabel = nullptr;
    QLabel       *m_emptyLabel = nullptr;
    QTableWidget *m_table = nullptr;
    QPushButton  *m_addButton = nullptr;
    QPushButton  *m_editButton = nullptr;
    QPushButton  *m_deleteButton = nullptr;
    QPushButton  *m_componentsButton = nullptr;
};

#endif // GUARANTEEWIDGET_H

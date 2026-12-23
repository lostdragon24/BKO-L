#ifndef PCCOMPONENTSWIDGET_H
#define PCCOMPONENTSWIDGET_H

#include <QString>
#include <QVector>
#include <QWidget>

class QLabel;
class QToolBox;
class ComponentTableWidget;

/**
 * Комплектующие ПК/ноутбука: секции QToolBox по типам компонентов
 * (вертикальная навигация вместо горизонтальных вкладок).
 * Каждая секция - самостоятельная таблица с полным CRUD.
 */
class PCComponentsWidget : public QWidget
{
    Q_OBJECT

public:
    explicit PCComponentsWidget(QWidget *parent = nullptr);

    void setEquipmentId(const QString &id);
    void loadData();
    void saveData();

private:
    void updateContextLabel();

    QString m_equipmentId;
    QLabel *m_contextLabel = nullptr;
    QToolBox *m_toolBox = nullptr;
    QVector<ComponentTableWidget *> m_tables;
};

#endif // PCCOMPONENTSWIDGET_H

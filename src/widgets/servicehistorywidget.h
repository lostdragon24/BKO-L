#ifndef SERVICEHISTORYWIDGET_H
#define SERVICEHISTORYWIDGET_H

#include <QString>
#include <QWidget>

class QLabel;
class QPushButton;
class QTableWidget;

/**
 * История ремонтов/заявок по оборудованию. Виджет только читает данные
 * и сообщает наружу о желании открыть или создать заявку.
 */
class ServiceHistoryWidget : public QWidget
{
    Q_OBJECT

public:
    explicit ServiceHistoryWidget(QWidget *parent = nullptr);

    void setEquipmentId(const QString &id);
    void loadData();
    void saveData();

signals:
    void openRepairRequested(const QString &repairId);
    /** Добавить заявку - передаёт id выбранной техники. */
    void addRepairRequested(const QString &equipmentId);

private slots:
    void openSelected();
    void addEvent();    // этап 21 п.2: событие по выбранной заявке
    void loadEvents();
    void updateButtons();

private:
    void setupUi();
    QString selectedId() const;

    QString m_equipmentId;

    QLabel       *m_contextLabel = nullptr;
    QLabel       *m_emptyLabel = nullptr;
    QLabel       *m_eventsLabel = nullptr;
    QTableWidget *m_table = nullptr;
    QTableWidget *m_eventsTable = nullptr;
    QPushButton  *m_addButton = nullptr;
    QPushButton  *m_openButton = nullptr;
    QPushButton  *m_refreshButton = nullptr;
    QPushButton  *m_addEventButton = nullptr;   // этап 21 п.2
};

#endif // SERVICEHISTORYWIDGET_H

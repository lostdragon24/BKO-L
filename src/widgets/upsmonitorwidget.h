#ifndef UPSMONITORWIDGET_H
#define UPSMONITORWIDGET_H

// Компактный блок мониторинга ИБП по стандартному UPS MIB (RFC 1628).
// Встраивается в карточку прочего оборудования, когда тип - ИБП.
// Адреса берутся из network_interfaces (вкладка Сеть), community и
// включение опроса - из блока SNMP родительской карточки; здесь -
// только просмотр и кнопка опроса.

#include "modules/upsstatus/upssnmp.h"
#include "modules/upsstatus/upstelemetrystore.h"

#include <QFutureWatcher>
#include <QGroupBox>
#include <QString>
#include <QStringList>

class QLabel;
class QPushButton;
class QTableWidget;

class UpsMonitorWidget : public QGroupBox
{
    Q_OBJECT

public:
    explicit UpsMonitorWidget(QWidget *parent = nullptr);

    void setEquipmentId(const QString &id);

    /** Перечитать сохранённые показания. allowAutoPoll=true - выполнить
     *  опрос, если он включён, задан IP и кэш старше 5 минут. */
    void loadData(bool allowAutoPoll = true);

    /** Принудительный опрос (например, после сохранения SNMP-настроек). */
    void refresh();

private slots:
    void poll();
    void onPolled();

private:
    void populateTable(const UpsSnapshot &snapshot);
    void setPollingUi(bool polling);
    bool readConfig(QStringList *ips, QString *community, bool *enabled) const;
    void startPoll(const QStringList &ips, const QString &community);

    QString m_equipmentId;
    QString m_pollEquipmentId;
    bool m_polling = false;

    QLabel *m_info = nullptr;
    QPushButton *m_pollButton = nullptr;
    QTableWidget *m_table = nullptr;
    QFutureWatcher<UpsSnapshot> *m_watcher = nullptr;
};

#endif // UPSMONITORWIDGET_H

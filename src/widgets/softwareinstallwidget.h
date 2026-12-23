#ifndef SOFTWAREINSTALLWIDGET_H
#define SOFTWAREINSTALLWIDGET_H

#include <QString>
#include <QStringList>
#include <QWidget>

class QLabel;
class QCheckBox;
class QPushButton;
class QTableWidget;

/**
 * Установленное на оборудовании ПО (таблица software_installations).
 *
 * Этап 8 (спецификация §14.2): по умолчанию записи-обновления
 * (…update, Обновление…, Исправление…) скрыты, как в legacy
 * LOAD_SOFT; чекбокс Показывать обновления возвращает их в список.
 */
class SoftwareInstallWidget : public QWidget
{
    Q_OBJECT

public:
    explicit SoftwareInstallWidget(QWidget *parent = nullptr);

    void setEquipmentId(const QString &id);
    void loadData();
    void saveData();

private slots:
    void addInstallation();
    void editInstallation();
    void removeInstallation();
    void updateButtons();

private:
    void setupUi();
    QString selectedId() const;
    bool hasPermission(const QString &key);
    bool hasAnyPermission(const QStringList &keys, const QString &denyKey);
    void refreshActionButtons();

    QString m_equipmentId;

    QLabel       *m_contextLabel = nullptr;
    QLabel       *m_emptyLabel = nullptr;
    QTableWidget *m_table = nullptr;
    QPushButton  *m_addButton = nullptr;
    QPushButton  *m_editButton = nullptr;
    QPushButton  *m_deleteButton = nullptr;
    QCheckBox    *m_showUpdatesCheck = nullptr;
};

#endif // SOFTWAREINSTALLWIDGET_H

#ifndef EQUIPMENTUSERSWIDGET_H
#define EQUIPMENTUSERSWIDGET_H

#include <QString>
#include <QWidget>

class QLabel;
class QPushButton;
class QTableWidget;

/**
 * Пользователи, закреплённые за оборудованием (equipment_users).
 *
 * Этап 8 (спецификация §15): учётные данные пользователя ПК -
 * логин/пароль (XOR-шифрование EncryptDecrypt), e-mail + пароль
 * почты, флажок PDC, MEMO. Права: equipment_edit
 * на добавление/правку, equipment_delete на удаление.
 */
class EquipmentUsersWidget : public QWidget
{
    Q_OBJECT

public:
    explicit EquipmentUsersWidget(QWidget *parent = nullptr);

    void setEquipmentId(const QString &id);
    void loadData();
    void saveData();

private slots:
    void addUser();
    void editUser();
    void removeUser();
    void updateButtons();

private:
    void setupUi();
    QString selectedId() const;
    /** Проверка права с отказом в журнал (аналог requirePermission). */
    bool requirePermission(const QString &key);

    QString m_equipmentId;

    QLabel       *m_contextLabel = nullptr;
    QLabel       *m_emptyLabel = nullptr;
    QTableWidget *m_table = nullptr;
    QPushButton  *m_addButton = nullptr;
    QPushButton  *m_editButton = nullptr;
    QPushButton  *m_deleteButton = nullptr;
};

#endif // EQUIPMENTUSERSWIDGET_H

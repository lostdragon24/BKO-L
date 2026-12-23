#ifndef ISSUEFROMSTOREDIALOG_H
#define ISSUEFROMSTOREDIALOG_H

// ---------------------------------------------------------------------
// Выдача комплектующего со склада ЗИП прямо в карточку техники.
//
// Диалог показывает ТОЛЬКО позиции в наличии и только тех складских
// типов, которые соответствуют таблице комплектующих (например, для
// 'Накопителей' - и HDD, и SSD). Пользователь выбирает позицию, дату
// выдачи и комментарий; 'куда выдано' - текущая карточка.
//
// По кнопке 'Выдать' вызывается zipstore::issueItem(): позиция склада
// становится written_off, в zi_write_offs пишется история, а в
// equipment_components появляется установленное комплектующее.
// ---------------------------------------------------------------------

#include <QDate>
#include <QDialog>
#include <QString>
#include <QStringList>
#include <QVariantMap>

class QDateEdit;
class QLabel;
class QLineEdit;
class QPushButton;
class QTableWidget;

class IssueFromStoreDialog : public QDialog
{
    Q_OBJECT

public:
    explicit IssueFromStoreDialog(const QStringList &componentTypes,
                                  const QString &equipmentId,
                                  QWidget *parent = nullptr);

    /** id созданной строки equipment_components (после успешной выдачи). */
    QString createdComponentId() const { return m_createdComponentId; }

    /** Текущая выбранная позиция склада (0 - ничего не выбрано). */
    int selectedItemId() const;
    QDate issueDate() const;
    QString comments() const;

private slots:
    void reloadItems();
    void updateSelection();
    void apply();

private:
    void setupUi();
    QString equipmentLabel() const;
    QString itemLabel(const QVariantMap &item) const;
    void setItemSelected(int itemId);
    int rowForItem(int itemId) const;

    QStringList m_componentTypes;
    QString m_equipmentId;
    QString m_createdComponentId;

    QLineEdit    *m_search = nullptr;
    QLabel       *m_hint = nullptr;
    QTableWidget *m_table = nullptr;
    QLabel       *m_availableLabel = nullptr;
    QLineEdit    *m_whatEdit = nullptr;
    QLineEdit    *m_whereEdit = nullptr;
    QDateEdit    *m_dateEdit = nullptr;
    QLineEdit    *m_commentEdit = nullptr;
    QPushButton  *m_issueButton = nullptr;
};

#endif // ISSUEFROMSTOREDIALOG_H

#ifndef EQUIPMENTSELECTDIALOG_H
#define EQUIPMENTSELECTDIALOG_H

// Многоразовый диалог выбора техники (СВТ / коммутатор).
// Поиск по инвентарному номеру, сетевому имени, модели и расположению.
// Возвращает equipment.id.

#include <QDialog>
#include <QString>

class QLabel;
class QLineEdit;
class QPushButton;
class QTableWidget;

class EquipmentSelectDialog : public QDialog
{
    Q_OBJECT

public:
    // currentId - предварительно выбранная запись (может быть пустой).
    explicit EquipmentSelectDialog(QWidget *parent = nullptr,
                                   const QString &currentId = QString());

    QString selectedId() const { return m_selectedId; }
    QString selectedTitle() const { return m_selectedTitle; }

    /**
     * Открыть диалог и вернуть идентификатор выбранной техники.
     * Пустая строка - пользователь отменил выбор.
     * @param titleOut необязательный приёмник отображаемого заголовка.
     */
    static QString select(QWidget *parent, const QString &currentId = QString(),
                          QString *titleOut = nullptr);

private slots:
    void reload();
    void acceptSelection();

private:
    void setupUi();
    void fill(const QString &needle);

    QString m_currentId;
    QString m_selectedId;
    QString m_selectedTitle;

    QLineEdit    *m_search = nullptr;
    QTableWidget *m_table  = nullptr;
    QLabel       *m_count  = nullptr;
    QPushButton  *m_btnOk  = nullptr;
};

#endif // EQUIPMENTSELECTDIALOG_H

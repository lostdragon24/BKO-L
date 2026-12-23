#ifndef NOTESWIDGET_H
#define NOTESWIDGET_H

#include <QString>
#include <QWidget>

class QLabel;
class QPushButton;
class QTableWidget;

/**
 * Заметки по оборудованию (таблица notes).
 */
class NotesWidget : public QWidget
{
    Q_OBJECT

public:
    explicit NotesWidget(QWidget *parent = nullptr);

    void setEquipmentId(const QString &id);
    void loadData();
    void saveData();

private slots:
    void addNote();
    void editNote();
    void removeNote();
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

#endif // NOTESWIDGET_H

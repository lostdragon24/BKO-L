#ifndef MOVEMENTS_H
#define MOVEMENTS_H

#include <QDialog>

class QTableWidget;
class QLineEdit;
class QComboBox;

/**
 * Записать перемещение техники и обновить её текущее размещение.
 *
 * @param equipmentId   id техники
 * @param toLocationId  новое помещение (id, может быть пустым если не меняется)
 * @param toContainerId новый контейнер (id; пустая строка - снять из контейнера)
 * @param reason        причина перемещения
 * @param fromLocationId/fromContainerId переопределение текущего места (иначе берётся из БД)
 * @return true при успехе
 */
bool recordMovement(const QString& equipmentId,
                    const QString& toLocationId,
                    const QString& toContainerId,
                    const QString& reason,
                    const QString& fromLocationId = QString(),
                    const QString& fromContainerId = QString());

/** Диалог истории перемещений (аналог legacy dvig / frmLOG). */
class MovementsDialog : public QDialog
{
    Q_OBJECT
public:
    explicit MovementsDialog(QWidget *parent = nullptr);

private slots:
    void refresh();
    void onFilterChanged();
    void onExportCsv();

private:
    void setupUi();

    QLineEdit*    m_search = nullptr;
    QComboBox*    m_reason = nullptr;
    QTableWidget* m_table  = nullptr;
};

#endif // MOVEMENTS_H

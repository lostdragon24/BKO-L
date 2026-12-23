#ifndef REPAIRPARTSDIALOG_H
#define REPAIRPARTSDIALOG_H

#include <QDialog>

class QTableWidget;
class QLabel;
class QPushButton;
class QTableWidgetItem;

/**
 * Диалог учёта запчастей, использованных при ремонте (таблица repair_parts).
 *
 * Показывает список запчастей выбранной заявки с возможностью добавления,
 * удаления и правки строк; итоговая сумма считается автоматически.
 */
class RepairPartsDialog : public QDialog
{
    Q_OBJECT

public:
    explicit RepairPartsDialog(const QString &repairId, QWidget *parent = nullptr);
    ~RepairPartsDialog() override;

private slots:
    void loadParts();
    void onAdd();
    void onDelete();
    void onSave();
    void onItemChanged(QTableWidgetItem *item);

private:
    enum Column {
        ColPart = 0,
        ColQuantity,
        ColPrice,
        ColSum,
        ColNotes,
        ColCount
    };

    void setupUi();
    void appendRow(const QString &id, const QString &part, double quantity,
                   double price, const QString &notes);
    void recalcRow(int row);
    void recalcTotal();

    QString       m_repairId;
    QTableWidget *m_table      = nullptr;
    QLabel       *m_totalLabel = nullptr;
    QPushButton  *m_saveButton = nullptr;
};

#endif // REPAIRPARTSDIALOG_H

#ifndef CARTRIDGEMOVEMENTDIALOG_H
#define CARTRIDGEMOVEMENTDIALOG_H

// Диалог добавления/редактирования перемещения картриджа (аналог CARTRIDG_D
// в frmCRT3). Позволяет указать локации и технику (принтеры), а также снять
// картридж с оборудования.

#include <QDialog>
#include <QString>

class QComboBox;
class QLineEdit;
class QDateEdit;
class QTimeEdit;

class CartridgeMovementDialog : public QDialog
{
    Q_OBJECT

public:
    // movementId пуст - добавление; presetCartridgeId задаёт картридж по умолчанию.
    explicit CartridgeMovementDialog(QWidget *parent = nullptr,
                                     const QString &movementId = QString(),
                                     const QString &presetCartridgeId = QString());

private slots:
    void save();

private:
    void buildUi();
    void loadCombos();
    void loadData();

    QString m_id;

    QComboBox *m_cartridge     = nullptr;
    QComboBox *m_fromLocation  = nullptr;
    QComboBox *m_toLocation    = nullptr;
    QComboBox *m_fromEquipment = nullptr;
    QComboBox *m_toEquipment   = nullptr;
    QComboBox *m_status        = nullptr;
    QLineEdit *m_reason        = nullptr;
    QDateEdit *m_date          = nullptr;
    QTimeEdit *m_time          = nullptr;
};

#endif // CARTRIDGEMOVEMENTDIALOG_H

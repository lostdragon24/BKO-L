#ifndef CARTRIDGEREFILLDIALOG_H
#define CARTRIDGEREFILLDIALOG_H

// Диалог добавления/редактирования заправки картриджа (аналог frmCartr_Add_Zap,
// таблица CARTRIDG_Z).

#include <QDialog>
#include <QString>

class QComboBox;
class QDateEdit;
class QLineEdit;
class QDoubleSpinBox;
class QCheckBox;
class QTextEdit;

class CartridgeRefillDialog : public QDialog
{
    Q_OBJECT

public:
    // refillId пуст - добавление; presetCartridgeId задаёт картридж по умолчанию.
    explicit CartridgeRefillDialog(QWidget *parent = nullptr,
                                   const QString &refillId = QString(),
                                   const QString &presetCartridgeId = QString());

private slots:
    void save();

private:
    void buildUi();
    void loadCartridges();
    void loadData();

    QString m_id;

    QComboBox      *m_cartridge = nullptr;
    QDateEdit      *m_date      = nullptr;
    QLineEdit      *m_number    = nullptr;
    QDoubleSpinBox *m_amount    = nullptr;
    QLineEdit      *m_act       = nullptr;
    QDoubleSpinBox *m_cost      = nullptr;
    QLineEdit      *m_paper     = nullptr;
    QCheckBox      *m_restored  = nullptr;
    QTextEdit      *m_notes     = nullptr;
};

#endif // CARTRIDGEREFILLDIALOG_H

#ifndef CARTRIDGEEDITDIALOG_H
#define CARTRIDGEEDITDIALOG_H

// Диалог добавления/редактирования картриджа (аналог frmCartr_ADD).

#include <QDialog>
#include <QString>

class QLineEdit;
class QComboBox;
class QSpinBox;
class QDoubleSpinBox;
class QTextEdit;
class QDateEdit;
class QCheckBox;
class QLabel;

class CartridgeEditDialog : public QDialog
{
    Q_OBJECT

public:
    // Если cartridgeId пуст - режим добавления, иначе редактирование.
    explicit CartridgeEditDialog(QWidget *parent = nullptr,
                                 const QString &cartridgeId = QString());

    /**
     * Предзаданное оборудование для режима добавления: комбо 'Оборудование'
     * выбирается заранее (аналог привязки картриджа к устройству принтера).
     * Вызывается после конструктора, работает только в режиме добавления.
     */
    void setPresetEquipmentId(const QString &equipmentId);

    /** id картриджа (доступен после успешного сохранения). */
    QString cartridgeId() const { return m_id; }

private slots:
    void save();

private:
    void buildUi();
    void loadCombos();
    void loadData();

    QString m_id;
    QString m_presetEquipmentId;

    QLineEdit      *m_model        = nullptr;
    QComboBox      *m_type         = nullptr;
    QComboBox      *m_color        = nullptr;
    QLineEdit      *m_serial       = nullptr;
    QSpinBox       *m_yield        = nullptr;
    QDoubleSpinBox *m_price        = nullptr;
    QLineEdit      *m_invoice      = nullptr;
    QComboBox      *m_supplier     = nullptr;
    QDateEdit      *m_receiptDate  = nullptr;
    QCheckBox      *m_receiptKnown = nullptr;
    QCheckBox      *m_refillable   = nullptr;
    QCheckBox      *m_worn         = nullptr;
    QSpinBox       *m_pagesPrinted = nullptr;
    QLabel         *m_refillCount  = nullptr;
    QComboBox      *m_status       = nullptr;
    QComboBox      *m_manufacturer = nullptr;
    QComboBox      *m_equipment    = nullptr;
    QComboBox      *m_location     = nullptr;
    QTextEdit      *m_notes        = nullptr;
};

#endif // CARTRIDGEEDITDIALOG_H

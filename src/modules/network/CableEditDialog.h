#ifndef CABLEEDITDIALOG_H
#define CABLEEDITDIALOG_H

// Диалог добавления/редактирования записи кабельного журнала (СКС).
// Работает с канонической таблицей cable_journal (legacy TBL_NET_MAG).

#include <QDialog>
#include <QString>

class QCheckBox;
class QComboBox;
class QLineEdit;
class QPlainTextEdit;
class QPushButton;
class QSpinBox;

class CableEditDialog : public QDialog
{
    Q_OBJECT

public:
    // recordId пустой - добавление; иначе - правка существующей записи.
    explicit CableEditDialog(QWidget *parent = nullptr, const QString &recordId = QString());

    // Идентификатор сохранённой записи (после accept()).
    QString recordId() const { return m_recordId; }

private slots:
    void save();
    void chooseEquipment();     // СВТ
    void clearEquipment();
    void chooseCommutator();    // коммутатор
    void clearCommutator();

private:
    void setupUi();
    void loadRecord();
    bool saveRecord();

    // Этап 21 п.6: подсказки портов (network_ports) + занятые линии.
    void refreshPortHints();

    void updateEquipmentDisplay();
    void updateCommutatorDisplay();

    QString m_recordId;

    // Идентификаторы связанной техники (equipment.id).
    QString m_equipmentId;
    QString m_commutatorId;

    QLineEdit      *m_lineId          = nullptr;
    QComboBox      *m_cableType       = nullptr;
    QSpinBox       *m_cableLength     = nullptr;
    QComboBox      *m_panelType       = nullptr;

    // СВТ (equipment.id) - только отображение + выбор через диалог.
    QLineEdit      *m_equipmentDisplay = nullptr;
    QPushButton    *m_btnSelectEquip   = nullptr;
    QPushButton    *m_btnClearEquip    = nullptr;

    QLineEdit      *m_port            = nullptr;
    QLineEdit      *m_phone           = nullptr;
    QLineEdit      *m_equipmentNote   = nullptr;

    // Коммутатор (equipment.id).
    QLineEdit      *m_commutatorDisplay = nullptr;
    QPushButton    *m_btnSelectComm     = nullptr;
    QPushButton    *m_btnClearComm      = nullptr;
    QLineEdit      *m_commutatorPort    = nullptr;
    QLineEdit      *m_commutatorNote    = nullptr;

    QLineEdit      *m_pref            = nullptr;
    QSpinBox       *m_sksId           = nullptr;
    QLineEdit      *m_socket          = nullptr;
    QLineEdit      *m_workplace       = nullptr;
    QComboBox      *m_cableCategory   = nullptr;
    QCheckBox      *m_isActive        = nullptr;
    QPlainTextEdit *m_notes           = nullptr;
};

#endif // CABLEEDITDIALOG_H

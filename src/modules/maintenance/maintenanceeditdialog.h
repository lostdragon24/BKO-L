#ifndef MAINTENANCEEDITDIALOG_H
#define MAINTENANCEEDITDIALOG_H

// Диалог создания/редактирования одной записи технического обслуживания (ТО).
// Аналог legacy-формы frmGarCPL/frmPPR для ввода данных по обслуживанию техники.

#include <QDialog>
#include <QString>

class QComboBox;
class QDateEdit;
class QPlainTextEdit;
class QDoubleSpinBox;
class QCheckBox;

class MaintenanceEditDialog : public QDialog
{
    Q_OBJECT

public:
    /**
     * @param equipmentId   предзаполненное оборудование (может быть пустым)
     * @param maintenanceId id записи ТО для правки; пусто - создание новой
     * @param parent        родительское окно
     */
    explicit MaintenanceEditDialog(const QString& equipmentId,
                                   const QString& maintenanceId = QString(),
                                   QWidget* parent = nullptr);

    /** id сохранённой записи ТО (валиден после accept()). */
    QString maintenanceId() const { return m_maintenanceId; }

private slots:
    void onSave();
    void onCompletedToggled(bool checked);

private:
    void setupUi();
    void loadEquipment();
    void loadTypes();
    void loadResponsible();
    void loadRecord();

    QComboBox*      m_equipmentCombo    = nullptr;
    QDateEdit*      m_dateEdit          = nullptr;
    QComboBox*      m_typeCombo         = nullptr;
    QPlainTextEdit* m_workEdit          = nullptr;
    QComboBox*      m_responsibleCombo  = nullptr;
    QDateEdit*      m_completionEdit    = nullptr;
    QCheckBox*      m_completedCheck    = nullptr;
    QDoubleSpinBox* m_costSpin          = nullptr;
    QPlainTextEdit* m_notesEdit         = nullptr;

    QString m_maintenanceId;   // пусто для новой записи
    QString m_equipmentId;     // предзаполненное оборудование
};

#endif // MAINTENANCEEDITDIALOG_H

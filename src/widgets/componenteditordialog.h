#ifndef COMPONENTEDITORDIALOG_H
#define COMPONENTEDITORDIALOG_H

#include <QDialog>
#include <QString>

class QComboBox;
class QDateEdit;
class QDoubleSpinBox;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QSpinBox;

/**
 * Диалог добавления/редактирования одной записи equipment_components.
 *
 * Тип компонента задаётся при создании и не меняется при редактировании.
 * Модель и производитель выбираются из справочников, но допускают ручной
 * ввод - новые значения автоматически добавляются в справочники при
 * сохранении.
 */
class ComponentEditorDialog : public QDialog
{
    Q_OBJECT

public:
    explicit ComponentEditorDialog(const QString &equipmentId,
                                   const QString &componentId = QString(),
                                   QWidget *parent = nullptr,
                                   const QString &initialType = QString());

    /** Идентификатор сохранённой записи (пуст, если сохранение не выполнено). */
    QString savedId() const { return m_id; }

    /** Только для смоков/диагностики: доступ к полям формы. */
    QComboBox *typeComboForDump() const { return m_type; }
    QComboBox *modelComboForDump() const { return m_model; }
    QComboBox *manufacturerComboForDump() const { return m_manufacturer; }
    QLineEdit *specEditForDump(int i) const { return m_spec[i]; }
    QLineEdit *inventoryForDump() const { return m_inventory; }
    QDoubleSpinBox *num1ForDump() const { return m_num1; }

    static QString statusTitle(const QString &status);
    static QString statusCode(int index);

private slots:
    void onTypeChanged();
    /** Выбор модели из справочника (component_models или класс-справочник
     *  dictionaries) - подтягивает производителя и характеристики. */
    void onModelActivated(int index);
    void save();

private:
    /** Значения модели из dictionaries (A/B/C/производитель) - раскладываются
     *  по своим характеристикам карточки; важнее component_models. */
    void applyDictionaryModel(const QString &typeCode, const QString &modelName);
    void setupUi();
    void applyTypeLabels();
    void loadModels(const QString &preselect = QString());
    void loadData();
    QString ensureManufacturer();
    QString ensureModel(const QString &modelName, const QString &manufacturerId);

    QString m_equipmentId;
    QString m_id;

    QComboBox       *m_type = nullptr;
    QComboBox       *m_model = nullptr;
    QComboBox       *m_manufacturer = nullptr;
    QComboBox       *m_supplier = nullptr;
    QComboBox       *m_status = nullptr;
    QLineEdit       *m_serial = nullptr;
    QLineEdit       *m_inventory = nullptr;
    QLabel          *m_inventoryLabel = nullptr;
    QSpinBox        *m_position = nullptr;
    QLineEdit       *m_spec[4] = { nullptr, nullptr, nullptr, nullptr };
    QLabel          *m_specLabel[4] = { nullptr, nullptr, nullptr, nullptr };
    QLabel          *m_num1Label = nullptr;
    QDoubleSpinBox  *m_num1 = nullptr;
    QDoubleSpinBox  *m_price = nullptr;
    QDateEdit       *m_purchaseDate = nullptr;
    QDateEdit       *m_warrantyDate = nullptr;
    QPlainTextEdit  *m_notes = nullptr;
};

#endif // COMPONENTEDITORDIALOG_H

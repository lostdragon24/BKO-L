#ifndef DISPATCHDIALOG_H
#define DISPATCHDIALOG_H

// ---------------------------------------------------------------------
// Этап 20В: отправка устройства/комплектующего на склад из карточки.
// Диалог предзаполняется из zipstore::dispatchDefaults(ForComponent)
// и по Accept создаёт или переиспользует позицию склада
// (sendEquipmentToStore / sendComponentToStore) - модель и производитель
// пополняют справочники.
// ---------------------------------------------------------------------

#include <QDialog>
#include <QVariantMap>

class QComboBox;
class QDateEdit;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QPushButton;

class DispatchToStoreDialog : public QDialog
{
    Q_OBJECT

public:
    explicit DispatchToStoreDialog(const QVariantMap &defaults,
                                   QWidget *parent = nullptr);

    /** true - позиция записана (создана или переиспользована; всё в БД). */
    bool performed() const { return m_performed; }
    int  sentItemId() const { return m_itemId; }

private slots:
    void apply();

private:
    void setupUi();
    /** Модель editable combo: дополнить списком и выбрать value. */
    void fillEditable(QComboBox *combo, const QStringList &items,
                      const QString &value);

    QVariantMap m_defaults;
    bool        m_isComponent = false;

    // Складские поля (editable combos - поведение ZIP).
    QComboBox     *m_typeCombo = nullptr;
    QComboBox     *m_manufacturerCombo = nullptr;
    QComboBox     *m_modelCombo = nullptr;
    QLineEdit     *m_partNumberEdit = nullptr;
    QLineEdit     *m_serialEdit = nullptr;
    QLineEdit     *m_capacityEdit = nullptr;
    QLineEdit     *m_interfaceEdit = nullptr;
    QLineEdit     *m_invoiceEdit = nullptr;
    QDateEdit     *m_arrivalEdit = nullptr;
    QPlainTextEdit *m_notesEdit = nullptr;
    QLabel        *m_titleLabel = nullptr;
    QPushButton   *m_okButton = nullptr;

    bool m_performed = false;
    int  m_itemId = -1;
};

#endif // DISPATCHDIALOG_H

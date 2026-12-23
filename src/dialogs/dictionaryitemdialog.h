#ifndef DICTIONARYITEMDIALOG_H
#define DICTIONARYITEMDIALOG_H

#include <QDialog>
#include <QMap>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QVariant>
#include <QVector>

QT_BEGIN_NAMESPACE
class QCheckBox;
class QComboBox;
class QDialogButtonBox;
class QDoubleSpinBox;
class QFormLayout;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QScrollArea;
class QSpinBox;
class QVBoxLayout;
class QWidget;
QT_END_NAMESPACE

/**
 * Универсальный диалог редактирования одной записи справочника.
 *
 * Поля добавляются программно, что позволяет использовать один диалог для
 * всех таблиц справочников и при этом явно задавать подписи, типы и
 * обязательность полей.
 */
class DictionaryItemDialog : public QDialog
{
    Q_OBJECT

public:
    explicit DictionaryItemDialog(QWidget *parent = nullptr);
    ~DictionaryItemDialog() override;

    void setTitle(const QString &title);
    void setInfoText(const QString &text);

    void addLineEdit(const QString &key, const QString &label,
                     const QString &value = QString(), bool required = false,
                     const QString &placeholder = QString());
    void addTextEdit(const QString &key, const QString &label,
                     const QString &value = QString(), bool required = false,
                     int height = 72);
    void addCombo(const QString &key, const QString &label,
                  const QVector<QPair<QString, QVariant>> &options,
                  const QVariant &current = QVariant(), bool required = false);
    /** Комбобокс с полем ввода: значение можно выбрать из подсказок или
     *  ввести своё (свободный текст сохраняется как есть). */
    void addComboEdit(const QString &key, const QString &label,
                      const QString &value = QString(),
                      const QStringList &suggestions = QStringList());
    void addCheckBox(const QString &key, const QString &label, bool value);
    void addSpinBox(const QString &key, const QString &label, int value,
                    int minimum = 0, int maximum = 999999,
                    const QString &specialValueText = QString());
    void addDoubleSpinBox(const QString &key, const QString &label, double value,
                          double minimum = 0.0, double maximum = 999999999.0,
                          int decimals = 2, const QString &suffix = QString());

    QVariant value(const QString &key) const;
    QString textValue(const QString &key) const;
    int intValue(const QString &key) const;
    double doubleValue(const QString &key) const;
    bool boolValue(const QString &key) const;

    /** Виджет поля по ключу. Нужен специализированным редакторам,
     *  которые связывают поля (например, выбор пользователя заполняет
     *  ФИО и e-mail мастера). */
    QWidget *field(const QString &key) const;

public slots:
    void accept() override;

private:
    void addRow(const QString &key, const QString &label, QWidget *widget,
                bool required);
    void removeAllRows();
    bool validateRequired();

    QVBoxLayout *m_mainLayout = nullptr;
    QLabel *m_titleLabel = nullptr;
    QLabel *m_infoLabel = nullptr;
    QScrollArea *m_scrollArea = nullptr;
    QFormLayout *m_formLayout = nullptr;
    QDialogButtonBox *m_buttonBox = nullptr;

    QMap<QString, QWidget *> m_widgets;
    QMap<QString, QString> m_labels;
    QSet<QString> m_required;
};

#endif // DICTIONARYITEMDIALOG_H

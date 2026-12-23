#include "dictionaryitemdialog.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFont>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QSpinBox>
#include <QVBoxLayout>

DictionaryItemDialog::DictionaryItemDialog(QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(QStringLiteral("Запись справочника"));
    resize(560, 620);

    m_mainLayout = new QVBoxLayout(this);
    m_mainLayout->setContentsMargins(12, 12, 12, 12);
    m_mainLayout->setSpacing(8);

    m_titleLabel = new QLabel(this);
    QFont titleFont = m_titleLabel->font();
    titleFont.setPointSize(titleFont.pointSize() + 3);
    titleFont.setBold(true);
    m_titleLabel->setFont(titleFont);
    m_titleLabel->setText(QStringLiteral("Редактирование записи"));
    m_mainLayout->addWidget(m_titleLabel);

    m_infoLabel = new QLabel(this);
    m_infoLabel->setWordWrap(true);
    m_infoLabel->setStyleSheet(QStringLiteral("color: #555;"));
    m_infoLabel->hide();
    m_mainLayout->addWidget(m_infoLabel);

    m_scrollArea = new QScrollArea(this);
    m_scrollArea->setWidgetResizable(true);
    m_scrollArea->setFrameShape(QFrame::NoFrame);
    m_scrollArea->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);

    QWidget *formHost = new QWidget(m_scrollArea);
    m_formLayout = new QFormLayout(formHost);
    m_formLayout->setContentsMargins(2, 2, 8, 2);
    m_formLayout->setHorizontalSpacing(12);
    m_formLayout->setVerticalSpacing(9);
    m_formLayout->setLabelAlignment(Qt::AlignRight | Qt::AlignVCenter);
    m_formLayout->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    m_scrollArea->setWidget(formHost);
    m_mainLayout->addWidget(m_scrollArea, 1);

    m_buttonBox = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    m_buttonBox->button(QDialogButtonBox::Ok)->setText(QStringLiteral("Сохранить"));
    m_buttonBox->button(QDialogButtonBox::Cancel)->setText(QStringLiteral("Отмена"));
    m_mainLayout->addWidget(m_buttonBox);

    connect(m_buttonBox, &QDialogButtonBox::accepted, this, &DictionaryItemDialog::accept);
    connect(m_buttonBox, &QDialogButtonBox::rejected, this, &QDialog::reject);
}

DictionaryItemDialog::~DictionaryItemDialog() = default;

void DictionaryItemDialog::setTitle(const QString &title)
{
    m_titleLabel->setText(title);
    setWindowTitle(title);
}

void DictionaryItemDialog::setInfoText(const QString &text)
{
    m_infoLabel->setText(text);
    m_infoLabel->setVisible(!text.trimmed().isEmpty());
}

void DictionaryItemDialog::addRow(const QString &key, const QString &label,
                                  QWidget *widget, bool required)
{
    if (!widget)
        return;

    widget->setParent(m_formLayout->parentWidget());
    m_formLayout->addRow(label.isEmpty() ? QString() : label + QStringLiteral(":"), widget);
    m_widgets.insert(key, widget);
    m_labels.insert(key, label);
    if (required)
        m_required.insert(key);
    else
        m_required.remove(key);
}

void DictionaryItemDialog::addLineEdit(const QString &key, const QString &label,
                                       const QString &value, bool required,
                                       const QString &placeholder)
{
    QLineEdit *edit = new QLineEdit;
    edit->setText(value);
    if (!placeholder.isEmpty())
        edit->setPlaceholderText(placeholder);
    addRow(key, label, edit, required);
}

void DictionaryItemDialog::addTextEdit(const QString &key, const QString &label,
                                       const QString &value, bool required,
                                       int height)
{
    QPlainTextEdit *edit = new QPlainTextEdit;
    edit->setPlainText(value);
    edit->setFixedHeight(height);
    edit->setTabChangesFocus(true);
    addRow(key, label, edit, required);
}

void DictionaryItemDialog::addCombo(const QString &key, const QString &label,
                                    const QVector<QPair<QString, QVariant>> &options,
                                    const QVariant &current, bool required)
{
    QComboBox *combo = new QComboBox;
    combo->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    combo->setMinimumContentsLength(24);

    for (const auto &option : options)
        combo->addItem(option.first, option.second);

    int index = -1;
    if (current.isValid()) {
        for (int i = 0; i < options.size(); ++i) {
            if (options.at(i).second == current) {
                index = i;
                break;
            }
        }
    }

    if (index < 0 && current.isValid() && !current.toString().isEmpty()) {
        // Сохраняем висящую ссылку, если связанная запись была удалена.
        combo->addItem(QStringLiteral("- неизвестно (%1) -").arg(current.toString()),
                       current);
        index = combo->count() - 1;
    }

    if (index >= 0)
        combo->setCurrentIndex(index);
    else if (combo->count() > 0)
        combo->setCurrentIndex(0);

    addRow(key, label, combo, required);
}

void DictionaryItemDialog::addComboEdit(const QString &key, const QString &label,
                                        const QString &value,
                                        const QStringList &suggestions)
{
    QComboBox *combo = new QComboBox;
    combo->setEditable(true);
    combo->setInsertPolicy(QComboBox::NoInsert);
    combo->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    combo->setMinimumContentsLength(24);
    for (const QString &item : suggestions) {
        const QString trimmed = item.trimmed();
        if (!trimmed.isEmpty() && combo->findText(trimmed, Qt::MatchFixedString) < 0)
            combo->addItem(trimmed);
    }
    // Снимаем возможный автовыбор первого пункта: у новой записи поле
    // должно быть пустым, а своё значение - сохраняться как есть.
    combo->setCurrentIndex(-1);
    combo->setEditText(value);
    addRow(key, label, combo, false);
}

void DictionaryItemDialog::addCheckBox(const QString &key, const QString &label, bool value)
{
    QCheckBox *check = new QCheckBox(QStringLiteral("Да"));
    check->setChecked(value);
    addRow(key, label, check, false);
}

void DictionaryItemDialog::addSpinBox(const QString &key, const QString &label,
                                      int value, int minimum, int maximum,
                                      const QString &specialValueText)
{
    QSpinBox *spin = new QSpinBox;
    spin->setRange(minimum, maximum);
    if (!specialValueText.isEmpty())
        spin->setSpecialValueText(specialValueText);
    spin->setValue(value);
    addRow(key, label, spin, false);
}

void DictionaryItemDialog::addDoubleSpinBox(const QString &key, const QString &label,
                                            double value, double minimum,
                                            double maximum, int decimals,
                                            const QString &suffix)
{
    QDoubleSpinBox *spin = new QDoubleSpinBox;
    spin->setRange(minimum, maximum);
    spin->setDecimals(decimals);
    if (!suffix.isEmpty())
        spin->setSuffix(suffix);
    spin->setValue(value);
    addRow(key, label, spin, false);
}

QVariant DictionaryItemDialog::value(const QString &key) const
{
    QWidget *widget = m_widgets.value(key, nullptr);
    if (!widget)
        return QVariant();

    if (auto *edit = qobject_cast<QLineEdit *>(widget))
        return edit->text().trimmed();
    if (auto *edit = qobject_cast<QPlainTextEdit *>(widget))
        return edit->toPlainText().trimmed();
    if (auto *combo = qobject_cast<QComboBox *>(widget)) {
        // Редактируемое комбо - свободный текст (подсказки не навязываются).
        if (combo->isEditable())
            return combo->currentText().trimmed();
        return combo->currentData();
    }
    if (auto *check = qobject_cast<QCheckBox *>(widget))
        return check->isChecked();
    if (auto *spin = qobject_cast<QSpinBox *>(widget))
        return spin->value();
    if (auto *spin = qobject_cast<QDoubleSpinBox *>(widget))
        return spin->value();
    return QVariant();
}

QString DictionaryItemDialog::textValue(const QString &key) const
{
    return value(key).toString();
}

int DictionaryItemDialog::intValue(const QString &key) const
{
    return value(key).toInt();
}

double DictionaryItemDialog::doubleValue(const QString &key) const
{
    return value(key).toDouble();
}

bool DictionaryItemDialog::boolValue(const QString &key) const
{
    return value(key).toBool();
}

QWidget *DictionaryItemDialog::field(const QString &key) const
{
    return m_widgets.value(key, nullptr);
}

bool DictionaryItemDialog::validateRequired()
{
    for (const QString &key : m_required) {
        QWidget *widget = m_widgets.value(key, nullptr);
        if (!widget)
            continue;

        bool empty = false;
        if (auto *edit = qobject_cast<QLineEdit *>(widget))
            empty = edit->text().trimmed().isEmpty();
        else if (auto *edit = qobject_cast<QPlainTextEdit *>(widget))
            empty = edit->toPlainText().trimmed().isEmpty();
        else if (auto *combo = qobject_cast<QComboBox *>(widget))
            empty = combo->isEditable()
                        ? combo->currentText().trimmed().isEmpty()
                        : combo->currentData().toString().trimmed().isEmpty();

        if (empty) {
            const QString label = m_labels.value(key, key);
            QMessageBox::warning(this, QStringLiteral("Проверка данных"),
                                 QStringLiteral("Заполните обязательное поле <b>%1</b>.").arg(label));
            widget->setFocus();
            return false;
        }
    }
    return true;
}

void DictionaryItemDialog::accept()
{
    if (!validateRequired())
        return;
    QDialog::accept();
}

void DictionaryItemDialog::removeAllRows()
{
    while (m_formLayout->rowCount() > 0)
        m_formLayout->removeRow(0);
    m_widgets.clear();
    m_labels.clear();
    m_required.clear();
}

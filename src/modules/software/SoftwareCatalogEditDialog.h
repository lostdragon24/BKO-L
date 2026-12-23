#ifndef SOFTWARECATALOGEDITDIALOG_H
#define SOFTWARECATALOGEDITDIALOG_H

#include <QDialog>
#include <QString>

class QLineEdit;
class QComboBox;
class QPlainTextEdit;

/**
 * Диалог добавления/редактирования записи каталога ПО (software_catalog).
 * Пустой id означает создание новой записи.
 */
class SoftwareCatalogEditDialog : public QDialog
{
    Q_OBJECT

public:
    explicit SoftwareCatalogEditDialog(QWidget *parent = nullptr, const QString &id = QString());

    QString id() const { return m_id; }

private slots:
    void save();

private:
    void setupUi();
    void load();

    QString m_id;
    QLineEdit *m_name = nullptr;
    QLineEdit *m_publisher = nullptr;
    QLineEdit *m_version = nullptr;
    QComboBox *m_licenseType = nullptr;
    QPlainTextEdit *m_notes = nullptr;
};

#endif // SOFTWARECATALOGEDITDIALOG_H

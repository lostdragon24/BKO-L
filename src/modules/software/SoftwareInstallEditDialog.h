#ifndef SOFTWAREINSTALLEDITDIALOG_H
#define SOFTWAREINSTALLEDITDIALOG_H

#include <QDialog>
#include <QString>

class QComboBox;
class QLineEdit;
class QDateEdit;
class QPlainTextEdit;

/**
 * Диалог добавления/редактирования записи об установленном ПО
 * (software_installations). Пустой id означает создание новой записи.
 */
class SoftwareInstallEditDialog : public QDialog
{
    Q_OBJECT

public:
    explicit SoftwareInstallEditDialog(QWidget *parent = nullptr, const QString &id = QString());

    QString id() const { return m_id; }

private slots:
    void onSoftwareChanged();
    void save();

private:
    void setupUi();
    void loadEquipment();
    void loadCatalog();
    void load();

    QString m_id;

    QComboBox *m_equipment = nullptr;
    QComboBox *m_software = nullptr;
    QLineEdit *m_softwareName = nullptr;
    QLineEdit *m_licenseKey = nullptr;
    QComboBox *m_licenseType = nullptr;
    QDateEdit *m_installDate = nullptr;
    QDateEdit *m_expireDate = nullptr;
    QLineEdit *m_publisher = nullptr;
    QPlainTextEdit *m_notes = nullptr;
};

#endif // SOFTWAREINSTALLEDITDIALOG_H

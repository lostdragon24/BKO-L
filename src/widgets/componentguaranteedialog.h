#ifndef COMPONENTGUARANTEEDIALOG_H
#define COMPONENTGUARANTEEDIALOG_H

// Диалог Гарантия компонентов - аналог legacy frmGarCPL (спека §26):
// по каждому комплектующему оборудования (таблица equipment_components)
// отдельно задаются даты начала/окончания гарантии и поставщик
// (таблица guarantees, ключ component_id). Системная гарантия на
// оборудование целиком остаётся на вкладке Гарантия.

#include <QDialog>
#include <QString>

class QLabel;
class QPushButton;
class QTableWidget;

class ComponentGuaranteeDialog : public QDialog
{
    Q_OBJECT

public:
    explicit ComponentGuaranteeDialog(const QString &equipmentId,
                                      QWidget *parent = nullptr);

    /** Перечитать компоненты и их гарантии. */
    void loadData();

private slots:
    void editComponentGuarantee();
    void removeComponentGuarantee();

private:
    void setupUi();
    QString selectedComponentId() const;
    bool requireEditPermission();

    QString m_equipmentId;

    QLabel       *m_contextLabel = nullptr;
    QTableWidget *m_table = nullptr;
    QPushButton  *m_editButton = nullptr;
    QPushButton  *m_removeButton = nullptr;
};

#endif // COMPONENTGUARANTEEDIALOG_H

#ifndef PRINTEROIDDIALOG_H
#define PRINTEROIDDIALOG_H

// Редактор пользовательских OID-правил печатающего устройства.
// Нужен для принтеров/МФУ, которые не отдают стандартный Printer MIB:
// каждое правило сопоставляет OID с названием и типом расходника,
// отдельное правило может задавать счётчик страниц.

#include "modules/printerstatus/printersnmp.h"

#include <QDialog>
#include <QString>

class QLabel;
class QTableWidget;

class PrinterOidDialog : public QDialog
{
    Q_OBJECT

public:
    explicit PrinterOidDialog(const QString &equipmentId,
                              QWidget *parent = nullptr);

private slots:
    void addRule();
    void removeSelected();
    void saveRules();

private:
    void setupUi();
    void loadRules();
    void addRuleRow(const PrinterOidRule &rule);
    PrinterOidRule ruleAt(int row) const;

    QString       m_equipmentId;
    QLabel       *m_contextLabel = nullptr;
    QTableWidget *m_table = nullptr;
};

#endif // PRINTEROIDDIALOG_H

#ifndef PORTMAPDIALOG_H
#define PORTMAPDIALOG_H

// Карта портов коммутатора: занятые и свободные номера портов.
// Порты берутся из кабельного журнала (cable_journal.commutator_port).

#include <QDialog>
#include <QString>

class QLabel;
class QPushButton;
class QTableWidget;

class PortMapDialog : public QDialog
{
    Q_OBJECT

public:
    explicit PortMapDialog(QWidget *parent = nullptr,
                           const QString &commutatorId = QString(),
                           const QString &commutatorTitle = QString());

private slots:
    void loadData();
    void print();

private:
    void setupUi();
    QString buildHtml() const;

    QString m_commutatorId;
    QString m_commutatorTitle;

    QTableWidget *m_table    = nullptr;
    QLabel       *m_summary  = nullptr;
    QPushButton  *m_btnPrint = nullptr;

    int m_totalPorts = 0;
    int m_usedPorts  = 0;
};

#endif // PORTMAPDIALOG_H

#ifndef NETWORKSCANDIALOG_H
#define NETWORKSCANDIALOG_H

// UI модуля опроса диапазона сети.
//
// Диалог показывает результаты сканирования, сопоставляет их с карточками
// equipment/network_interfaces по IP, MAC и сетевому имени и позволяет
// вручную добавить новые узлы или игнорировать их. Добавление создаёт
// обычную карточку техники + сетевой интерфейс, чтобы её можно было
// дальше редактировать штатными средствами.

#include <QDialog>
#include <QHash>
#include <QVector>

#include "networkscanner.h"

class QCheckBox;
class QCloseEvent;
class QLabel;
class QLineEdit;
class QProgressBar;
class QPushButton;
class QSpinBox;
class QTableWidget;
class QThread;

class NetworkScanDialog : public QDialog
{
    Q_OBJECT

public:
    explicit NetworkScanDialog(QWidget *parent = nullptr);
    ~NetworkScanDialog() override;

signals:
    void startRequested(const NetworkScanner::Options &options);

private slots:
    void startScan();
    void stopScan();
    void onStageChanged(const QString &stage);
    void onProgressChanged(int done, int total);
    void onHostDiscovered(const NetworkScanner::Host &host);
    void onHostUpdated(const NetworkScanner::Host &host);
    void onScanFinished(int found, const QString &error);
    void addSelected();
    void ignoreSelected();
    void selectAllNew();
    void clearSelection();
    void updateButtons();

protected:
    void closeEvent(QCloseEvent *event) override;

private:
    struct RowInfo {
        NetworkScanner::Host host;
        QString existingId;
        QString existingLabel;
        QString status; // Новое / В базе / Добавлено / Игнорировано
        bool added = false;
        bool ignored = false;
    };

    void setupUi();
    void prefillRange();
    void resetResults();
    void addHostRow(const NetworkScanner::Host &host);
    void updateHostRow(const NetworkScanner::Host &host);
    void refreshRow(int row);
    int rowForIp(const QString &ip) const;
    QString findExisting(const NetworkScanner::Host &host, QString *label) const;
    bool addHostToDatabase(const NetworkScanner::Host &host, QString *error);
    QString typeIdForHost(const NetworkScanner::Host &host) const;
    QString manufacturerIdFor(const QString &name) const;
    bool isRowChecked(int row) const;
    void setRowChecked(int row, bool checked);
    int checkedNewCount() const;
    void setScanning(bool scanning);

    QLineEdit *m_startEdit = nullptr;
    QLineEdit *m_endEdit = nullptr;
    QLineEdit *m_communityEdit = nullptr;
    QSpinBox *m_timeoutSpin = nullptr;
    QCheckBox *m_serviceCheck = nullptr;
    QCheckBox *m_snmpCheck = nullptr;
    QPushButton *m_scanButton = nullptr;
    QPushButton *m_stopButton = nullptr;
    QPushButton *m_addButton = nullptr;
    QPushButton *m_ignoreButton = nullptr;
    QPushButton *m_selectAllButton = nullptr;
    QPushButton *m_clearButton = nullptr;
    QPushButton *m_closeButton = nullptr;
    QProgressBar *m_progress = nullptr;
    QLabel *m_statusLabel = nullptr;
    QTableWidget *m_table = nullptr;
    QThread *m_thread = nullptr;
    NetworkScanner *m_scanner = nullptr;
    QVector<RowInfo> m_rows;
    QHash<QString, int> m_rowByIp;
    bool m_scanning = false;
};

#endif // NETWORKSCANDIALOG_H

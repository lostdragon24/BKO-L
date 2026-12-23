#ifndef CARTRIDGESDIALOG_H
#define CARTRIDGESDIALOG_H

// Модуль учёта картриджей (аналог legacy-форм frmCartr/frmCartr2/frmCRT3).
// Вкладки: Картриджи, Заправки, Перемещения, Отчёты.

#include <QDialog>
#include <QString>
#include <QVariantList>

class QTabWidget;
class QTableWidget;
class QLineEdit;
class QComboBox;
class QLabel;
class QDateEdit;
class QCheckBox;

class CartridgesDialog : public QDialog
{
    Q_OBJECT

public:
    explicit CartridgesDialog(QWidget *parent = nullptr);

private slots:
    // Загрузка данных по вкладкам
    void loadCartridges();
    void loadRefills();
    void loadMovements();
    void reloadAll();

    // Вкладка 'Картриджи'
    void addCartridge();
    void editCartridge();
    void deleteCartridge();
    void assignCartridge();
    void detachCartridge();

    // Вкладка 'Заправки'
    void addRefill();
    void editRefill();
    void deleteRefill();
    void printRefillAct();

    // Вкладка 'Перемещения'
    void addMovement();
    void editMovement();
    void deleteMovement();

    // Вкладка 'Отчёты'
    void runReportCosts();
    void runReportStock();
    void runReportDue();
    void runReportNonRefillable();

    // Экспорт активной вкладки / отчёта в CSV
    void exportActiveTab();
    void exportReport();

private:
    void buildUi();
    QWidget *buildCartridgesTab();
    QWidget *buildRefillsTab();
    QWidget *buildMovementsTab();
    QWidget *buildReportsTab();

    // Вернуть id выделенной записи (хранится в UserRole первого столбца).
    QString selectedId(QTableWidget *table) const;

    // Экспорт произвольной таблицы в CSV (';', UTF-8 с BOM).
    void exportTable(QTableWidget *table, const QString &suggestedName);

    // Выполнить SQL отчёта и заполнить таблицу отчётов.
    void runReport(const QString &sql, const QVariantList &bindings, const QString &title);

    // Печать HTML-документа через предварительный просмотр.
    void printHtml(const QString &html, const QString &title);

    // Открыть диалог выбора техники; вернуть её id (пустая строка - отмена).
    QString pickEquipment();

    QTabWidget   *m_tabs        = nullptr;

    QTableWidget *m_cartTable   = nullptr;
    QLineEdit    *m_cartSearch  = nullptr;
    QComboBox    *m_cartStatus  = nullptr;
    QComboBox    *m_cartManuf   = nullptr;

    QTableWidget *m_refillTable = nullptr;
    QCheckBox    *m_refillPeriod= nullptr;
    QDateEdit    *m_refillFrom  = nullptr;
    QDateEdit    *m_refillTo    = nullptr;
    QLabel       *m_refillTotal = nullptr;

    QTableWidget *m_moveTable   = nullptr;

    QTableWidget *m_reportTable = nullptr;
    QDateEdit    *m_reportFrom  = nullptr;
    QDateEdit    *m_reportTo    = nullptr;
    QLabel       *m_reportTitle = nullptr;
    QString       m_reportName;
    QString       m_reportWhere = QStringLiteral("1=1");

    // Данные текущего отчёта для печати/экспорта.
    QString       m_lastReportTitle;
};

#endif // CARTRIDGESDIALOG_H

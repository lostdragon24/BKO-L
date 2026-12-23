#pragma once
// ---------------------------------------------------------------
// Этап 12Б: диалог пакетного импорта ini-отчётов AIDA64/Everest.
//
// Каталог -> сканирование *.ini (рекурсивно, глубина 2) ->
// разбор каждого (AidaImport::parse) -> таблица с чекбоксами ->
// пакетный импорт: обновление существующей техники (матч по
// серийнику / сетевому имени / псевдониму) и создание новых
// (AidaImport::apply / createFrom), отчёт по счётчикам.
// ---------------------------------------------------------------

#include <QDialog>
#include <QHash>
#include <QList>
#include <QStringList>

#include "aidaini.h"

class QLineEdit;
class QPushButton;
class QTableWidget;
class QRadioButton;
class QComboBox;
class QLabel;

class AidaImportDialog : public QDialog
{
    Q_OBJECT

public:
    explicit AidaImportDialog(QWidget *parent = nullptr);

    /** Было ли реальное изменение (для обновления дерева в MainWindow). */
    bool importPerformed() const { return m_importPerformed; }

private:
    enum Mode {
        UpdateExisting = 0,   // 1 только обновление распознанных
        CreateOnly     = 1,   // 2 только создание нераспознанных
        Both           = 2    // 3 обновить + создать
    };

    /** Строка результата сканирования. */
    struct ScanRow {
        QString path;
        bool parsed = false;
        QString error;
        AidaImport::Snapshot snapshot;
    };

    void buildUi();
    void loadLocations();
    void browseDirectory();
    QStringList findIniFiles(const QString &dir, int depth) const;
    void doScan();
    void doImport();

    QLineEdit *m_dirEdit = nullptr;
    QPushButton *m_browseBtn = nullptr;
    QPushButton *m_scanBtn = nullptr;
    QTableWidget *m_table = nullptr;
    QRadioButton *m_modeUpdate = nullptr;
    QRadioButton *m_modeCreate = nullptr;
    QRadioButton *m_modeBoth = nullptr;
    QComboBox *m_locationCombo = nullptr;
    QPushButton *m_importBtn = nullptr;
    QLabel *m_statusLabel = nullptr;

    QHash<QString, ScanRow> m_rows;   // по абсолютному пути
    bool m_importPerformed = false;
};

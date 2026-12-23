#include "bkoimportdialog.h"
#include "bkoimporter.h"

#include "database/databasemanager.h"

#include <QApplication>
#include <QCheckBox>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QProgressBar>
#include <QPushButton>
#include <QTableWidget>
#include <QTextEdit>
#include <QVBoxLayout>
#include <QFormLayout>
#include <QGroupBox>
#include <QDebug>

BkoImportDialog::BkoImportDialog(QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(QStringLiteral("Импорт из BKO"));
    resize(820, 700);
    buildUi();
}

BkoImportDialog::~BkoImportDialog() = default;

QString BkoImportDialog::sourcePath() const
{
    return m_pathEdit ? m_pathEdit->text().trimmed() : QString();
}

void BkoImportDialog::buildUi()
{
    auto *main = new QVBoxLayout(this);

    auto *hint = new QLabel(
        QStringLiteral(
            "<b>Импорт данных из старой программы BKO.</b><br>"
            "Поддерживаются SQL-дамп MySQL (например, <code>struktura_bko.sql</code>) "
            "и файл SQLite с таблицами BKO (<code>kompy</code>, <code>SPR_*</code>, "
            "<code>dvig</code>, <code>Remont</code>).<br>"
            "Импорт можно запускать повторно: уже перенесённые записи пропускаются."),
        this);
    hint->setWordWrap(true);
    main->addWidget(hint);

    auto *fileRow = new QHBoxLayout();
    m_pathEdit = new QLineEdit(this);
    m_pathEdit->setPlaceholderText(QStringLiteral("Путь к файлу базы BKO…"));
    m_browseBtn = new QPushButton(QStringLiteral("Обзор…"), this);
    m_openBtn = new QPushButton(QStringLiteral("Проверить"), this);
    m_openBtn->setEnabled(false);
    fileRow->addWidget(m_pathEdit, 1);
    fileRow->addWidget(m_browseBtn);
    fileRow->addWidget(m_openBtn);
    main->addLayout(fileRow);

    m_sourceLabel = new QLabel(QStringLiteral("Источник не выбран"), this);
    m_sourceLabel->setWordWrap(true);
    main->addWidget(m_sourceLabel);

    m_tablesTable = new QTableWidget(this);
    m_tablesTable->setColumnCount(3);
    m_tablesTable->setHorizontalHeaderLabels(
        {QStringLiteral("Таблица BKO"), QStringLiteral("Строк"), QStringLiteral("Будет использована")});
    m_tablesTable->horizontalHeader()->setStretchLastSection(true);
    m_tablesTable->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_tablesTable->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    m_tablesTable->verticalHeader()->setVisible(false);
    m_tablesTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_tablesTable->setSelectionMode(QAbstractItemView::NoSelection);
    m_tablesTable->setMaximumHeight(220);
    main->addWidget(m_tablesTable);

    auto *optionsBox = new QGroupBox(QStringLiteral("Что импортировать"), this);
    auto *options = new QFormLayout(optionsBox);
    m_directoriesCheck = new QCheckBox(QStringLiteral("Здания, этажи, кабинеты, МОЛ, производители, справочники"), optionsBox);
    m_equipmentCheck = new QCheckBox(QStringLiteral("Техника (kompy)"), optionsBox);
    m_componentsCheck = new QCheckBox(QStringLiteral("Комплектующие и сетевые интерфейсы"), optionsBox);
    m_movementsCheck = new QCheckBox(QStringLiteral("История перемещений (dvig)"), optionsBox);
    m_repairsCheck = new QCheckBox(QStringLiteral("Ремонты и заявки (Remont)"), optionsBox);
    m_cartridgesCheck = new QCheckBox(QStringLiteral("Картриджи, заправки и перемещения"), optionsBox);
    m_softwareCheck = new QCheckBox(QStringLiteral("Установленное ПО (SOFT_INSTALL)"), optionsBox);
    m_warehouseCheck = new QCheckBox(QStringLiteral("Склад (Sclad)"), optionsBox);
    // Этап 9А: дозаполнение legacy-таблиц BKO.
    m_usersCheck = new QCheckBox(QStringLiteral("Пользователи ПК (USER_COMP)"), optionsBox);
    m_notesCheck = new QCheckBox(QStringLiteral("Заметки (Zametki / ZAM_OTD)"), optionsBox);
    m_guaranteesCheck = new QCheckBox(QStringLiteral("Гарантии (Garantia_sis)"), optionsBox);
    m_componentWarrantyCheck = new QCheckBox(
        QStringLiteral("Гарантии по компонентам (garant_comp)"), optionsBox);
    m_netPortsCheck = new QCheckBox(QStringLiteral("Сетевые порты (net_port)"), optionsBox);
    m_repairEventsCheck = new QCheckBox(QStringLiteral("Реакции на заявки (remonty_plus)"), optionsBox);
    m_cableCheck = new QCheckBox(QStringLiteral("Журнал СКС (TBL_NET_MAG)"), optionsBox);
    m_pprCheck = new QCheckBox(QStringLiteral("Планы ППР (TBL_PPR)"), optionsBox);

    for (QCheckBox *cb : {m_directoriesCheck, m_equipmentCheck, m_componentsCheck,
                          m_movementsCheck, m_repairsCheck, m_cartridgesCheck,
                          m_softwareCheck, m_warehouseCheck,
                          m_usersCheck, m_notesCheck, m_guaranteesCheck,
                          m_componentWarrantyCheck,
                          m_netPortsCheck, m_repairEventsCheck, m_cableCheck,
                          m_pprCheck})
        cb->setChecked(true);

    m_encodingCheck = new QCheckBox(
        QStringLiteral("Исправлять кодировку Windows-1251 в старых SQL-дампах"), optionsBox);
    m_encodingCheck->setChecked(true);
    m_encodingCheck->setToolTip(
        QStringLiteral("Старые дампы BKO часто содержат русский текст, "
                       "прочитанный как Latin-1. Включите, если после импорта "
                       "видны строки вида Îëèìïèàäà."));

    options->addRow(m_directoriesCheck);
    options->addRow(m_equipmentCheck);
    options->addRow(m_componentsCheck);
    options->addRow(m_movementsCheck);
    options->addRow(m_repairsCheck);
    options->addRow(m_cartridgesCheck);
    options->addRow(m_softwareCheck);
    options->addRow(m_warehouseCheck);
    options->addRow(m_usersCheck);
    options->addRow(m_notesCheck);
    options->addRow(m_guaranteesCheck);
    options->addRow(m_componentWarrantyCheck);
    options->addRow(m_netPortsCheck);
    options->addRow(m_repairEventsCheck);
    options->addRow(m_cableCheck);
    options->addRow(m_pprCheck);
    options->addRow(m_encodingCheck);
    main->addWidget(optionsBox);

    m_progress = new QProgressBar(this);
    m_progress->setRange(0, 100);
    m_progress->setValue(0);
    main->addWidget(m_progress);

    m_log = new QTextEdit(this);
    m_log->setReadOnly(true);
    m_log->setPlaceholderText(QStringLiteral("Журнал импорта"));
    main->addWidget(m_log, 1);

    auto *buttons = new QHBoxLayout();
    buttons->addStretch(1);
    m_importBtn = new QPushButton(QStringLiteral("Импортировать"), this);
    m_importBtn->setEnabled(false);
    m_importBtn->setDefault(true);
    m_closeBtn = new QPushButton(QStringLiteral("Закрыть"), this);
    buttons->addWidget(m_importBtn);
    buttons->addWidget(m_closeBtn);
    main->addLayout(buttons);

    connect(m_browseBtn, &QPushButton::clicked, this, &BkoImportDialog::browse);
    connect(m_openBtn, &QPushButton::clicked, this, &BkoImportDialog::openSource);
    connect(m_pathEdit, &QLineEdit::textChanged, this, &BkoImportDialog::updateImportButton);
    connect(m_pathEdit, &QLineEdit::returnPressed, this, &BkoImportDialog::openSource);
    connect(m_importBtn, &QPushButton::clicked, this, &BkoImportDialog::runImport);
    connect(m_closeBtn, &QPushButton::clicked, this, &QDialog::accept);
}

void BkoImportDialog::browse()
{
    const QString path = QFileDialog::getOpenFileName(
        this, QStringLiteral("Выберите файл базы BKO"), QString(),
        QStringLiteral("Базы BKO (*.sql *.db *.sqlite *.sqlite3 *.mdb);;"
                       "SQL-дампы (*.sql);;SQLite (*.db *.sqlite *.sqlite3);;Все файлы (*)"));
    if (path.isEmpty())
        return;
    m_pathEdit->setText(path);
    openSource();
}

void BkoImportDialog::openSource()
{
    const QString path = sourcePath();
    if (path.isEmpty()) {
        QMessageBox::information(this, QStringLiteral("Импорт BKO"),
                                 QStringLiteral("Сначала выберите файл."));
        return;
    }
    if (!QFileInfo::exists(path)) {
        QMessageBox::warning(this, QStringLiteral("Импорт BKO"),
                             QStringLiteral("Файл не найден:\n%1").arg(path));
        return;
    }

    setBusy(true);
    m_log->clear();
    m_source.reset();
    m_tablesTable->setRowCount(0);
    m_sourceLabel->setText(QStringLiteral("Чтение источника…"));
    QApplication::processEvents();

    QString error;
    auto source = BkoSource::open(path, &error);
    if (!source) {
        setBusy(false);
        m_sourceLabel->setText(QStringLiteral("Не удалось открыть источник"));
        QMessageBox::warning(this, QStringLiteral("Импорт BKO"),
                             QStringLiteral("Не удалось прочитать файл:\n%1\n\n%2")
                                 .arg(path, error));
        updateImportButton();
        return;
    }

    m_source = std::shared_ptr<BkoSource>(source.release());
    showSourceInfo();
    setBusy(false);
    updateImportButton();
}

void BkoImportDialog::showSourceInfo()
{
    if (!m_source)
        return;

    m_sourceLabel->setText(
        QStringLiteral("Источник: <b>%1</b><br>Формат: %2")
            .arg(sourcePath().toHtmlEscaped(), m_source->kind().toHtmlEscaped()));

    const QStringList names = m_source->tableNames();
    m_tablesTable->setRowCount(names.size());

    int row = 0;
    for (const QString &name : names) {
        const int count = m_source->rowCount(name);
        auto *nameItem = new QTableWidgetItem(name);
        auto *countItem = new QTableWidgetItem(QString::number(count));
        countItem->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);

        const QString lower = name.toLower();
        QString purpose;
        if (lower == "kompy")
            purpose = QStringLiteral("Техника");
        else if (lower == "dvig")
            purpose = QStringLiteral("Перемещения");
        else if (lower == "remont")
            purpose = QStringLiteral("Ремонты");
        else if (lower.startsWith("cartridg"))
            purpose = QStringLiteral("Картриджи");
        else if (lower == "soft_install")
            purpose = QStringLiteral("Программное обеспечение");
        else if (lower == "sclad")
            purpose = QStringLiteral("Склад");
        else if (lower == "user_comp")
            purpose = QStringLiteral("Пользователи ПК");
        else if (lower == "zametki" || lower == "zam_otd")
            purpose = QStringLiteral("Заметки");
        else if (lower == "garantia_sis" || lower == "garant_comp")
            purpose = QStringLiteral("Гарантии");
        else if (lower == "net_port")
            purpose = QStringLiteral("Сетевые порты");
        else if (lower == "remonty_plus")
            purpose = QStringLiteral("Реакции на заявки");
        else if (lower == "tbl_net_mag")
            purpose = QStringLiteral("Журнал СКС");
        else if (lower == "tbl_ppr")
            purpose = QStringLiteral("Планы ППР");
        else if (lower == "ses_pass" || lower == "otd_o")
            purpose = QStringLiteral("Данные объекта");
        else if (lower.startsWith("spr_"))
            purpose = QStringLiteral("Справочник");
        else
            purpose = QStringLiteral("-");

        m_tablesTable->setItem(row, 0, nameItem);
        m_tablesTable->setItem(row, 1, countItem);
        m_tablesTable->setItem(row, 2, new QTableWidgetItem(purpose));
        ++row;
    }

    m_log->append(QStringLiteral("Открыт источник: %1").arg(sourcePath()));
    m_log->append(QStringLiteral("Таблиц: %1").arg(names.size()));

    if (!m_source->hasTable("kompy"))
        m_log->append(QStringLiteral("Внимание: таблица kompy не найдена - техника не будет импортирована."));
}

void BkoImportDialog::updateImportButton()
{
    const bool ready = m_source && !m_pathEdit->text().trimmed().isEmpty();
    m_importBtn->setEnabled(ready);
    m_openBtn->setEnabled(!m_pathEdit->text().trimmed().isEmpty());
}

void BkoImportDialog::setBusy(bool busy)
{
    m_openBtn->setEnabled(!busy && !m_pathEdit->text().trimmed().isEmpty());
    m_browseBtn->setEnabled(!busy);
    m_importBtn->setEnabled(!busy && m_source != nullptr);
    m_progress->setRange(0, busy ? 0 : 100);
    if (!busy)
        m_progress->setValue(0);
    if (busy)
        QApplication::setOverrideCursor(Qt::WaitCursor);
    else
        QApplication::restoreOverrideCursor();
}

void BkoImportDialog::runImport()
{
    if (!m_source) {
        QMessageBox::warning(this, QStringLiteral("Импорт BKO"),
                             QStringLiteral("Сначала откройте источник."));
        return;
    }

    BkoImportOptions options;
    options.directories = m_directoriesCheck->isChecked();
    options.equipment = m_equipmentCheck->isChecked();
    options.components = m_componentsCheck->isChecked();
    options.movements = m_movementsCheck->isChecked();
    options.repairs = m_repairsCheck->isChecked();
    options.cartridges = m_cartridgesCheck->isChecked();
    options.software = m_softwareCheck->isChecked();
    options.warehouse = m_warehouseCheck->isChecked();
    options.pcUsers = m_usersCheck->isChecked();
    options.notes = m_notesCheck->isChecked();
    options.guarantees = m_guaranteesCheck->isChecked();
    options.componentWarranties = m_componentWarrantyCheck->isChecked();
    options.netPorts = m_netPortsCheck->isChecked();
    options.repairEvents = m_repairEventsCheck->isChecked();
    options.cableJournal = m_cableCheck->isChecked();
    options.maintenancePlans = m_pprCheck->isChecked();
    options.repairEncoding = m_encodingCheck->isChecked();

    if (!options.directories && !options.equipment && !options.movements &&
        !options.repairs && !options.cartridges && !options.software &&
        !options.warehouse && !options.pcUsers && !options.notes &&
        !options.guarantees && !options.componentWarranties &&
        !options.netPorts && !options.repairEvents &&
        !options.cableJournal && !options.maintenancePlans) {
        QMessageBox::information(this, QStringLiteral("Импорт BKO"),
                                 QStringLiteral("Выберите хотя бы один раздел."));
        return;
    }

    const auto answer = QMessageBox::question(
        this, QStringLiteral("Импорт BKO"),
        QStringLiteral("Начать импорт данных?\n\n"
                       "Импорт выполняется в одной транзакции. "
                       "Существующие записи не удаляются."),
        QMessageBox::Yes | QMessageBox::No, QMessageBox::Yes);
    if (answer != QMessageBox::Yes)
        return;

    setBusy(true);
    m_log->clear();
    m_progress->setRange(0, 100);
    m_progress->setValue(0);
    m_log->append(QStringLiteral("Начат импорт из %1").arg(sourcePath()));
    QApplication::processEvents();

    BkoImporter importer;
    const BkoImportResult result = importer.import(
        *m_source, options,
        [this](int current, int total, const QString &message) {
            const int percent = total > 0 ? qBound(0, current * 100 / total, 100) : 0;
            m_progress->setValue(percent);
            if (!message.isEmpty()) {
                m_log->append(message);
                m_log->moveCursor(QTextCursor::End);
            }
            QApplication::processEvents();
        });

    m_progress->setValue(result.ok ? 100 : 0);
    setBusy(false);

    if (result.ok) {
        m_importPerformed = true;
        m_log->append(QStringLiteral("\n=== Импорт завершён ==="));
        m_log->append(result.summary());
        DatabaseManager::instance().logAction(
            "import", "bko", QString(),
            QStringLiteral("Импорт BKO: техника=%1, ремонты=%2, картриджи=%3, ПО=%4, "
                           "пользователи ПК=%5, заметки=%6")
                .arg(result.equipment).arg(result.repairs)
                .arg(result.cartridges).arg(result.software)
                .arg(result.pcUsers).arg(result.notes));

        QMessageBox::information(
            this, QStringLiteral("Импорт BKO"),
            QStringLiteral("Импорт завершён.\n\n"
                           "Техника: %1\nКомплектующие: %2\nПеремещения: %3\n"
                           "Ремонты: %4\nКартриджи: %5\nПО: %6\n"
                           "Пользователи ПК: %7\nЗаметки: %8\nГарантии: %9\n"
                           "Гарантии по компонентам: %14\n"
                           "Порты/Реакции/СКС/ППР: %10 / %11 / %12 / %13\n\n"
                           "Предупреждений: %15")
                .arg(result.equipment).arg(result.components).arg(result.movements)
                .arg(result.repairs).arg(result.cartridges).arg(result.software)
                .arg(result.pcUsers).arg(result.notes).arg(result.warranties)
                .arg(result.netPorts).arg(result.repairEvents)
                .arg(result.cableLines).arg(result.maintenancePlans)
                .arg(result.componentWarranties)
                .arg(result.warnings.size()));
    } else {
        m_log->append(QStringLiteral("\n=== Ошибка импорта ==="));
        for (const QString &e : result.errors)
            m_log->append(e);
        if (!result.warnings.isEmpty())
            m_log->append(result.summary());
        QMessageBox::critical(this, QStringLiteral("Импорт BKO"),
                              QStringLiteral("Импорт не выполнен:\n\n%1")
                                  .arg(result.errors.join('\n')));
    }
    updateImportButton();
}

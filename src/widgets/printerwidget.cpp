#include "printerwidget.h"

#include "database/db_utils.h"
#include "database/databasemanager.h"
#include "modules/equipmentops/dictmodels.h"
#include "modules/printerstatus/printeroidstore.h"
#include "modules/printerstatus/printersuppliesstore.h"
#include "printeroiddialog.h"

#include <QComboBox>
#include <QCompleter>
#include <QCheckBox>
#include <QColor>
#include <QDate>
#include <QDateTime>
#include <QFont>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QSpinBox>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QVBoxLayout>
#include <QVariant>
#include <QtConcurrent>
#include "database/dbquery.h"

PrinterWidget::PrinterWidget(QWidget *parent)
    : QWidget(parent)
{
    setupUi();
    updateButtons();
}

void PrinterWidget::setupUi()
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(4, 4, 4, 4);

    m_contextLabel = new QLabel(QStringLiteral("Принтер"), this);
    QFont titleFont = m_contextLabel->font();
    titleFont.setBold(true);
    m_contextLabel->setFont(titleFont);
    layout->addWidget(m_contextLabel);

    auto *printerGroup = new QGroupBox(QStringLiteral("Параметры устройства"), this);
    auto *form = new QFormLayout(printerGroup);
    form->setLabelAlignment(Qt::AlignRight);

    m_model = new QComboBox(printerGroup);
    m_model->setObjectName(QStringLiteral("printerModel"));
    m_model->setEditable(true);
    m_model->setInsertPolicy(QComboBox::NoInsert);
    // Автодополнение справочника моделей (addEXISTTEH_ BKO):
    // ввод фильтрует список, новую модель можно ввести вручную - она
    // добавится в справочник при сохранении.
    if (m_model->completer()) {
        m_model->completer()->setCompletionMode(QCompleter::PopupCompletion);
        m_model->completer()->setCaseSensitivity(Qt::CaseInsensitive);
        m_model->completer()->setFilterMode(Qt::MatchContains);
    }
    m_networkName = new QLineEdit(printerGroup);
    m_networkName->setObjectName(QStringLiteral("printerNetworkName"));

    m_pageCounter = new QSpinBox(printerGroup);
    m_pageCounter->setObjectName(QStringLiteral("printerPageCounter"));
    m_pageCounter->setRange(0, 1000000000);
    m_pagesPrinted = new QSpinBox(printerGroup);
    m_pagesPrinted->setObjectName(QStringLiteral("printerPagesPrinted"));
    m_pagesPrinted->setRange(0, 1000000000);

    m_notes = new QPlainTextEdit(printerGroup);
    m_notes->setFixedHeight(60);

    // Обратная связь пользователя: собственной кнопки Сохранить у
    // карточки нет - поля (модель/сеть/счётчики/примечания/SNMP)
    // сохраняет ГЛОБАЛЬНАЯ кнопка тулбара Сохранить
    // (MainWindow::saveEquipmentData читает их, пока карточка активна).
    // IP-адреса - только на вкладке Сеть (network_interfaces).

    form->addRow(QStringLiteral("Модель:"), m_model);
    form->addRow(QStringLiteral("Сетевое имя:"), m_networkName);
    form->addRow(QStringLiteral("Счётчик страниц:"), m_pageCounter);
    form->addRow(QStringLiteral("Напечатано страниц:"), m_pagesPrinted);
    form->addRow(QStringLiteral("Примечания:"), m_notes);
    layout->addWidget(printerGroup);

    // Этап 21 п.7: раздел Картриджи устройства - просмотр расхода нового
    // склада (zi_cartridge_ledger); операции с картриджами - в Склад ЗИП.
    // Раздел стоит сразу после параметров и ВЫШЕ SNMP-телеметрии:
    // установленные картриджи - учётные данные, они должны быть видны
    // без прокрутки. Минимальной высоты хватает на 4 строки (комплект CMYK).
    auto *cartridgeGroup = new QGroupBox(
        QStringLiteral("\U0001F5A8 Картриджи устройства (учёт - Склад ЗИП)"),
        this);
    auto *cartridgeLayout = new QVBoxLayout(cartridgeGroup);

    m_cartridgeSummary = new QLabel(cartridgeGroup);
    m_cartridgeSummary->setObjectName(QStringLiteral("printerCartridgeSummary"));
    m_cartridgeSummary->setStyleSheet(QStringLiteral("color: #555;"));
    m_cartridgeSummary->setWordWrap(true);
    cartridgeLayout->addWidget(m_cartridgeSummary);

    m_cartridgeTable = new QTableWidget(cartridgeGroup);
    m_cartridgeTable->setObjectName(QStringLiteral("printerCartridgeTable"));
    m_cartridgeTable->setColumnCount(5);
    m_cartridgeTable->setHorizontalHeaderLabels({
        QStringLiteral("Модель картриджа"), QStringLiteral("Цвет"),
        QStringLiteral("Дата установки"), QStringLiteral("Установлено, шт."),
        QStringLiteral("Примечание")
    });
    m_cartridgeTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_cartridgeTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_cartridgeTable->setAlternatingRowColors(true);
    m_cartridgeTable->verticalHeader()->setVisible(false);
    m_cartridgeTable->horizontalHeader()->setStretchLastSection(true);
    m_cartridgeTable->horizontalHeader()->setSectionResizeMode(
        QHeaderView::ResizeToContents);
    m_cartridgeTable->horizontalHeader()->setSectionResizeMode(
        0, QHeaderView::Stretch);
    m_cartridgeTable->setMinimumHeight(150);
    cartridgeLayout->addWidget(m_cartridgeTable, 1);

    m_emptyLabel = new QLabel(cartridgeGroup);
    m_emptyLabel->setAlignment(Qt::AlignCenter);
    m_emptyLabel->setStyleSheet(QStringLiteral("color: #777; padding: 6px;"));
    cartridgeLayout->addWidget(m_emptyLabel);

    layout->addWidget(cartridgeGroup, 1);

    // --- SNMP (equipment.snmp_enabled/snmp_community) ----------------
    // Обратная связь пользователя: блок SNMP вернулся в карточки
    // печатающих устройств (в BKO он был на sSTAB3 - прочее/ИБП);
    // сохраняется глобальной кнопкой тулбара, отдельной кнопки нет.
    auto *snmpGroup = new QGroupBox(QStringLiteral("📡 SNMP      "), this);
    auto *snmpLayout = new QVBoxLayout(snmpGroup);
    auto *snmpRow = new QHBoxLayout;
    m_snmpEnabled = new QCheckBox(QStringLiteral("Опрос включён"), snmpGroup);
    m_snmpEnabled->setObjectName(QStringLiteral("printerSnmpEnabled"));
    m_snmpEnabled->setToolTip(QStringLiteral("equipment.snmp_enabled (legacy SNMP)"));
    m_snmpCommunity = new QLineEdit(snmpGroup);
    m_snmpCommunity->setObjectName(QStringLiteral("printerSnmpCommunity"));
    m_snmpCommunity->setPlaceholderText(QStringLiteral("community (public)"));
    snmpRow->addWidget(m_snmpEnabled);
    snmpRow->addWidget(m_snmpCommunity, 1);
    snmpLayout->addLayout(snmpRow);

    auto *snmpHint = new QLabel(QStringLiteral(
        "IP-адреса - на вкладке <b>Сеть</b>; настройки сохраняет "
        "глобальная кнопка <b>💾 Сохранить</b>."), snmpGroup);
    QFont snmpHintFont = snmpHint->font();
    snmpHintFont.setPointSize(qMax(8, snmpHintFont.pointSize() - 1));
    snmpHint->setFont(snmpHintFont);
    snmpHint->setStyleSheet(QStringLiteral("color: #666;"));
    snmpHint->setWordWrap(true);
    snmpLayout->addWidget(snmpHint);
    layout->addWidget(snmpGroup);

    // --- Состояние расходников (Printer MIB) --------------------------
    auto *supplyGroup = new QGroupBox(
        QStringLiteral("Состояние расходников (SNMP)"), this);
    auto *supplyLayout = new QVBoxLayout(supplyGroup);

    auto *supplyHeader = new QHBoxLayout;
    m_supplyInfo = new QLabel(supplyGroup);
    m_supplyInfo->setObjectName(QStringLiteral("printerSuppliesInfo"));
    m_supplyInfo->setWordWrap(true);
    m_supplyInfo->setStyleSheet(QStringLiteral("color: #555;"));
    m_pollButton = new QPushButton(
        QStringLiteral("\U0001F504 Опросить SNMP"), supplyGroup);
    m_pollButton->setObjectName(QStringLiteral("printerPollButton"));
    m_pollButton->setToolTip(QStringLiteral(
        "Запросить тонер, барабан и другие расходники по Printer MIB"));
    supplyHeader->addWidget(m_supplyInfo, 1);
    supplyHeader->addWidget(m_pollButton);
    supplyLayout->addLayout(supplyHeader);

    auto *oidRow = new QHBoxLayout;
    m_oidInfo = new QLabel(supplyGroup);
    m_oidInfo->setObjectName(QStringLiteral("printerOidInfo"));
    m_oidInfo->setWordWrap(true);
    m_oidInfo->setStyleSheet(QStringLiteral("color: #555;"));
    m_oidButton = new QPushButton(
        QStringLiteral("\u2699 OID-профиль…"), supplyGroup);
    m_oidButton->setObjectName(QStringLiteral("printerOidButton"));
    m_oidButton->setToolTip(QStringLiteral(
        "Настроить OID для принтеров, не поддерживающих стандартный "
        "Printer MIB, и сопоставить их с расходниками"));
    oidRow->addWidget(m_oidInfo, 1);
    oidRow->addWidget(m_oidButton);
    supplyLayout->addLayout(oidRow);
    connect(m_oidButton, &QPushButton::clicked,
            this, &PrinterWidget::openOidProfile);

    m_supplyTable = new QTableWidget(supplyGroup);
    m_supplyTable->setObjectName(QStringLiteral("printerSuppliesTable"));
    m_supplyTable->setColumnCount(5);
    m_supplyTable->setHorizontalHeaderLabels({
        QStringLiteral("Расходник"), QStringLiteral("Тип"),
        QStringLiteral("Уровень"), QStringLiteral("Состояние"),
        QStringLiteral("Обновлено")
    });
    m_supplyTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_supplyTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_supplyTable->setAlternatingRowColors(true);
    m_supplyTable->verticalHeader()->setVisible(false);
    m_supplyTable->horizontalHeader()->setStretchLastSection(true);
    m_supplyTable->horizontalHeader()->setSectionResizeMode(
        QHeaderView::ResizeToContents);
    m_supplyTable->horizontalHeader()->setSectionResizeMode(
        0, QHeaderView::Stretch);
    m_supplyTable->setMinimumHeight(110);
    m_supplyTable->setMaximumHeight(190);
    supplyLayout->addWidget(m_supplyTable);
    layout->addWidget(supplyGroup);

    m_pollWatcher = new QFutureWatcher<PrinterPollResult>(this);
    connect(m_pollWatcher, &QFutureWatcher<PrinterPollResult>::finished,
            this, &PrinterWidget::onSuppliesPolled);
    connect(m_pollButton, &QPushButton::clicked,
            this, &PrinterWidget::pollSupplies);
}

void PrinterWidget::setEquipmentId(const QString &id)
{
    m_equipmentId = id;
    updateButtons();
}

void PrinterWidget::loadModels(const QString &preselect)
{
    m_model->clear();
    // Модели - из справочника оценки класса (et dict_type):
    // Принтер -> printer, МФУ -> mfu, Копир -> kopir
    // (см. dictmodels::codeForTypeName, багрепорт №10 пп. 2–3:
    // общий Все модели с выборкой printer/mfu не тот источник).
    const QStringList models = dictmodels::listModels(m_modelDictTypes);
    m_model->addItems(models);
    if (m_model->completer()) {
        m_model->completer()->setModel(m_model->model());
    }
    m_model->setEditText(preselect);
}

void PrinterWidget::setModelDictTypes(const QStringList &codes)
{
    const QStringList first = codes.isEmpty()
        ? QStringList{ QStringLiteral("printer") } : codes;
    if (first == m_modelDictTypes)
        return;
    m_modelDictTypes = first;
    loadModels(m_model->currentText());
}

void PrinterWidget::loadData()
{
    m_cartridgeTable->setRowCount(0);

    if (m_equipmentId.isEmpty()) {
        m_contextLabel->setText(QStringLiteral("Принтер: оборудование не выбрано"));
        loadModels();
        m_networkName->clear();
        m_pageCounter->setValue(0);
        m_pagesPrinted->setValue(0);
        m_notes->clear();
        m_cartridgeSummary->setText(
            QStringLiteral("Установленные картриджи не выбраны."));
        m_emptyLabel->setText(QStringLiteral("Оборудование не выбрано."));
        m_emptyLabel->setVisible(true);
        loadSupplyData();
        updateButtons();
        return;
    }

    loadPrinterData();
    loadCartridgeData();
    loadSupplyData();
    updateButtons();
}

void PrinterWidget::loadPrinterData()
{
    DbQuery q = dbu::select(
        "SELECT model, page_counter, pages_printed, network_name, notes, "
        "COALESCE(inventory_number, ''), COALESCE(snmp_enabled, 0), "
        "COALESCE(snmp_community, '') FROM equipment WHERE id = ?", {m_equipmentId});
    if (!q.next())
        return;

    const QString model = q.value(0).toString();
    loadModels(model);
    m_pageCounter->setValue(q.value(1).toInt());
    m_pagesPrinted->setValue(q.value(2).toInt());
    m_networkName->setText(q.value(3).toString());
    m_notes->setPlainText(q.value(4).toString());
    m_snmpEnabled->setChecked(q.value(6).toInt() != 0);
    m_snmpCommunity->setText(q.value(7).toString());

    const QString inventory = q.value(5).toString();
    QString label = QStringLiteral("Принтер");
    if (!model.isEmpty())
        label += QStringLiteral(": %1").arg(model);
    if (!inventory.isEmpty())
        label += QStringLiteral(" - инв. № %1").arg(inventory);
    m_contextLabel->setText(label);
}

/** Установленные картриджи - расход нового склада (этап 21 п.7). */
void PrinterWidget::loadCartridgeData()
{
    m_cartridgeTable->setRowCount(0);

    if (m_equipmentId.isEmpty()) {
        m_cartridgeSummary->setText(
            QStringLiteral("Установленные картриджи не выбраны."));
        m_emptyLabel->setText(QStringLiteral("Оборудование не выбрано."));
        m_emptyLabel->setVisible(true);
        updateButtons();
        return;
    }

    // Установленные = расход − возвраты той же модели в это
    // устройство; строки с нулевым остатком не показываются
    // (картридж снят - карточка это отражает).
    DbQuery q = dbu::select(QStringLiteral(
        "SELECT m.name, m.color, "
        "       (SELECT i2.d_date FROM zi_cartridge_ledger i2 "
        "        WHERE i2.operation = 'issue' AND i2.equipment_id = ? "
        "          AND i2.cartridge_model_id = iss.cartridge_model_id "
        "        ORDER BY i2.d_date DESC, i2.id DESC LIMIT 1), "
        "       SUM(iss.qty) - ("
        "         SELECT COALESCE(SUM(r.qty), 0) "
        "         FROM zi_cartridge_ledger r "
        "         WHERE r.operation = 'receipt' "
        "           AND r.equipment_id = ? "
        "           AND r.cartridge_model_id = iss.cartridge_model_id), "
        "       (SELECT i3.comments FROM zi_cartridge_ledger i3 "
        "        WHERE i3.operation = 'issue' AND i3.equipment_id = ? "
        "          AND i3.cartridge_model_id = iss.cartridge_model_id "
        "        ORDER BY i3.d_date DESC, i3.id DESC LIMIT 1) "
        "FROM zi_cartridge_ledger iss "
        "JOIN zi_cartridge_models m ON m.id = iss.cartridge_model_id "
        "WHERE iss.operation = 'issue' AND iss.equipment_id = ? "
        "GROUP BY iss.cartridge_model_id, m.name, m.color "
        "HAVING SUM(iss.qty) - ("
        "         SELECT COALESCE(SUM(r.qty), 0) "
        "         FROM zi_cartridge_ledger r "
        "         WHERE r.operation = 'receipt' "
        "           AND r.equipment_id = ? "
        "           AND r.cartridge_model_id = iss.cartridge_model_id) > 0 "
        "ORDER BY m.name COLLATE NOCASE"),
        {m_equipmentId, m_equipmentId, m_equipmentId, m_equipmentId,
         m_equipmentId});
    while (q.next()) {
        const int row = m_cartridgeTable->rowCount();
        m_cartridgeTable->insertRow(row);

        m_cartridgeTable->setItem(row, 0, new QTableWidgetItem(q.value(0).toString()));
        m_cartridgeTable->setItem(row, 1, new QTableWidgetItem(q.value(1).toString()));

        const QDate d = QDate::fromString(q.value(2).toString(), Qt::ISODate);
        m_cartridgeTable->setItem(row, 2, new QTableWidgetItem(
            d.isValid() ? d.toString(QStringLiteral("dd.MM.yyyy"))
                        : q.value(2).toString()));

        auto *qtyItem = new QTableWidgetItem(QString::number(q.value(3).toInt()));
        qtyItem->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
        m_cartridgeTable->setItem(row, 3, qtyItem);

        m_cartridgeTable->setItem(row, 4, new QTableWidgetItem(q.value(4).toString()));
    }

    const int installed = m_cartridgeTable->rowCount();
    if (installed > 0) {
        m_cartridgeSummary->setText(
            QStringLiteral("Установлено моделей: %1. Список читается из "
                           "журнала <b>Склад ЗИП</b> -> <b>Картриджи</b>.")
                .arg(installed));
    } else {
        m_cartridgeSummary->setText(
            QStringLiteral("Установленных картриджей нет. Выдача и возврат - "
                           "в журнале <b>Склад ЗИП</b> -> <b>Картриджи</b>."));
    }
    m_emptyLabel->setText(
        QStringLiteral("Установленных картриджей нет "
                       "(учёт - модуль <b>Склад ЗИП</b>)."));
    m_emptyLabel->setVisible(installed == 0);
}

void PrinterWidget::refreshInstalledCartridges()
{
    if (m_equipmentId.isEmpty())
        return;
    loadCartridgeData();
}

void PrinterWidget::updateOidInfo()
{
    if (!m_oidInfo)
        return;
    if (m_equipmentId.isEmpty()) {
        m_oidInfo->setText(
            QStringLiteral("OID-профиль: оборудование не выбрано."));
        return;
    }

    const QVector<PrinterOidRule> rules = PrinterOidStore::load(m_equipmentId);
    int enabled = 0;
    bool hasPageCounter = false;
    for (const PrinterOidRule &rule : rules) {
        if (!rule.enabled)
            continue;
        ++enabled;
        if (rule.role == QLatin1String("page_counter"))
            hasPageCounter = true;
    }

    if (enabled == 0) {
        m_oidInfo->setText(QStringLiteral(
            "Источник данных: стандартный Printer MIB. "
            "Для нестандартных OID настройте профиль."));
    } else {
        m_oidInfo->setText(QStringLiteral(
            "Источник данных: пользовательские OID - %1 %2%3.")
            .arg(enabled)
            .arg(enabled == 1 ? QStringLiteral("правило")
                              : QStringLiteral("правил"))
            .arg(hasPageCounter
                     ? QStringLiteral(", включая счётчик страниц")
                     : QString()));
    }
}

void PrinterWidget::openOidProfile()
{
    if (m_equipmentId.isEmpty()) {
        QMessageBox::information(this, QStringLiteral("OID-профиль"),
                                 QStringLiteral("Сначала выберите оборудование."));
        return;
    }

    PrinterOidDialog dlg(m_equipmentId, this);
    if (dlg.exec() != QDialog::Accepted)
        return;

    updateOidInfo();
    // Профиль изменился - не ждём пятиминутный кэш, сразу проверяем
    // новые OID, если опрос включён и есть сетевой адрес. При ошибке
    // старые значения останутся, а причина будет видна в карточке.
    if (m_snmpEnabled && m_snmpEnabled->isChecked()
        && !dbu::equipmentSnmpIps(m_equipmentId).isEmpty())
        startSupplyPoll();
}

void PrinterWidget::loadSupplyData(bool allowAutoPoll)
{
    if (!m_supplyTable)
        return;

    updateOidInfo();
    m_supplyTable->setRowCount(0);
    PrinterSupplyState state;
    QVector<PrinterSupply> supplies;
    if (!m_equipmentId.isEmpty())
        supplies = PrinterSuppliesStore::load(m_equipmentId, &state);

    populateSupplyTable(supplies, state.lastPoll);
    updateSupplyInfo(state.lastPoll, state.lastError);

    const QStringList ips = m_equipmentId.isEmpty()
        ? QStringList() : dbu::equipmentSnmpIps(m_equipmentId);
    if (m_pollButton)
        m_pollButton->setEnabled(!m_equipmentId.isEmpty()
                                 && !ips.isEmpty() && !m_polling);

    if (!allowAutoPoll || m_polling || m_equipmentId.isEmpty() || ips.isEmpty())
        return;
    if (!m_snmpEnabled || !m_snmpEnabled->isChecked())
        return;

    // Не дёргаем принтер при каждом переключении карточки: кэш 5 минут.
    const QDateTime last = QDateTime::fromString(state.lastPoll, Qt::ISODate);
    if (!last.isValid()
        || last.secsTo(QDateTime::currentDateTime()) >= 300)
        startSupplyPoll();
}

void PrinterWidget::populateSupplyTable(const QVector<PrinterSupply> &supplies,
                                        const QString &lastPoll)
{
    if (!m_supplyTable)
        return;

    const QDateTime last = QDateTime::fromString(lastPoll, Qt::ISODate);
    const QString updated = last.isValid()
        ? last.toString(QStringLiteral("dd.MM.yyyy HH:mm"))
        : QStringLiteral("-");

    for (const PrinterSupply &s : supplies) {
        const int row = m_supplyTable->rowCount();
        m_supplyTable->insertRow(row);

        auto *name = new QTableWidgetItem(
            s.description.isEmpty()
                ? QStringLiteral("Расходник %1").arg(s.indexSuffix)
                : s.description);
        name->setToolTip(QStringLiteral(
            "Индекс Printer MIB: %1\nКласс: %2, тип: %3\n"
            "Уровень: %4 / %5, единица: %6")
            .arg(s.indexSuffix)
            .arg(s.supplyClass)
            .arg(s.supplyType)
            .arg(s.level)
            .arg(s.maxCapacity)
            .arg(s.unit));
        m_supplyTable->setItem(row, 0, name);

        m_supplyTable->setItem(row, 1, new QTableWidgetItem(
            PrinterSnmp::typeName(static_cast<int>(s.supplyType))));

        QString levelText;
        if (s.percent >= 0.0)
            levelText = QStringLiteral("%1 %")
                            .arg(QString::number(s.percent, 'f', 0));
        else if (s.status == QStringLiteral("some"))
            levelText = QStringLiteral("Есть остаток");
        else if (s.level >= 0 && s.maxCapacity > 0)
            levelText = QStringLiteral("%1 / %2")
                            .arg(s.level)
                            .arg(s.maxCapacity);
        else if (s.level >= 0 && s.unit == 0)
            levelText = QString::number(s.level);
        else
            levelText = QStringLiteral("-");
        auto *level = new QTableWidgetItem(levelText);
        level->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
        m_supplyTable->setItem(row, 2, level);

        auto *status = new QTableWidgetItem(
            PrinterSnmp::statusName(s.status));
        if (s.status == QStringLiteral("ok"))
            status->setForeground(QColor(QStringLiteral("#1b7f3a")));
        else if (s.status == QStringLiteral("low")
                 || s.status == QStringLiteral("near_full")
                 || s.status == QStringLiteral("some"))
            status->setForeground(QColor(QStringLiteral("#b36b00")));
        else if (s.status == QStringLiteral("empty")
                 || s.status == QStringLiteral("full"))
            status->setForeground(QColor(QStringLiteral("#b00020")));
        else
            status->setForeground(QColor(QStringLiteral("#777777")));
        m_supplyTable->setItem(row, 3, status);

        m_supplyTable->setItem(row, 4, new QTableWidgetItem(updated));
    }
}

void PrinterWidget::updateSupplyInfo(const QString &lastPoll,
                                     const QString &lastError)
{
    if (!m_supplyInfo)
        return;

    QStringList parts;
    const QDateTime last = QDateTime::fromString(lastPoll, Qt::ISODate);
    if (last.isValid())
        parts << QStringLiteral("Последний опрос: %1")
                     .arg(last.toString(QStringLiteral("dd.MM.yyyy HH:mm")));
    else
        parts << QStringLiteral("SNMP-опрос ещё не выполнялся.");

    if (!lastError.isEmpty())
        parts << QStringLiteral("Ошибка: %1").arg(lastError);
    else if (last.isValid() && m_supplyTable
             && m_supplyTable->rowCount() == 0)
        parts << QStringLiteral("Устройство не вернуло данные расходников.");

    m_supplyInfo->setText(parts.join(QStringLiteral(" · ")));
}

void PrinterWidget::startSupplyPoll()
{
    if (m_polling || m_equipmentId.isEmpty() || !m_pollWatcher)
        return;

    // IP-адреса читаем в GUI-потоке: у устройства может быть несколько
    // VLAN-интерфейсов, опрос перебирает их до первого ответившего.
    const QStringList ips = dbu::equipmentSnmpIps(m_equipmentId);
    if (ips.isEmpty())
        return;

    QString community = m_snmpCommunity
        ? m_snmpCommunity->text().trimmed() : QString();
    if (community.isEmpty())
        community = QStringLiteral("public");

    // Правила читаем в GUI-потоке: QSqlDatabase нельзя использовать из
    // рабочего потока QtConcurrent.
    const QVector<PrinterOidRule> oidRules =
        PrinterOidStore::load(m_equipmentId);

    m_pollEquipmentId = m_equipmentId;
    m_polling = true;
    setPollingUi(true);
    if (m_supplyInfo)
        m_supplyInfo->setText(QStringLiteral("Опрос SNMP…"));

    m_pollWatcher->setFuture(QtConcurrent::run([ips, community, oidRules]() {
        return PrinterSnmp::poll(ips, community, 900, 161, nullptr, oidRules);
    }));
}

void PrinterWidget::pollSupplies()
{
    if (m_equipmentId.isEmpty()) {
        QMessageBox::information(this, QStringLiteral("SNMP"),
                                 QStringLiteral("Сначала выберите оборудование."));
        return;
    }
    if (dbu::equipmentSnmpIps(m_equipmentId).isEmpty()) {
        QMessageBox::information(this, QStringLiteral("SNMP"),
                                 QStringLiteral("У устройства не задан IP-адрес. "
                                                "Добавьте сетевой интерфейс "
                                                "на вкладке Сеть."));
        return;
    }
    startSupplyPoll();
}

void PrinterWidget::onSuppliesPolled()
{
    if (!m_pollWatcher)
        return;

    const PrinterPollResult result = m_pollWatcher->result();
    const QString equipmentId = m_pollEquipmentId;
    m_pollEquipmentId.clear();
    m_polling = false;

    const QString pollError = result.error.isEmpty()
        ? QStringLiteral("SNMP-опрос завершился ошибкой.")
        : result.error;

    QString saveError;
    if (result.ok) {
        if (!PrinterSuppliesStore::saveSuccess(equipmentId, result, &saveError))
            qWarning() << "PrinterWidget: save supplies failed:" << saveError;
    } else {
        if (!PrinterSuppliesStore::saveError(equipmentId, pollError, &saveError))
            qWarning() << "PrinterWidget: save SNMP error failed:" << saveError;
    }

    setPollingUi(false);

    if (equipmentId == m_equipmentId) {
        if (result.ok && result.pageCounter >= 0 && m_pageCounter
            && !m_pageCounter->hasFocus()) {
            const qint64 value = qMin<qint64>(result.pageCounter,
                                             m_pageCounter->maximum());
            m_pageCounter->setValue(static_cast<int>(value));
        }
        loadSupplyData(false);
        if (!result.ok && m_supplyInfo)
            m_supplyInfo->setText(QStringLiteral("Ошибка SNMP: %1")
                                      .arg(pollError));
        else if (!saveError.isEmpty() && m_supplyInfo)
            m_supplyInfo->setText(QStringLiteral("Ошибка сохранения: %1")
                                      .arg(saveError));
    } else {
        // Пока шёл опрос, пользователь открыл другую карточку. Для неё
        // могли пропустить автоопрос - проверим кэш ещё раз.
        loadSupplyData();
    }
    updateButtons();
}

void PrinterWidget::setPollingUi(bool polling)
{
    if (m_pollButton) {
        m_pollButton->setText(polling
            ? QStringLiteral("⏳ Опрос…")
            : QStringLiteral("\U0001F504 Опросить SNMP"));
        const bool hasIps = !m_equipmentId.isEmpty()
            && !dbu::equipmentSnmpIps(m_equipmentId).isEmpty();
        m_pollButton->setEnabled(!polling && hasIps);
    }
}

void PrinterWidget::updateButtons()
{
    // Собственной кнопки сохранения нет (глобальный тулбар); поля
    // SNMP активны, когда выбрано устройство. Опрос возможен, когда
    // на вкладке Сеть задан хотя бы один IPv4-адрес.
    const bool hasEquipment = !m_equipmentId.isEmpty();
    const bool hasIps = hasEquipment
        && !dbu::equipmentSnmpIps(m_equipmentId).isEmpty();
    if (m_snmpEnabled) {
        m_snmpEnabled->setEnabled(hasEquipment);
        m_snmpCommunity->setEnabled(hasEquipment);
    }
    if (m_pollButton) {
        m_pollButton->setEnabled(hasEquipment && !m_polling && hasIps);
        m_pollButton->setToolTip(hasIps
            ? QStringLiteral("Запросить тонер, барабан и другие расходники "
                             "по Printer MIB")
            : QStringLiteral("Сначала добавьте сетевой интерфейс "
                             "на вкладке Сеть."));
    }
    if (m_oidButton)
        m_oidButton->setEnabled(hasEquipment);
}

// ---------------------------------------------------------------------
// 🏷 Модель - значение комбо читает глобальное сохранение
// (MainWindow::saveEquipmentData включает колонку model).
// ---------------------------------------------------------------------
QString PrinterWidget::currentModelText() const
{
    return m_model ? m_model->currentText().trimmed() : QString();
}

QString PrinterWidget::networkNameText() const
{
    return m_networkName ? m_networkName->text().trimmed() : QString();
}

int PrinterWidget::pageCounterValue() const
{
    return m_pageCounter ? m_pageCounter->value() : 0;
}

int PrinterWidget::pagesPrintedValue() const
{
    return m_pagesPrinted ? m_pagesPrinted->value() : 0;
}

QString PrinterWidget::notesText() const
{
    return m_notes ? m_notes->toPlainText().trimmed() : QString();
}

bool PrinterWidget::snmpEnabled() const
{
    return m_snmpEnabled && m_snmpEnabled->isChecked();
}

QString PrinterWidget::snmpCommunity() const
{
    return m_snmpCommunity ? m_snmpCommunity->text().trimmed() : QString();
}

void PrinterWidget::savePrinter()
{
    if (m_equipmentId.isEmpty())
        return;

    const bool ok = dbu::execute(
        "UPDATE equipment SET model = ?, page_counter = ?, "
        "pages_printed = ?, network_name = ?, notes = ?, updated_at = CURRENT_TIMESTAMP "
        "WHERE id = ?",
        {m_model->currentText().trimmed(), m_pageCounter->value(),
         m_pagesPrinted->value(), m_networkName->text().trimmed(),
         m_notes->toPlainText().trimmed(), m_equipmentId});
    if (!ok) {
        dbu::showError(this, QStringLiteral("Не удалось сохранить параметры принтера."));
        return;
    }

    // addEXISTTEH_: модель отсутствует в справочнике - добавляется
    // (первичный код, остальные коды - только для показа).
    if (!m_modelDictTypes.isEmpty())
        dictmodels::ensureEntry(m_modelDictTypes.first(),
                                m_model->currentText().trimmed());

    DatabaseManager::instance().logAction(
        QStringLiteral("update"), QStringLiteral("equipment"), m_equipmentId,
        QStringLiteral("Обновлены параметры принтера"));

    QString label = QStringLiteral("Принтер");
    const QString model = m_model->currentText().trimmed();
    if (!model.isEmpty())
        label += QStringLiteral(": %1").arg(model);
    m_contextLabel->setText(label);
}

void PrinterWidget::refreshAfterSave()
{
    if (m_equipmentId.isEmpty())
        return;
    updateButtons();
    loadSupplyData();
}

void PrinterWidget::saveData()
{
    savePrinter();
}

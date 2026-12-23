#include "SoftwareDialog.h"
#include "SoftwareCatalogEditDialog.h"
#include "SoftwareInstallEditDialog.h"
#include "database/db_utils.h"
#include "database/databasemanager.h"

#include <QTabWidget>
#include <QTableWidget>
#include <QHeaderView>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QLineEdit>
#include <QComboBox>
#include <QLabel>
#include <QPushButton>
#include <QDialogButtonBox>
#include <QMessageBox>
#include <QFileDialog>
#include <QStandardPaths>
#include <QFile>
#include <QTextStream>
#include <QStringConverter>
#include <QSqlQuery>
#include <QVariant>
#include "database/dbquery.h"

namespace {

/** Экранирование значения для CSV. */
QString csvField(const QString &value)
{
    QString escaped = value;
    escaped.replace('"', QStringLiteral("\"\""));
    if (escaped.contains(',') || escaped.contains('"') ||
        escaped.contains('\n') || escaped.contains('\r'))
        return QStringLiteral("\"") + escaped + QStringLiteral("\"");
    return escaped;
}

/** Экспорт содержимого таблицы в CSV (UTF-8 с BOM для Excel). */
void exportTableToCsv(QWidget *parent, const QString &defaultName, QTableWidget *table)
{
    if (!table || table->rowCount() == 0) {
        QMessageBox::information(parent, QStringLiteral("Экспорт CSV"),
                                 QStringLiteral("Нет данных для экспорта."));
        return;
    }

    const QString dir = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    QString fileName = QFileDialog::getSaveFileName(
        parent, QStringLiteral("Сохранить как CSV"),
        dir + QStringLiteral("/") + defaultName, QStringLiteral("CSV файлы (*.csv)"));
    if (fileName.isEmpty())
        return;
    if (!fileName.endsWith(QStringLiteral(".csv"), Qt::CaseInsensitive))
        fileName += QStringLiteral(".csv");

    QFile file(fileName);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        dbu::showError(parent, QStringLiteral("Не удалось открыть файл:\n%1").arg(file.errorString()));
        return;
    }

    QTextStream out(&file);
    out.setEncoding(QStringConverter::Utf8);
    out << QChar(0xFEFF); // BOM

    QStringList header;
    for (int col = 0; col < table->columnCount(); ++col) {
        auto *item = table->horizontalHeaderItem(col);
        header << csvField(item ? item->text() : QString());
    }
    out << header.join(QStringLiteral(",")) << '\n';

    for (int row = 0; row < table->rowCount(); ++row) {
        QStringList fields;
        for (int col = 0; col < table->columnCount(); ++col) {
            auto *item = table->item(row, col);
            fields << csvField(item ? item->text() : QString());
        }
        out << fields.join(QStringLiteral(",")) << '\n';
    }

    file.close();
    QMessageBox::information(parent, QStringLiteral("Экспорт CSV"),
                             QStringLiteral("Данные сохранены в файл:\n%1").arg(fileName));
}

} // namespace

SoftwareDialog::SoftwareDialog(QWidget *parent)
    : QDialog(parent)
{
    setupUi();
    reloadAll();
}

void SoftwareDialog::setupUi()
{
    setWindowTitle(QStringLiteral("Учёт программного обеспечения"));
    resize(1000, 640);

    m_tabs = new QTabWidget(this);

    // ------------------------------------------------------------------
    // Вкладка Каталог ПО
    // ------------------------------------------------------------------
    auto *catalogPage = new QWidget(this);
    m_catalogTable = new QTableWidget(catalogPage);
    m_catalogTable->setColumnCount(5);
    m_catalogTable->setHorizontalHeaderLabels({QStringLiteral("Название"),
                                               QStringLiteral("Издатель"),
                                               QStringLiteral("Версия"),
                                               QStringLiteral("Тип лицензии"),
                                               QStringLiteral("Заметки")});
    m_catalogTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_catalogTable->setSelectionMode(QAbstractItemView::SingleSelection);
    m_catalogTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_catalogTable->setAlternatingRowColors(true);
    m_catalogTable->horizontalHeader()->setStretchLastSection(true);
    m_catalogTable->verticalHeader()->setVisible(false);

    auto *catalogAdd = new QPushButton(QStringLiteral("Добавить"), catalogPage);
    auto *catalogEdit = new QPushButton(QStringLiteral("Редактировать"), catalogPage);
    auto *catalogDelete = new QPushButton(QStringLiteral("Удалить"), catalogPage);
    auto *catalogExport = new QPushButton(QStringLiteral("Экспорт CSV"), catalogPage);
    auto *catalogRefresh = new QPushButton(QStringLiteral("Обновить"), catalogPage);

    auto *catalogButtons = new QHBoxLayout;
    catalogButtons->addWidget(catalogAdd);
    catalogButtons->addWidget(catalogEdit);
    catalogButtons->addWidget(catalogDelete);
    catalogButtons->addStretch();
    catalogButtons->addWidget(catalogExport);
    catalogButtons->addWidget(catalogRefresh);

    auto *catalogLayout = new QVBoxLayout(catalogPage);
    catalogLayout->addWidget(m_catalogTable);
    catalogLayout->addLayout(catalogButtons);

    connect(catalogAdd, &QPushButton::clicked, this, &SoftwareDialog::addCatalogItem);
    connect(catalogEdit, &QPushButton::clicked, this, &SoftwareDialog::editCatalogItem);
    connect(catalogDelete, &QPushButton::clicked, this, &SoftwareDialog::deleteCatalogItem);
    connect(catalogExport, &QPushButton::clicked, this, &SoftwareDialog::exportCatalogCsv);
    connect(catalogRefresh, &QPushButton::clicked, this, &SoftwareDialog::loadCatalog);
    connect(m_catalogTable, &QTableWidget::doubleClicked,
            this, &SoftwareDialog::editCatalogItem);

    m_tabs->addTab(catalogPage, QStringLiteral("Каталог ПО"));

    // ------------------------------------------------------------------
    // Вкладка Установленное ПО
    // ------------------------------------------------------------------
    auto *installPage = new QWidget(this);

    m_installSearch = new QLineEdit(installPage);
    m_installSearch->setPlaceholderText(QStringLiteral("Поиск по названию ПО..."));
    m_installSearch->setClearButtonEnabled(true);

    m_installEquipmentFilter = new QComboBox(installPage);
    m_installEquipmentFilter->setMinimumWidth(260);

    auto *filterLayout = new QHBoxLayout;
    filterLayout->addWidget(new QLabel(QStringLiteral("ПО:"), installPage));
    filterLayout->addWidget(m_installSearch, 1);
    filterLayout->addSpacing(12);
    filterLayout->addWidget(new QLabel(QStringLiteral("Оборудование:"), installPage));
    filterLayout->addWidget(m_installEquipmentFilter);

    m_installTable = new QTableWidget(installPage);
    m_installTable->setColumnCount(8);
    m_installTable->setHorizontalHeaderLabels({QStringLiteral("Оборудование"),
                                               QStringLiteral("ПО"),
                                               QStringLiteral("Ключ лицензии"),
                                               QStringLiteral("Тип лицензии"),
                                               QStringLiteral("Дата установки"),
                                               QStringLiteral("Дата окончания"),
                                               QStringLiteral("Издатель"),
                                               QStringLiteral("Заметки")});
    m_installTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_installTable->setSelectionMode(QAbstractItemView::SingleSelection);
    m_installTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_installTable->setAlternatingRowColors(true);
    m_installTable->horizontalHeader()->setStretchLastSection(true);
    m_installTable->verticalHeader()->setVisible(false);

    auto *installAdd = new QPushButton(QStringLiteral("Добавить"), installPage);
    auto *installEdit = new QPushButton(QStringLiteral("Редактировать"), installPage);
    auto *installDelete = new QPushButton(QStringLiteral("Удалить"), installPage);
    auto *installExport = new QPushButton(QStringLiteral("Экспорт CSV"), installPage);
    auto *installRefresh = new QPushButton(QStringLiteral("Обновить"), installPage);

    auto *installButtons = new QHBoxLayout;
    installButtons->addWidget(installAdd);
    installButtons->addWidget(installEdit);
    installButtons->addWidget(installDelete);
    installButtons->addStretch();
    installButtons->addWidget(installExport);
    installButtons->addWidget(installRefresh);

    auto *installLayout = new QVBoxLayout(installPage);
    installLayout->addLayout(filterLayout);
    installLayout->addWidget(m_installTable);
    installLayout->addLayout(installButtons);

    connect(installAdd, &QPushButton::clicked, this, &SoftwareDialog::addInstallation);
    connect(installEdit, &QPushButton::clicked, this, &SoftwareDialog::editInstallation);
    connect(installDelete, &QPushButton::clicked, this, &SoftwareDialog::deleteInstallation);
    connect(installExport, &QPushButton::clicked, this, &SoftwareDialog::exportInstallationsCsv);
    connect(installRefresh, &QPushButton::clicked, this, &SoftwareDialog::loadInstallations);
    connect(m_installTable, &QTableWidget::doubleClicked,
            this, &SoftwareDialog::editInstallation);
    connect(m_installSearch, &QLineEdit::textChanged,
            this, &SoftwareDialog::loadInstallations);
    connect(m_installEquipmentFilter, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &SoftwareDialog::loadInstallations);

    m_tabs->addTab(installPage, QStringLiteral("Установленное ПО"));

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
    buttons->button(QDialogButtonBox::Close)->setText(QStringLiteral("Закрыть"));
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

    auto *layout = new QVBoxLayout(this);
    layout->addWidget(m_tabs);
    layout->addWidget(buttons);
}

void SoftwareDialog::reloadAll()
{
    m_loading = true;
    fillEquipmentFilter();
    m_loading = false;

    loadCatalog();
    loadInstallations();
}

void SoftwareDialog::fillEquipmentFilter()
{
    if (!m_installEquipmentFilter)
        return;

    const QString current = m_installEquipmentFilter->currentData().toString();
    dbu::fillCombo(m_installEquipmentFilter,
                   "SELECT id, COALESCE(NULLIF(network_name, ''), NULLIF(inventory_number, ''), "
                   "NULLIF(model, ''), '-') AS label "
                   "FROM equipment ORDER BY label COLLATE NOCASE",
                   {}, QStringLiteral("Все оборудование"));

    const int index = m_installEquipmentFilter->findData(current);
    if (index >= 0)
        m_installEquipmentFilter->setCurrentIndex(index);
}

void SoftwareDialog::loadCatalog()
{
    if (!m_catalogTable)
        return;

    m_catalogTable->setSortingEnabled(false);
    m_catalogTable->setRowCount(0);

    DbQuery q = dbu::select(
        "SELECT id, name, publisher, version, license_type, notes "
        "FROM software_catalog ORDER BY name COLLATE NOCASE");

    int row = 0;
    while (q.next()) {
        m_catalogTable->insertRow(row);

        auto *idItem = new QTableWidgetItem(q.value(1).toString());
        idItem->setData(Qt::UserRole, q.value(0).toString());
        m_catalogTable->setItem(row, 0, idItem);
        m_catalogTable->setItem(row, 1, new QTableWidgetItem(q.value(2).toString()));
        m_catalogTable->setItem(row, 2, new QTableWidgetItem(q.value(3).toString()));
        m_catalogTable->setItem(row, 3, new QTableWidgetItem(q.value(4).toString()));
        m_catalogTable->setItem(row, 4, new QTableWidgetItem(q.value(5).toString()));
        ++row;
    }

    m_catalogTable->resizeColumnsToContents();
    m_catalogTable->setSortingEnabled(true);
}

void SoftwareDialog::loadInstallations()
{
    if (!m_installTable)
        return;

    m_installTable->setSortingEnabled(false);
    m_installTable->setRowCount(0);

    QString sql =
        "SELECT si.id, "
        "COALESCE(NULLIF(TRIM(e.network_name), ''), NULLIF(TRIM(e.alias), ''), "
        "NULLIF(TRIM(e.model), ''), NULLIF(e.inventory_number, ''), '-') "
        "AS equipment_label, "
        "COALESCE(NULLIF(si.software_name, ''), sc.name, '') AS software_name, "
        "si.license_key, si.license_type, si.install_date, si.expire_date, "
        "COALESCE(NULLIF(si.publisher, ''), sc.publisher, '') AS publisher, "
        "si.notes "
        "FROM software_installations si "
        "LEFT JOIN equipment e ON e.id = si.equipment_id "
        "LEFT JOIN software_catalog sc ON sc.id = si.software_id "
        "WHERE 1 = 1";

    QVariantList bindings;

    const QString search = m_installSearch ? m_installSearch->text().trimmed() : QString();
    if (!search.isEmpty()) {
        sql += " AND (si.software_name LIKE ? OR sc.name LIKE ? OR si.publisher LIKE ?)";
        const QString pattern = QLatin1Char('%') + search + QLatin1Char('%');
        bindings << pattern << pattern << pattern;
    }

    const QString equipmentId = m_installEquipmentFilter
                                    ? m_installEquipmentFilter->currentData().toString()
                                    : QString();
    if (!equipmentId.isEmpty()) {
        sql += " AND si.equipment_id = ?";
        bindings << equipmentId;
    }

    sql += " ORDER BY software_name COLLATE NOCASE";

    DbQuery q = dbu::select(sql, bindings);

    int row = 0;
    while (q.next()) {
        m_installTable->insertRow(row);

        auto *equipmentItem = new QTableWidgetItem(q.value(1).toString());
        equipmentItem->setData(Qt::UserRole, q.value(0).toString());
        m_installTable->setItem(row, 0, equipmentItem);
        m_installTable->setItem(row, 1, new QTableWidgetItem(q.value(2).toString()));
        m_installTable->setItem(row, 2, new QTableWidgetItem(q.value(3).toString()));
        m_installTable->setItem(row, 3, new QTableWidgetItem(q.value(4).toString()));
        m_installTable->setItem(row, 4, new QTableWidgetItem(q.value(5).toString()));
        m_installTable->setItem(row, 5, new QTableWidgetItem(q.value(6).toString()));
        m_installTable->setItem(row, 6, new QTableWidgetItem(q.value(7).toString()));
        m_installTable->setItem(row, 7, new QTableWidgetItem(q.value(8).toString()));
        ++row;
    }

    m_installTable->resizeColumnsToContents();
    m_installTable->setSortingEnabled(true);
}

QString SoftwareDialog::selectedId(QTableWidget *table) const
{
    if (!table)
        return QString();
    const int row = table->currentRow();
    if (row < 0)
        return QString();
    auto *item = table->item(row, 0);
    return item ? item->data(Qt::UserRole).toString() : QString();
}

// ----------------------------------------------------------------------
// Каталог ПО
// ----------------------------------------------------------------------
void SoftwareDialog::addCatalogItem()
{
    SoftwareCatalogEditDialog dlg(this);
    if (dlg.exec() == QDialog::Accepted)
        loadCatalog();
}

void SoftwareDialog::editCatalogItem()
{
    const QString id = selectedId(m_catalogTable);
    if (id.isEmpty()) {
        QMessageBox::information(this, QStringLiteral("Каталог ПО"),
                                 QStringLiteral("Выберите запись для редактирования."));
        return;
    }

    SoftwareCatalogEditDialog dlg(this, id);
    if (dlg.exec() == QDialog::Accepted)
        loadCatalog();
}

void SoftwareDialog::deleteCatalogItem()
{
    const QString id = selectedId(m_catalogTable);
    if (id.isEmpty()) {
        QMessageBox::information(this, QStringLiteral("Каталог ПО"),
                                 QStringLiteral("Выберите запись для удаления."));
        return;
    }

    const QString name = m_catalogTable->item(m_catalogTable->currentRow(), 0)->text();
    if (QMessageBox::question(this, QStringLiteral("Подтверждение"),
                              QStringLiteral("Удалить <b>%1</b> из каталога ПО?").arg(name),
                              QMessageBox::Yes | QMessageBox::No) != QMessageBox::Yes)
        return;

    if (!dbu::execute("DELETE FROM software_catalog WHERE id = ?", {id})) {
        dbu::showError(this, QStringLiteral("Не удалось удалить запись каталога."));
        return;
    }

    DatabaseManager::instance().logAction("delete", "software_catalog", id,
                                          QStringLiteral("Удалено ПО: %1").arg(name));
    loadCatalog();
}

void SoftwareDialog::exportCatalogCsv()
{
    exportTableToCsv(this, QStringLiteral("software_catalog.csv"), m_catalogTable);
}

// ----------------------------------------------------------------------
// Установленное ПО
// ----------------------------------------------------------------------
void SoftwareDialog::addInstallation()
{
    SoftwareInstallEditDialog dlg(this);
    if (dlg.exec() == QDialog::Accepted)
        loadInstallations();
}

void SoftwareDialog::editInstallation()
{
    const QString id = selectedId(m_installTable);
    if (id.isEmpty()) {
        QMessageBox::information(this, QStringLiteral("Установленное ПО"),
                                 QStringLiteral("Выберите запись для редактирования."));
        return;
    }

    SoftwareInstallEditDialog dlg(this, id);
    if (dlg.exec() == QDialog::Accepted)
        loadInstallations();
}

void SoftwareDialog::deleteInstallation()
{
    const QString id = selectedId(m_installTable);
    if (id.isEmpty()) {
        QMessageBox::information(this, QStringLiteral("Установленное ПО"),
                                 QStringLiteral("Выберите запись для удаления."));
        return;
    }

    const int row = m_installTable->currentRow();
    const QString softwareName = m_installTable->item(row, 1)->text();
    const QString equipment = m_installTable->item(row, 0)->text();

    if (QMessageBox::question(this, QStringLiteral("Подтверждение"),
                              QStringLiteral("Удалить запись об установке <b>%1</b> на <b>%2</b>?")
                                  .arg(softwareName, equipment),
                              QMessageBox::Yes | QMessageBox::No) != QMessageBox::Yes)
        return;

    if (!dbu::execute("DELETE FROM software_installations WHERE id = ?", {id})) {
        dbu::showError(this, QStringLiteral("Не удалось удалить запись об установке ПО."));
        return;
    }

    DatabaseManager::instance().logAction("delete", "software_installations", id,
                                          QStringLiteral("Удалена установка ПО: %1").arg(softwareName));
    loadInstallations();
}

void SoftwareDialog::exportInstallationsCsv()
{
    exportTableToCsv(this, QStringLiteral("software_installations.csv"), m_installTable);
}

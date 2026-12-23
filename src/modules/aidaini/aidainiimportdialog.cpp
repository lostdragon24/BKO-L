// ---------------------------------------------------------------
// Этап 12Б: AidaImportDialog - пакетный импорт *.ini AIDA64/Everest.
// Матч и режимы:
//   приоритет матча: а) serialNumber == equipment.serial_number
//   (если в снимке не пуст); б) computerName/netName ==
//   equipment.network_name/alias (без учёта регистра); иначе нет.
//   1 Обновить существующие: матч -> apply(), нет матча -> skip.
//   2 Только создать новые: нет матча -> createFrom(), есть -> skip.
//   3 То и то: матч -> apply(), нет -> createFrom().
// Права: equipment_edit (обновление), equipment_add (создание).
// ---------------------------------------------------------------

#include "aidainiimportdialog.h"

#include "database/db_utils.h"
#include "database/databasemanager.h"

#include <QBrush>
#include <QCoreApplication>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QProgressDialog>
#include <QPushButton>
#include <QRadioButton>
#include <QSqlQuery>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QVBoxLayout>
#include "database/dbquery.h"

namespace {

// Человекочитаемые подписи типов локаций.
QString locationTypeLabel(const QString &type)
{
    if (type == QLatin1String("territory"))  return QStringLiteral("Территория");
    if (type == QLatin1String("building"))   return QStringLiteral("Здание");
    if (type == QLatin1String("department")) return QStringLiteral("Отдел");
    if (type == QLatin1String("floor"))      return QStringLiteral("Этаж");
    if (type == QLatin1String("warehouse"))  return QStringLiteral("Склад");
    return QStringLiteral("Кабинет");   // room и прочие
}

// Роли данных строки таблицы.
const int kPathRole   = Qt::UserRole;       // абсолютный путь файла
const int kParsedRole = Qt::UserRole + 1;   // отчёт успешно разобран

QTableWidgetItem *wrapItem(const QString &text)
{
    auto *item = new QTableWidgetItem(text);
    item->setFlags(item->flags() & ~Qt::ItemIsEditable);
    return item;
}

// Позиция строки снимка (разделитель \x1F - договорённость этапа 12А).
QString rowItem(const QString &row, int idx)
{
    return row.section(QChar(0x1F), idx, idx).trimmed();
}

} // namespace

AidaImportDialog::AidaImportDialog(QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(QStringLiteral("Импорт из AIDA/Everest (.ini)"));
    resize(860, 640);
    buildUi();
    loadLocations();
}

void AidaImportDialog::buildUi()
{
    auto *main = new QVBoxLayout(this);

    // --- Каталог отчётов ---------------------------------------------------
    auto *dirRow = new QHBoxLayout();
    m_dirEdit = new QLineEdit(this);
    m_dirEdit->setPlaceholderText(QStringLiteral("Каталог с отчётами AIDA (.ini)"));
    m_browseBtn = new QPushButton(QStringLiteral("…"), this);
    m_browseBtn->setFixedWidth(36);
    m_browseBtn->setToolTip(QStringLiteral("Выбрать каталог…"));
    dirRow->addWidget(m_dirEdit, 1);
    dirRow->addWidget(m_browseBtn);

    m_scanBtn = new QPushButton(QStringLiteral("🔍 Сканировать"), this);
    m_scanBtn->setToolTip(QStringLiteral(
        "Найти все *.ini в каталоге (рекурсивно, глубина 2) и разобрать"));
    dirRow->addWidget(m_scanBtn);
    main->addLayout(dirRow);

    // По умолчанию: app_config aida_path (этап 11А) или домашний каталог.
    const QString aidaPath =
        DatabaseManager::instance().configValue(QStringLiteral("aida_path"));
    m_dirEdit->setText(aidaPath.isEmpty() ? QDir::homePath() : aidaPath);

    // --- Таблица результатов сканирования ----------------------------------
    m_table = new QTableWidget(0, 3, this);
    m_table->setHorizontalHeaderLabels({ QStringLiteral("Файл"),
                                         QStringLiteral("Имя ПК"),
                                         QStringLiteral("Сводка (ЦП / память / диски)") });
    m_table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Stretch);
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->verticalHeader()->setVisible(false);
    main->addWidget(m_table, 1);

    // --- Режим импорта -----------------------------------------------------
    auto *modeGroup = new QGroupBox(QStringLiteral("Режим импорта"), this);
    auto *modeBox = new QVBoxLayout(modeGroup);
    modeBox->setContentsMargins(8, 4, 8, 4);
    m_modeUpdate = new QRadioButton(
        QStringLiteral("Обновить существующие (по имени/серийнику)"), modeGroup);
    m_modeCreate = new QRadioButton(
        QStringLiteral("Только создать новые (все не распознанные)"), modeGroup);
    m_modeBoth = new QRadioButton(
        QStringLiteral("Обновить существующие и создать новые"), modeGroup);
    m_modeBoth->setChecked(true);
    modeBox->addWidget(m_modeUpdate);
    modeBox->addWidget(m_modeCreate);
    modeBox->addWidget(m_modeBoth);
    main->addWidget(modeGroup);

    // --- Локация для новых -------------------------------------------------
    m_locationCombo = new QComboBox(this);
    auto *form = new QFormLayout();
    form->addRow(QStringLiteral("Локация для новых:"), m_locationCombo);
    main->addLayout(form);

    // --- Кнопки ------------------------------------------------------------
    auto *btnRow = new QHBoxLayout();
    m_statusLabel = new QLabel(this);
    m_importBtn = new QPushButton(QStringLiteral("▶ Импортировать"), this);
    m_importBtn->setDefault(true);
    btnRow->addWidget(m_statusLabel, 1);
    btnRow->addWidget(m_importBtn);
    main->addLayout(btnRow);

    connect(m_browseBtn, &QPushButton::clicked,
            this, &AidaImportDialog::browseDirectory);
    connect(m_scanBtn, &QPushButton::clicked, this, &AidaImportDialog::doScan);
    connect(m_importBtn, &QPushButton::clicked, this, &AidaImportDialog::doImport);
}

void AidaImportDialog::browseDirectory()
{
    const QString dir = QFileDialog::getExistingDirectory(
        this, QStringLiteral("Выберите каталог отчётов AIDA"), m_dirEdit->text());
    if (!dir.isEmpty())
        m_dirEdit->setText(dir);
}

// --- Локации: Тип: Здание / Этаж / Кабинет -------------------------------
void AidaImportDialog::loadLocations()
{
    m_locationCombo->clear();
    m_locationCombo->addItem(QStringLiteral("-"), QString());

    struct Loc { QString name, type, parent; };
    QHash<QString, Loc> locs;
    DbQuery q = dbu::select(
        "SELECT id, name, type, COALESCE(parent_id,'') FROM locations "
        "ORDER BY name COLLATE NOCASE");
    while (q.next()) {
        Loc l;
        l.name = q.value(1).toString();
        l.type = q.value(2).toString();
        l.parent = q.value(3).toString();
        locs.insert(q.value(0).toString(), l);
    }

    struct Option { QString label, id; };
    QList<Option> options;
    options.reserve(locs.size());
    for (auto it = locs.constBegin(); it != locs.constEnd(); ++it) {
        // Полный путь вверх по parent_id (защита от циклов).
        QStringList chain{ it.value().name };
        QString cur = it.value().parent;
        int guard = 0;
        while (!cur.isEmpty() && locs.contains(cur) && guard++ <= locs.size()) {
            chain.prepend(locs.value(cur).name);
            cur = locs.value(cur).parent;
        }
        Option o;
        o.label = QStringLiteral("%1: %2")
                      .arg(locationTypeLabel(it.value().type),
                           chain.join(QStringLiteral(" / ")));
        o.id = it.key();
        options.append(o);
    }
    std::sort(options.begin(), options.end(),
              [](const Option &a, const Option &b) { return a.label < b.label; });
    for (const Option &o : options)
        m_locationCombo->addItem(o.label, o.id);
}

// --- Сканирование ------------------------------------------------------------
QStringList AidaImportDialog::findIniFiles(const QString &dir, int depth) const
{
    QStringList out;
    const QDir parent(dir);
    if (!parent.exists())
        return out;

    const QFileInfoList files =
        parent.entryInfoList({ QStringLiteral("*.ini") }, QDir::Files);
    for (const QFileInfo &f : files)
        out << f.absoluteFilePath();
    if (depth <= 0)
        return out;

    const QFileInfoList subdirs =
        parent.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot,
                             QDir::Name | QDir::LocaleAware);
    for (const QFileInfo &d : subdirs)
        out << findIniFiles(d.absoluteFilePath(), depth - 1);
    return out;
}

void AidaImportDialog::doScan()
{
    const QString dir = m_dirEdit->text().trimmed();
    if (dir.isEmpty() || !QDir(dir).exists()) {
        QMessageBox::warning(this, QStringLiteral("Сканирование"),
            QStringLiteral("Каталог не задан или не существует:\n%1")
                .arg(dir.isEmpty() ? QStringLiteral("(пусто)") : dir));
        return;
    }

    m_table->setRowCount(0);
    m_rows.clear();

    const QStringList iniFiles = findIniFiles(dir, 2);
    if (iniFiles.isEmpty()) {
        m_statusLabel->clear();
        QMessageBox::information(this, QStringLiteral("Сканирование"),
            QStringLiteral("В каталоге нет файлов *.ini (глубина поиска 2):\n%1")
                .arg(dir));
        return;
    }

    QProgressDialog progress(QStringLiteral("Разбор отчётов…"),
                             QStringLiteral("Отменить"),
                             0, iniFiles.size(), this);
    progress.setWindowModality(Qt::WindowModal);
    progress.setMinimumDuration(0);

    int parsedCount = 0;
    for (const QString &path : iniFiles) {
        if (progress.wasCanceled())
            break;
        progress.setLabelText(QFileInfo(path).fileName());
        progress.setValue(progress.value() + 1);
        QCoreApplication::processEvents();
        if (progress.wasCanceled())
            break;

        ScanRow row;
        row.path = path;
        row.snapshot = AidaImport::parse(path, row.error);
        // Разобранным считаем отчёт, в котором есть имя ПК; прочие *.ini
        // (например desktop.ini) - ошибка: не отчёт AIDA.
        row.parsed = row.error.isEmpty()
            && (!row.snapshot.computerName.isEmpty() || !row.snapshot.netName.isEmpty());
        if (row.parsed) {
            ++parsedCount;
        } else if (row.error.isEmpty()) {
            row.error = QStringLiteral("не отчёт AIDA (нет имени ПК)");
        }
        m_rows.insert(path, row);

        const QString fileName = QFileInfo(path).fileName();
        const int r = m_table->rowCount();
        m_table->insertRow(r);

        auto *checkItem = new QTableWidgetItem(fileName);
        if (row.parsed) {
            checkItem->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable
                                | Qt::ItemIsUserCheckable);
            checkItem->setCheckState(Qt::Checked);
        } else {
            // Непарсячиеся - серые, без чекбокса, со ⚠.
            checkItem->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
            checkItem->setForeground(QBrush(Qt::gray));
        }
        checkItem->setData(kPathRole, path);
        checkItem->setData(kParsedRole, row.parsed);
        checkItem->setToolTip(path);
        m_table->setItem(r, 0, checkItem);

        const QString pcName = row.parsed
            ? (!row.snapshot.computerName.isEmpty()
                   ? row.snapshot.computerName : row.snapshot.netName)
            : QStringLiteral("⚠ (ошибка: %1)").arg(row.error);
        auto *nameItem = wrapItem(pcName);
        if (!row.parsed)
            nameItem->setForeground(QBrush(Qt::gray));
        m_table->setItem(r, 1, nameItem);

        // Сводка: ЦП / модули памяти / накопители.
        QString summary;
        if (row.parsed) {
            QStringList parts;
            if (!row.snapshot.cpus.isEmpty())
                parts << QStringLiteral("ЦП: %1")
                    .arg(rowItem(row.snapshot.cpus.first(), 0));
            parts << QStringLiteral("память: %1 мод.").arg(row.snapshot.rams.size());
            parts << QStringLiteral("диски: %1").arg(row.snapshot.storages.size());
            if (!row.snapshot.software.isEmpty())
                parts << QStringLiteral("ПО: %1").arg(row.snapshot.software.size());
            summary = parts.join(QStringLiteral(", "));
        } else {
            summary = row.error;
        }
        auto *sumItem = wrapItem(summary);
        if (!row.parsed)
            sumItem->setForeground(QBrush(Qt::gray));
        m_table->setItem(r, 2, sumItem);
    }
    progress.setValue(iniFiles.size());

    m_statusLabel->setText(QStringLiteral(
        "Найдено файлов: %1, разобрано: %2")
        .arg(QString::number(iniFiles.size()), QString::number(parsedCount)));
}

// --- Импорт ------------------------------------------------------------------
void AidaImportDialog::doImport()
{
    DatabaseManager &db = DatabaseManager::instance();

    const Mode mode = m_modeUpdate->isChecked() ? UpdateExisting
        : m_modeCreate->isChecked() ? CreateOnly : Both;

    // Сбор отмеченных (и успешно разобранных) строк.
    struct Selected { QString path; AidaImport::Snapshot snap; };
    QList<Selected> items;
    for (int r = 0; r < m_table->rowCount(); ++r) {
        const QTableWidgetItem *it = m_table->item(r, 0);
        if (!it || it->checkState() != Qt::Checked)
            continue;
        const QString path = it->data(kPathRole).toString();
        if (!m_rows.contains(path) || !m_rows.value(path).parsed)
            continue;
        const ScanRow &row = m_rows.value(path);
        items.append({ path, row.snapshot });
    }
    if (items.isEmpty()) {
        QMessageBox::information(this, QStringLiteral("Импорт"),
            QStringLiteral("Не отмечено ни одного распознанного файла.\n"
                           "Нажмите <b>Сканировать</b> и отметьте строки в таблице."));
        return;
    }

    // Права: обновление - equipment_edit, создание - equipment_add.
    const bool canEdit = db.hasPermission(QStringLiteral("equipment_edit"));
    const bool canAdd = db.hasPermission(QStringLiteral("equipment_add"));
    if (mode != CreateOnly && !canEdit) {
        QMessageBox::warning(this, QStringLiteral("Импорт"),
            QStringLiteral("Для обновления существующей техники требуется право "
                           "<b>equipment_edit</b> (Редактирование техники)."));
        return;
    }
    if (mode != UpdateExisting && !canAdd) {
        QMessageBox::warning(this, QStringLiteral("Импорт"),
            QStringLiteral("Для создания новой техники требуется право "
                           "<b>equipment_add</b> (Добавление техники)."));
        return;
    }

    // Карта существующей техники: а) серийник -> id; б) сетевое имя /
    // псевдоним (lower) -> id; первый встретившийся побеждает.
    QHash<QString, QString> bySerial;
    QHash<QString, QString> byName;
    DbQuery eq = dbu::select(
        "SELECT id, COALESCE(serial_number,''), COALESCE(network_name,''), "
        "       COALESCE(alias,'') FROM equipment");
    while (eq.next()) {
        const QString id = eq.value(0).toString();
        const QString serial = eq.value(1).toString().trimmed().toLower();
        const QString net = eq.value(2).toString().trimmed().toLower();
        const QString alias = eq.value(3).toString().trimmed().toLower();
        if (!serial.isEmpty() && !bySerial.contains(serial))
            bySerial.insert(serial, id);
        if (!net.isEmpty() && !byName.contains(net))
            byName.insert(net, id);
        if (!alias.isEmpty() && !byName.contains(alias))
            byName.insert(alias, id);
    }

    const QString locationId = m_locationCombo->currentData().toString();
    if (locationId.isEmpty() && mode != UpdateExisting) {
        const QMessageBox::StandardButton answer = QMessageBox::question(
            this, QStringLiteral("Импорт"),
            QStringLiteral("Локация для новых записей не выбрана (<b>-</b>).\n"
                           "Создать карточки без привязки к локации?"),
            QMessageBox::Yes | QMessageBox::No);
        if (answer != QMessageBox::Yes)
            return;
    }

    QProgressDialog progress(QStringLiteral("Импорт отчётов AIDA…"),
                             QStringLiteral("Отменить"),
                             0, items.size(), this);
    progress.setWindowModality(Qt::WindowModal);
    progress.setMinimumDuration(0);

    int updated = 0, created = 0, skipped = 0, failed = 0;
    QStringList errors;

    for (int i = 0; i < items.size(); ++i) {
        if (progress.wasCanceled())
            break;
        progress.setLabelText(QFileInfo(items[i].path).fileName());
        progress.setValue(i);
        QCoreApplication::processEvents();
        if (progress.wasCanceled())
            break;

        // Матч по приоритету: а) серийник; б) имя ПК (сnet/псевдоним).
        const AidaImport::Snapshot &snap = items[i].snap;
        QString matchedId;
        const QString sn = snap.serialNumber.trimmed().toLower();
        if (!sn.isEmpty())
            matchedId = bySerial.value(sn);
        if (matchedId.isEmpty()) {
            const QString nm = (!snap.computerName.isEmpty()
                ? snap.computerName : snap.netName).trimmed().toLower();
            if (!nm.isEmpty())
                matchedId = byName.value(nm);
        }

        if (!matchedId.isEmpty()) {
            if (mode == CreateOnly) {
                ++skipped;      // 1: распознан -> не создаём
                continue;
            }
            const AidaImport::ApplyResult r = AidaImport::apply(snap, matchedId);
            if (r.ok) {
                ++updated;
            } else {
                ++failed;
                errors << QFileInfo(items[i].path).fileName() + ": " + r.error;
            }
        } else {
            if (mode == UpdateExisting) {
                ++skipped;      // 1: не найден -> только отчёт
                continue;
            }
            const AidaImport::CreateResult r = AidaImport::createFrom(snap, locationId);
            if (r.ok) {
                ++created;
            } else {
                ++failed;
                errors << QFileInfo(items[i].path).fileName() + ": " + r.error;
            }
        }
    }
    progress.setValue(items.size());

    // Отчёт по счётчикам + первые 10 ошибок.
    QString report = QStringLiteral(
        "Обновлено: %1\nСоздано: %2\nПропущено: %3\nОшибок: %4")
        .arg(QString::number(updated), QString::number(created),
             QString::number(skipped), QString::number(failed));
    if (!errors.isEmpty())
        report += QStringLiteral("\n\nОшибки (первые 10):\n• ")
            + errors.mid(0, 10).join(QStringLiteral("\n• "));

    if (failed > 0)
        QMessageBox::warning(this, QStringLiteral("Импорт из AIDA"), report);
    else
        QMessageBox::information(this, QStringLiteral("Импорт из AIDA"), report);
    m_statusLabel->setText(QStringLiteral(
        "Обновлено: %1, создано: %2, пропущено: %3, ошибок: %4")
        .arg(QString::number(updated), QString::number(created),
             QString::number(skipped), QString::number(failed)));

    db.logAction(QStringLiteral("aida_import_batch"), QStringLiteral("equipment"),
                 QString(), QStringLiteral(
                     "files=%1, updated=%2, created=%3, skipped=%4, failed=%5")
        .arg(QString::number(items.size()), QString::number(updated),
             QString::number(created), QString::number(skipped),
             QString::number(failed)));

    if (updated > 0 || created > 0)
        m_importPerformed = true;
}

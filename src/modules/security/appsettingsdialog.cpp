#include "appsettingsdialog.h"
#include "database/databasemanager.h"

#include <QButtonGroup>
#include <QCheckBox>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QRadioButton>
#include <QVBoxLayout>

AppSettingsDialog::AppSettingsDialog(QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle("Настройки приложения");

    auto *main = new QVBoxLayout(this);

    // --- Группа Организация (company_name -> печать, city -> бланки) ----
    auto *orgGroup = new QGroupBox("🏢 Организация      ", this);
    auto *orgForm = new QFormLayout(orgGroup);

    m_companyEdit = new QLineEdit(orgGroup);
    m_companyEdit->setPlaceholderText("Название организации (в шапке печатных документов)");
    m_companyEdit->setToolTip("app_config.company_name - используется при формировании отчётов");
    orgForm->addRow("Название:", m_companyEdit);

    m_cityEdit = new QLineEdit(orgGroup);
    m_cityEdit->setPlaceholderText("Город для бланков (акт, ведомость, инвентаризация)");
    m_cityEdit->setToolTip("app_config.city - населённый пункт в бланках документов");
    orgForm->addRow("Город:", m_cityEdit);
    main->addWidget(orgGroup);

    // --- Группа Дерево: имя узла (tree_naming_mode) -------------------
    // Подписи радио - как в меню Вид главного окна.
    auto *treeGroup = new QGroupBox("🌳 Дерево техники - имя узла      ", this);
    treeGroup->setObjectName(QStringLiteral("treeNamingGroup"));
    auto *treeForm = new QFormLayout(treeGroup);

    // Имя узла техники (tree_naming_mode; аналог sTREENAME).
    m_namingBoth = new QRadioButton("Сетевое имя (псевдоним)", treeGroup);      // both
    m_namingBoth->setObjectName(QStringLiteral("treeNamingBoth"));
    m_namingNet = new QRadioButton("Только сетевое имя", treeGroup);            // net
    m_namingNet->setObjectName(QStringLiteral("treeNamingNet"));
    m_namingAlias = new QRadioButton("Только псевдоним", treeGroup);            // alias
    m_namingAlias->setObjectName(QStringLiteral("treeNamingAlias"));

    // Явная группа: радиокнопки имени не должны пересекаться с сортировкой.
    auto *namingButtonGroup = new QButtonGroup(treeGroup);
    namingButtonGroup->addButton(m_namingBoth);
    namingButtonGroup->addButton(m_namingNet);
    namingButtonGroup->addButton(m_namingAlias);

    auto *namingBox = new QVBoxLayout();
    namingBox->setContentsMargins(0, 0, 0, 0);
    namingBox->addWidget(m_namingBoth);
    namingBox->addWidget(m_namingNet);
    namingBox->addWidget(m_namingAlias);
    treeForm->addRow("Имя узла:", namingBox);
    main->addWidget(treeGroup);

    // --- Отдельная группа Сортировка периферии (tree_children_sort) ---
    // Свой QGroupBox/QButtonGroup обязателен: иначе QRadioButton с общим
    // родителем становится взаимоисключающим с кнопками Имя узла.
    auto *sortGroup = new QGroupBox("↕ Сортировка периферии", this);
    sortGroup->setObjectName(QStringLiteral("treeSortGroup"));
    auto *sortLayout = new QVBoxLayout(sortGroup);
    sortLayout->setContentsMargins(9, 6, 9, 6);

    m_sortAliasFirst = new QRadioButton("Псевдоним, тип", sortGroup);           // 0
    m_sortAliasFirst->setObjectName(QStringLiteral("treeSortAliasFirst"));
    m_sortTypeFirst = new QRadioButton("Тип, псевдоним", sortGroup);            // 1
    m_sortTypeFirst->setObjectName(QStringLiteral("treeSortTypeFirst"));

    auto *sortButtonGroup = new QButtonGroup(sortGroup);
    sortButtonGroup->addButton(m_sortAliasFirst);
    sortButtonGroup->addButton(m_sortTypeFirst);

    auto *sortHint = new QLabel(
        "Порядок периферийных устройств под ПК в дереве техники.", sortGroup);
    sortHint->setStyleSheet(QStringLiteral("color: #666;"));
    sortHint->setWordWrap(true);

    sortLayout->addWidget(sortHint);
    sortLayout->addWidget(m_sortAliasFirst);
    sortLayout->addWidget(m_sortTypeFirst);
    main->addWidget(sortGroup);

    // --- Группа Импорт AIDA (ключ aida_path - резерв этапа 12) -------
    auto *aidaGroup = new QGroupBox("📥 Импорт AIDA      ", this);
    auto *aidaForm = new QFormLayout(aidaGroup);

    auto *aidaRow = new QHBoxLayout();
    m_aidaPathEdit = new QLineEdit(aidaGroup);
    m_aidaPathEdit->setPlaceholderText("Каталог с отчётами AIDA64 (зарезервировано)");
    m_aidaPathEdit->setToolTip("app_config.aida_path - каталог, из которого этап 12 "
                               "будет читать отчёты AIDA");
    auto *aidaBrowseBtn = new QPushButton("…", aidaGroup);
    aidaBrowseBtn->setFixedWidth(36);
    aidaBrowseBtn->setToolTip("Выбрать каталог…");
    aidaRow->addWidget(m_aidaPathEdit, 1);
    aidaRow->addWidget(aidaBrowseBtn);
    aidaForm->addRow("Каталог отчётов:", aidaRow);
    main->addWidget(aidaGroup);

    // --- Этап 19: проверка уникальности номеров (аналог BKO) -----------
    auto *uniqGroup = new QGroupBox("🔒 Уникальные номера (проверка при сохранении)      ", this);
    auto *uniqBox = new QVBoxLayout(uniqGroup);

    m_serialUniqueCheck = new QCheckBox(
        "Проверять уникальность серийных номеров", uniqGroup);
    m_serialUniqueCheck->setToolTip(
        "app_config.serial_unique - при сохранении карточки техника с уже "
        "занятым серийным номером не сохранится (аналог настройки BKO)");
    uniqBox->addWidget(m_serialUniqueCheck);

    m_inventoryUniqueCheck = new QCheckBox(
        "Проверять уникальность инвентарных номеров", uniqGroup);
    m_inventoryUniqueCheck->setToolTip(
        "app_config.inventory_unique - включайте, если инвентарные № в вашей "
        "организации уникальны; по умолчанию выключено, потому что у комплектов "
        "(системы из множества компонентов) инвентарный № бывает общий");
    uniqBox->addWidget(m_inventoryUniqueCheck);

    main->addWidget(uniqGroup);

    main->addWidget(new QLabel(
        "Настройки сохраняются по кнопке <b>ОК</b> и применяются сразу "
        "(данные читаются из app_config)."));

    // --- Кнопки ----------------------------------------------------------
    auto *buttons = new QDialogButtonBox(
        QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    buttons->button(QDialogButtonBox::Ok)->setText("ОК");
    connect(buttons, &QDialogButtonBox::accepted, this, [this]() {
        if (saveToConfig())
            accept();
    });
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    main->addWidget(buttons);

    connect(aidaBrowseBtn, &QPushButton::clicked,
            this, &AppSettingsDialog::browseAidaPath);

    loadFromConfig();
}

void AppSettingsDialog::browseAidaPath()
{
    const QString dir = QFileDialog::getExistingDirectory(
        this, "Выберите каталог отчётов AIDA", m_aidaPathEdit->text());
    if (!dir.isEmpty())
        m_aidaPathEdit->setText(dir);
}

void AppSettingsDialog::loadFromConfig()
{
    const DatabaseManager &db = DatabaseManager::instance();

    m_companyEdit->setText(db.configValue(QStringLiteral("company_name")));
    m_cityEdit->setText(db.configValue(QStringLiteral("city")));

    // tree_naming_mode: both/net/alias (цифры 0/1/2 тоже принимаем -
    // как EquipmentTreeModel::namingModeFromConfig).
    const QString naming =
        db.configValue(QStringLiteral("tree_naming_mode"), QStringLiteral("both"))
            .trimmed().toLower();
    if (naming == QLatin1String("net") || naming == QLatin1String("1"))
        m_namingNet->setChecked(true);
    else if (naming == QLatin1String("alias") || naming == QLatin1String("2"))
        m_namingAlias->setChecked(true);
    else
        m_namingBoth->setChecked(true);   // both, 0, пусто и прочее

    // tree_children_sort: 0 -> псевдоним, тип; 1 (type_alias/type) -> тип,
    // псевдоним - как EquipmentTreeModel::childrenSortFromConfig.
    const QString sort =
        db.configValue(QStringLiteral("tree_children_sort"), QStringLiteral("0"))
            .trimmed().toLower();
    if (sort == QLatin1String("1") || sort == QLatin1String("type_alias") ||
        sort == QLatin1String("type,alias") || sort == QLatin1String("type"))
        m_sortTypeFirst->setChecked(true);
    else
        m_sortAliasFirst->setChecked(true);

    m_aidaPathEdit->setText(db.configValue(QStringLiteral("aida_path")));

    // Этап 19: серийники - как в BKO (включено), инвентарники - по умолчанию
    // нет (у комплектов инвентарный № бывает общий).
    m_serialUniqueCheck->setChecked(
        db.configValue(QStringLiteral("serial_unique"), QStringLiteral("1"))
            .trimmed() == QLatin1String("1"));
    m_inventoryUniqueCheck->setChecked(
        db.configValue(QStringLiteral("inventory_unique"), QStringLiteral("0"))
            .trimmed() == QLatin1String("1"));
}

bool AppSettingsDialog::saveToConfig()
{
    DatabaseManager &db = DatabaseManager::instance();

    // setConfigValue создаёт отсутствующие ключи (ON CONFLICT DO UPDATE).
    bool ok = db.setConfigValue(QStringLiteral("company_name"),
                                m_companyEdit->text().trimmed());
    ok = db.setConfigValue(QStringLiteral("city"),
                           m_cityEdit->text().trimmed()) && ok;

    const QString naming = m_namingNet->isChecked()
        ? QStringLiteral("net")
        : (m_namingAlias->isChecked() ? QStringLiteral("alias")
                                      : QStringLiteral("both"));
    ok = db.setConfigValue(QStringLiteral("tree_naming_mode"), naming) && ok;

    ok = db.setConfigValue(QStringLiteral("tree_children_sort"),
        m_sortTypeFirst->isChecked() ? QStringLiteral("1") : QStringLiteral("0")) && ok;

    ok = db.setConfigValue(QStringLiteral("aida_path"),
                           m_aidaPathEdit->text().trimmed()) && ok;

    // Этап 19: ключи уникальности номеров (1/0).
    ok = db.setConfigValue(QStringLiteral("serial_unique"),
        m_serialUniqueCheck->isChecked() ? QStringLiteral("1") : QStringLiteral("0")) && ok;
    ok = db.setConfigValue(QStringLiteral("inventory_unique"),
        m_inventoryUniqueCheck->isChecked() ? QStringLiteral("1") : QStringLiteral("0")) && ok;

    if (!ok) {
        QMessageBox::warning(this, "Настройки приложения",
            QString("Не удалось сохранить настройки:\n%1").arg(db.lastError()));
        return false;
    }

    db.logAction("update", "app_config", QString(), "app_settings");
    return true;
}

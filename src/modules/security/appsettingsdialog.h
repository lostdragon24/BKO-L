#ifndef APPSETTINGSDIALOG_H
#define APPSETTINGSDIALOG_H

// ---------------------------------------------------------------------
// Этап 11А: диалог Настройки приложения.
// Структурированная форма над app_config (в отличие от вкладки
// Настройки UsersDialog - не ломайте её):
//   • Организация: company_name (название для печати документов),
//                  city (город для бланков);
//   • Дерево:      tree_naming_mode (both/net/alias),
//                  tree_children_sort (0 = псевдоним, тип / 1 = тип,
//                  псевдоним - аналогично EquipmentTreeModel::setChildrenSort);
//   • Импорт AIDA: aida_path - зарезервированный ключ (подготовка к этапу 12).
// Все ключи читаются при старте (configValue) и пишутся по ОК
// (setConfigValue - отсутствующие ключи создаёт).
// ---------------------------------------------------------------------

#include <QDialog>

class QDialog;
class QCheckBox;
class QLineEdit;
class QRadioButton;

class AppSettingsDialog : public QDialog
{
    Q_OBJECT

public:
    explicit AppSettingsDialog(QWidget *parent = nullptr);

private slots:
    /** Выбор каталога отчётов AIDA (aida_path). */
    void browseAidaPath();

private:
    /** Прочитать текущие значения из app_config. */
    void loadFromConfig();
    /** Записать все ключи (setConfigValue); false - ошибка записи. */
    bool saveToConfig();

    // --- Организация ---------------------------------------------------
    QLineEdit *m_companyEdit = nullptr;   // company_name
    QLineEdit *m_cityEdit = nullptr;      // city

    // --- Дерево ----------------------------------------------------------
    QRadioButton *m_namingBoth = nullptr;   // both
    QRadioButton *m_namingNet = nullptr;    // net
    QRadioButton *m_namingAlias = nullptr;  // alias
    QRadioButton *m_sortAliasFirst = nullptr; // 0
    QRadioButton *m_sortTypeFirst = nullptr;  // 1

    // Этап 19: проверка уникальности номеров (app_config.serial_unique /
    // inventory_unique; серийники - аналог настройки BKO).
    QCheckBox *m_serialUniqueCheck = nullptr;
    QCheckBox *m_inventoryUniqueCheck = nullptr;

    // --- Импорт AIDA ----------------------------------------------------
    QLineEdit *m_aidaPathEdit = nullptr;  // aida_path
};

#endif // APPSETTINGSDIALOG_H

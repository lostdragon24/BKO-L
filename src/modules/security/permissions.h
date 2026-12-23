#ifndef SECURITY_PERMISSIONS_H
#define SECURITY_PERMISSIONS_H

// ---------------------------------------------------------------------
// Список известных прав доступа модуля безопасности.
// Каждое право хранится в таблице user_permissions (user_id, permission_key).
// Аналог флагов доступа из legacy frmSetup.vb (SETUP, PCADD, PCDEL, ...).
// ---------------------------------------------------------------------

#include <QString>
#include <QList>

namespace security {

struct PermissionInfo
{
    QString key;    // permission_key в БД
    QString title;  // русская подпись для интерфейса
};

/** Полный список известных прав приложения. */
inline QList<PermissionInfo> knownPermissions()
{
    return {
        { QStringLiteral("equipment_add"),      QStringLiteral("Добавление техники") },
        { QStringLiteral("equipment_edit"),     QStringLiteral("Редактирование техники") },
        { QStringLiteral("equipment_delete"),   QStringLiteral("Удаление техники") },
        { QStringLiteral("movements"),          QStringLiteral("Перемещения техники") },
        { QStringLiteral("cartridge"),          QStringLiteral("Учёт картриджей") },
        { QStringLiteral("network"),            QStringLiteral("Сетевой журнал") },
        { QStringLiteral("repairs"),            QStringLiteral("Ремонты и заявки") },
        { QStringLiteral("repairs_add"),        QStringLiteral("Добавление заявок") },
        { QStringLiteral("repairs_del"),        QStringLiteral("Удаление заявок") },
        { QStringLiteral("software"),           QStringLiteral("Программное обеспечение") },
        // специфика §28 legacy: uLevelPOAdd/uLevelPODel (frags поверх software)
        { QStringLiteral("software_add"),       QStringLiteral("Добавление установки ПО") },
        { QStringLiteral("software_del"),       QStringLiteral("Удаление установки ПО") },
        { QStringLiteral("warehouse"),          QStringLiteral("Склад") },
        { QStringLiteral("inventory"),          QStringLiteral("Инвентаризация") },
        { QStringLiteral("reports"),            QStringLiteral("Отчёты") },
        { QStringLiteral("maintenance"),        QStringLiteral("Техническое обслуживание") },
        { QStringLiteral("users_admin"),        QStringLiteral("Управление пользователями") },
        { QStringLiteral("dictionaries_admin"), QStringLiteral("Управление справочниками") },
        { QStringLiteral("notes_add"),          QStringLiteral("Добавление заметок") },
        { QStringLiteral("notes_del"),          QStringLiteral("Удаление заметок") },
        { QStringLiteral("import_bko"),         QStringLiteral("Импорт данных из BKO") }
    };
}

} // namespace security

#endif // SECURITY_PERMISSIONS_H

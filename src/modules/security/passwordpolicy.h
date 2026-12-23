#ifndef SECURITY_PASSWORD_POLICY_H
#define SECURITY_PASSWORD_POLICY_H

// ---------------------------------------------------------------------
// Политика паролей приложения (app_config.password_policy).
// Используется диалогами создания/редактирования пользователя и
// самостоятельной смены пароля.
// ---------------------------------------------------------------------

#include <QChar>
#include <QString>

#include "database/databasemanager.h"

namespace security {

/** Минимальная длина пароля по настройке password_policy (например,
 *  "min6"). Если значение отсутствует или некорректно — 6. */
inline int passwordMinLength()
{
    const QString policy = DatabaseManager::instance().configValue(
        QStringLiteral("password_policy"), QStringLiteral("min6"));
    QString digits;
    for (const QChar c : policy) {
        if (c.isDigit())
            digits.append(c);
    }
    const int value = digits.toInt();
    return value > 0 ? value : 6;
}

} // namespace security

#endif // SECURITY_PASSWORD_POLICY_H

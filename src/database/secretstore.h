#ifndef SECRETSTORE_H
#define SECRETSTORE_H

#include <QString>

/**
 * Хранение паролей подключения к БД в системном хранилище секретов:
 * Windows Credential Manager, Linux Secret Service/KWallet, macOS Keychain.
 *
 * Через QtKeychain. Пароли никогда не пишутся в QSettings/INI. Если
 * хранилище недоступно, приложение работает без сохранения пароля.
 */
class SecretStore
{
public:
    /** Сервис-пространство ключей приложения. */
    static QString serviceName();

    /** Ключ вида mysql/host:port/db/user (без пароля). */
    static QString connectionKey(const QString& host, int port,
                                 const QString& dbName, const QString& user);

    static bool isAvailable();

    static bool read(const QString& key, QString* value, QString* error = nullptr);
    static bool write(const QString& key, const QString& value, QString* error = nullptr);
    static bool remove(const QString& key, QString* error = nullptr);
};

#endif // SECRETSTORE_H

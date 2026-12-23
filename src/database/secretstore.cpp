#include "secretstore.h"

#ifdef BKO_HAVE_QTKEYCHAIN
#include <QEventLoop>
#include <QTimer>
#include "keychain.h"
#endif

namespace {

void setError(QString* target, const QString& text)
{
    if (target)
        *target = text;
}

#ifdef BKO_HAVE_QTKEYCHAIN
QString jobError(const QKeychain::Job& job)
{
    if (job.error() == QKeychain::NoError)
        return QString();
    if (job.error() == QKeychain::EntryNotFound)
        return QStringLiteral("Сохранённый пароль не найден.");
    const QString text = job.errorString().trimmed();
    if (!text.isEmpty())
        return text;
    return QStringLiteral("Ошибка системного хранилища паролей (код %1).")
        .arg(static_cast<int>(job.error()));
}

bool runJob(QKeychain::Job& job, QString* error)
{
    QEventLoop loop;
    QTimer timer;
    timer.setSingleShot(true);
    QObject::connect(&timer, &QTimer::timeout, &loop, &QEventLoop::quit);
    QObject::connect(&job, &QKeychain::Job::finished, &loop, &QEventLoop::quit);
    timer.start(15000);
    job.start();
    if (timer.isActive())
        loop.exec();
    if (job.error() != QKeychain::NoError) {
        setError(error, jobError(job));
        return false;
    }
    return true;
}
#endif

} // namespace

QString SecretStore::serviceName()
{
    return QStringLiteral("basekomp2");
}

QString SecretStore::connectionKey(const QString& host, int port,
                                   const QString& dbName, const QString& user)
{
    return QStringLiteral("mysql/%1:%2/%3/%4")
        .arg(host.trimmed().toLower())
        .arg(port)
        .arg(dbName.trimmed())
        .arg(user.trimmed());
}

bool SecretStore::isAvailable()
{
#ifdef BKO_HAVE_QTKEYCHAIN
    return QKeychain::isAvailable();
#else
    return false;
#endif
}

bool SecretStore::read(const QString& key, QString* value, QString* error)
{
    if (value)
        value->clear();
#ifdef BKO_HAVE_QTKEYCHAIN
    QKeychain::ReadPasswordJob job(serviceName());
    job.setAutoDelete(false);
    job.setKey(key);
    if (!runJob(job, error))
        return false;
    if (value)
        *value = job.textData();
    return true;
#else
    Q_UNUSED(key);
    setError(error, QStringLiteral(
        "Системное хранилище паролей не подключено при сборке."));
    return false;
#endif
}

bool SecretStore::write(const QString& key, const QString& value, QString* error)
{
#ifdef BKO_HAVE_QTKEYCHAIN
    QKeychain::WritePasswordJob job(serviceName());
    job.setAutoDelete(false);
    job.setKey(key);
    job.setTextData(value);
    return runJob(job, error);
#else
    Q_UNUSED(key);
    Q_UNUSED(value);
    setError(error, QStringLiteral(
        "Системное хранилище паролей не подключено при сборке."));
    return false;
#endif
}

bool SecretStore::remove(const QString& key, QString* error)
{
#ifdef BKO_HAVE_QTKEYCHAIN
    QKeychain::DeletePasswordJob job(serviceName());
    job.setAutoDelete(false);
    job.setKey(key);
    return runJob(job, error);
#else
    Q_UNUSED(key);
    setError(error, QStringLiteral(
        "Системное хранилище паролей не подключено при сборке."));
    return false;
#endif
}

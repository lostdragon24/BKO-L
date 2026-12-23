#include "xorcipher.h"

#include <QChar>
#include <QString>

namespace xorcipher {

QString xorCrypt(const QString &text, bool encrypt)
{
    Q_UNUSED(encrypt);   // шифр симметричный: обе операции совпадают

    if (text.isEmpty())
        return text;

    // XOR посимвольно по UTF-16-юнитам (QChar). Операция биективна на
    // уровне кодовых единиц, поэтому roundtrip гарантирован для любого
    // текста. Примечание: XOR-наброски ASCII-ключом не меняют ASCII-байты,
    // так что для ASCII-паролей (все legacy-данные) результат идентичен
    // побайтовому ANSI-XOR оригинала EncryptDecrypt.
    const QString key = QString::fromLatin1(kKey());
    QString result;
    result.reserve(text.size());

    for (int i = 0; i < text.size(); ++i) {
        const ushort mixed = static_cast<ushort>(
            text.at(i).unicode() ^ key.at(i % key.size()).unicode());
        result.append(QChar::fromUcs2(mixed));
    }

    return result;
}

bool isSaneDecoded(const QString &decoded)
{
    if (decoded.isEmpty())
        return true;

    // Управляющие символы после XOR - признак того, что строка
    // не расшифрована (например, хранилась открытым текстом).
    for (const QChar ch : decoded) {
        const ushort u = ch.unicode();
        if (u < 32 && u != '\t')
            return false;
    }
    return true;
}

} // namespace xorcipher

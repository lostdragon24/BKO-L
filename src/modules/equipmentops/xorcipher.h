#ifndef XORCIPHER_H
#define XORCIPHER_H

#include <QString>

/**
 * Этап 8: legacy-шифрение паролей BKO (EncryptDecrypt, MOD_DATABASE:185–195).
 *
 * Алгоритм: каждый символ текста XOR-ится посимвольно с символами
 * ключа 1234567890 (i-й символ текста ↔ ключ[(i-1) mod 10]).
 * Шифр бесключево-симметричный: повторное применение к зашифрованной
 * строке возвращает исходный текст.
 *
 * В порту операция выполняется по UTF-16-юнитам (QChar::unicode), что
 * даёт корректный roundtrip для любого текста, включая кириллицу.
 * Для ASCII-паролей (все legacy-данные) результат посимвольно
 * совпадает с ANSI-XOR оригинала EncryptDecrypt.
 */
namespace xorcipher {

/** Ключ legacy-шифра BKO (EncryptDecrypt). */
inline const char *kKey() { return "1234567890"; }

/**
 * Симметричное преобразование (encrypt = true - зашифровать,
 * encrypt = false - расшифровать; обе операции идентичны, флаг
 * оставлен для читаемости кода, как в сигнатуре legacy EncryptDecrypt).
 */
QString xorCrypt(const QString &text, bool encrypt = true);

/**
 * Эвристика строка Зашифрована корректно? - после расшифровки
 * не должно остаться непечатаемых управляющих символов.
 * Нужна для legacy-совместимости: plaintext-пароли, внесённые
 * вашей редакцией шифрования, показываются как есть.
 */
bool isSaneDecoded(const QString &decoded);

} // namespace xorcipher

#endif // XORCIPHER_H

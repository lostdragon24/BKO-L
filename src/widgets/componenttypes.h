#ifndef COMPONENTTYPES_H
#define COMPONENTTYPES_H

#include <QString>
#include <QStringList>
#include <QVector>

/**
 * Описание типа комплектующего: код, отображаемое название и подписи
 * для четырёх текстовых характеристик и числового поля.
 */
struct ComponentTypeInfo
{
    QString code;
    QString title;
    QString spec1Label;
    QString spec2Label;
    QString spec3Label;
    QString spec4Label;
    QString num1Label;
    QString unit;
    /** Обратная связь: Инвентарный № имеет смысл только у отдельных
     *  устройств (монитор/принтер/сканер/ИБП/модем); у встраиваемых
     *  комплектующих (ЦП/память/накопители/плата/БП/корпус/…) поле
     *  скрывается - глобальная нумерация техники ведётся в карточке. */
    bool inventory = true;
    /** Скрыть характеристику 3/4 или числовое поле (слот схемы не
     *  используется типом). Скрытые поля при сохранении значения НЕ
     *  теряют: loadData заполняет их из БД, save пишет обратно. */
    bool spec3 = true;
    bool spec4 = true;
    bool num1 = true;
};

namespace componenttypes {

inline const QVector<ComponentTypeInfo> &all()
{
    static const QVector<ComponentTypeInfo> types = {
        { QStringLiteral("cpu"), QStringLiteral("Процессор"),
         QStringLiteral("Частота"), QStringLiteral("Сокет"),
         QStringLiteral("Ядра/потоки"), QStringLiteral("Производитель"),
         QStringLiteral("TDP, Вт"), QStringLiteral("Вт"),
         false, true, false, true },
        { QStringLiteral("ram"), QStringLiteral("Память"),
         QStringLiteral("Объём, ГБ"), QStringLiteral("Частота, МГц"),
         QStringLiteral("Тип"), QStringLiteral("Форм-фактор"),
         QStringLiteral("Количество модулей"), QStringLiteral("шт."),
         false, true, true, false },
        { QStringLiteral("storage"), QStringLiteral("Накопитель"),
         QStringLiteral("Объём, ГБ"), QStringLiteral("Интерфейс"),
         QStringLiteral("Тип"), QStringLiteral("Форм-фактор"),
         QStringLiteral("Скорость чтения, МБ/с"), QStringLiteral("МБ/с"),
         false, true, true, true },
        { QStringLiteral("gpu"), QStringLiteral("Видеокарта"),
         QStringLiteral("Объём памяти, ГБ"), QStringLiteral("Тип памяти"),
         QStringLiteral("Разъём"), QStringLiteral("Производитель чипа"),
         QStringLiteral("Ширина шины, бит"), QStringLiteral("бит"),
         false, false, true, true },
        { QStringLiteral("motherboard"), QStringLiteral("Материнская плата"),
         QStringLiteral("Сокет"), QStringLiteral("Чипсет"),
         QStringLiteral("Форм-фактор"), QStringLiteral("Слоты памяти"),
         QStringLiteral("Макс. память, ГБ"), QStringLiteral("ГБ"),
         false, true, true, true },
        { QStringLiteral("psu"), QStringLiteral("Блок питания"),
         QStringLiteral("Мощность, Вт"), QStringLiteral("Стандарт"),
         QStringLiteral("Разъёмы"), QStringLiteral("Модульный"),
         QStringLiteral("Мощность, Вт"), QStringLiteral("Вт"),
         false, true, true, true },
        { QStringLiteral("case"), QStringLiteral("Корпус"),
         QStringLiteral("Форм-фактор"), QStringLiteral("Типоразмер"),
         QStringLiteral("Отсеки"), QStringLiteral("Цвет"),
         QStringLiteral("Высота, мм"), QStringLiteral("мм"),
         false, true, true, true },
        { QStringLiteral("optical"), QStringLiteral("Оптический привод"),
         QStringLiteral("Тип"), QStringLiteral("Интерфейс"),
         QStringLiteral("Скорость чтения"), QStringLiteral("Запись"),
         QStringLiteral("Скорость, ×"), QStringLiteral("×"),
         false, true, true, true },
        { QStringLiteral("sound"), QStringLiteral("Звуковая карта"),
         QStringLiteral("Тип"), QStringLiteral("Каналы"),
         QStringLiteral("Интерфейс"), QStringLiteral("Чип"),
         QStringLiteral("Каналы"), QStringLiteral("кан."),
         false, true, true, true },
        { QStringLiteral("network"), QStringLiteral("Сетевой адаптер"),
         QStringLiteral("Тип"), QStringLiteral("IP-адрес"),
         QStringLiteral("Интерфейс"), QStringLiteral("MAC"),
         QStringLiteral("Скорость, Мбит/с"), QStringLiteral("Мбит/с"),
         false, true, true, true },
        // Этап 8 (спецификация §7.2, группы gbCreader/gbModem/gbUSB/gbPCI):
        // legacy-группы, импортируемые из одноимённых полей kompy.
        // Дисковод FDD убран как устаревшая сущность: в новых базах
        // не создаётся и не импортируется.
        { QStringLiteral("cardreader"), QStringLiteral("Картридер (Creader)"),
         QStringLiteral("Интерфейс"), QStringLiteral("Тип"),
         QStringLiteral("Поддерживаемые карты"), QStringLiteral("Производитель"),
         QStringLiteral("Слотов, шт."), QStringLiteral("шт."),
         false, true, true, true },
        { QStringLiteral("modem"), QStringLiteral("Модем"),
         QStringLiteral("Стандарт"), QStringLiteral("Порт"),
         QStringLiteral("Прошивка"), QStringLiteral("Производитель"),
         QStringLiteral("Скорость, Кбит/с"), QStringLiteral("Кбит/с") },
        { QStringLiteral("usb"), QStringLiteral("USB-устройство"),
         QStringLiteral("Тип устройства"), QStringLiteral("Интерфейс"),
         QStringLiteral("Характеристика 3"), QStringLiteral("Характеристика 4"),
         QStringLiteral("Портов, шт."), QStringLiteral("шт."),
         false, true, true, true },
        { QStringLiteral("pci"), QStringLiteral("PCI-устройство"),
         QStringLiteral("Слот"), QStringLiteral("Тип устройства"),
         QStringLiteral("Прошивка"), QStringLiteral("Производитель"),
         QStringLiteral("Слотов, шт."), QStringLiteral("шт."),
         false, true, true, true },
        { QStringLiteral("monitor"), QStringLiteral("Монитор"),
         QStringLiteral("Диагональ, \""), QStringLiteral("Разрешение"),
         QStringLiteral("Тип матрицы"), QStringLiteral("Частота, Гц"),
         QStringLiteral("Диагональ, \""), QStringLiteral("\"") },
        { QStringLiteral("keyboard"), QStringLiteral("Клавиатура"),
         QStringLiteral("Тип"), QStringLiteral("Интерфейс"),
         QStringLiteral("Раскладка"), QStringLiteral("Подсветка"),
         QStringLiteral("Количество клавиш"), QStringLiteral("шт."),
         false, true, true, true },
        { QStringLiteral("mouse"), QStringLiteral("Мышь"),
         QStringLiteral("Тип"), QStringLiteral("Интерфейс"),
         QStringLiteral("DPI"), QStringLiteral("Количество кнопок"),
         QStringLiteral("DPI"), QStringLiteral("dpi"),
         false, true, true, true },
        { QStringLiteral("printer"), QStringLiteral("Принтер"),
         QStringLiteral("Тип печати"), QStringLiteral("Формат"),
         QStringLiteral("Скорость, стр/мин"), QStringLiteral("Двусторонняя печать"),
         QStringLiteral("Скорость, стр/мин"), QStringLiteral("стр/мин") },
        { QStringLiteral("scanner"), QStringLiteral("Сканер"),
         QStringLiteral("Тип"), QStringLiteral("Формат"),
         QStringLiteral("Разрешение, dpi"), QStringLiteral("Интерфейс"),
         QStringLiteral("Разрешение, dpi"), QStringLiteral("dpi") },
        { QStringLiteral("ups"), QStringLiteral("ИБП"),
         QStringLiteral("Мощность, ВА"), QStringLiteral("Мощность, Вт"),
         QStringLiteral("Время автономии"), QStringLiteral("Тип"),
         QStringLiteral("Мощность, ВА"), QStringLiteral("ВА") },
        { QStringLiteral("other"), QStringLiteral("Другое"),
         QStringLiteral("Характеристика 1"), QStringLiteral("Характеристика 2"),
         QStringLiteral("Характеристика 3"), QStringLiteral("Характеристика 4"),
         QStringLiteral("Числовое значение"), QString(),
         false, true, true, true }
    };
    return types;
}

inline QString title(const QString &code)
{
    for (const ComponentTypeInfo &info : all()) {
        if (info.code == code)
            return info.title;
    }
    return code.isEmpty() ? QStringLiteral("Не указан") : code;
}

inline QVector<ComponentTypeInfo> forGroup(const QString &group)
{
    QStringList codes;
    if (group == QLatin1String("pc")) {
        codes = { QStringLiteral("cpu"), QStringLiteral("ram"), QStringLiteral("storage"),
                 QStringLiteral("gpu"), QStringLiteral("motherboard"), QStringLiteral("psu"),
                 QStringLiteral("case"), QStringLiteral("optical"), QStringLiteral("sound"),
                 QStringLiteral("network"),
                 QStringLiteral("cardreader"),
                 QStringLiteral("modem"), QStringLiteral("usb"), QStringLiteral("pci") };
    } else if (group == QLatin1String("peripherals")) {
        codes = { QStringLiteral("monitor"), QStringLiteral("keyboard"), QStringLiteral("mouse"),
                 QStringLiteral("printer"), QStringLiteral("scanner"), QStringLiteral("ups"),
                 QStringLiteral("other") };
    }

    QVector<ComponentTypeInfo> result;
    result.reserve(codes.size());
    for (const QString &code : codes) {
        for (const ComponentTypeInfo &info : all()) {
            if (info.code == code) {
                result.append(info);
                break;
            }
        }
    }
    return result;
}

} // namespace componenttypes

#endif // COMPONENTTYPES_H

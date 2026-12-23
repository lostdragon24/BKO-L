#-------------------------------------------------
#
# Project created by QtCreator 2024-02-12 for OpenSUSE 15.6
#
#-------------------------------------------------

QT       += core gui sql concurrent network printsupport

greaterThan(QT_MAJOR_VERSION, 4): QT += widgets

TARGET = basekomp2
TEMPLATE = app

# Версия приложения
VERSION = 2.0.0.b.2
DEFINES += APP_VERSION=\\\"$$VERSION\\\"
DEFINES += QT_DEPRECATED_WARNINGS

# Стиль C++17
CONFIG += c++17
CONFIG += debug_and_release

# Системное хранилище паролей БД. Заголовки QtKeychain лежат в
# third_party/qtkeychain; на Linux достаточно runtime-библиотеки
# libqt6keychain.so.1. Для Windows положите qt6keychain.lib в
# third_party/qtkeychain/lib и раскомментируйте блок win32 ниже.
unix:!macx {
    exists(/usr/lib/x86_64-linux-gnu/libqt6keychain.so.1) {
        DEFINES += BKO_HAVE_QTKEYCHAIN
        INCLUDEPATH += $$PWD/third_party/qtkeychain
        LIBS += -l:libqt6keychain.so.1
    }
}
 win32:exists($$PWD/third_party/qtkeychain/lib/qt6keychain.lib) {
     DEFINES += BKO_HAVE_QTKEYCHAIN
     INCLUDEPATH += $$PWD/third_party/qtkeychain
     LIBS += -L$$PWD/third_party/qtkeychain/lib -lqt6keychain
 }

# Пути для Linux
unix:!macx {
    QMAKE_LFLAGS += -Wl,-rpath,\'\$$ORIGIN/libs\'
}

# Windows: кодировка исходников UTF-8 без BOM (MSVC иначе считает их CP1251
# и портит кириллицу в строковых литералах), иконка exe из app.rc/app.ico.
win32 {
    msvc: QMAKE_CXXFLAGS += /utf-8
    RC_FILE = $$PWD/app.rc
    # rc.exe/windres ищут app.ico относительно каталога сборки — добавляем
    # корень проекта в include-пути компилятора ресурсов.
    INCLUDEPATH += $$PWD
}

# Директории для выходных файлов.
# На Windows при debug_and_release конфигурации разделены, иначе объектники
# debug и release перезаписывают друг друга. На Linux оставляем прежнюю
# раскладку (bin/basekomp2), чтобы не ломать scripts/build.sh и install.sh.
win32 {
    CONFIG(debug, debug|release) {
        DESTDIR = bin/debug
        OBJECTS_DIR = build/debug/.obj
        MOC_DIR = build/debug/.moc
        RCC_DIR = build/debug/.rcc
        UI_DIR = build/debug/.ui
    } else {
        DESTDIR = bin/release
        OBJECTS_DIR = build/release/.obj
        MOC_DIR = build/release/.moc
        RCC_DIR = build/release/.rcc
        UI_DIR = build/release/.ui
    }
}
!win32 {
    DESTDIR = bin
    OBJECTS_DIR = build/.obj
    MOC_DIR = build/.moc
    RCC_DIR = build/.rcc
    UI_DIR = build/.ui
}

# Подключаем модули
include(database/database.pri)
include(dialogs/dialogs.pri)
include(mainwindow/mainwindow.pri)
include(models/models.pri)
include(widgets/widgets.pri)

# Функциональные модули
include(modules/maintenance/maintenance.pri)
include(modules/import/import.pri)
# Зависимости заголовков от включённых файлов modules/...: qmake должен
# отслеживать их для каждого .cpp (иначе при изменении заголовка модуля
# пересобираются не все TU и бинарник получает несовместимые layoutы -
# так случилось 01.11.2025).
DEPENDPATH += $$PWD

include(modules/periphery/periphery.pri)
include(modules/equipmentops/equipmentops.pri)
include(modules/movements/movements.pri)
include(modules/network/network.pri)
include(modules/netscan/netscan.pri)
include(modules/printerstatus/printerstatus.pri)
include(modules/upsstatus/upsstatus.pri)
include(modules/switchstatus/switchstatus.pri)
include(modules/repairs/repairs.pri)
include(modules/software/software.pri)
include(modules/zipstore/zipstore.pri)
include(modules/reports/reports.pri)
include(modules/security/security.pri)
include(modules/search/search.pri)
include(modules/inventory/inventory.pri)
include(modules/aidaini/aidaini.pri)
include(modules/printing/printing.pri)

# Ресурсы
RESOURCES += resources.qrc

# Исходные файлы
SOURCES += \
    main.cpp

HEADERS +=

FORMS +=

DISTFILES += \
    README.md \
    INSTALL \
    CHANGELOG.md

# Модуль aidaini: парсер ini-отчётов AIDA64/Everest
# и диалог пакетного импорта.
# Парсер UI-независим; namespace AidaImport.

INCLUDEPATH += $$PWD

HEADERS += \
    $$PWD/aidaini.h \
    $$PWD/aidainiimportdialog.h

SOURCES += \
    $$PWD/aidaini.cpp \
    $$PWD/aidainiimportdialog.cpp

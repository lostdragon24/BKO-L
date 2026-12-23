# Этап 20 (пп. 2): универсальный складской модуль - ядро, портированное
# из программы ZIP (/home/alex/develop/ZIP/, GPLv2). Таблицы в общей базе
# (миграция 14, префикс zi_). UI-диалог добавляется этапом 20Б.
INCLUDEPATH += $$PWD

HEADERS += \
    $$PWD/zipstore.h \
    $$PWD/zipstoredialog.h \
    $$PWD/dispatchdialog.h \
    $$PWD/issuefromstoredialog.h

SOURCES += \
    $$PWD/zipstore.cpp \
    $$PWD/zipstoredialog.cpp \
    $$PWD/dispatchdialog.cpp \
    $$PWD/issuefromstoredialog.cpp

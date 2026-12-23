# Модуль printing (этап 6): печатная система - аналог MOD_OPENOFFICE.
# Сборка HTML-документов (DocumentGenerator) и диалог печати/экспорта
# (PrintPreviewDialog, QPrintPreviewWidget/QPrinter). Без вызовов OOo.
INCLUDEPATH += $$PWD

HEADERS += \
    $$PWD/documenttemplates.h \
    $$PWD/printpreview.h

SOURCES += \
    $$PWD/documenttemplates.cpp \
    $$PWD/printpreview.cpp

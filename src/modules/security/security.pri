# Модуль безопасности: пользователи, права, журнал действий, настройки
INCLUDEPATH += $$PWD

HEADERS += \
    $$PWD/security.h \
    $$PWD/permissions.h \
    $$PWD/passwordpolicy.h \
    $$PWD/usereditdialog.h \
    $$PWD/passwordchangedialog.h \
    $$PWD/appsettingsdialog.h \
    $$PWD/dbmaintenancedialog.h

SOURCES += \
    $$PWD/security.cpp \
    $$PWD/usereditdialog.cpp \
    $$PWD/passwordchangedialog.cpp \
    $$PWD/appsettingsdialog.cpp \
    $$PWD/dbmaintenancedialog.cpp

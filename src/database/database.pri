# Подсистема базы данных

INCLUDEPATH += $$PWD

HEADERS += \
    $$PWD/baseline_schema.h \
    $$PWD/baseline_schema_mysql.h \
    $$PWD/baseschema.h \
    $$PWD/databasemanager.h \
    $$PWD/db_utils.h \
    $$PWD/dbquery.h \
    $$PWD/migrations.h \
    $$PWD/mysqlbackup.h \
    $$PWD/secretstore.h \
    $$PWD/sqldialect.h

SOURCES += \
    $$PWD/baseline_schema.cpp \
    $$PWD/baseline_schema_mysql.cpp \
    $$PWD/baseschema.cpp \
    $$PWD/databasemanager.cpp \
    $$PWD/dbquery.cpp \
    $$PWD/migrations.cpp \
    $$PWD/mysqlbackup.cpp \
    $$PWD/secretstore.cpp \
    $$PWD/sqldialect.cpp

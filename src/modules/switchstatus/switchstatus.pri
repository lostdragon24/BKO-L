# SNMP-порты управляемых коммутаторов/маршрутизаторов:
# IF-MIB + BRIDGE-MIB/Q-BRIDGE-MIB, сопоставление MAC с карточками.
INCLUDEPATH += $$PWD
HEADERS += \
    $$PWD/switchsnmp.h \
    $$PWD/switchjournal.h
SOURCES += \
    $$PWD/switchsnmp.cpp \
    $$PWD/switchjournal.cpp

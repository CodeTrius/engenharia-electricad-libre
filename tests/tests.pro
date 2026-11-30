QT += core gui widgets testlib

TEMPLATE = app
CONFIG += console testcase c++17
TARGET = electricad_tests

isEmpty(LIBRECAD_SOURCE) {
    error("Defina LIBRECAD_SOURCE com a pasta do codigo-fonte do LibreCAD 2.2.1.5")
}

INCLUDEPATH += ../src
INCLUDEPATH += $$LIBRECAD_SOURCE/librecad/src/plugins
DESTDIR = ../build/tests
OBJECTS_DIR = ../build/tests/obj
MOC_DIR = ../build/tests/moc

win32-msvc* {
    QMAKE_CXXFLAGS += /utf-8
}

SOURCES += \
    test_electrical_model.cpp \
    ../src/batch_operations.cpp \
    ../src/board_hierarchy.cpp \
    ../src/circuit_planner.cpp \
    ../src/circuit_sizing.cpp \
    ../src/conduit_sizing.cpp \
    ../src/correction_factors.cpp \
    ../src/demand_analyzer.cpp \
    ../src/drawing_service.cpp \
    ../src/electrical_model.cpp \
    ../src/feeder_sizing.cpp \
    ../src/material_estimator.cpp \
    ../src/memorial.cpp \
    ../src/odt_writer.cpp \
    ../src/protection_devices.cpp \
    ../src/project_validator.cpp \
    ../src/report_exporter.cpp \
    ../src/short_circuit.cpp \
    ../src/room_containment.cpp \
    ../src/room_detector.cpp \
    ../src/room_annotations.cpp \
    ../src/sheet_layout.cpp \
    ../src/room_geometry.cpp \
    ../src/room_boundaries.cpp \
    ../src/room_requirements.cpp \
    ../src/service_entrance.cpp \
    ../src/wiring_routes.cpp \
    ../src/wiring_plan.cpp \
    ../src/wall_routing.cpp \
    ../src/voltage_drop.cpp

HEADERS += \
    ../src/batch_operations.h \
    ../src/circuit_planner.h \
    ../src/circuit_sizing.h \
    ../src/conduit_sizing.h \
    ../src/demand_analyzer.h \
    ../src/drawing_service.h \
    ../src/electrical_model.h \
    ../src/material_estimator.h \
    ../src/memorial.h \
    ../src/odt_writer.h \
    ../src/project_validator.h \
    ../src/report_exporter.h \
    ../src/room_containment.h \
    ../src/room_detector.h \
    ../src/room_annotations.h \
    ../src/room_geometry.h \
    ../src/room_requirements.h \
    ../src/service_entrance.h \
    ../src/wiring_routes.h \
    ../src/wiring_plan.h \
    ../src/wall_routing.h \
    ../src/voltage_drop.h



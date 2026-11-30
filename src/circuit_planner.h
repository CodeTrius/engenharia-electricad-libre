#ifndef CIRCUIT_PLANNER_H
#define CIRCUIT_PLANNER_H

#include "electrical_model.h"

#include <QList>
#include <QMap>
#include <QString>

struct CircuitPlanningRules {
    double lightingMaxVA {1200.0};
    double generalOutletMaxVA {1800.0};
    double serviceOutletMaxVA {2200.0};
    int firstCircuitNumber {1};
    int branchVoltage {127};
    bool dedicatedEquipmentPerPoint {true};
};

struct CircuitPlanAssignment {
    QString pointId;
    QString pointDescription;
    QString room;
    QString type;
    QString currentCircuit;
    QString suggestedCircuit;
    QString category;
    double loadVA {0.0};
    QString status;
};

struct CircuitPlanCircuit {
    CircuitConfig config;
    QString category;
    int pointCount {0};
    double loadVA {0.0};
};

struct CircuitPlanResult {
    QList<CircuitPlanAssignment> assignments;
    QList<CircuitPlanCircuit> circuits;
    int reassignedPointCount {0};
    int unchangedPointCount {0};
    int pendingPointCount {0};
};

namespace CircuitPlanner {

CircuitPlanResult analyze(const QList<ElectricalPoint> &points,
                          const QList<CircuitConfig> &circuits,
                          const QList<RoomConfig> &rooms,
                          const CircuitPlanningRules &rules);
QMap<QString, QString> assignmentMap(const CircuitPlanResult &plan);
QString categoryLabel(const QString &category);
QString buildCsv(const CircuitPlanResult &plan,
                 const CircuitPlanningRules &rules);

} // namespace CircuitPlanner

#endif // CIRCUIT_PLANNER_H

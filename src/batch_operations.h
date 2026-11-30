#ifndef BATCH_OPERATIONS_H
#define BATCH_OPERATIONS_H

#include "electrical_model.h"

#include <QList>
#include <QMap>
#include <QSet>
#include <QString>

struct CircuitAssignmentResult {
    QList<ElectricalPoint> changedPoints;
    QList<ManualRoute> changedRoutes;
    int updatedRouteCount {0};
    int removedRouteCount {0};
};

namespace BatchOperations {

CircuitAssignmentResult assignCircuit(
    const QList<ElectricalPoint> &points,
    const QList<ManualRoute> &routes,
    const QSet<QString> &selectedPointIds,
    const QString &targetCircuit,
    qint64 firstRevision);

CircuitAssignmentResult applyCircuitPlan(
    const QList<ElectricalPoint> &points,
    const QList<ManualRoute> &routes,
    const QMap<QString, QString> &pointAssignments,
    qint64 firstRevision);

} // namespace BatchOperations

#endif // BATCH_OPERATIONS_H

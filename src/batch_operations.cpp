#include "batch_operations.h"

#include <QMap>

namespace {

QString routeCircuit(const ManualRoute &route,
                     const QMap<QString, QString> &pointCircuits,
                     bool *valid)
{
    const QString fromCircuit = route.fromPointId.isEmpty()
        ? QString() : pointCircuits.value(route.fromPointId);
    const QString toCircuit = route.toPointId.isEmpty()
        ? QString() : pointCircuits.value(route.toPointId);

    if (route.fromPointId.isEmpty() && route.toPointId.isEmpty()) {
        *valid = false;
        return QString();
    }
    if (route.fromPointId.isEmpty()) {
        *valid = !toCircuit.isEmpty();
        return toCircuit;
    }
    if (route.toPointId.isEmpty()) {
        *valid = !fromCircuit.isEmpty();
        return fromCircuit;
    }
    *valid = !fromCircuit.isEmpty() &&
             fromCircuit.compare(toCircuit, Qt::CaseInsensitive) == 0;
    return *valid ? fromCircuit : QString();
}

} // namespace

CircuitAssignmentResult BatchOperations::assignCircuit(
    const QList<ElectricalPoint> &points,
    const QList<ManualRoute> &routes,
    const QSet<QString> &selectedPointIds,
    const QString &targetCircuit,
    qint64 firstRevision)
{
    CircuitAssignmentResult result;
    const QString normalizedTarget = targetCircuit.trimmed().toUpper();
    if (normalizedTarget.isEmpty() || selectedPointIds.isEmpty()) return result;

    QMap<QString, QString> pointCircuits;
    qint64 revision = firstRevision;
    for (const ElectricalPoint &point : points) {
        if (point.deleted) continue;
        const bool selected = selectedPointIds.contains(point.id);
        pointCircuits.insert(point.id,
                             selected ? normalizedTarget : point.circuit);
        if (!selected ||
            point.circuit.compare(normalizedTarget, Qt::CaseInsensitive) == 0) {
            continue;
        }
        ElectricalPoint changed = point;
        changed.circuit = normalizedTarget;
        changed.revision = revision++;
        result.changedPoints.append(changed);
    }

    for (const ManualRoute &route : routes) {
        if (route.deleted) continue;
        const bool touchesSelection =
            selectedPointIds.contains(route.fromPointId) ||
            selectedPointIds.contains(route.toPointId);
        if (!touchesSelection) continue;

        bool valid = false;
        const QString newCircuit = routeCircuit(route, pointCircuits, &valid);
        if (!valid) {
            ManualRoute changed = route;
            changed.deleted = true;
            changed.revision = revision++;
            result.changedRoutes.append(changed);
            ++result.removedRouteCount;
        } else if (route.circuit.compare(newCircuit, Qt::CaseInsensitive) != 0) {
            ManualRoute changed = route;
            changed.circuit = newCircuit;
            changed.revision = revision++;
            result.changedRoutes.append(changed);
            ++result.updatedRouteCount;
        }
    }
    return result;
}

CircuitAssignmentResult BatchOperations::applyCircuitPlan(
    const QList<ElectricalPoint> &points,
    const QList<ManualRoute> &routes,
    const QMap<QString, QString> &pointAssignments,
    qint64 firstRevision)
{
    CircuitAssignmentResult result;
    if (pointAssignments.isEmpty()) return result;

    QMap<QString, QString> pointCircuits;
    QSet<QString> changedIds;
    qint64 revision = firstRevision;
    for (const ElectricalPoint &point : points) {
        if (point.deleted) continue;
        QString target = pointAssignments.value(point.id, point.circuit)
                             .trimmed().toUpper();
        if (target.isEmpty()) target = point.circuit.trimmed().toUpper();
        pointCircuits.insert(point.id, target);
        if (point.circuit.compare(target, Qt::CaseInsensitive) == 0) continue;

        ElectricalPoint changed = point;
        changed.circuit = target;
        changed.revision = revision++;
        result.changedPoints.append(changed);
        changedIds.insert(point.id);
    }

    for (const ManualRoute &route : routes) {
        if (route.deleted) continue;
        if (!changedIds.contains(route.fromPointId) &&
            !changedIds.contains(route.toPointId)) continue;

        bool valid = false;
        const QString newCircuit = routeCircuit(route, pointCircuits, &valid);
        if (!valid) {
            ManualRoute changed = route;
            changed.deleted = true;
            changed.revision = revision++;
            result.changedRoutes.append(changed);
            ++result.removedRouteCount;
        } else if (route.circuit.compare(newCircuit, Qt::CaseInsensitive) != 0) {
            ManualRoute changed = route;
            changed.circuit = newCircuit;
            changed.revision = revision++;
            result.changedRoutes.append(changed);
            ++result.updatedRouteCount;
        }
    }
    return result;
}

#include "wiring_plan.h"

#include "board_hierarchy.h"

#include <algorithm>
#include <cmath>

namespace {

// Extremidade de uma ligação: ponto pelo identificador, quadro pela
// posição, já que todos os quadros têm identificador vazio.
bool sameEnd(const QString &id,
             double x,
             double y,
             const QString &expectedId,
             const QPointF &expectedPosition)
{
    if (id != expectedId) return false;
    return !id.isEmpty() || QPointF(x, y) == expectedPosition;
}

} // namespace

QMap<QString, QString> WiringPlan::boardIdByCircuit(
    const QList<BoardConfig> &boards,
    const QList<CircuitSummary> &circuits)
{
    QMap<QString, QString> result;
    for (const CircuitSummary &circuit : circuits) {
        CircuitConfig reference;
        reference.boardId = circuit.boardId;
        result.insert(circuit.id.trimmed().toUpper(),
                      BoardHierarchy::boardIdForCircuit(boards, reference));
    }
    return result;
}

QMap<QString, QPointF> WiringPlan::boardPositionByCircuit(
    const QList<BoardConfig> &boards,
    const QList<CircuitSummary> &circuits,
    const QPointF &fallback)
{
    QMap<QString, QPointF> result;
    if (boards.isEmpty()) return result;

    QMap<QString, QPointF> positionByBoard;
    for (const BoardConfig &board : boards) {
        positionByBoard.insert(board.id.trimmed().toUpper(),
                               board.planPlaced
                                   ? QPointF(board.planX, board.planY)
                                   : fallback);
    }
    const QMap<QString, QString> owners = boardIdByCircuit(boards, circuits);
    for (auto owner = owners.constBegin(); owner != owners.constEnd(); ++owner) {
        result.insert(owner.key(), positionByBoard.value(owner.value(), fallback));
    }
    return result;
}

QList<BoardSymbol> WiringPlan::boardSymbols(const QList<BoardConfig> &boards,
                                            const QPointF &fallback)
{
    QList<BoardSymbol> result;
    for (const BoardConfig &board : boards) {
        if (!board.planPlaced) continue;
        result.append(BoardSymbol{QPointF(board.planX, board.planY), board.id});
    }
    if (result.isEmpty()) result.append(BoardSymbol{fallback, QString()});
    return result;
}

QList<WiringConnection> WiringPlan::connections(
    const QList<ElectricalPoint> &points,
    const QList<CircuitSummary> &circuits,
    const QList<BoardConfig> &boards,
    const QPointF &fallback,
    const QList<ManualRoute> &routes,
    const QList<QList<QPointF>> &roomContours,
    const QList<WallSegment> &wallFaces,
    const WallRoutingRules &wallRules)
{
    return WiringRoutes::build(points, fallback.x(), fallback.y(), routes,
                               roomContours,
                               boardPositionByCircuit(boards, circuits, fallback),
                               wallFaces, wallRules);
}

int WiringPlan::findConnection(const QList<WiringConnection> &connections,
                               const QString &firstId,
                               const QPointF &firstPosition,
                               const QString &secondId,
                               const QPointF &secondPosition,
                               bool *reversed)
{
    for (int index = 0; index < connections.size(); ++index) {
        const WiringConnection &connection = connections.at(index);
        const bool direct =
            sameEnd(connection.fromPointId, connection.x1, connection.y1,
                    firstId, firstPosition) &&
            sameEnd(connection.toPointId, connection.x2, connection.y2,
                    secondId, secondPosition);
        const bool opposite =
            sameEnd(connection.fromPointId, connection.x1, connection.y1,
                    secondId, secondPosition) &&
            sameEnd(connection.toPointId, connection.x2, connection.y2,
                    firstId, firstPosition);
        if (!direct && !opposite) continue;
        if (reversed) *reversed = !direct;
        return index;
    }
    return -1;
}

QList<FeederPath> WiringPlan::feederPaths(const QList<BoardConfig> &boards,
                                          const QList<ManualRoute> &routes)
{
    QMap<QString, BoardConfig> boardById;
    for (const BoardConfig &board : boards) {
        boardById.insert(board.id.trimmed().toUpper(), board);
    }
    QMap<QString, ManualRoute> routeByBoard;
    for (const ManualRoute &route : routes) {
        if (route.deleted || route.boardId.trimmed().isEmpty()) continue;
        routeByBoard.insert(route.boardId.trimmed().toUpper(), route);
    }

    QList<FeederPath> result;
    for (const BoardConfig &board : boards) {
        if (board.feederPlanUnitToMeters <= 0.0 || !board.planPlaced) continue;
        FeederPath feeder;
        feeder.boardId = board.id.trimmed().toUpper();
        feeder.supplierId = board.supplierId.trimmed().toUpper();
        if (feeder.supplierId.isEmpty() || feeder.supplierId == feeder.boardId) {
            continue;
        }
        const auto supplier = boardById.constFind(feeder.supplierId);
        if (supplier == boardById.constEnd() || !supplier->planPlaced) continue;

        feeder.from = QPointF(supplier->planX, supplier->planY);
        feeder.to = QPointF(board.planX, board.planY);
        const auto route = routeByBoard.constFind(feeder.boardId);
        if (route != routeByBoard.constEnd()) {
            for (const RouteVertex &vertex : route->waypoints) {
                feeder.waypoints.append(QPointF(vertex.x, vertex.y));
            }
            feeder.manualRouteId = route->id;
        }

        double length = 0.0;
        QPointF previous = feeder.from;
        for (const QPointF &point : feeder.waypoints + QList<QPointF>{feeder.to}) {
            length += std::hypot(point.x() - previous.x(), point.y() - previous.y());
            previous = point;
        }
        feeder.lengthMeters = length * board.feederPlanUnitToMeters +
                              std::max(0.0, board.feederVerticalMeters);
        result.append(feeder);
    }
    return result;
}

QList<BoardConfig> WiringPlan::withPlanFeederLengths(
    const QList<BoardConfig> &boards,
    const QList<ManualRoute> &routes)
{
    QMap<QString, double> measured;
    for (const FeederPath &feeder : feederPaths(boards, routes)) {
        measured.insert(feeder.boardId, feeder.lengthMeters);
    }
    QList<BoardConfig> result = boards;
    for (BoardConfig &board : result) {
        const auto length = measured.constFind(board.id.trimmed().toUpper());
        if (length != measured.constEnd()) board.feederLengthMeters = length.value();
    }
    return result;
}

int WiringPlan::findFeeder(const QList<FeederPath> &feeders,
                           const QPointF &first,
                           const QPointF &second,
                           bool *reversed)
{
    for (int index = 0; index < feeders.size(); ++index) {
        const FeederPath &feeder = feeders.at(index);
        const bool direct = feeder.from == first && feeder.to == second;
        const bool opposite = feeder.from == second && feeder.to == first;
        if (!direct && !opposite) continue;
        if (reversed) *reversed = !direct;
        return index;
    }
    return -1;
}

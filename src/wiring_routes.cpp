#include "wiring_routes.h"

#include "room_geometry.h"

#include <QMap>
#include <QPair>
#include <QRegularExpression>
#include <QSet>
#include <QVector>

#include <algorithm>
#include <cmath>
#include <limits>

namespace {

struct RouteNode {
    QString id;
    double x {0.0};
    double y {0.0};
};

double distanceSquared(double x1, double y1, double x2, double y2)
{
    const double dx = x2 - x1;
    const double dy = y2 - y1;
    return dx * dx + dy * dy;
}

WiringConnection connection(const QString &circuit,
                            const RouteNode &from,
                            const ElectricalPoint &to,
                            bool switchReturn,
                            const QString &controlGroup = QString(),
                            WiringConductorRole conductorRole = WiringConductorRole::Circuit)
{
    WiringConnection result;
    result.circuit = circuit;
    result.fromPointId = from.id;
    result.toPointId = to.id;
    result.controlGroup = controlGroup;
    result.x1 = from.x;
    result.y1 = from.y;
    result.x2 = to.x;
    result.y2 = to.y;
    result.switchReturn = switchReturn;
    result.conductorRole = conductorRole;
    return result;
}

bool findPath(const QString &current,
              const QString &target,
              const QString &parent,
              const QMap<QString, QList<QPair<QString, int>>> &adjacency,
              QList<int> *path)
{
    if (current == target) return true;

    const auto neighbours = adjacency.constFind(current);
    if (neighbours == adjacency.constEnd()) return false;

    for (const auto &neighbour : neighbours.value()) {
        if (neighbour.first == parent) continue;
        path->append(neighbour.second);
        if (findPath(neighbour.first, target, current, adjacency, path)) {
            return true;
        }
        path->removeLast();
    }
    return false;
}

QStringList normalizedGroups(const ElectricalPoint &point)
{
    QStringList result;
    const QStringList parts = point.controlGroup.toUpper().split(
        QRegularExpression(QStringLiteral("[,;/\\s]+")), Qt::SkipEmptyParts);
    for (const QString &part : parts) {
        const QString group = part.trimmed();
        if (!group.isEmpty() && !result.contains(group)) result.append(group);
    }
    return result;
}

QString normalizedGroup(const ElectricalPoint &point)
{
    const QStringList groups = normalizedGroups(point);
    return groups.isEmpty() ? QString() : groups.first();
}

bool isParallelSwitch(const ElectricalPoint &point)
{
    return point.symbolVariant == QStringLiteral("INT_PARALELO");
}

bool isIntermediateSwitch(const ElectricalPoint &point)
{
    return point.symbolVariant == QStringLiteral("INT_INTERMEDIARIO");
}

const ElectricalPoint &nearestPoint(const ElectricalPoint &origin,
                                    const QList<ElectricalPoint> &targets)
{
    int nearest = 0;
    double nearestDistance = distanceSquared(origin.x, origin.y,
                                             targets.first().x, targets.first().y);
    for (int index = 1; index < targets.size(); ++index) {
        const double candidate = distanceSquared(origin.x, origin.y,
                                                  targets.at(index).x,
                                                  targets.at(index).y);
        if (candidate < nearestDistance - 1.0e-9 ||
            (std::abs(candidate - nearestDistance) <= 1.0e-9 &&
             targets.at(index).id < targets.at(nearest).id)) {
            nearest = index;
            nearestDistance = candidate;
        }
    }
    return targets.at(nearest);
}

void markReturnDistribution(QList<WiringConnection> *tree,
                            const QMap<QString, QList<QPair<QString, int>>> &adjacency,
                            const ElectricalPoint &anchor,
                            const QList<ElectricalPoint> &lights,
                            const QString &group)
{
    for (const ElectricalPoint &light : lights) {
        if (light.id == anchor.id) continue;
        QList<int> path;
        if (!findPath(anchor.id, light.id, QString(), adjacency, &path)) continue;
        for (int edgeIndex : path) {
            if (!tree->at(edgeIndex).returnGroups.contains(group)) {
                (*tree)[edgeIndex].returnGroups.append(group);
            }
        }
    }
}

// ---------------------------------------------------------------------------
// Roteamento por dentro dos ambientes
//
// O traçado automático liga origem e destino em linha reta. Em ambientes em L
// ou com reentrâncias essa reta atravessa a parede. Quando os dois pontos
// estão no mesmo contorno, o percurso passa a ser o menor caminho que
// permanece dentro do polígono, apoiado nos próprios vértices do ambiente.
// ---------------------------------------------------------------------------

constexpr double kGeometryEpsilon = 1.0e-9;

double crossProduct(const QPointF &origin, const QPointF &first,
                    const QPointF &second)
{
    return (first.x() - origin.x()) * (second.y() - origin.y()) -
           (first.y() - origin.y()) * (second.x() - origin.x());
}

// Interseção própria: ignora contatos em extremidade, que são esperados
// quando o caminho se apoia nos vértices do próprio contorno.
bool segmentsProperlyIntersect(const QPointF &a1, const QPointF &a2,
                               const QPointF &b1, const QPointF &b2)
{
    const double d1 = crossProduct(b1, b2, a1);
    const double d2 = crossProduct(b1, b2, a2);
    const double d3 = crossProduct(a1, a2, b1);
    const double d4 = crossProduct(a1, a2, b2);
    if (std::abs(d1) <= kGeometryEpsilon || std::abs(d2) <= kGeometryEpsilon ||
        std::abs(d3) <= kGeometryEpsilon || std::abs(d4) <= kGeometryEpsilon) {
        return false;
    }
    return ((d1 > 0.0) != (d2 > 0.0)) && ((d3 > 0.0) != (d4 > 0.0));
}

bool segmentInsidePolygon(const QList<QPointF> &polygon,
                          const QPointF &start,
                          const QPointF &end)
{
    for (int index = 0; index < polygon.size(); ++index) {
        const QPointF &a = polygon.at(index);
        const QPointF &b = polygon.at((index + 1) % polygon.size());
        if (segmentsProperlyIntersect(start, end, a, b)) return false;
    }
    // Sem cruzamento próprio, o ponto médio decide entre ficar dentro do
    // polígono ou atravessar uma reentrância encostando só nos vértices.
    const QPointF middle((start.x() + end.x()) / 2.0,
                         (start.y() + end.y()) / 2.0);
    return RoomGeometry::polygonContainsPoint(polygon, middle);
}

double polygonArea(const QList<QPointF> &polygon)
{
    double twice = 0.0;
    for (int index = 0; index < polygon.size(); ++index) {
        const QPointF &a = polygon.at(index);
        const QPointF &b = polygon.at((index + 1) % polygon.size());
        twice += a.x() * b.y() - b.x() * a.y();
    }
    return std::abs(twice) / 2.0;
}

// Menor ambiente que contém os dois pontos. O menor evita que um contorno
// externo, como o perímetro do pavimento, engula ambientes internos.
int smallestContainingContour(const QList<QList<QPointF>> &contours,
                              const QPointF &start,
                              const QPointF &end)
{
    int best = -1;
    double bestArea = 0.0;
    for (int index = 0; index < contours.size(); ++index) {
        const QList<QPointF> &polygon = contours.at(index);
        if (polygon.size() < 3) continue;
        if (!RoomGeometry::polygonContainsPoint(polygon, start)) continue;
        if (!RoomGeometry::polygonContainsPoint(polygon, end)) continue;
        const double area = polygonArea(polygon);
        if (area <= kGeometryEpsilon) continue;
        if (best < 0 || area < bestArea) {
            best = index;
            bestArea = area;
        }
    }
    return best;
}

// Menor caminho dentro do polígono, por grafo de visibilidade sobre os
// vértices do contorno. Devolve apenas os pontos intermediários; vazio
// quando a reta já serve ou quando não há caminho interno.
QList<QPointF> interiorPath(const QList<QPointF> &polygon,
                            const QPointF &start,
                            const QPointF &end)
{
    if (segmentInsidePolygon(polygon, start, end)) return {};

    QList<QPointF> nodes;
    nodes.append(start);
    nodes.append(end);
    nodes.append(polygon);

    const int count = nodes.size();
    QList<QList<int>> visible;
    for (int i = 0; i < count; ++i) {
        QList<int> neighbours;
        for (int j = 0; j < count; ++j) {
            if (i == j) continue;
            if (segmentInsidePolygon(polygon, nodes.at(i), nodes.at(j))) {
                neighbours.append(j);
            }
        }
        visible.append(neighbours);
    }

    QVector<double> distance(count, std::numeric_limits<double>::max());
    QVector<int> previous(count, -1);
    QVector<bool> settled(count, false);
    distance[0] = 0.0;

    for (int step = 0; step < count; ++step) {
        int current = -1;
        double best = std::numeric_limits<double>::max();
        for (int node = 0; node < count; ++node) {
            if (settled.at(node)) continue;
            if (distance.at(node) < best) {
                best = distance.at(node);
                current = node;
            }
        }
        if (current < 0 || current == 1) break;
        settled[current] = true;
        for (int neighbour : visible.at(current)) {
            const double length = std::hypot(
                nodes.at(neighbour).x() - nodes.at(current).x(),
                nodes.at(neighbour).y() - nodes.at(current).y());
            if (distance.at(current) + length < distance.at(neighbour)) {
                distance[neighbour] = distance.at(current) + length;
                previous[neighbour] = current;
            }
        }
    }

    if (previous.at(1) < 0) return {};

    QList<QPointF> path;
    for (int node = previous.at(1); node > 1; node = previous.at(node)) {
        path.prepend(nodes.at(node));
    }
    return path;
}

} // namespace

QList<WiringConnection> WiringRoutes::build(const QList<ElectricalPoint> &points,
                                            double boardX,
                                            double boardY,
                                            const QList<ManualRoute> &manualRoutes,
                                            const QList<QList<QPointF>> &roomContours,
                                            const QMap<QString, QPointF> &boardByCircuit,
                                            const QList<WallSegment> &wallFaces,
                                            const WallRoutingRules &wallRules)
{
    QMap<QString, QList<ElectricalPoint>> byCircuit;
    for (const ElectricalPoint &point : points) {
        if (!point.circuit.isEmpty()) byCircuit[point.circuit].append(point);
    }

    QList<WiringConnection> result;
    // Nó do quadro resolvido por circuito: cada um liga no seu.

    for (auto circuit = byCircuit.constBegin(); circuit != byCircuit.constEnd(); ++circuit) {
        const QPointF boardPoint = boardByCircuit.value(
            circuit.key().trimmed().toUpper(), QPointF(boardX, boardY));
        const RouteNode board {QString(), boardPoint.x(), boardPoint.y()};
        QList<ElectricalPoint> ordered = circuit.value();
        std::sort(ordered.begin(), ordered.end(),
                  [](const ElectricalPoint &left, const ElectricalPoint &right) {
                      return left.id < right.id;
                  });

        QList<ElectricalPoint> loads;
        QList<ElectricalPoint> switches;
        QList<ElectricalPoint> junctions;
        for (const ElectricalPoint &point : ordered) {
            if (point.type == QStringLiteral("INT")) {
                switches.append(point);
            } else if (point.type == QStringLiteral("CX")) {
                junctions.append(point);
            } else {
                loads.append(point);
            }
        }

        if (loads.isEmpty() && junctions.isEmpty()) {
            loads = switches;
            switches.clear();
        }

        QList<WiringConnection> tree;
        QList<RouteNode> connected;
        connected.append(board);

        const auto connectNearestTree = [&](QList<ElectricalPoint> remaining) {
            while (!remaining.isEmpty()) {
                double bestDistance = std::numeric_limits<double>::max();
                int bestSource = -1;
                int bestTarget = -1;
                QString bestKey;

                for (int sourceIndex = 0; sourceIndex < connected.size(); ++sourceIndex) {
                    const RouteNode &from = connected.at(sourceIndex);
                    for (int targetIndex = 0; targetIndex < remaining.size(); ++targetIndex) {
                        const ElectricalPoint &to = remaining.at(targetIndex);
                        const double candidate =
                            distanceSquared(from.x, from.y, to.x, to.y);
                        const QString key = to.id + QStringLiteral("|") + from.id;
                        if (candidate < bestDistance - 1.0e-9 ||
                            (std::abs(candidate - bestDistance) <= 1.0e-9 &&
                             (bestKey.isEmpty() || key < bestKey))) {
                            bestDistance = candidate;
                            bestSource = sourceIndex;
                            bestTarget = targetIndex;
                            bestKey = key;
                        }
                    }
                }

                const ElectricalPoint target = remaining.takeAt(bestTarget);
                const RouteNode from = connected.at(bestSource);
                tree.append(connection(circuit.key(), from, target, false));
                connected.append({target.id, target.x, target.y});
            }
        };

        connectNearestTree(junctions);
        if (junctions.isEmpty()) {
            connectNearestTree(loads);
        } else {
            for (const ElectricalPoint &load : loads) {
                const ElectricalPoint &anchor = nearestPoint(load, junctions);
                const RouteNode from {anchor.id, anchor.x, anchor.y};
                tree.append(connection(circuit.key(), from, load, false));
                connected.append({load.id, load.x, load.y});
            }
        }

        QList<ElectricalPoint> lights;
        for (const ElectricalPoint &point : loads) {
            if (point.type == QStringLiteral("LUZ")) lights.append(point);
        }

        QMap<QString, QList<QPair<QString, int>>> adjacency;
        for (int index = 0; index < tree.size(); ++index) {
            const WiringConnection &edge = tree.at(index);
            adjacency[edge.fromPointId].append(qMakePair(edge.toPointId, index));
            adjacency[edge.toPointId].append(qMakePair(edge.fromPointId, index));
        }

        QList<WiringConnection> switchConnections;
        QMap<QString, QList<ElectricalPoint>> switchesByGroup;
        for (const ElectricalPoint &switchPoint : switches) {
            const QString group = normalizedGroup(switchPoint);
            if (!group.isEmpty()) switchesByGroup[group].append(switchPoint);
        }

        QSet<QString> switchesInParallelChains;
        for (auto groupIt = switchesByGroup.constBegin();
             groupIt != switchesByGroup.constEnd(); ++groupIt) {
            const QString group = groupIt.key();
            QList<ElectricalPoint> parallelSwitches;
            QList<ElectricalPoint> intermediateSwitches;
            for (const ElectricalPoint &switchPoint : groupIt.value()) {
                if (isParallelSwitch(switchPoint)) parallelSwitches.append(switchPoint);
                else if (isIntermediateSwitch(switchPoint)) intermediateSwitches.append(switchPoint);
            }

            if (parallelSwitches.size() != 2) continue;

            QList<ElectricalPoint> controlledLights;
            for (const ElectricalPoint &light : lights) {
                if (normalizedGroup(light) == group) controlledLights.append(light);
            }
            if (controlledLights.isEmpty()) continue;

            ElectricalPoint first = parallelSwitches.first();
            ElectricalPoint last = parallelSwitches.last();
            const double firstSourceDistance = junctions.isEmpty()
                ? distanceSquared(first.x, first.y, boardPoint.x(), boardPoint.y())
                : distanceSquared(first.x, first.y,
                                  nearestPoint(first, junctions).x,
                                  nearestPoint(first, junctions).y);
            const double lastSourceDistance = junctions.isEmpty()
                ? distanceSquared(last.x, last.y, boardPoint.x(), boardPoint.y())
                : distanceSquared(last.x, last.y,
                                  nearestPoint(last, junctions).x,
                                  nearestPoint(last, junctions).y);
            if (lastSourceDistance < firstSourceDistance - 1.0e-9 ||
                (std::abs(lastSourceDistance - firstSourceDistance) <= 1.0e-9 &&
                 last.id < first.id)) {
                std::swap(first, last);
            }

            const double dx = last.x - first.x;
            const double dy = last.y - first.y;
            const double lengthSquared = dx * dx + dy * dy;
            std::sort(intermediateSwitches.begin(), intermediateSwitches.end(),
                      [&](const ElectricalPoint &left, const ElectricalPoint &right) {
                          const double leftProjection = lengthSquared > 0.0
                              ? ((left.x - first.x) * dx + (left.y - first.y) * dy) /
                                    lengthSquared
                              : 0.0;
                          const double rightProjection = lengthSquared > 0.0
                              ? ((right.x - first.x) * dx + (right.y - first.y) * dy) /
                                    lengthSquared
                              : 0.0;
                          if (std::abs(leftProjection - rightProjection) > 1.0e-9) {
                              return leftProjection < rightProjection;
                          }
                          return left.id < right.id;
                      });

            const ElectricalPoint &phaseAnchor =
                nearestPoint(first, junctions.isEmpty() ? controlledLights : junctions);
            const RouteNode phaseSource {phaseAnchor.id, phaseAnchor.x, phaseAnchor.y};
            switchConnections.append(connection(circuit.key(), phaseSource, first, false,
                                                group, WiringConductorRole::ParallelPhase));

            ElectricalPoint chainFrom = first;
            for (const ElectricalPoint &intermediate : intermediateSwitches) {
                const RouteNode from {chainFrom.id, chainFrom.x, chainFrom.y};
                switchConnections.append(connection(
                    circuit.key(), from, intermediate, false, group,
                    WiringConductorRole::ParallelTravelers));
                chainFrom = intermediate;
            }
            const RouteNode travelerFrom {chainFrom.id, chainFrom.x, chainFrom.y};
            switchConnections.append(connection(circuit.key(), travelerFrom, last, false,
                                                group,
                                                WiringConductorRole::ParallelTravelers));

            const ElectricalPoint &returnAnchor =
                nearestPoint(last, junctions.isEmpty() ? controlledLights : junctions);
            const RouteNode returnFrom {last.id, last.x, last.y};
            switchConnections.append(connection(circuit.key(), returnFrom, returnAnchor, true,
                                                group, WiringConductorRole::ParallelReturn));
            markReturnDistribution(&tree, adjacency, returnAnchor, controlledLights, group);

            switchesInParallelChains.insert(first.id);
            switchesInParallelChains.insert(last.id);
            for (const ElectricalPoint &intermediate : intermediateSwitches) {
                switchesInParallelChains.insert(intermediate.id);
            }
        }

        for (const ElectricalPoint &switchPoint : switches) {
            if (switchesInParallelChains.contains(switchPoint.id)) continue;
            if (isParallelSwitch(switchPoint) || isIntermediateSwitch(switchPoint)) {
                continue;
            }

            QList<ElectricalPoint> controlledLights;
            const QStringList requestedGroups = normalizedGroups(switchPoint);
            const QString requestedGroup = requestedGroups.isEmpty()
                ? QString() : requestedGroups.first();

            if (requestedGroups.size() > 1) {
                QMap<QString, QList<ElectricalPoint>> lightsByGroup;
                QSet<QString> controlledIds;
                for (const QString &group : requestedGroups) {
                    for (const ElectricalPoint &light : lights) {
                        if (!normalizedGroups(light).contains(group)) continue;
                        lightsByGroup[group].append(light);
                        if (!controlledIds.contains(light.id)) {
                            controlledLights.append(light);
                            controlledIds.insert(light.id);
                        }
                    }
                }

                const QList<ElectricalPoint> &targets = !junctions.isEmpty()
                    ? junctions
                    : (controlledLights.isEmpty() ? loads : controlledLights);
                const QString effectiveGroup =
                    requestedGroups.join(QLatin1Char('/'));
                WiringConnection switchConnection;
                ElectricalPoint anchor;
                const bool hasAnchor = !targets.isEmpty();
                if (hasAnchor) {
                    anchor = nearestPoint(switchPoint, targets);
                    const RouteNode from {anchor.id, anchor.x, anchor.y};
                    switchConnection = connection(
                        circuit.key(), from, switchPoint, true, effectiveGroup,
                        WiringConductorRole::SimpleSwitch);
                } else {
                    switchConnection = connection(
                        circuit.key(), board, switchPoint, true, effectiveGroup,
                        WiringConductorRole::SimpleSwitch);
                }
                switchConnection.returnGroups = requestedGroups;
                switchConnections.append(switchConnection);

                if (hasAnchor) {
                    for (const QString &group : requestedGroups) {
                        markReturnDistribution(&tree, adjacency, anchor,
                                               lightsByGroup.value(group), group);
                    }
                }
                continue;
            }

            if (!requestedGroup.isEmpty()) {
                for (const ElectricalPoint &light : lights) {
                    if (normalizedGroups(light).contains(requestedGroup)) {
                        controlledLights.append(light);
                    }
                }
            }

            const bool inferSingleGroup = requestedGroup.isEmpty() && switches.size() == 1;
            if (controlledLights.isEmpty() && requestedGroup.isEmpty()) {
                controlledLights = lights;
            }

            const QList<ElectricalPoint> &targets = !junctions.isEmpty()
                ? junctions
                : (controlledLights.isEmpty() ? loads : controlledLights);
            if (targets.isEmpty()) {
                WiringConnection switchConnection = connection(
                    circuit.key(), board, switchPoint, true, requestedGroup,
                    WiringConductorRole::SimpleSwitch);
                if (!requestedGroup.isEmpty()) {
                    switchConnection.returnGroups.append(requestedGroup);
                }
                switchConnections.append(switchConnection);
                continue;
            }

            const ElectricalPoint &anchor = nearestPoint(switchPoint, targets);
            QString effectiveGroup = requestedGroup;
            if (effectiveGroup.isEmpty() && inferSingleGroup) {
                effectiveGroup = QStringLiteral("AUTO");
            } else if (effectiveGroup.isEmpty()) {
                effectiveGroup = switchPoint.id.left(8).toUpper();
            }

            const RouteNode from {anchor.id, anchor.x, anchor.y};
            WiringConnection switchConnection = connection(
                circuit.key(), from, switchPoint, true, effectiveGroup,
                WiringConductorRole::SimpleSwitch);
            switchConnection.returnGroups.append(effectiveGroup);
            switchConnections.append(switchConnection);

            QList<ElectricalPoint> returnTargets;
            if (inferSingleGroup || !requestedGroup.isEmpty()) {
                returnTargets = controlledLights;
            } else {
                returnTargets.append(anchor);
            }
            markReturnDistribution(&tree, adjacency, anchor, returnTargets, effectiveGroup);
        }
        result.append(tree);
        result.append(switchConnections);
    }

    for (const ManualRoute &route : manualRoutes) {
        if (route.deleted) continue;
        for (WiringConnection &connection : result) {
            if (route.circuit.compare(connection.circuit,
                                      Qt::CaseInsensitive) != 0) {
                continue;
            }

            const bool direct =
                route.fromPointId == connection.fromPointId &&
                route.toPointId == connection.toPointId;
            const bool reversed =
                route.fromPointId == connection.toPointId &&
                route.toPointId == connection.fromPointId;
            if (!direct && !reversed) continue;

            connection.waypoints.clear();
            if (direct) {
                for (const RouteVertex &vertex : route.waypoints) {
                    connection.waypoints.append(QPointF(vertex.x, vertex.y));
                }
            } else {
                for (auto vertex = route.waypoints.crbegin();
                     vertex != route.waypoints.crend(); ++vertex) {
                    connection.waypoints.append(QPointF(vertex->x, vertex->y));
                }
            }
            connection.manualRouteId = route.id;
            break;
        }
    }

    // Percursos manuais têm precedência. Quando há duas faces paralelas,
    // o trecho automático segue o eixo da parede antes de usar o contorno.
    const WallRoutingRules effective = WallRouting::resolvedRules(wallFaces, wallRules);
    const bool validWallRules = std::isfinite(effective.drawingUnitToMeters) &&
        effective.drawingUnitToMeters > 0.0 &&
        std::isfinite(effective.minimumThicknessMeters) && effective.minimumThicknessMeters > 0.0 &&
        std::isfinite(effective.maximumThicknessMeters) &&
        effective.maximumThicknessMeters >= effective.minimumThicknessMeters &&
        std::isfinite(effective.maximumPointDistanceMeters) && effective.maximumPointDistanceMeters > 0.0;
    const double maximumWallThickness = validWallRules
        ? effective.maximumThicknessMeters / effective.drawingUnitToMeters : 0.0;
    const QList<WallSegment> wallAxes = validWallRules && !wallRules.layer.isEmpty()
        ? WallRouting::centerlines(wallFaces, maximumWallThickness,
            effective.minimumThicknessMeters / effective.drawingUnitToMeters)
        : QList<WallSegment>();
    if (!wallRules.layer.isEmpty() || wallRules.allowCeiling) {
        MixedRoutingOptions mixed;
        mixed.enabled = wallRules.allowCeiling;
        if (wallRules.preference == RoutingPreference::PreferWalls) {
            mixed.ceilingWeight = 2.5;
            mixed.transitionCost = 3.0;
        } else if (wallRules.preference == RoutingPreference::Shortest) {
            mixed.ceilingWeight = 1.0;
            mixed.transitionCost = 0.25;
        }
        if (validWallRules) mixed.transitionCost /= wallRules.drawingUnitToMeters;
        QSet<QString> ceilingPoints;
        QSet<QString> floorPoints;
        for (const ElectricalPoint &point : points) {
            if (point.type == QStringLiteral("LUZ") && point.symbolVariant != QStringLiteral("LUZ_PAREDE"))
                ceilingPoints.insert(point.id);
            if (point.symbolVariant == QStringLiteral("TUG_PISO")) floorPoints.insert(point.id);
        }
        for (WiringConnection &edge : result) {
            if (!edge.manualRouteId.isEmpty()) continue;
            if (floorPoints.contains(edge.fromPointId) || floorPoints.contains(edge.toPointId)) continue;
            QList<QPointF> path;
            QList<bool> levels;
            edge.startOnCeiling = ceilingPoints.contains(edge.fromPointId);
            edge.endOnCeiling = ceilingPoints.contains(edge.toPointId);
            if (validWallRules && WallRouting::route(wallAxes, QPointF(edge.x1, edge.y1),
                                   QPointF(edge.x2, edge.y2),
                                   maximumWallThickness, &path,
                                   effective.maximumPointDistanceMeters / effective.drawingUnitToMeters,
                                   edge.startOnCeiling, edge.endOnCeiling, mixed, &levels)) {
                edge.waypoints = path;
                edge.automaticRoute = true;
                edge.wallRouted = !mixed.enabled || levels.contains(false);
                if (mixed.enabled) edge.ceilingSegments = levels;
            } else {
                edge.wallWarning = wallAxes.isEmpty()
                    ? QStringLiteral("Nenhuma parede reconhecida; confira camada, unidade e espessuras")
                    : QStringLiteral("Sem rota contínua pela parede ou ponto afastado do eixo");
            }
        }
    }
    // Percursos manuais têm precedência: o desenho do usuário manda.
    // Nos demais, se origem e destino estão no mesmo ambiente e a reta sai
    // dele, contorna por dentro apoiando-se nos vértices do cômodo.
    if (!roomContours.isEmpty()) {
        for (WiringConnection &connection : result) {
            if (!connection.manualRouteId.isEmpty()) continue;
            if (connection.automaticRoute || connection.wallRouted) continue;
            if (!connection.waypoints.isEmpty()) continue;

            const QPointF start(connection.x1, connection.y1);
            const QPointF end(connection.x2, connection.y2);
            const int contour =
                smallestContainingContour(roomContours, start, end);
            if (contour < 0) continue;
            connection.waypoints =
                interiorPath(roomContours.at(contour), start, end);
        }
    }

    return result;
}



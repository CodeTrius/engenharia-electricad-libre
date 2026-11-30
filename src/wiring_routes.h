#ifndef WIRING_ROUTES_H
#define WIRING_ROUTES_H

#include "electrical_model.h"
#include "wall_routing.h"

#include <QList>
#include <QMap>
#include <QPointF>
#include <QString>
#include <QStringList>

enum class WiringConductorRole {
    Circuit,
    SimpleSwitch,
    ParallelPhase,
    ParallelTravelers,
    ParallelReturn
};

struct WiringConnection {
    QString circuit;
    QString fromPointId;
    QString toPointId;
    QString controlGroup;
    QStringList returnGroups;
    QList<QPointF> waypoints;
    QString manualRouteId;
    bool wallRouted {false};
    bool automaticRoute {false};
    // Um valor por segmento de origem + desvios + destino. Vazio: legado/manual.
    QList<bool> ceilingSegments;
    bool startOnCeiling {false};
    bool endOnCeiling {false};
    QString wallWarning;
    double x1 {0.0};
    double y1 {0.0};
    double x2 {0.0};
    double y2 {0.0};
    bool switchReturn {false};
    WiringConductorRole conductorRole {WiringConductorRole::Circuit};
};

namespace WiringRoutes {

QList<WiringConnection> build(const QList<ElectricalPoint> &points,
                              double boardX,
                              double boardY,
                              const QList<ManualRoute> &manualRoutes = {},
                              const QList<QList<QPointF>> &roomContours = {},
                              // Posição do quadro de cada circuito. Circuito
                              // ausente do mapa usa boardX e boardY.
                              const QMap<QString, QPointF> &boardByCircuit = {},
                              const QList<WallSegment> &wallFaces = {},
                              const WallRoutingRules &wallRules = {});

} // namespace WiringRoutes

#endif // WIRING_ROUTES_H



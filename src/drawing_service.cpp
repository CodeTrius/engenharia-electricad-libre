#include "drawing_service.h"

#include "document_interface.h"
#include "board_hierarchy.h"
#include "room_geometry.h"
#include "wiring_plan.h"
#include "wiring_routes.h"

#include <QHash>
#include <QPointF>
#include <QSet>
#include <QStringList>

#include <algorithm>
#include <cmath>
#include <vector>

namespace {

// Contornos dos ambientes já desenhados na planta, usados para manter o
// traçado automático dentro do cômodo. Polilinhas sem área útil são
// descartadas por contourPoints.
QList<QList<QPointF>> roomContours(Document_Interface *document)
{
    QList<QList<QPointF>> result;
    for (const DrawingPolyline &polyline :
             DrawingService::readClosedPolylines(document)) {
        const QList<QPointF> contour = RoomGeometry::contourPoints(polyline);
        if (contour.size() >= 3) result.append(contour);
    }
    return result;
}

void line(Document_Interface *document, double x1, double y1, double x2, double y2)
{
    QPointF start(x1, y1);
    QPointF end(x2, y2);
    document->addLine(&start, &end);
}

void text(Document_Interface *document,
          const QString &value,
          double x,
          double y,
          double height,
          DPI::HAlign horizontal = DPI::HAlignLeft)
{
    QPointF position(x, y);
    document->addText(value,
                      QStringLiteral("standard"),
                      &position,
                      height,
                      0.0,
                      horizontal,
                      DPI::VAlignTop);
}

void rectangle(Document_Interface *document,
               double left,
               double bottom,
               double right,
               double top)
{
    std::vector<QPointF> corners;
    corners.emplace_back(left, bottom);
    corners.emplace_back(right, bottom);
    corners.emplace_back(right, top);
    corners.emplace_back(left, top);
    document->addLines(corners, true);
}

QPointF rotatedPoint(double pointX,
                     double pointY,
                     double centerX,
                     double centerY,
                     double rotationDegrees)
{
    constexpr double degreesToRadians =
        3.14159265358979323846 / 180.0;
    const double angle = rotationDegrees * degreesToRadians;
    const double cosine = std::cos(angle);
    const double sine = std::sin(angle);
    const double dx = pointX - centerX;
    const double dy = pointY - centerY;
    return QPointF(centerX + dx * cosine - dy * sine,
                   centerY + dx * sine + dy * cosine);
}

void rotatedLine(Document_Interface *document,
                 double x1,
                 double y1,
                 double x2,
                 double y2,
                 double centerX,
                 double centerY,
                 double rotationDegrees)
{
    const QPointF start =
        rotatedPoint(x1, y1, centerX, centerY, rotationDegrees);
    const QPointF end =
        rotatedPoint(x2, y2, centerX, centerY, rotationDegrees);
    line(document, start.x(), start.y(), end.x(), end.y());
}

void rotatedRectangle(Document_Interface *document,
                      double left,
                      double bottom,
                      double right,
                      double top,
                      double centerX,
                      double centerY,
                      double rotationDegrees)
{
    std::vector<QPointF> corners;
    corners.push_back(rotatedPoint(
        left, bottom, centerX, centerY, rotationDegrees));
    corners.push_back(rotatedPoint(
        right, bottom, centerX, centerY, rotationDegrees));
    corners.push_back(rotatedPoint(
        right, top, centerX, centerY, rotationDegrees));
    corners.push_back(rotatedPoint(
        left, top, centerX, centerY, rotationDegrees));
    document->addLines(corners, true);
}

QString number(double value, int decimals = 1)
{
    QString result = QString::number(value, 'f', decimals);
    while (result.contains(QLatin1Char('.')) && result.endsWith(QLatin1Char('0'))) {
        result.chop(1);
    }
    if (result.endsWith(QLatin1Char('.'))) result.chop(1);
    return result;
}

QString phaseLabel(int phases)
{
    if (phases == 1) return QStringLiteral("1 fase");
    if (phases == 2) return QStringLiteral("2 fases");
    if (phases == 3) return QStringLiteral("3 fases");
    return QStringLiteral("fases a definir");
}

QString pointTypeSummary(const CircuitSummary &circuit)
{
    QStringList parts;
    for (auto it = circuit.pointTypes.constBegin(); it != circuit.pointTypes.constEnd(); ++it) {
        parts << QStringLiteral("%1 %2")
                     .arg(it.value())
                     .arg(ElectricalModel::typeAbbreviation(it.key()));
    }
    return parts.join(QStringLiteral(" + "));
}

int conductorCount(const QString &conductors)
{
    const int count = conductors.split(QLatin1Char('+'), Qt::SkipEmptyParts).size();
    return std::max(1, std::min(6, count));
}

QString roleConductors(const CircuitSummary &circuit,
                       const WiringConnection &connection)
{
    QStringList parts;
    switch (connection.conductorRole) {
    case WiringConductorRole::ParallelPhase:
        parts << QStringLiteral("F");
        break;
    case WiringConductorRole::ParallelTravelers:
        parts << QStringLiteral("V1") << QStringLiteral("V2");
        break;
    case WiringConductorRole::ParallelReturn:
        parts << QStringLiteral("R");
        break;
    case WiringConductorRole::SimpleSwitch:
        return ElectricalModel::conductorSet(
            circuit, true, std::max(0, connection.returnGroups.size() - 1));
    case WiringConductorRole::Circuit:
        return ElectricalModel::conductorSet(circuit, false,
                                             connection.returnGroups.size());
    }
    if (circuit.protectiveEarth) parts << QStringLiteral("T");
    return parts.join(QLatin1Char('+'));
}

QString roleLabel(const WiringConnection &connection)
{
    switch (connection.conductorRole) {
    case WiringConductorRole::ParallelPhase:
        return QStringLiteral("FASE");
    case WiringConductorRole::ParallelTravelers:
        return QStringLiteral("VIAJANTES");
    case WiringConductorRole::ParallelReturn:
        return QStringLiteral("RETORNO");
    case WiringConductorRole::SimpleSwitch:
    case WiringConductorRole::Circuit:
        return QString();
    }
    return QString();
}
QString conduitLabel(const WiringConnection &connection,
                     const CircuitSummary *circuit)
{
    const QString conductors = circuit
        ? roleConductors(*circuit, connection)
        : QStringLiteral("COND. A DEFINIR");

    QString label = QStringLiteral("%1 | %2").arg(connection.circuit, conductors);
    const QString connectionRole = roleLabel(connection);
    if (!connectionRole.isEmpty()) {
        label += QStringLiteral(" | %1 %2")
                     .arg(connectionRole, connection.controlGroup);
    } else if (connection.switchReturn && !connection.controlGroup.isEmpty()) {
        label += QStringLiteral(" | %1").arg(connection.controlGroup);
    } else if (!connection.returnGroups.isEmpty()) {
        label += QStringLiteral(" | R:%1").arg(
            connection.returnGroups.join(QLatin1Char(',')));
    }
    if (circuit && circuit->cableSquareMm > 0.0) {
        label += QStringLiteral(" | %1 mm²").arg(
            number(circuit->cableSquareMm, 2));
    }
    if (!connection.wallWarning.isEmpty()) label += QStringLiteral(" | REVISAR PAREDES");
    if (!connection.ceilingSegments.isEmpty()) {
        const bool ceiling = connection.ceilingSegments.contains(true);
        const bool wall = connection.ceilingSegments.contains(false);
        label += ceiling ? (wall ? QStringLiteral(" | PAREDE+TETO") : QStringLiteral(" | TETO"))
                         : QStringLiteral(" | PAREDE");
    }
    return label;
}

// Eletroduto em linha reta pelos pontos dados, com o rótulo e os traços dos
// condutores no meio do caminho. As pontas recuam para não cobrir os
// símbolos.
void drawPathConduit(Document_Interface *document,
                     const QList<QPointF> &points,
                     double startMargin,
                     double endMargin,
                     const QString &label,
                     int ticks,
                     double unit,
                     int routeIndex,
                     const QList<bool> &ceilingSegments = {})
{
    const bool marked = ceilingSegments.size() == points.size() - 1 && !ceilingSegments.isEmpty();
    std::vector<QPointF> path;
    const auto appendDistinct = [&path, unit](const QPointF &point) {
        if (!path.empty()) {
            const QPointF &last = path.back();
            if (std::hypot(point.x() - last.x(), point.y() - last.y()) <
                unit * 0.05) {
                return;
            }
        }
        path.push_back(point);
    };

    for (const QPointF &point : points) {
        if (marked) path.push_back(point);
        else appendDistinct(point);
    }
    if (path.size() < 2) return;

    const auto trimToward = [](const QPointF &from,
                               const QPointF &toward,
                               double margin) {
        const double dx = toward.x() - from.x();
        const double dy = toward.y() - from.y();
        const double length = std::hypot(dx, dy);
        if (length <= 0.0) return from;
        const double applied = std::min(margin, length * 0.35);
        return QPointF(from.x() + dx / length * applied,
                       from.y() + dy / length * applied);
    };

    path.front() = trimToward(path.front(), path.at(1), startMargin);
    path.back() = trimToward(path.back(), path.at(path.size() - 2), endMargin);
    if (!marked || !ceilingSegments.contains(true)) document->addLines(path, false);
    else {
        for (int index = 0; index < ceilingSegments.size(); ++index) {
            const auto a = path.at(index);
            const auto b = path.at(index + 1);
            if (!ceilingSegments.at(index)) {
                document->addLines({a, b}, false);
                continue;
            }
            const double distance = std::hypot(b.x() - a.x(), b.y() - a.y());
            const int dashes = std::max(1, static_cast<int>(std::ceil(std::min(80.0, distance / (unit * 1.6)))));
            for (int dash = 0; dash < dashes; ++dash) {
                const auto from = a + (b - a) * (static_cast<double>(dash) / dashes);
                const auto to = a + (b - a) * ((dash + 0.65) / dashes);
                document->addLines({from, to}, false);
            }
        }
    }

    double totalLength = 0.0;
    for (std::size_t index = 1; index < path.size(); ++index) {
        totalLength += std::hypot(path.at(index).x() - path.at(index - 1).x(),
                                  path.at(index).y() - path.at(index - 1).y());
    }
    if (totalLength <= 0.0) return;

    const double target = totalLength * 0.5;
    double covered = 0.0;
    QPointF middle = path.front();
    double directionX = 1.0;
    double directionY = 0.0;
    double middleSegmentLength = totalLength;
    for (std::size_t index = 1; index < path.size(); ++index) {
        const QPointF &start = path.at(index - 1);
        const QPointF &end = path.at(index);
        const double dx = end.x() - start.x();
        const double dy = end.y() - start.y();
        const double length = std::hypot(dx, dy);
        if (length <= 0.0) continue;
        if (covered + length >= target) {
            const double parameter = (target - covered) / length;
            middle = QPointF(start.x() + dx * parameter,
                             start.y() + dy * parameter);
            directionX = dx / length;
            directionY = dy / length;
            middleSegmentLength = length;
            break;
        }
        covered += length;
    }

    const double normalX = -directionY;
    const double normalY = directionX;
    const double side = routeIndex % 2 == 0 ? 1.0 : -1.0;
    text(document, label,
         middle.x() + normalX * side * unit * 0.60,
         middle.y() + normalY * side * unit * 0.60,
         unit * 0.34, DPI::HAlignCenter);

    const double spacing = std::min(unit * 0.18,
                                    middleSegmentLength / (ticks + 2.0));
    for (int tick = 0; tick < ticks; ++tick) {
        const double offset = (tick - (ticks - 1) * 0.5) * spacing;
        const QPointF point(middle.x() + directionX * offset,
                            middle.y() + directionY * offset);
        line(document,
             point.x() - normalX * unit * 0.24,
             point.y() - normalY * unit * 0.24,
             point.x() + normalX * unit * 0.24,
             point.y() + normalY * unit * 0.24);
    }
}

// Trecho em linha reta pelos desvios: o percurso manual ou o contorno
// automático por dentro do ambiente. É o caminho que as análises medem.
void drawRoutedConduit(Document_Interface *document,
                       const WiringConnection &connection,
                       const CircuitSummary *circuit,
                       double unit,
                       int routeIndex)
{
    QList<QPointF> points;
    points << QPointF(connection.x1, connection.y1) << connection.waypoints
           << QPointF(connection.x2, connection.y2);
    const QString conductors = circuit
        ? roleConductors(*circuit, connection)
        : QStringLiteral("COND. A DEFINIR");
    drawPathConduit(document, points,
                    connection.fromPointId.isEmpty() ? unit * 0.95 : unit * 0.55,
                    unit * 0.55, conduitLabel(connection, circuit),
                    conductorCount(conductors), unit, routeIndex, connection.ceilingSegments);
    if (connection.ceilingSegments.size() == points.size() - 1 && !connection.ceilingSegments.isEmpty()) {
        for (int index = 0; index < points.size(); ++index) {
            const bool before = index == 0 ? connection.startOnCeiling : connection.ceilingSegments.at(index - 1);
            const bool after = index == points.size() - 1 ? connection.endOnCeiling : connection.ceilingSegments.at(index);
            if (before == after) continue;
            auto p = points.at(index);
            document->addCircle(&p, unit * 0.12);
            text(document, after ? QStringLiteral("SOBE") : QStringLiteral("DESCE"),
                 p.x() + unit * 0.20, p.y() + unit * 0.20, unit * 0.25);
        }
    }
}

// Alimentador medido na planta, do quadro que alimenta até o alimentado,
// com os condutores e a seção cadastrados neste.
void drawFeederConduit(Document_Interface *document,
                       const FeederPath &feeder,
                       const BoardConfig &board,
                       double unit,
                       int routeIndex)
{
    QList<QPointF> points;
    points << feeder.from << feeder.waypoints << feeder.to;
    const QString conductors = ElectricalModel::boardConductorSet(board);
    QString label =
        QStringLiteral("ALIM. %1 | %2").arg(feeder.boardId, conductors);
    if (board.feederPhaseSquareMm > 0.0) {
        label += QStringLiteral(" | %1 mm²")
                     .arg(number(board.feederPhaseSquareMm, 2));
    }
    drawPathConduit(document, points, unit * 0.95, unit * 0.95, label,
                    conductorCount(conductors), unit, routeIndex);
}

QPointF quadraticPoint(const QPointF &start,
                       const QPointF &control,
                       const QPointF &end,
                       double parameter)
{
    const double inverse = 1.0 - parameter;
    return QPointF(inverse * inverse * start.x() +
                       2.0 * inverse * parameter * control.x() +
                       parameter * parameter * end.x(),
                   inverse * inverse * start.y() +
                       2.0 * inverse * parameter * control.y() +
                       parameter * parameter * end.y());
}

void drawConduit(Document_Interface *document,
                 const WiringConnection &connection,
                 const CircuitSummary *circuit,
                 double unit,
                 int routeIndex)
{
    // Só o trecho sem desvio sai em curva.
    if (connection.automaticRoute || connection.wallRouted || !connection.manualRouteId.isEmpty() || !connection.waypoints.isEmpty()) {
        drawRoutedConduit(document, connection, circuit, unit, routeIndex);
        return;
    }

    QPointF rawStart(connection.x1, connection.y1);
    QPointF rawEnd(connection.x2, connection.y2);
    const double rawDx = rawEnd.x() - rawStart.x();
    const double rawDy = rawEnd.y() - rawStart.y();
    const double rawLength = std::hypot(rawDx, rawDy);
    if (rawLength < unit * 0.20) return;

    const double directionX = rawDx / rawLength;
    const double directionY = rawDy / rawLength;
    double startMargin = connection.fromPointId.isEmpty() ? unit * 0.95 : unit * 0.55;
    double endMargin = unit * 0.55;
    if (startMargin + endMargin > rawLength * 0.70) {
        const double scale = rawLength * 0.70 / (startMargin + endMargin);
        startMargin *= scale;
        endMargin *= scale;
    }

    const QPointF start(rawStart.x() + directionX * startMargin,
                        rawStart.y() + directionY * startMargin);
    const QPointF end(rawEnd.x() - directionX * endMargin,
                      rawEnd.y() - directionY * endMargin);
    const double dx = end.x() - start.x();
    const double dy = end.y() - start.y();
    const double length = std::hypot(dx, dy);
    if (length <= 0.0) return;

    const double normalX = -dy / length;
    const double normalY = dx / length;
    const double side = routeIndex % 2 == 0 ? 1.0 : -1.0;
    const double bend = side * std::min(unit * 1.10, length * 0.14);
    const QPointF control((start.x() + end.x()) * 0.5 + normalX * bend,
                          (start.y() + end.y()) * 0.5 + normalY * bend);

    std::vector<QPointF> curve;
    constexpr int segments = 18;
    curve.reserve(segments + 1);
    for (int index = 0; index <= segments; ++index) {
        curve.push_back(quadraticPoint(start, control, end,
                                       static_cast<double>(index) / segments));
    }
    document->addLines(curve, false);

    const QString conductors = circuit
                                   ? roleConductors(*circuit, connection)
                                   : QStringLiteral("COND. A DEFINIR");
    const QString label = conduitLabel(connection, circuit);

    const QPointF middle = quadraticPoint(start, control, end, 0.50);
    const double labelSide = bend >= 0.0 ? 1.0 : -1.0;
    text(document, label,
         middle.x() + normalX * labelSide * unit * 0.60,
         middle.y() + normalY * labelSide * unit * 0.60,
         unit * 0.34, DPI::HAlignCenter);

    const int ticks = conductorCount(conductors);
    for (int tick = 0; tick < ticks; ++tick) {
        const double parameter = 0.46 +
                                 (tick - (ticks - 1) * 0.5) * 0.045;
        const QPointF point = quadraticPoint(start, control, end, parameter);
        const double inverse = 1.0 - parameter;
        const double tangentX = 2.0 * inverse * (control.x() - start.x()) +
                                2.0 * parameter * (end.x() - control.x());
        const double tangentY = 2.0 * inverse * (control.y() - start.y()) +
                                2.0 * parameter * (end.y() - control.y());
        const double tangentLength = std::hypot(tangentX, tangentY);
        if (tangentLength <= 0.0) continue;
        const double tickX = -tangentY / tangentLength * unit * 0.24;
        const double tickY = tangentX / tangentLength * unit * 0.24;
        line(document,
             point.x() - tickX, point.y() - tickY,
             point.x() + tickX, point.y() + tickY);
    }
}

void drawDistributionBoard(Document_Interface *document,
                           const QPointF &position,
                           double unit)
{
    rectangle(document,
              position.x() - unit * 0.65,
              position.y() - unit * 0.90,
              position.x() + unit * 0.65,
              position.y() + unit * 0.90);
    text(document, QStringLiteral("QD"),
         position.x(), position.y() + unit * 0.27,
         unit * 0.55, DPI::HAlignCenter);
    text(document, QStringLiteral("QUADRO DE DISTRIBUIÇÃO"),
         position.x() + unit * 0.90,
         position.y() + unit * 0.55,
         unit * 0.36);
}

void outlineOutletTriangle(Document_Interface *document,
                           double baseX,
                           double tipX,
                           double centerX,
                           double centerY,
                           double halfHeight,
                           double rotationDegrees)
{
    std::vector<QPointF> points;
    points.push_back(rotatedPoint(
        baseX, centerY + halfHeight,
        centerX, centerY, rotationDegrees));
    points.push_back(rotatedPoint(
        tipX, centerY,
        centerX, centerY, rotationDegrees));
    points.push_back(rotatedPoint(
        baseX, centerY - halfHeight,
        centerX, centerY, rotationDegrees));
    document->addLines(points, true);
}

void hatchOutletTriangle(Document_Interface *document,
                         double baseX,
                         double tipX,
                         double centerX,
                         double centerY,
                         double halfHeight,
                         bool lowerHalfOnly,
                         double rotationDegrees)
{
    const int divisions = lowerHalfOnly ? 20 : 40;
    const double minimumY = centerY - halfHeight;
    const double maximumY = lowerHalfOnly ? centerY : centerY + halfHeight;
    const double step = (maximumY - minimumY) / divisions;
    for (int index = 0; index <= divisions; ++index) {
        const double currentY = minimumY + index * step;
        const double relative = std::abs(currentY - centerY) / halfHeight;
        const double rightX = baseX + (tipX - baseX) * (1.0 - relative);
        rotatedLine(document,
                    baseX, currentY, rightX, currentY,
                    centerX, centerY, rotationDegrees);
    }
}
QString pointSymbolCode(const ElectricalPoint &point)
{
    const QString variant = point.symbolVariant;
    if (variant == QStringLiteral("TUG_BAIXA")) return QStringLiteral("TB");
    if (variant == QStringLiteral("TUG_MEDIA")) return QStringLiteral("TM");
    if (variant == QStringLiteral("TUG_ALTA")) return QStringLiteral("TA");
    if (variant == QStringLiteral("TUG_PISO")) return QStringLiteral("TP");
    if (variant == QStringLiteral("LUZ_PAREDE")) return QStringLiteral("AR");
    if (variant == QStringLiteral("LUZ_LINEAR")) return QStringLiteral("LL");
    if (variant == QStringLiteral("INT_PARALELO")) return QStringLiteral("S3W");
    if (variant == QStringLiteral("INT_INTERMEDIARIO")) return QStringLiteral("S4W");
    if (variant == QStringLiteral("INT_DUPLO")) return QStringLiteral("S2");
    if (variant == QStringLiteral("INT_TRIPLO")) return QStringLiteral("S3");
    if (variant == QStringLiteral("CX_PASSAGEM")) return QStringLiteral("CP");
    if (variant == QStringLiteral("EQUIP_CHUVEIRO")) return QStringLiteral("CH");
    if (variant == QStringLiteral("EQUIP_AR")) return QStringLiteral("AC");
    if (variant == QStringLiteral("EQUIP_MOTOR")) return QStringLiteral("M");
    return ElectricalModel::typeAbbreviation(point.type);
}

QString legendSymbolName(const QString &variant)
{
    if (variant == QStringLiteral("TUG_BAIXA")) return QStringLiteral("Tomada baixa");
    if (variant == QStringLiteral("TUG_MEDIA")) return QStringLiteral("Tomada média");
    if (variant == QStringLiteral("TUG_ALTA")) return QStringLiteral("Tomada alta");
    if (variant == QStringLiteral("TUG_PISO")) return QStringLiteral("Tomada no piso");
    if (variant == QStringLiteral("LUZ_TETO")) return QStringLiteral("Ponto de luz no teto");
    if (variant == QStringLiteral("LUZ_PAREDE")) return QStringLiteral("Arandela / luz na parede");
    if (variant == QStringLiteral("LUZ_LINEAR")) return QStringLiteral("Luminária linear");
    if (variant == QStringLiteral("INT_SIMPLES")) return QStringLiteral("Interruptor de 1 seção");
    if (variant == QStringLiteral("INT_DUPLO")) return QStringLiteral("Interruptor de 2 seções");
    if (variant == QStringLiteral("INT_TRIPLO")) return QStringLiteral("Interruptor de 3 seções");
    if (variant == QStringLiteral("INT_PARALELO")) return QStringLiteral("Interruptor paralelo");
    if (variant == QStringLiteral("INT_INTERMEDIARIO")) return QStringLiteral("Interruptor intermediário");
    if (variant == QStringLiteral("CX_PASSAGEM")) return QStringLiteral("Caixa de passagem");
    if (variant == QStringLiteral("EQUIP_CHUVEIRO")) return QStringLiteral("Chuveiro");
    if (variant == QStringLiteral("EQUIP_AR")) return QStringLiteral("Ar-condicionado");
    if (variant == QStringLiteral("EQUIP_MOTOR")) return QStringLiteral("Motor");
    return QStringLiteral("Carga específica / TUE");
}


void drawOutletSymbol(Document_Interface *document,
                      const ElectricalPoint &point,
                      double x,
                      double y,
                      double radius)
{
    const double baseX = x - radius * 0.35;
    const double tipX = x + radius * 1.05;
    const double halfHeight = radius * 0.82;
    const bool floorOutlet = point.symbolVariant == QStringLiteral("TUG_PISO");
    const double rotation = point.rotationDegrees;

    if (!floorOutlet) {
        const double boxCenterX = x - radius * 1.55;
        const double boxHalfSize = radius * 0.18;
        rotatedRectangle(document,
                         boxCenterX - boxHalfSize, y - boxHalfSize,
                         boxCenterX + boxHalfSize, y + boxHalfSize,
                         x, y, rotation);
        rotatedLine(document,
                    boxCenterX + boxHalfSize, y, baseX, y,
                    x, y, rotation);
    }

    if (point.symbolVariant == QStringLiteral("TUG_MEDIA")) {
        hatchOutletTriangle(
            document, baseX, tipX, x, y, halfHeight, true, rotation);
    } else if (point.symbolVariant == QStringLiteral("TUG_ALTA")) {
        hatchOutletTriangle(
            document, baseX, tipX, x, y, halfHeight, false, rotation);
    }
    outlineOutletTriangle(
        document, baseX, tipX, x, y, halfHeight, rotation);

    if (floorOutlet) {
        rotatedRectangle(document,
                         x - radius * 0.78, y - radius * 1.08,
                         x + radius * 1.28, y + radius * 1.08,
                         x, y, rotation);
    }
}
void drawLightingSymbol(Document_Interface *document,
                        const ElectricalPoint &point,
                        double x,
                        double y,
                        double radius)
{
    if (point.symbolVariant == QStringLiteral("LUZ_LINEAR")) {
        rotatedRectangle(document,
                         x - radius * 1.55, y - radius * 0.45,
                         x + radius * 1.55, y + radius * 0.45,
                         x, y, point.rotationDegrees);
        rotatedLine(document,
                    x - radius * 1.25, y,
                    x + radius * 1.25, y,
                    x, y, point.rotationDegrees);
        return;
    }

    QPointF center(x, y);
    document->addCircle(&center, radius);
    const double diagonal = radius * 0.72;
    rotatedLine(document,
                x - diagonal, y - diagonal,
                x + diagonal, y + diagonal,
                x, y, point.rotationDegrees);
    rotatedLine(document,
                x - diagonal, y + diagonal,
                x + diagonal, y - diagonal,
                x, y, point.rotationDegrees);
    if (point.symbolVariant == QStringLiteral("LUZ_PAREDE")) {
        rotatedLine(document,
                    x - radius * 1.15, y - radius,
                    x + radius * 1.15, y - radius,
                    x, y, point.rotationDegrees);
    }
}

void hatchSwitchCircle(Document_Interface *document,
                       double x,
                       double y,
                       double radius,
                       bool lowerHalfOnly,
                       double rotationDegrees)
{
    const int divisions = 12;
    const double minimumY = y - radius;
    const double maximumY = lowerHalfOnly ? y : y + radius;
    const double step = (maximumY - minimumY) / divisions;
    for (int index = 0; index <= divisions; ++index) {
        const double currentY = minimumY + index * step;
        const double dy = currentY - y;
        const double halfWidth = std::sqrt(
            std::max(0.0, radius * radius - dy * dy));
        rotatedLine(document,
                    x - halfWidth, currentY,
                    x + halfWidth, currentY,
                    x, y, rotationDegrees);
    }
}

void drawSwitchSymbol(Document_Interface *document,
                      const ElectricalPoint &point,
                      double x,
                      double y,
                      double radius,
                      double symbolSize)
{
    Q_UNUSED(symbolSize);
    const double switchRadius = radius * 0.62;
    QPointF center(x, y);

    if (point.symbolVariant == QStringLiteral("INT_PARALELO")) {
        hatchSwitchCircle(
            document, x, y, switchRadius, false, point.rotationDegrees);
    } else if (point.symbolVariant == QStringLiteral("INT_INTERMEDIARIO")) {
        hatchSwitchCircle(
            document, x, y, switchRadius, true, point.rotationDegrees);
    }

    document->addCircle(&center, switchRadius);

    if (point.symbolVariant == QStringLiteral("INT_DUPLO")) {
        rotatedLine(document,
                    x, y - switchRadius, x, y + switchRadius,
                    x, y, point.rotationDegrees);
    } else if (point.symbolVariant == QStringLiteral("INT_TRIPLO")) {
        rotatedLine(document,
                    x, y, x, y + switchRadius,
                    x, y, point.rotationDegrees);
        rotatedLine(document,
                    x, y,
                    x - switchRadius * 0.866, y - switchRadius * 0.50,
                    x, y, point.rotationDegrees);
        rotatedLine(document,
                    x, y,
                    x + switchRadius * 0.866, y - switchRadius * 0.50,
                    x, y, point.rotationDegrees);
    } else if (point.symbolVariant == QStringLiteral("INT_INTERMEDIARIO")) {
        rotatedLine(document,
                    x - switchRadius, y, x + switchRadius, y,
                    x, y, point.rotationDegrees);
    }
}

void drawJunctionBoxSymbol(Document_Interface *document,
                           const ElectricalPoint &point,
                           double x,
                           double y,
                           double radius,
                           double symbolSize)
{
    rotatedRectangle(document,
                     x - radius, y - radius, x + radius, y + radius,
                     x, y, point.rotationDegrees);
    rotatedLine(document,
                x - radius, y - radius, x + radius, y + radius,
                x, y, point.rotationDegrees);
    rotatedLine(document,
                x - radius, y + radius, x + radius, y - radius,
                x, y, point.rotationDegrees);
    rotatedRectangle(document,
                     x - radius * 0.36, y - radius * 0.30,
                     x + radius * 0.36, y + radius * 0.30,
                     x, y, point.rotationDegrees);
    text(document, QStringLiteral("CP"), x, y + radius * 0.16,
         symbolSize * 0.22, DPI::HAlignCenter);
}

void drawEquipmentSymbol(Document_Interface *document,
                         const ElectricalPoint &point,
                         double x,
                         double y,
                         double radius,
                         double symbolSize)
{
    rotatedRectangle(document,
                     x - radius, y - radius, x + radius, y + radius,
                     x, y, point.rotationDegrees);
    QString label = QStringLiteral("E");
    if (point.symbolVariant == QStringLiteral("EQUIP_CHUVEIRO")) {
        label = QStringLiteral("CH");
    } else if (point.symbolVariant == QStringLiteral("EQUIP_AR")) {
        label = QStringLiteral("AC");
    } else if (point.symbolVariant == QStringLiteral("EQUIP_MOTOR")) {
        label = QStringLiteral("M");
        QPointF center(x, y);
        document->addCircle(&center, radius * 0.72);
    }
    text(document, label, x, y + radius * 0.35,
         symbolSize * (label.size() > 1 ? 0.34 : 0.52),
         DPI::HAlignCenter);
}

void writeMarker(Document_Interface *document,
                 const QString &payload,
                 const QPointF &position,
                 double symbolSize)
{
    const QString previousLayer = document->getCurrentLayer();
    document->setLayer(ElectricalModel::dataLayer());
    QPointF markerPosition = position;
    document->addText(payload,
                      QStringLiteral("standard"),
                      &markerPosition,
                      symbolSize * 0.001,
                      0.0,
                      DPI::HAlignLeft,
                      DPI::VAlignTop);
    document->setLayer(previousLayer);
}

void drawBreakerSymbol(Document_Interface *document,
                       double x,
                       double y,
                       double unit,
                       const QString &label)
{
    rectangle(document,
              x - unit * 0.55, y - unit * 0.34,
              x + unit * 0.55, y + unit * 0.34);
    line(document,
         x - unit * 0.38, y - unit * 0.24,
         x + unit * 0.38, y + unit * 0.24);
    text(document, label,
         x, y + unit * 0.78,
         unit * 0.27, DPI::HAlignCenter);
}

void drawProtectionBox(Document_Interface *document,
                       double x,
                       double y,
                       double unit,
                       const QString &code,
                       const QString &details)
{
    rectangle(document,
              x - unit * 0.65, y - unit * 0.40,
              x + unit * 0.65, y + unit * 0.40);
    text(document, code, x, y + unit * 0.24,
         unit * 0.31, DPI::HAlignCenter);
    if (!details.isEmpty()) {
        text(document, details, x + unit * 0.90, y + unit * 0.20,
             unit * 0.25);
    }
}

void drawPanelCell(Document_Interface *document,
                   const QString &value,
                   double left,
                   double top,
                   double width,
                   double height,
                   double textHeight,
                   bool centered = true)
{
    rectangle(document, left, top - height, left + width, top);
    text(document, value,
         centered ? left + width * 0.50 : left + textHeight * 0.35,
         top - height * 0.25,
         textHeight,
         centered ? DPI::HAlignCenter : DPI::HAlignLeft);
}

QString shortened(const QString &value, int maximum)
{
    const QString trimmed = value.trimmed();
    if (trimmed.size() <= maximum) return trimmed;
    return trimmed.left(std::max(1, maximum - 1)) + QStringLiteral("…");
}

int clearGeneratedLayer(Document_Interface *document, const QString &layerName)
{
    if (!document || !document->getAllLayer().contains(layerName)) return 0;

    QList<Plug_Entity *> entities;
    int entityCount = 0;
    if (document->getAllEntities(&entities, false)) {
        for (Plug_Entity *entity : entities) {
            QHash<int, QVariant> data;
            entity->getData(&data);
            if (data.value(DPI::LAYER).toString() == layerName) ++entityCount;
            delete entity;
        }
    }

    if (!document->deleteLayer(layerName)) return 0;
    document->updateView();
    return entityCount;
}
} // namespace

ElectricalProjectData DrawingService::readProject(Document_Interface *document)
{
    ElectricalProjectData result;
    if (!document) return result;

    QList<Plug_Entity *> entities;
    if (!document->getAllEntities(&entities, false)) return result;

    QHash<QString, ElectricalPoint> latestPoints;
    QHash<QString, RoomConfig> latestRooms;
    QHash<QString, CircuitConfig> latestCircuits;
    QHash<QString, ManualRoute> latestRoutes;
    DiagramConfig latestDiagram;
    LegendConfig latestLegend;
    SheetConfig latestSheet;
    bool hasSheet = false;
    QMap<QString, BoardConfig> latestBoards;
    bool hasDiagram = false;
    bool hasLegend = false;
    bool hasBoard = false;

    for (Plug_Entity *entity : entities) {
        QHash<int, QVariant> data;
        entity->getData(&data);

        const int type = data.value(DPI::ETYPE).toInt();
        const QString layer = data.value(DPI::LAYER).toString();
        if ((type != DPI::TEXT && type != DPI::MTEXT) ||
            layer != ElectricalModel::dataLayer()) {
            delete entity;
            continue;
        }

        QString kind;
        ElectricalPoint point;
        RoomConfig room;
        CircuitConfig circuit;
        DiagramConfig diagram;
        BoardConfig board;
        ManualRoute route;
        LegendConfig legend;
        SheetConfig sheet;
        if (ElectricalModel::decodeMarker(data.value(DPI::TEXTCONTENT).toString(),
                                          &kind,
                                          &point,
                                          &circuit,
                                          &diagram,
                                          &board,
                                          &route,
                                          &legend,
                                          &room,
                                          &sheet)) {
            if (kind == QStringLiteral("point")) {
                const auto current = latestPoints.constFind(point.id);
                if (current == latestPoints.constEnd() || current->revision <= point.revision) {
                    latestPoints.insert(point.id, point);
                }
            } else if (kind == QStringLiteral("room")) {
                const QString key = room.name.trimmed().toUpper();
                const auto current = latestRooms.constFind(key);
                if (current == latestRooms.constEnd() ||
                    current->revision <= room.revision) {
                    latestRooms.insert(key, room);
                }
            } else if (kind == QStringLiteral("route")) {
                const auto current = latestRoutes.constFind(route.id);
                if (current == latestRoutes.constEnd() ||
                    current->revision <= route.revision) {
                    latestRoutes.insert(route.id, route);
                }
            } else if (kind == QStringLiteral("circuit")) {
                const auto current = latestCircuits.constFind(circuit.id);
                if (current == latestCircuits.constEnd() || current->revision <= circuit.revision) {
                    latestCircuits.insert(circuit.id, circuit);
                }
            } else if (kind == QStringLiteral("board")) {
                const QString key = board.id.trimmed().toUpper();
                const auto current = latestBoards.constFind(key);
                if (current == latestBoards.constEnd() ||
                    current->revision <= board.revision) {
                    latestBoards.insert(key, board);
                }
            } else if (kind == QStringLiteral("diagram") &&
                       (!hasDiagram || latestDiagram.revision <= diagram.revision)) {
                latestDiagram = diagram;
                hasDiagram = true;
            } else if (kind == QStringLiteral("sheet") &&
                       (!hasSheet || latestSheet.revision <= sheet.revision)) {
                latestSheet = sheet;
                hasSheet = true;
            } else if (kind == QStringLiteral("legend") &&
                       (!hasLegend || latestLegend.revision <= legend.revision)) {
                latestLegend = legend;
                hasLegend = true;
            }
        }
        delete entity;
    }

    for (const ElectricalPoint &point : latestPoints) {
        if (!point.deleted) result.points.append(point);
    }
    result.rooms = latestRooms.values();
    std::sort(result.rooms.begin(), result.rooms.end(),
              [](const RoomConfig &left, const RoomConfig &right) {
                  return left.name.compare(right.name, Qt::CaseInsensitive) < 0;
              });
    result.circuits = latestCircuits.values();
    for (const ManualRoute &route : latestRoutes) {
        if (!route.deleted) result.routes.append(route);
    }
    result.diagram = latestDiagram;
    result.hasDiagram = hasDiagram;
    result.legend = latestLegend;
    result.hasLegend = hasLegend;
    result.sheet = latestSheet;
    result.hasSheet = hasSheet;
    // O alimentador medido na planta já chega com o comprimento desenhado:
    // análises, unifilar e memorial leem o mesmo valor.
    result.boards = WiringPlan::withPlanFeederLengths(latestBoards.values(),
                                                      result.routes);
    // O principal é o alimentado pela origem; sem nenhum assim, o primeiro
    // serve de raiz para não deixar o projeto sem quadro.
    for (const BoardConfig &candidate : result.boards) {
        if (candidate.supplierId.trimmed().isEmpty()) {
            result.board = candidate;
            hasBoard = true;
            break;
        }
    }
    if (!hasBoard && !result.boards.isEmpty()) {
        result.board = result.boards.first();
        hasBoard = true;
    }
    result.hasBoard = hasBoard;


    return result;
}

QList<DrawingTextLabel> DrawingService::readDrawingTexts(
    Document_Interface *document)
{
    QList<DrawingTextLabel> result;
    if (!document) return result;

    QList<Plug_Entity *> entities;
    if (!document->getAllEntities(&entities, false)) return result;
    for (Plug_Entity *entity : entities) {
        QHash<int, QVariant> data;
        entity->getData(&data);
        const int type = data.value(DPI::ETYPE).toInt();
        if (type == DPI::TEXT || type == DPI::MTEXT) {
            DrawingTextLabel label;
            label.text = data.value(DPI::TEXTCONTENT).toString();
            label.layer = data.value(DPI::LAYER).toString();
            label.x = data.value(DPI::STARTX).toDouble();
            label.y = data.value(DPI::STARTY).toDouble();
            if (!label.text.trimmed().isEmpty()) result.append(label);
        }
        delete entity;
    }
    return result;
}

QList<DrawingPolyline> DrawingService::readClosedPolylines(
    Document_Interface *document)
{
    QList<DrawingPolyline> result;
    if (!document) return result;

    QList<Plug_Entity *> entities;
    if (!document->getAllEntities(&entities, false)) return result;
    for (Plug_Entity *entity : entities) {
        QHash<int, QVariant> data;
        entity->getData(&data);
        if (data.value(DPI::ETYPE).toInt() == DPI::POLYLINE &&
            data.value(DPI::CLOSEPOLY).toInt() != 0) {
            QList<Plug_VertexData> sourceVertices;
            entity->getPolylineData(&sourceVertices);
            DrawingPolyline polyline;
            polyline.id = QString::number(data.value(DPI::EID).toULongLong());
            polyline.layer = data.value(DPI::LAYER).toString();
            polyline.closed = true;
            for (const Plug_VertexData &vertex : sourceVertices) {
                polyline.vertices.append(vertex.point);
                polyline.bulges.append(vertex.bulge);
            }
            if (polyline.vertices.size() >= 3) result.append(polyline);
        }
        delete entity;
    }
    return result;
}

QStringList DrawingService::readWallLayers(Document_Interface *document)
{
    QStringList result;
    if (!document) return result;
    QList<Plug_Entity *> entities;
    if (!document->getAllEntities(&entities, false)) return result;
    for (Plug_Entity *entity : entities) {
        QHash<int, QVariant> data;
        entity->getData(&data);
        const int type = data.value(DPI::ETYPE).toInt();
        const QString layer = data.value(DPI::LAYER).toString();
        if ((type == DPI::LINE || type == DPI::POLYLINE) && !layer.isEmpty() &&
            !layer.startsWith(QStringLiteral("ELECTRICAD_"), Qt::CaseInsensitive) &&
            !result.contains(layer)) result.append(layer);
        delete entity;
    }
    result.sort(Qt::CaseInsensitive);
    return result;
}

QList<WallSegment> DrawingService::readWallSegments(Document_Interface *document,
                                                   const QString &layer)
{
    QList<WallSegment> result;
    if (!document || layer.isEmpty() ||
        layer.startsWith(QStringLiteral("ELECTRICAD_"), Qt::CaseInsensitive)) return result;
    QList<Plug_Entity *> entities;
    if (!document->getAllEntities(&entities, false)) return result;
    const auto append = [&result](const QPointF &start, const QPointF &end) {
        if (std::isfinite(start.x()) && std::isfinite(start.y()) &&
            std::isfinite(end.x()) && std::isfinite(end.y()) &&
            std::hypot(end.x() - start.x(), end.y() - start.y()) > 1.0e-9) {
            result.append(WallSegment{start, end});
        }
    };
    for (Plug_Entity *entity : entities) {
        QHash<int, QVariant> data;
        entity->getData(&data);
        if (data.value(DPI::LAYER).toString() == layer) {
            const int type = data.value(DPI::ETYPE).toInt();
            if (type == DPI::LINE) {
                append(QPointF(data.value(DPI::STARTX).toDouble(), data.value(DPI::STARTY).toDouble()),
                       QPointF(data.value(DPI::ENDX).toDouble(), data.value(DPI::ENDY).toDouble()));
            } else if (type == DPI::POLYLINE) {
                QList<Plug_VertexData> vertices;
                entity->getPolylineData(&vertices);
                const bool closed = data.value(DPI::CLOSEPOLY).toInt() != 0;
                const int count = closed ? vertices.size() : vertices.size() - 1;
                for (int index = 0; index < count; ++index) {
                    if (std::abs(vertices.at(index).bulge) > 1.0e-9) continue;
                    append(vertices.at(index).point, vertices.at((index + 1) % vertices.size()).point);
                }
            }
        }
        delete entity;
    }
    return result;
}

void DrawingService::drawRoomContour(Document_Interface *document,
                                     const QList<QPointF> &vertices)
{
    if (!document || vertices.size() < 3) return;
    const QString previousLayer = document->getCurrentLayer();
    document->setLayer(ElectricalModel::roomContoursLayer());
    std::vector<Plug_VertexData> points;
    points.reserve(static_cast<std::size_t>(vertices.size()));
    for (const QPointF &vertex : vertices) {
        points.emplace_back(vertex, 0.0);
    }
    document->addPolyline(points, true);
    document->setLayer(previousLayer);
    document->updateView();
}

bool DrawingService::deleteRoomContour(Document_Interface *document,
                                       const QString &entityId)
{
    if (!document || entityId.trimmed().isEmpty()) return false;
    QList<Plug_Entity *> entities;
    if (!document->getAllEntities(&entities, false)) return false;
    bool removed = false;
    for (Plug_Entity *entity : entities) {
        QHash<int, QVariant> data;
        entity->getData(&data);
        if (!removed && data.value(DPI::ETYPE).toInt() == DPI::POLYLINE &&
            data.value(DPI::LAYER).toString().compare(
                ElectricalModel::roomContoursLayer(),
                Qt::CaseInsensitive) == 0 &&
            QString::number(data.value(DPI::EID).toULongLong()) == entityId) {
            document->removeEntity(entity);
            removed = true;
        }
        delete entity;
    }
    if (removed) document->updateView();
    return removed;
}

void DrawingService::drawPoint(Document_Interface *document,
                               const ElectricalPoint &point,
                               double symbolSize)
{
    if (!document || symbolSize <= 0.0) return;

    const QString previousLayer = document->getCurrentLayer();
    document->setLayer(ElectricalModel::pointsLayer());

    const double x = point.x;
    const double y = point.y;
    const double radius = symbolSize * 0.5;

    if (point.type == QStringLiteral("TUG")) {
        drawOutletSymbol(document, point, x, y, radius);
    } else if (point.type == QStringLiteral("LUZ")) {
        drawLightingSymbol(document, point, x, y, radius);
    } else if (point.type == QStringLiteral("INT")) {
        drawSwitchSymbol(document, point, x, y, radius, symbolSize);
    } else if (point.type == QStringLiteral("CX")) {
        drawJunctionBoxSymbol(document, point, x, y, radius, symbolSize);
    } else {
        drawEquipmentSymbol(document, point, x, y, radius, symbolSize);
    }

    if (point.type == QStringLiteral("TUG")) {
        const double annotationX = x + radius * 0.32;
        if (point.powerWatts > 0.0) {
            text(document,
                 QStringLiteral("%1%2").arg(number(point.powerWatts), point.powerUnit),
                 annotationX,
                 y + radius * 1.42,
                 symbolSize * 0.34,
                 DPI::HAlignCenter);
        }
        text(document,
             ElectricalModel::circuitAnnotation(point.circuit),
             annotationX,
             y - radius * 1.05,
             symbolSize * 0.34,
             DPI::HAlignCenter);
    } else {
        QString label = QStringLiteral("%1 %2").arg(point.circuit,
                                                     pointSymbolCode(point));
        if (!point.controlGroup.isEmpty() &&
            (point.type == QStringLiteral("LUZ") ||
             point.type == QStringLiteral("INT"))) {
            label += QStringLiteral(" %1").arg(point.controlGroup);
        }
        if (point.type != QStringLiteral("INT") &&
            point.type != QStringLiteral("CX") &&
            point.powerWatts > 0.0) {
            label += QStringLiteral(" %1 %2").arg(number(point.powerWatts),
                                                   point.powerUnit);
        }

        text(document, label,
             x + symbolSize * 0.80,
             y + symbolSize * 0.28,
             symbolSize * 0.40);
    }

    document->setLayer(previousLayer);
    document->updateView();
}

void DrawingService::savePointMarker(Document_Interface *document,
                                     const ElectricalPoint &point,
                                     double symbolSize)
{
    writeMarker(document,
                ElectricalModel::encodePoint(point),
                QPointF(point.x, point.y),
                symbolSize);
}

void DrawingService::saveRoomMarker(Document_Interface *document,
                                    const RoomConfig &room,
                                    double symbolSize)
{
    writeMarker(document,
                ElectricalModel::encodeRoom(room),
                QPointF(0.0, 0.0),
                symbolSize);
}

void DrawingService::saveRouteMarker(Document_Interface *document,
                                     const ManualRoute &route,
                                     double symbolSize)
{
    const RouteVertex marker = route.waypoints.isEmpty()
        ? RouteVertex {} : route.waypoints.first();
    writeMarker(document,
                ElectricalModel::encodeRoute(route),
                QPointF(marker.x, marker.y),
                symbolSize);
}

void DrawingService::saveCircuitMarker(Document_Interface *document,
                                       const CircuitConfig &circuit,
                                       double symbolSize)
{
    writeMarker(document,
                ElectricalModel::encodeCircuit(circuit),
                QPointF(0.0, 0.0),
                symbolSize);
}

void DrawingService::saveBoardMarker(Document_Interface *document,
                                     const BoardConfig &board)
{
    writeMarker(document,
                ElectricalModel::encodeBoard(board),
                QPointF(board.diagramX, board.diagramY),
                board.diagramUnit);
}

void DrawingService::saveDiagramMarker(Document_Interface *document,
                                       const DiagramConfig &diagram)
{
    writeMarker(document,
                ElectricalModel::encodeDiagram(diagram),
                QPointF(diagram.x, diagram.y),
                diagram.unit);
}

void DrawingService::saveLegendMarker(Document_Interface *document,
                                      const LegendConfig &legend)
{
    writeMarker(document,
                ElectricalModel::encodeLegend(legend),
                QPointF(legend.x, legend.y),
                legend.unit);
}

void DrawingService::saveSheetMarker(Document_Interface *document,
                                     const SheetConfig &sheet)
{
    writeMarker(document,
                ElectricalModel::encodeSheet(sheet),
                QPointF(sheet.x, sheet.y),
                SheetLayout::unitsPerMillimetre(sheet.scaleDenominator,
                                                sheet.drawingUnitToMeters));
}

int DrawingService::clearPoints(Document_Interface *document)
{
    return clearGeneratedLayer(document, ElectricalModel::pointsLayer());
}

int DrawingService::clearDiagram(Document_Interface *document)
{
    return clearGeneratedLayer(document, ElectricalModel::diagramLayer());
}

int DrawingService::clearLegend(Document_Interface *document)
{
    return clearGeneratedLayer(document, ElectricalModel::legendLayer());
}

int DrawingService::clearRoomAnnotations(Document_Interface *document)
{
    return clearGeneratedLayer(document,
                               ElectricalModel::roomAnnotationsLayer());
}

int DrawingService::clearPanel(Document_Interface *document)
{
    return clearGeneratedLayer(document, ElectricalModel::panelLayer());
}

int DrawingService::drawRoomAnnotations(
    Document_Interface *document,
    const QList<RoomAnnotation> &annotations,
    double textHeight)
{
    if (!document || textHeight <= 0.0) return 0;
    const bool hadPreviousLayer = document->getAllLayer().contains(
        ElectricalModel::roomAnnotationsLayer());
    clearRoomAnnotations(document);
    if (hadPreviousLayer && document->getAllLayer().contains(
            ElectricalModel::roomAnnotationsLayer())) {
        return -1;
    }
    if (annotations.isEmpty()) return 0;

    const QString previousLayer = document->getCurrentLayer();
    document->setLayer(ElectricalModel::roomAnnotationsLayer());
    for (const RoomAnnotation &annotation : annotations) {
        text(document,
             annotation.label,
             annotation.x,
             annotation.y - textHeight * 1.35,
             textHeight,
             DPI::HAlignCenter);
    }
    document->setLayer(previousLayer);
    document->updateView();
    return annotations.size();
}

int DrawingService::drawLegend(Document_Interface *document,
                                const QList<ElectricalPoint> &points,
                                const QPointF &position,
                                double unit)
{
    if (!document || unit <= 0.0) return 0;

    QSet<QString> uniqueVariants;
    for (const ElectricalPoint &point : points) {
        QString variant = point.symbolVariant;
        if (variant.isEmpty()) {
            variant = ElectricalModel::defaultSymbolVariant(point.type);
        }
        if (!variant.isEmpty()) uniqueVariants.insert(variant);
    }

    QStringList variants = uniqueVariants.values();
    std::sort(variants.begin(), variants.end(),
              [](const QString &left, const QString &right) {
                  const QString leftName = legendSymbolName(left);
                  const QString rightName = legendSymbolName(right);
                  if (leftName != rightName) return leftName < rightName;
                  return left < right;
              });

    clearLegend(document);
    if (variants.isEmpty()) return 0;

    const QString previousLayer = document->getCurrentLayer();
    document->setLayer(ElectricalModel::legendLayer());

    const double left = position.x();
    const double top = position.y();
    const double width = unit * 18.0;
    const double rowHeight = unit * 1.55;
    const double headerHeight = unit * 1.70;
    const double height = headerHeight + variants.size() * rowHeight;

    rectangle(document, left, top - height, left + width, top);
    text(document, QStringLiteral("LEGENDA ELÉTRICA"),
         left + unit * 0.65, top - unit * 0.38, unit * 0.48);
    line(document,
         left, top - headerHeight,
         left + width, top - headerHeight);

    for (int index = 0; index < variants.size(); ++index) {
        const QString variant = variants.at(index);
        const double rowTop = top - headerHeight - index * rowHeight;
        const double centerY = rowTop - rowHeight * 0.50;
        if (index > 0) {
            line(document, left, rowTop, left + width, rowTop);
        }

        ElectricalPoint symbol;
        symbol.symbolVariant = variant;
        symbol.symbolSize = unit;
        symbol.rotationDegrees = 0.0;
        if (variant.startsWith(QStringLiteral("TUG_"))) {
            symbol.type = QStringLiteral("TUG");
        } else if (variant.startsWith(QStringLiteral("LUZ_"))) {
            symbol.type = QStringLiteral("LUZ");
        } else if (variant.startsWith(QStringLiteral("INT_"))) {
            symbol.type = QStringLiteral("INT");
        } else if (variant.startsWith(QStringLiteral("CX_"))) {
            symbol.type = QStringLiteral("CX");
        } else {
            symbol.type = QStringLiteral("EQUIP");
        }

        const double centerX = left + unit * 1.55;
        const double radius = unit * 0.50;
        if (symbol.type == QStringLiteral("TUG")) {
            drawOutletSymbol(document, symbol, centerX, centerY, radius);
        } else if (symbol.type == QStringLiteral("LUZ")) {
            drawLightingSymbol(document, symbol, centerX, centerY, radius);
        } else if (symbol.type == QStringLiteral("INT")) {
            drawSwitchSymbol(document, symbol, centerX, centerY, radius, unit);
        } else if (symbol.type == QStringLiteral("CX")) {
            drawJunctionBoxSymbol(
                document, symbol, centerX, centerY, radius, unit);
        } else {
            drawEquipmentSymbol(
                document, symbol, centerX, centerY, radius, unit);
        }

        text(document, legendSymbolName(variant),
             left + unit * 3.10, centerY + unit * 0.23,
             unit * 0.34);
    }

    document->setLayer(previousLayer);
    document->updateView();
    return variants.size();
}

void DrawingService::drawPanelAt(Document_Interface *document,
                                 const BoardConfig &board,
                                 const QList<CircuitSummary> &circuits,
                                 const QPointF &position,
                                 double unit)
{
    if (!document || unit <= 0.0) return;

    const QString previousLayer = document->getCurrentLayer();
    document->setLayer(ElectricalModel::panelLayer());

    const PhaseBalanceResult balance =
        ElectricalModel::balancePhases(circuits, board.phases);
    const double totalLoad = [&circuits]() {
        double total = 0.0;
        for (const CircuitSummary &circuit : circuits) {
            total += ElectricalModel::apparentPowerVA(circuit);
        }
        return total;
    }();

    const double left = position.x();
    const double top = position.y();
    const double busX = left + unit * 3.2;
    const double circuitStartY = top - unit * 6.0;
    const double rowSpacing = unit * 1.65;
    const double panelHeight = std::max(unit * 10.0,
                                        unit * (7.5 + circuits.size() * 1.65));

    rectangle(document, left, top - panelHeight, left + unit * 18.0, top);
    text(document,
         QStringLiteral("DIAGRAMA UNIFILAR — %1").arg(board.id),
         left + unit * 0.65, top - unit * 0.55,
         unit * 0.46);
    text(document,
         board.description,
         left + unit * 0.65, top - unit * 1.12,
         unit * 0.29);
    text(document,
         QStringLiteral("ALIMENTAÇÃO: %1 | %2 V | %3")
             .arg(ElectricalModel::boardConductorSet(board))
             .arg(board.voltage)
             .arg(phaseLabel(board.phases)),
         left + unit * 0.65, top - unit * 1.62,
         unit * 0.29);
    text(document,
         QStringLiteral("ALIMENTADOR: %1 | L=%2 m")
             .arg(ElectricalModel::boardFeederDescription(board))
             .arg(number(board.feederLengthMeters, 2)),
         left + unit * 0.65, top - unit * 2.04,
         unit * 0.26);

    line(document, busX, top - unit * 2.28, busX, top - unit * 2.55);
    drawBreakerSymbol(document, busX, top - unit * 2.95, unit,
                      board.mainBreakerAmps > 0.0
                          ? QStringLiteral("DJ GERAL %1P %2 A")
                                .arg(board.phases)
                                .arg(number(board.mainBreakerAmps))
                          : QStringLiteral("DJ GERAL %1P — A DEFINIR")
                                .arg(board.phases));
    double chainY = top - unit * 3.75;
    line(document, busX, top - unit * 3.29, busX, chainY + unit * 0.42);

    if (board.hasRcd) {
        drawProtectionBox(document, busX, chainY, unit,
                          QStringLiteral("DR"),
                          QStringLiteral("%1 A / %2 mA")
                              .arg(number(board.rcdAmps))
                              .arg(number(board.rcdSensitivityMa)));
        chainY -= unit * 1.08;
        line(document, busX, chainY + unit * 1.50, busX, chainY + unit * 0.42);
    }

    if (board.hasSpd) {
        line(document, busX, chainY, busX + unit * 1.35, chainY);
        drawProtectionBox(document, busX + unit * 2.0, chainY, unit,
                          QStringLiteral("DPS"), QStringLiteral("Proteção contra surtos"));
    }
    line(document, busX, chainY + unit * 0.05,
         busX, top - panelHeight + unit * 1.75);

    for (int index = 0; index < circuits.size(); ++index) {
        const CircuitSummary &circuit = circuits.at(index);
        const double y = circuitStartY - index * rowSpacing;
        line(document, busX, y, busX + unit * 1.20, y);
        drawBreakerSymbol(document, busX + unit * 1.85, y, unit,
                          circuit.breakerAmps > 0.0
                              ? QStringLiteral("%1P %2 A")
                                    .arg(std::max(1, circuit.phases))
                                    .arg(number(circuit.breakerAmps))
                              : QStringLiteral("DJ A DEFINIR"));
        line(document, busX + unit * 2.40, y,
             busX + unit * 4.05, y);

        const QString phase = balance.circuitPhases.value(
            circuit.id, QStringLiteral("—"));
        const QString conductor = circuit.configured
                                      ? ElectricalModel::conductorSet(circuit)
                                      : QStringLiteral("CONDUTORES A DEFINIR");
        text(document,
             QStringLiteral("%1 — %2")
                 .arg(circuit.id, shortened(circuit.description, 30)),
             busX + unit * 4.30, y + unit * 0.40,
             unit * 0.31);
        text(document,
             QStringLiteral("%1 VA | %2 V | %3 | FASE %4")
                 .arg(number(ElectricalModel::apparentPowerVA(circuit)))
                 .arg(circuit.voltage)
                 .arg(conductor, phase),
             busX + unit * 4.30, y - unit * 0.04,
             unit * 0.25);
        text(document,
             QStringLiteral("I=%1 A | CABO %2 mm²")
                 .arg(number(ElectricalModel::designCurrentAmps(circuit), 2))
                 .arg(number(circuit.cableSquareMm, 2)),
             busX + unit * 4.30, y - unit * 0.42,
             unit * 0.23);
    }

    const double barsY = top - panelHeight + unit * 1.10;
    if (board.neutralRequired) {
        line(document, left + unit * 1.0, barsY + unit * 0.45,
             left + unit * 7.5, barsY + unit * 0.45);
        text(document, QStringLiteral("BARRAMENTO N"),
             left + unit * 7.75, barsY + unit * 0.66, unit * 0.25);
    }
    if (board.protectiveEarth) {
        line(document, left + unit * 1.0, barsY,
             left + unit * 7.5, barsY);
        text(document, QStringLiteral("BARRAMENTO PE"),
             left + unit * 7.75, barsY + unit * 0.20, unit * 0.25);
    }
    text(document,
         QStringLiteral("CARGA TOTAL: %1 VA").arg(number(totalLoad)),
         left + unit * 11.5, barsY + unit * 0.30,
         unit * 0.28);

    QStringList balanceParts;
    for (auto phase = balance.phaseLoadsVA.constBegin();
         phase != balance.phaseLoadsVA.constEnd(); ++phase) {
        balanceParts << QStringLiteral("%1=%2 VA")
                            .arg(phase.key())
                            .arg(number(phase.value()));
    }
    text(document,
         QStringLiteral("BALANCEAMENTO: %1").arg(balanceParts.join(QStringLiteral(" | "))),
         left + unit * 11.5, barsY - unit * 0.15,
         unit * 0.25);

    const double tableLeft = left + unit * 20.0;
    const double tableTop = top;
    const double rowHeight = unit * 0.82;
    const double textHeight = unit * 0.22;
    const QStringList headers = {QStringLiteral("CIRC."), QStringLiteral("DESCRIÇÃO"),
                                 QStringLiteral("FASE"), QStringLiteral("VA"),
                                 QStringLiteral("V"), QStringLiteral("I (A)"),
                                 QStringLiteral("DJ"), QStringLiteral("CABO"),
                                 QStringLiteral("CONDUTORES")};
    const QList<double> widths = {unit * 2.4, unit * 7.0, unit * 2.4,
                                  unit * 3.2, unit * 2.4, unit * 3.0,
                                  unit * 3.0, unit * 3.3, unit * 5.2};
    text(document, QStringLiteral("QUADRO DE CARGAS — %1").arg(board.id),
         tableLeft, tableTop + unit * 0.65, unit * 0.42);

    double columnX = tableLeft;
    for (int column = 0; column < headers.size(); ++column) {
        drawPanelCell(document, headers.at(column), columnX, tableTop,
                      widths.at(column), rowHeight, textHeight);
        columnX += widths.at(column);
    }

    for (int row = 0; row < circuits.size(); ++row) {
        const CircuitSummary &circuit = circuits.at(row);
        const QStringList values = {
            circuit.id,
            shortened(circuit.description, 24),
            balance.circuitPhases.value(circuit.id, QStringLiteral("—")),
            number(ElectricalModel::apparentPowerVA(circuit)),
            circuit.voltage > 0 ? QString::number(circuit.voltage) : QStringLiteral("—"),
            number(ElectricalModel::designCurrentAmps(circuit), 2),
            circuit.breakerAmps > 0.0 ? number(circuit.breakerAmps) : QStringLiteral("—"),
            circuit.cableSquareMm > 0.0 ? number(circuit.cableSquareMm, 2) : QStringLiteral("—"),
            circuit.configured ? ElectricalModel::conductorSet(circuit)
                               : QStringLiteral("PENDENTE")};
        columnX = tableLeft;
        const double rowTop = tableTop - (row + 1) * rowHeight;
        for (int column = 0; column < values.size(); ++column) {
            drawPanelCell(document, values.at(column), columnX, rowTop,
                          widths.at(column), rowHeight, textHeight,
                          column != 1);
            columnX += widths.at(column);
        }
    }

    const double totalRowTop = tableTop - (circuits.size() + 1) * rowHeight;
    drawPanelCell(document, QStringLiteral("TOTAL"), tableLeft, totalRowTop,
                  widths.at(0) + widths.at(1) + widths.at(2), rowHeight,
                  textHeight, false);
    drawPanelCell(document, number(totalLoad),
                  tableLeft + widths.at(0) + widths.at(1) + widths.at(2),
                  totalRowTop, widths.at(3), rowHeight, textHeight);

    document->setLayer(previousLayer);
    document->updateView();
}

void DrawingService::drawPanelDiagram(Document_Interface *document,
                                      const BoardConfig &board,
                                      const QList<CircuitSummary> &circuits,
                                      const QPointF &position,
                                      double unit)
{
    if (!document) return;
    clearPanel(document);
    drawPanelAt(document, board, circuits, position, unit);
}

void DrawingService::drawAllPanels(Document_Interface *document,
                                   const QList<BoardConfig> &boards,
                                   const QList<CircuitSummary> &circuits)
{
    if (!document) return;
    // Uma limpeza só para todos: desenhar quadro a quadro com a limpeza
    // dentro apagaria os anteriores a cada passagem.
    clearPanel(document);
    for (const BoardConfig &board : boards) {
        if (!board.diagramPlaced || board.diagramUnit <= 0.0) continue;

        // Cada quadro mostra apenas os circuitos que lhe pertencem.
        QList<CircuitSummary> own;
        for (const CircuitSummary &circuit : circuits) {
            CircuitConfig reference;
            reference.boardId = circuit.boardId;
            if (BoardHierarchy::boardIdForCircuit(boards, reference) ==
                board.id.trimmed().toUpper()) {
                own.append(circuit);
            }
        }
        drawPanelAt(document, board, own,
                    QPointF(board.diagramX, board.diagramY), board.diagramUnit);
    }
}

QList<WiringConnection> DrawingService::wiringConnections(
    Document_Interface *document,
    const ElectricalProjectData &project)
{
    return WiringPlan::connections(
        project.points,
        ElectricalModel::summarize(project.points, project.circuits),
        project.boards,
        QPointF(project.diagram.x, project.diagram.y),
        project.routes,
        roomContours(document),
        readWallSegments(document, project.diagram.walls.layer),
        project.diagram.walls);
}

void DrawingService::drawWiringPlan(Document_Interface *document,
                                    const ElectricalProjectData &project)
{
    const double unit = project.diagram.unit;
    if (!document || project.points.isEmpty() || unit <= 0.0) return;

    clearDiagram(document);
    const QString previousLayer = document->getCurrentLayer();
    document->setLayer(ElectricalModel::diagramLayer());

    // Um símbolo de quadro por posição declarada. Sem posições, o marcador
    // da fiação serve de quadro, como antes.
    for (const BoardSymbol &symbol : WiringPlan::boardSymbols(
             project.boards, QPointF(project.diagram.x, project.diagram.y))) {
        drawDistributionBoard(document, symbol.position, unit);
    }

    // Alimentadores medidos na planta: o comprimento desenhado é o que as
    // análises recebem no lugar do informado.
    QMap<QString, BoardConfig> boardById;
    for (const BoardConfig &board : project.boards) {
        boardById.insert(board.id.trimmed().toUpper(), board);
    }
    int feederIndex = 0;
    for (const FeederPath &feeder :
         WiringPlan::feederPaths(project.boards, project.routes)) {
        drawFeederConduit(document, feeder, boardById.value(feeder.boardId),
                          unit, feederIndex++);
    }

    QMap<QString, CircuitSummary> circuitById;
    for (const CircuitSummary &circuit :
         ElectricalModel::summarize(project.points, project.circuits)) {
        circuitById.insert(circuit.id, circuit);
    }

    const QList<WiringConnection> connections =
        wiringConnections(document, project);

    for (int index = 0; index < connections.size(); ++index) {
        const WiringConnection &connection = connections.at(index);
        const auto summary = circuitById.constFind(connection.circuit);
        drawConduit(document,
                    connection,
                    summary == circuitById.constEnd() ? nullptr : &summary.value(),
                    unit,
                    index);
    }

    document->setLayer(previousLayer);
    document->updateView();
}



void DrawingService::drawSheet(Document_Interface *document,
                               const SheetConfig &config)
{
    if (!document) return;
    const SheetGeometry geometry = SheetLayout::geometry(config);
    if (!geometry.valid) return;

    clearSheet(document);
    const QString previousLayer = document->getCurrentLayer();
    document->setLayer(ElectricalModel::sheetLayer());

    // Limite do papel e quadro interno.
    rectangle(document, geometry.border.left, geometry.border.bottom,
              geometry.border.right, geometry.border.top);
    rectangle(document, geometry.frame.left, geometry.frame.bottom,
              geometry.frame.right, geometry.frame.top);

    // Carimbo: moldura e as linhas que separam as faixas.
    const SheetRect &block = geometry.titleBlock;
    rectangle(document, block.left, block.bottom, block.right, block.top);

    const QList<QPair<QString, QString>> fields =
        SheetLayout::titleBlockFields(config);
    // Três colunas por faixa, quatro faixas: doze campos ao todo.
    const int columns = 3;
    const int rows = (fields.size() + columns - 1) / columns;
    const double cellWidth = block.width() / columns;
    const double cellHeight = block.height() / rows;
    const double labelHeight = geometry.unitsPerMm * 2.0;
    const double valueHeight = geometry.unitsPerMm * 3.0;
    const double padding = geometry.unitsPerMm * 1.5;

    for (int row = 1; row < rows; ++row) {
        const double y = block.bottom + row * cellHeight;
        line(document, block.left, y, block.right, y);
    }
    for (int column = 1; column < columns; ++column) {
        const double x = block.left + column * cellWidth;
        line(document, x, block.bottom, x, block.top);
    }

    for (int index = 0; index < fields.size(); ++index) {
        const int row = index / columns;
        const int column = index % columns;
        // A primeira faixa de campos fica no topo do carimbo.
        const double cellLeft = block.left + column * cellWidth;
        const double cellTop = block.top - row * cellHeight;
        text(document, fields.at(index).first,
             cellLeft + padding, cellTop - padding, labelHeight);
        text(document, fields.at(index).second,
             cellLeft + padding, cellTop - padding - labelHeight * 1.6,
             valueHeight);
    }

    document->setLayer(previousLayer);
    document->updateView();
}

int DrawingService::clearSheet(Document_Interface *document)
{
    return clearGeneratedLayer(document, ElectricalModel::sheetLayer());
}

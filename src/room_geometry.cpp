#include "room_geometry.h"

#include <QMap>
#include <QSet>

#include <algorithm>
#include <cmath>
#include <limits>

namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr double kEpsilon = 1.0e-9;

QString csvField(QString value)
{
    value.replace(QLatin1Char('"'), QStringLiteral("\"\""));
    return QStringLiteral("\"%1\"").arg(value);
}

bool generatedLayer(const QString &layer)
{
    const QString normalized = layer.trimmed().toUpper();
    return normalized.startsWith(QStringLiteral("ELECTRICAD_")) &&
           normalized != ElectricalModel::roomContoursLayer();
}

QString roomKey(const QString &value)
{
    return RoomDetector::cleanRoomLabel(value).trimmed().toUpper();
}

QList<QPointF> normalizedVertices(const DrawingPolyline &polyline)
{
    QList<QPointF> result = polyline.vertices;
    if (result.size() > 2 &&
        std::hypot(result.first().x() - result.last().x(),
                   result.first().y() - result.last().y()) <= kEpsilon) {
        result.removeLast();
    }
    return result;
}

double bulgeAt(const DrawingPolyline &polyline, int index)
{
    return index >= 0 && index < polyline.bulges.size()
        ? polyline.bulges.at(index) : 0.0;
}

struct ContourInfo {
    int sourceIndex {-1};
    QString id;
    QString layer;
    QList<QPointF> vertices;
    QList<QPointF> sampledVertices;
    double areaDrawingUnits {0.0};
    double perimeterDrawingUnits {0.0};
};

void appendArcSamples(QList<QPointF> *target,
                      const QPointF &start,
                      const QPointF &end,
                      double bulge)
{
    const double chord = std::hypot(end.x() - start.x(), end.y() - start.y());
    if (std::abs(bulge) <= kEpsilon || chord <= kEpsilon) {
        target->append(end);
        return;
    }
    const double theta = 4.0 * std::atan(bulge);
    const QPointF midpoint((start.x() + end.x()) * 0.5,
                           (start.y() + end.y()) * 0.5);
    const double centerOffset = chord * (1.0 - bulge * bulge) /
                                (4.0 * bulge);
    const double dx = end.x() - start.x();
    const double dy = end.y() - start.y();
    const QPointF center(midpoint.x() - dy / chord * centerOffset,
                         midpoint.y() + dx / chord * centerOffset);
    const double radius = std::hypot(start.x() - center.x(),
                                     start.y() - center.y());
    const double startAngle = std::atan2(start.y() - center.y(),
                                         start.x() - center.x());
    const int pieces = std::max(2, static_cast<int>(
        std::ceil(std::abs(theta) / (kPi / 18.0))));
    for (int piece = 1; piece <= pieces; ++piece) {
        const double angle = startAngle + theta * piece / pieces;
        target->append(QPointF(center.x() + radius * std::cos(angle),
                               center.y() + radius * std::sin(angle)));
    }
}

bool makeContour(const DrawingPolyline &polyline,
                 int sourceIndex,
                 ContourInfo *result)
{
    if (!polyline.closed) return false;
    const QList<QPointF> vertices = normalizedVertices(polyline);
    if (vertices.size() < 3) return false;

    double twiceChordArea = 0.0;
    double curvedArea = 0.0;
    double perimeter = 0.0;
    QList<QPointF> samples;
    samples.append(vertices.first());
    for (int index = 0; index < vertices.size(); ++index) {
        const QPointF start = vertices.at(index);
        const QPointF end = vertices.at((index + 1) % vertices.size());
        const double chord = std::hypot(end.x() - start.x(),
                                        end.y() - start.y());
        if (chord <= kEpsilon) continue;
        twiceChordArea += start.x() * end.y() - end.x() * start.y();
        const double bulge = bulgeAt(polyline, index);
        if (std::abs(bulge) <= kEpsilon) {
            perimeter += chord;
        } else {
            const double theta = 4.0 * std::atan(bulge);
            const double radius = chord * (1.0 + bulge * bulge) /
                                  (4.0 * std::abs(bulge));
            perimeter += radius * std::abs(theta);
            curvedArea += 0.5 * radius * radius *
                          (theta - std::sin(theta));
        }
        appendArcSamples(&samples, start, end, bulge);
    }
    const double area = std::abs(0.5 * twiceChordArea + curvedArea);
    if (area <= kEpsilon || perimeter <= kEpsilon) return false;

    result->sourceIndex = sourceIndex;
    result->id = polyline.id;
    result->layer = polyline.layer;
    result->vertices = vertices;
    result->sampledVertices = samples;
    result->areaDrawingUnits = area;
    result->perimeterDrawingUnits = perimeter;
    return true;
}

bool pointOnSegment(const QPointF &point,
                    const QPointF &start,
                    const QPointF &end)
{
    const double cross = (point.y() - start.y()) * (end.x() - start.x()) -
                         (point.x() - start.x()) * (end.y() - start.y());
    if (std::abs(cross) > kEpsilon) return false;
    return point.x() >= std::min(start.x(), end.x()) - kEpsilon &&
           point.x() <= std::max(start.x(), end.x()) + kEpsilon &&
           point.y() >= std::min(start.y(), end.y()) - kEpsilon &&
           point.y() <= std::max(start.y(), end.y()) + kEpsilon;
}

bool containsPoint(const QList<QPointF> &polygon, const QPointF &point)
{
    if (polygon.size() < 3) return false;
    bool inside = false;
    for (int current = 0, previous = polygon.size() - 1;
         current < polygon.size(); previous = current++) {
        const QPointF a = polygon.at(previous);
        const QPointF b = polygon.at(current);
        if (pointOnSegment(point, a, b)) return true;
        const bool crosses = ((a.y() > point.y()) != (b.y() > point.y())) &&
            point.x() < (b.x() - a.x()) * (point.y() - a.y()) /
                            (b.y() - a.y()) + a.x();
        if (crosses) inside = !inside;
    }
    return inside;
}

} // namespace

bool RoomGeometry::measurePolyline(const DrawingPolyline &polyline,
                                   double drawingUnitToMeters,
                                   double *areaSquareMeters,
                                   double *perimeterMeters)
{
    ContourInfo contour;
    if (!makeContour(polyline, 0, &contour)) return false;
    const double scale = std::max(kEpsilon, drawingUnitToMeters);
    if (areaSquareMeters) {
        *areaSquareMeters = contour.areaDrawingUnits * scale * scale;
    }
    if (perimeterMeters) {
        *perimeterMeters = contour.perimeterDrawingUnits * scale;
    }
    return true;
}

QList<QPointF> RoomGeometry::contourPoints(const DrawingPolyline &polyline)
{
    ContourInfo contour;
    if (!makeContour(polyline, -1, &contour)) return {};
    return contour.sampledVertices;
}

bool RoomGeometry::polygonContainsPoint(const QList<QPointF> &polygon,
                                        const QPointF &point)
{
    return containsPoint(polygon, point);
}

int RoomGeometry::findSmallestContainingPolyline(
    const QList<DrawingPolyline> &polylines,
    const QPointF &point,
    const QString &layerFilter)
{
    int bestIndex = -1;
    double bestArea = std::numeric_limits<double>::max();
    for (int index = 0; index < polylines.size(); ++index) {
        const DrawingPolyline &polyline = polylines.at(index);
        if (!layerFilter.trimmed().isEmpty() &&
            polyline.layer.compare(layerFilter, Qt::CaseInsensitive) != 0) {
            continue;
        }
        ContourInfo contour;
        if (!makeContour(polyline, index, &contour) ||
            !containsPoint(contour.sampledVertices, point)) {
            continue;
        }
        if (contour.areaDrawingUnits < bestArea) {
            bestArea = contour.areaDrawingUnits;
            bestIndex = index;
        }
    }
    return bestIndex;
}
RoomMeasurementResult RoomGeometry::analyze(
    const QList<DrawingPolyline> &polylines,
    const QList<DrawingTextLabel> &labels,
    const QList<RoomConfig> &rooms,
    const RoomMeasurementRules &rules)
{
    RoomMeasurementResult result;
    result.candidates = RoomDetector::findCandidates(
        labels, rules.additionalRoomNames);

    QMap<QString, RoomConfig> newestRooms;
    for (const RoomConfig &room : rooms) {
        const QString key = roomKey(room.name);
        const auto current = newestRooms.constFind(key);
        if (current == newestRooms.constEnd() ||
            current->revision <= room.revision) {
            newestRooms.insert(key, room);
        }
    }

    const double scale = std::max(kEpsilon, rules.drawingUnitToMeters);
    const double minimumArea = std::max(0.0, rules.minimumAreaSquareMeters);
    const double maximumArea = std::max(minimumArea,
                                        rules.maximumAreaSquareMeters);
    QList<ContourInfo> contours;
    for (int index = 0; index < polylines.size(); ++index) {
        const DrawingPolyline &polyline = polylines.at(index);
        if (generatedLayer(polyline.layer)) continue;
        if (!rules.layerFilter.trimmed().isEmpty() &&
            polyline.layer.compare(rules.layerFilter,
                                   Qt::CaseInsensitive) != 0) continue;
        ContourInfo contour;
        if (!makeContour(polyline, index, &contour)) continue;
        const double areaSquareMeters = contour.areaDrawingUnits * scale * scale;
        if (areaSquareMeters < minimumArea ||
            areaSquareMeters > maximumArea) continue;
        contours.append(contour);
    }
    result.closedContourCount = contours.size();

    QMap<int, QList<int>> measurementRowsByContour;
    for (int labelIndex = 0; labelIndex < result.candidates.size(); ++labelIndex) {
        const RoomLabelCandidate &candidate = result.candidates.at(labelIndex);
        const QString key = roomKey(candidate.room);
        const RoomConfig currentRoom = newestRooms.value(key);
        const bool alreadyMeasured = currentRoom.areaSquareMeters > 0.0 &&
                                     currentRoom.perimeterMeters > 0.0;
        if (rules.onlyRoomsWithoutDimensions && alreadyMeasured) {
            ++result.ignoredMeasuredRoomCount;
            continue;
        }

        RoomContourMeasurement measurement;
        measurement.labelIndex = labelIndex;
        measurement.room = candidate.room;
        measurement.sourceText = candidate.sourceText;
        measurement.textLayer = candidate.layer;
        measurement.currentAreaSquareMeters = currentRoom.areaSquareMeters;
        measurement.currentPerimeterMeters = currentRoom.perimeterMeters;

        int bestContour = -1;
        double bestArea = std::numeric_limits<double>::max();
        const QPointF labelPoint(candidate.x, candidate.y);
        for (int contourIndex = 0; contourIndex < contours.size(); ++contourIndex) {
            const ContourInfo &contour = contours.at(contourIndex);
            if (!containsPoint(contour.sampledVertices, labelPoint)) continue;
            if (contour.areaDrawingUnits < bestArea) {
                bestArea = contour.areaDrawingUnits;
                bestContour = contourIndex;
            }
        }
        if (bestContour < 0) {
            measurement.status = QStringLiteral("Sem contorno fechado ao redor do texto");
            ++result.unmatchedRoomCount;
            result.measurements.append(measurement);
            continue;
        }

        const ContourInfo &contour = contours.at(bestContour);
        measurement.contourIndex = contour.sourceIndex;
        measurement.contourId = contour.id;
        measurement.contourLayer = contour.layer;
        measurement.vertexCount = contour.vertices.size();
        measurement.areaSquareMeters = contour.areaDrawingUnits * scale * scale;
        measurement.perimeterMeters = contour.perimeterDrawingUnits * scale;
        measurement.hasContour = true;
        measurement.recommended = true;
        measurement.status = QStringLiteral("Pronto para aplicar");
        const int row = result.measurements.size();
        result.measurements.append(measurement);
        measurementRowsByContour[bestContour].append(row);
    }

    for (auto group = measurementRowsByContour.constBegin();
         group != measurementRowsByContour.constEnd(); ++group) {
        if (group.value().size() == 1) {
            ++result.recommendedRoomCount;
            continue;
        }
        for (int row : group.value()) {
            RoomContourMeasurement &measurement = result.measurements[row];
            measurement.recommended = false;
            measurement.status = QStringLiteral("Revisar: o contorno contém %1 nomes")
                                     .arg(group.value().size());
            ++result.ambiguousRoomCount;
        }
    }
    return result;
}

QString RoomGeometry::buildCsv(const RoomMeasurementResult &result,
                               const RoomMeasurementRules &rules)
{
    QString output;
    output += QStringLiteral("MEDIÇÃO DE AMBIENTES NA PLANTA\r\n");
    output += QStringLiteral("Método;%1\r\nFechamento virtual de vãos;%2\r\n")
        .arg(csvField(result.automaticBoundaries ? QStringLiteral("Automático pelas linhas das paredes")
                                                 : QStringLiteral("Contornos fechados existentes")))
        .arg(csvField(result.automaticBoundaries && rules.closeAlignedOpenings ? QStringLiteral("Sim, sujeito a revisão")
                                                                             : QStringLiteral("Não")));
    output += QStringLiteral("Unidade do desenho;Fator para metros;Camada;Área mínima (m²);Área máxima (m²);Somente sem dimensões;Contornos válidos;Recomendados;Ambíguos;Sem contorno;Ignorados já medidos\r\n");
    output += QStringLiteral("%1;%2;%3;%4;%5;%6;%7;%8;%9;%10;%11\r\n\r\n")
                  .arg(csvField(rules.drawingUnitLabel))
                  .arg(rules.drawingUnitToMeters, 0, 'g', 12)
                  .arg(csvField(rules.layerFilter.isEmpty()
                                    ? QStringLiteral("Todas")
                                    : rules.layerFilter))
                  .arg(rules.minimumAreaSquareMeters, 0, 'f', 3)
                  .arg(rules.maximumAreaSquareMeters, 0, 'f', 3)
                  .arg(rules.onlyRoomsWithoutDimensions
                           ? QStringLiteral("Sim") : QStringLiteral("Não"))
                  .arg(result.closedContourCount)
                  .arg(result.recommendedRoomCount)
                  .arg(result.ambiguousRoomCount)
                  .arg(result.unmatchedRoomCount)
                  .arg(result.ignoredMeasuredRoomCount);
    output += QStringLiteral("AMBIENTES\r\n");
    output += QStringLiteral("Ambiente;Camada do texto;Camada do contorno;Vértices;Área medida (m²);Perímetro medido (m);Área atual (m²);Perímetro atual (m);Aplicação recomendada;Situação;ID do contorno\r\n");
    for (const RoomContourMeasurement &measurement : result.measurements) {
        output += QStringLiteral("%1;%2;%3;%4;%5;%6;%7;%8;%9;%10;%11\r\n")
                      .arg(csvField(measurement.room),
                           csvField(measurement.textLayer),
                           csvField(measurement.contourLayer))
                      .arg(measurement.vertexCount)
                      .arg(measurement.areaSquareMeters, 0, 'f', 3)
                      .arg(measurement.perimeterMeters, 0, 'f', 3)
                      .arg(measurement.currentAreaSquareMeters, 0, 'f', 3)
                      .arg(measurement.currentPerimeterMeters, 0, 'f', 3)
                      .arg(csvField(measurement.recommended
                                        ? QStringLiteral("Sim")
                                        : QStringLiteral("Não")),
                           csvField(measurement.status),
                           csvField(measurement.contourId));
    }
    return output;
}

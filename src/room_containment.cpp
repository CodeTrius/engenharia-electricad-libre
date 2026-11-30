#include "room_containment.h"

#include <QMap>
#include <QPointF>
#include <QSet>

#include <algorithm>
#include <cmath>
#include <limits>

namespace {

struct ContourSource {
    DrawingPolyline polyline;
    int sourceIndex {-1};
    double areaDrawingUnits {0.0};
};

QString csvField(QString value)
{
    value.replace(QLatin1Char('"'), QStringLiteral("\"\""));
    return QStringLiteral("\"%1\"").arg(value);
}

QString roomKey(const QString &value)
{
    return RoomDetector::cleanRoomLabel(value).trimmed().toUpper();
}

QString pointLabel(const ElectricalPoint &point)
{
    return point.description.trimmed().isEmpty()
        ? ElectricalModel::typeLabel(point.type)
        : point.description.trimmed();
}

bool generatedLayer(const QString &layer)
{
    const QString normalized = layer.trimmed().toUpper();
    return normalized.startsWith(QStringLiteral("ELECTRICAD_")) &&
           normalized != ElectricalModel::roomContoursLayer();
}

bool contains(const DrawingPolyline &polyline, const QPointF &point)
{
    return RoomGeometry::findSmallestContainingPolyline(
               QList<DrawingPolyline> {polyline}, point) == 0;
}

} // namespace

RoomContainmentResult RoomContainment::analyze(
    const QList<ElectricalPoint> &points,
    const QList<DrawingPolyline> &polylines,
    const QList<DrawingTextLabel> &labels,
    const RoomContainmentRules &rules)
{
    RoomContainmentResult result;
    result.candidates = RoomDetector::findCandidates(
        labels, rules.additionalRoomNames);

    QList<ContourSource> sources;
    QList<DrawingPolyline> eligiblePolylines;
    for (int index = 0; index < polylines.size(); ++index) {
        const DrawingPolyline &polyline = polylines.at(index);
        if (generatedLayer(polyline.layer)) continue;
        if (!rules.layerFilter.trimmed().isEmpty() &&
            polyline.layer.compare(rules.layerFilter,
                                   Qt::CaseInsensitive) != 0) {
            continue;
        }
        double area = 0.0;
        if (!RoomGeometry::measurePolyline(polyline, 1.0, &area, nullptr)) {
            continue;
        }
        ContourSource source;
        source.polyline = polyline;
        source.sourceIndex = index;
        source.areaDrawingUnits = area;
        sources.append(source);
        eligiblePolylines.append(polyline);
    }
    result.validContourCount = sources.size();

    QMap<int, QList<int>> labelsByContour;
    for (int labelIndex = 0; labelIndex < result.candidates.size(); ++labelIndex) {
        const RoomLabelCandidate &candidate = result.candidates.at(labelIndex);
        const int contourIndex = RoomGeometry::findSmallestContainingPolyline(
            eligiblePolylines, QPointF(candidate.x, candidate.y));
        if (contourIndex < 0) {
            ++result.unmatchedLabelCount;
            continue;
        }
        labelsByContour[contourIndex].append(labelIndex);
    }

    QMap<int, int> namedRowBySource;
    for (auto group = labelsByContour.constBegin();
         group != labelsByContour.constEnd(); ++group) {
        const ContourSource &source = sources.at(group.key());
        NamedRoomContour named;
        named.contourIndex = source.sourceIndex;
        named.contourId = source.polyline.id;
        named.contourLayer = source.polyline.layer;
        named.areaDrawingUnits = source.areaDrawingUnits;
        named.labelCount = group.value().size();

        QSet<QString> distinctRooms;
        QStringList roomNames;
        QStringList sourceTexts;
        QStringList textLayers;
        for (int labelIndex : group.value()) {
            const RoomLabelCandidate &candidate = result.candidates.at(labelIndex);
            const QString key = roomKey(candidate.room);
            distinctRooms.insert(key);
            if (!roomNames.contains(candidate.room, Qt::CaseInsensitive)) {
                roomNames.append(candidate.room);
            }
            if (!sourceTexts.contains(candidate.sourceText)) {
                sourceTexts.append(candidate.sourceText);
            }
            if (!textLayers.contains(candidate.layer, Qt::CaseInsensitive)) {
                textLayers.append(candidate.layer);
            }
        }
        named.room = roomNames.join(QStringLiteral(" / "));
        named.sourceText = sourceTexts.join(QStringLiteral(" / "));
        named.textLayer = textLayers.join(QStringLiteral(", "));
        named.usable = distinctRooms.size() == 1;
        if (named.usable) {
            named.room = result.candidates.at(group.value().first()).room;
            named.status = named.labelCount == 1
                ? QStringLiteral("Contorno identificado")
                : QStringLiteral("Textos repetidos com o mesmo ambiente");
        } else {
            named.status = QStringLiteral("Revisar: contorno com %1 ambientes")
                               .arg(distinctRooms.size());
            ++result.ambiguousContourCount;
        }
        namedRowBySource.insert(group.key(), result.contours.size());
        result.contours.append(named);
    }
    result.namedContourCount = result.contours.size();

    for (const ElectricalPoint &point : points) {
        if (point.deleted) continue;
        if (rules.onlyUnassignedPoints && !point.room.trimmed().isEmpty()) {
            ++result.ignoredAssignedPointCount;
            continue;
        }
        ++result.eligiblePointCount;

        RoomContainmentAssignment assignment;
        assignment.pointId = point.id;
        assignment.pointDescription = pointLabel(point);
        assignment.pointType = point.type;
        assignment.currentRoom = point.room.trimmed();

        QList<int> containingRows;
        for (auto row = namedRowBySource.constBegin();
             row != namedRowBySource.constEnd(); ++row) {
            if (contains(sources.at(row.key()).polyline,
                         QPointF(point.x, point.y))) {
                containingRows.append(row.value());
            }
        }
        if (containingRows.isEmpty()) {
            assignment.status = QStringLiteral("Fora dos contornos identificados");
            ++result.unmatchedPointCount;
            result.assignments.append(assignment);
            continue;
        }

        std::sort(containingRows.begin(), containingRows.end(),
                  [&result](int left, int right) {
            return result.contours.at(left).areaDrawingUnits <
                   result.contours.at(right).areaDrawingUnits;
        });
        const int bestRow = containingRows.first();
        const NamedRoomContour &best = result.contours.at(bestRow);
        assignment.contourId = best.contourId;
        assignment.contourLayer = best.contourLayer;

        const double tolerance = std::max(
            1.0e-9, best.areaDrawingUnits * 1.0e-9);
        QSet<QString> smallestRooms;
        bool smallestHasAmbiguousContour = false;
        for (int row : containingRows) {
            const NamedRoomContour &current = result.contours.at(row);
            if (current.areaDrawingUnits > best.areaDrawingUnits + tolerance) {
                break;
            }
            if (!current.usable) {
                smallestHasAmbiguousContour = true;
            } else {
                smallestRooms.insert(roomKey(current.room));
            }
        }
        if (smallestHasAmbiguousContour || smallestRooms.size() != 1) {
            assignment.status = smallestHasAmbiguousContour
                ? QStringLiteral("Revisar: contorno com mais de um ambiente")
                : QStringLiteral("Revisar: ponto no limite entre ambientes");
            ++result.ambiguousPointCount;
            result.assignments.append(assignment);
            continue;
        }

        assignment.suggestedRoom = best.room;
        assignment.hasSuggestion = true;
        assignment.recommended = true;
        assignment.status = assignment.currentRoom.compare(
                                best.room, Qt::CaseInsensitive) == 0
            ? QStringLiteral("Ambiente confirmado pelo contorno")
            : QStringLiteral("Dentro do contorno identificado");
        ++result.recommendedPointCount;
        ++result.contours[bestRow].assignedPointCount;
        result.assignments.append(assignment);
    }
    return result;
}

QString RoomContainment::buildCsv(const RoomContainmentResult &result,
                                  const RoomContainmentRules &rules)
{
    QString output;
    output += QStringLiteral("ATRIBUIÇÃO DE AMBIENTES POR CONTORNO\r\n");
    output += QStringLiteral("Camada dos contornos;Somente pontos sem ambiente;Textos reconhecidos;Contornos válidos;Contornos identificados;Contornos ambíguos;Textos sem contorno;Pontos elegíveis;Recomendados;Ambíguos;Fora dos contornos\r\n");
    output += QStringLiteral("%1;%2;%3;%4;%5;%6;%7;%8;%9;%10;%11\r\n\r\n")
                  .arg(csvField(rules.layerFilter.isEmpty()
                                    ? QStringLiteral("Todas")
                                    : rules.layerFilter))
                  .arg(rules.onlyUnassignedPoints
                           ? QStringLiteral("Sim") : QStringLiteral("Não"))
                  .arg(result.candidates.size())
                  .arg(result.validContourCount)
                  .arg(result.namedContourCount)
                  .arg(result.ambiguousContourCount)
                  .arg(result.unmatchedLabelCount)
                  .arg(result.eligiblePointCount)
                  .arg(result.recommendedPointCount)
                  .arg(result.ambiguousPointCount)
                  .arg(result.unmatchedPointCount);
    output += QStringLiteral("CONTORNOS IDENTIFICADOS\r\n");
    output += QStringLiteral("Ambiente;Texto;Camada do texto;Camada do contorno;Área em unidades²;Textos;Pontos recomendados;Utilizável;Situação;ID do contorno\r\n");
    for (const NamedRoomContour &contour : result.contours) {
        output += QStringLiteral("%1;%2;%3;%4;%5;%6;%7;%8;%9;%10\r\n")
                      .arg(csvField(contour.room),
                           csvField(contour.sourceText),
                           csvField(contour.textLayer),
                           csvField(contour.contourLayer))
                      .arg(contour.areaDrawingUnits, 0, 'f', 3)
                      .arg(contour.labelCount)
                      .arg(contour.assignedPointCount)
                      .arg(contour.usable ? QStringLiteral("Sim")
                                          : QStringLiteral("Não"))
                      .arg(csvField(contour.status),
                           csvField(contour.contourId));
    }
    output += QStringLiteral("\r\nPONTOS\r\n");
    output += QStringLiteral("Ponto;Tipo;Ambiente atual;Ambiente sugerido;Camada do contorno;Situação;Recomendado;ID do ponto;ID do contorno\r\n");
    for (const RoomContainmentAssignment &assignment : result.assignments) {
        output += QStringLiteral("%1;%2;%3;%4;%5;%6;%7;%8;%9\r\n")
                      .arg(csvField(assignment.pointDescription),
                           csvField(ElectricalModel::typeLabel(assignment.pointType)),
                           csvField(assignment.currentRoom),
                           csvField(assignment.suggestedRoom),
                           csvField(assignment.contourLayer),
                           csvField(assignment.status),
                           assignment.recommended ? QStringLiteral("Sim")
                                                  : QStringLiteral("Não"),
                           csvField(assignment.pointId),
                           csvField(assignment.contourId));
    }
    return output;
}

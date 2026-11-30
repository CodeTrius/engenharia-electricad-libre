#include "electrical_model.h"

#include <QByteArray>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>

#include <algorithm>
#include <cmath>

namespace {

const QString kPrefix = QStringLiteral("ELECTRICAD1:");
const QString kDataLayer = QStringLiteral("ELECTRICAD_DADOS");
const QString kPointsLayer = QStringLiteral("ELECTRICAD_PONTOS");
const QString kDiagramLayer = QStringLiteral("ELECTRICAD_UNIFILAR");
const QString kPanelLayer = QStringLiteral("ELECTRICAD_QUADRO");
const QString kLegendLayer = QStringLiteral("ELECTRICAD_LEGENDA");
const QString kRoomContoursLayer = QStringLiteral("ELECTRICAD_AMBIENTES");
const QString kRoomAnnotationsLayer =
    QStringLiteral("ELECTRICAD_ETIQUETAS_AMBIENTES");

QString encodeObject(const QJsonObject &object)
{
    const QByteArray json = QJsonDocument(object).toJson(QJsonDocument::Compact);
    return kPrefix + QString::fromLatin1(json.toBase64(QByteArray::Base64UrlEncoding |
                                                       QByteArray::OmitTrailingEquals));
}

QJsonObject pointObject(const ElectricalPoint &point)
{
    QJsonObject object;
    object.insert(QStringLiteral("schema"), 1);
    object.insert(QStringLiteral("kind"), QStringLiteral("point"));
    object.insert(QStringLiteral("id"), point.id);
    object.insert(QStringLiteral("type"), point.type);
    object.insert(QStringLiteral("symbolVariant"), point.symbolVariant);
    object.insert(QStringLiteral("circuit"), point.circuit);
    object.insert(QStringLiteral("description"), point.description);
    object.insert(QStringLiteral("room"), point.room);
    object.insert(QStringLiteral("controlGroup"), point.controlGroup);
    object.insert(QStringLiteral("powerUnit"), point.powerUnit);
    object.insert(QStringLiteral("powerWatts"), point.powerWatts);
    object.insert(QStringLiteral("x"), point.x);
    object.insert(QStringLiteral("y"), point.y);
    object.insert(QStringLiteral("symbolSize"), point.symbolSize);
    object.insert(QStringLiteral("rotationDegrees"), point.rotationDegrees);
    object.insert(QStringLiteral("deleted"), point.deleted);
    object.insert(QStringLiteral("revision"), static_cast<double>(point.revision));
    return object;
}

QJsonObject roomObject(const RoomConfig &room)
{
    QJsonObject object;
    object.insert(QStringLiteral("schema"), 1);
    object.insert(QStringLiteral("kind"), QStringLiteral("room"));
    object.insert(QStringLiteral("name"), room.name);
    object.insert(QStringLiteral("category"), room.category);
    object.insert(QStringLiteral("areaSquareMeters"), room.areaSquareMeters);
    object.insert(QStringLiteral("perimeterMeters"), room.perimeterMeters);
    object.insert(QStringLiteral("revision"), static_cast<double>(room.revision));
    return object;
}

QJsonObject routeObject(const ManualRoute &route)
{
    QJsonObject object;
    object.insert(QStringLiteral("schema"), 1);
    object.insert(QStringLiteral("kind"), QStringLiteral("route"));
    object.insert(QStringLiteral("id"), route.id);
    object.insert(QStringLiteral("circuit"), route.circuit);
    if (!route.boardId.isEmpty()) {
        object.insert(QStringLiteral("boardId"), route.boardId);
    }
    object.insert(QStringLiteral("fromPointId"), route.fromPointId);
    object.insert(QStringLiteral("toPointId"), route.toPointId);
    QJsonArray waypoints;
    for (const RouteVertex &vertex : route.waypoints) {
        QJsonObject waypoint;
        waypoint.insert(QStringLiteral("x"), vertex.x);
        waypoint.insert(QStringLiteral("y"), vertex.y);
        waypoints.append(waypoint);
    }
    object.insert(QStringLiteral("waypoints"), waypoints);
    object.insert(QStringLiteral("deleted"), route.deleted);
    object.insert(QStringLiteral("revision"), static_cast<double>(route.revision));
    return object;
}

QJsonObject circuitObject(const CircuitConfig &circuit)
{
    QJsonObject object;
    object.insert(QStringLiteral("schema"), 1);
    object.insert(QStringLiteral("kind"), QStringLiteral("circuit"));
    object.insert(QStringLiteral("id"), circuit.id);
    object.insert(QStringLiteral("boardId"), circuit.boardId);
    object.insert(QStringLiteral("description"), circuit.description);
    object.insert(QStringLiteral("voltage"), circuit.voltage);
    object.insert(QStringLiteral("phases"), circuit.phases);
    object.insert(QStringLiteral("powerFactor"), circuit.powerFactor);
    object.insert(QStringLiteral("efficiency"), circuit.efficiency);
    object.insert(QStringLiteral("automaticConductors"), circuit.automaticConductors);
    object.insert(QStringLiteral("neutralRequired"), circuit.neutralRequired);
    object.insert(QStringLiteral("protectiveEarth"), circuit.protectiveEarth);
    object.insert(QStringLiteral("breakerAmps"), circuit.breakerAmps);
    object.insert(QStringLiteral("cableSquareMm"), circuit.cableSquareMm);
    object.insert(QStringLiteral("conductors"), circuit.conductors);
    object.insert(QStringLiteral("revision"), static_cast<double>(circuit.revision));
    return object;
}


QJsonObject sheetObject(const SheetConfig &sheet)
{
    QJsonObject object;
    object.insert(QStringLiteral("schema"), 1);
    object.insert(QStringLiteral("kind"), QStringLiteral("sheet"));
    object.insert(QStringLiteral("formatName"), sheet.formatName);
    object.insert(QStringLiteral("landscape"), sheet.landscape);
    object.insert(QStringLiteral("scaleDenominator"), sheet.scaleDenominator);
    object.insert(QStringLiteral("drawingUnitToMeters"), sheet.drawingUnitToMeters);
    object.insert(QStringLiteral("x"), sheet.x);
    object.insert(QStringLiteral("y"), sheet.y);
    object.insert(QStringLiteral("placed"), sheet.placed);
    object.insert(QStringLiteral("project"), sheet.titleBlock.project);
    object.insert(QStringLiteral("client"), sheet.titleBlock.client);
    object.insert(QStringLiteral("drawingTitle"), sheet.titleBlock.drawingTitle);
    object.insert(QStringLiteral("author"), sheet.titleBlock.author);
    object.insert(QStringLiteral("responsible"), sheet.titleBlock.responsible);
    object.insert(QStringLiteral("registration"), sheet.titleBlock.registration);
    object.insert(QStringLiteral("sheetNumber"), sheet.titleBlock.sheetNumber);
    object.insert(QStringLiteral("sheetRevision"), sheet.titleBlock.revision);
    object.insert(QStringLiteral("date"), sheet.titleBlock.date);
    object.insert(QStringLiteral("notes"), sheet.titleBlock.notes);
    object.insert(QStringLiteral("revision"), static_cast<double>(sheet.revision));
    return object;
}
QJsonObject boardObject(const BoardConfig &board)
{
    QJsonObject object;
    object.insert(QStringLiteral("schema"), 1);
    object.insert(QStringLiteral("kind"), QStringLiteral("board"));
    object.insert(QStringLiteral("id"), board.id);
    object.insert(QStringLiteral("supplierId"), board.supplierId);
    object.insert(QStringLiteral("description"), board.description);
    object.insert(QStringLiteral("voltage"), board.voltage);
    object.insert(QStringLiteral("phases"), board.phases);
    object.insert(QStringLiteral("neutralRequired"), board.neutralRequired);
    object.insert(QStringLiteral("protectiveEarth"), board.protectiveEarth);
    object.insert(QStringLiteral("mainBreakerAmps"), board.mainBreakerAmps);
    object.insert(QStringLiteral("feederPhaseSquareMm"), board.feederPhaseSquareMm);
    object.insert(QStringLiteral("feederNeutralSquareMm"), board.feederNeutralSquareMm);
    object.insert(QStringLiteral("feederProtectiveEarthSquareMm"),
                  board.feederProtectiveEarthSquareMm);
    object.insert(QStringLiteral("feederLengthMeters"), board.feederLengthMeters);
    object.insert(QStringLiteral("feederPlanUnitToMeters"),
                  board.feederPlanUnitToMeters);
    object.insert(QStringLiteral("feederVerticalMeters"),
                  board.feederVerticalMeters);
    object.insert(QStringLiteral("hasRcd"), board.hasRcd);
    object.insert(QStringLiteral("rcdAmps"), board.rcdAmps);
    object.insert(QStringLiteral("rcdSensitivityMa"), board.rcdSensitivityMa);
    object.insert(QStringLiteral("hasSpd"), board.hasSpd);
    object.insert(QStringLiteral("planPlaced"), board.planPlaced);
    object.insert(QStringLiteral("planX"), board.planX);
    object.insert(QStringLiteral("planY"), board.planY);
    object.insert(QStringLiteral("diagramPlaced"), board.diagramPlaced);
    object.insert(QStringLiteral("diagramX"), board.diagramX);
    object.insert(QStringLiteral("diagramY"), board.diagramY);
    object.insert(QStringLiteral("diagramUnit"), board.diagramUnit);
    object.insert(QStringLiteral("revision"), static_cast<double>(board.revision));
    return object;
}

QJsonObject diagramObject(const DiagramConfig &diagram)
{
    QJsonObject object;
    object.insert(QStringLiteral("schema"), 1);
    object.insert(QStringLiteral("kind"), QStringLiteral("diagram"));
    object.insert(QStringLiteral("wallLayer"), diagram.walls.layer);
    object.insert(QStringLiteral("wallUnit"), diagram.walls.drawingUnitToMeters);
    object.insert(QStringLiteral("wallMinThickness"), diagram.walls.minimumThicknessMeters);
    object.insert(QStringLiteral("wallMaxThickness"), diagram.walls.maximumThicknessMeters);
    object.insert(QStringLiteral("wallPointDistance"), diagram.walls.maximumPointDistanceMeters);
    object.insert(QStringLiteral("wallAutomaticLimits"), diagram.walls.automaticLimits);
    object.insert(QStringLiteral("allowCeiling"), diagram.walls.allowCeiling);
    object.insert(QStringLiteral("routingPreference"), static_cast<int>(diagram.walls.preference));
    object.insert(QStringLiteral("x"), diagram.x);
    object.insert(QStringLiteral("y"), diagram.y);
    object.insert(QStringLiteral("unit"), diagram.unit);
    object.insert(QStringLiteral("revision"), static_cast<double>(diagram.revision));
    return object;
}

QJsonObject legendObject(const LegendConfig &legend)
{
    QJsonObject object;
    object.insert(QStringLiteral("schema"), 1);
    object.insert(QStringLiteral("kind"), QStringLiteral("legend"));
    object.insert(QStringLiteral("x"), legend.x);
    object.insert(QStringLiteral("y"), legend.y);
    object.insert(QStringLiteral("unit"), legend.unit);
    object.insert(QStringLiteral("revision"), static_cast<double>(legend.revision));
    return object;
}

} // namespace

QString ElectricalModel::markerPrefix()
{
    return kPrefix;
}

QString ElectricalModel::dataLayer()
{
    return kDataLayer;
}

QString ElectricalModel::pointsLayer()
{
    return kPointsLayer;
}

QString ElectricalModel::diagramLayer()
{
    return kDiagramLayer;
}

QString ElectricalModel::panelLayer()
{
    return kPanelLayer;
}

QString ElectricalModel::sheetLayer()
{
    return QStringLiteral("ELECTRICAD_PRANCHA");
}

QString ElectricalModel::legendLayer()
{
    return kLegendLayer;
}

QString ElectricalModel::roomContoursLayer()
{
    return kRoomContoursLayer;
}

QString ElectricalModel::roomAnnotationsLayer()
{
    return kRoomAnnotationsLayer;
}

QString ElectricalModel::encodePoint(const ElectricalPoint &point)
{
    return encodeObject(pointObject(point));
}

QString ElectricalModel::encodeRoom(const RoomConfig &room)
{
    return encodeObject(roomObject(room));
}

QString ElectricalModel::encodeRoute(const ManualRoute &route)
{
    return encodeObject(routeObject(route));
}

QString ElectricalModel::encodeCircuit(const CircuitConfig &circuit)
{
    return encodeObject(circuitObject(circuit));
}

QString ElectricalModel::encodeDiagram(const DiagramConfig &diagram)
{
    return encodeObject(diagramObject(diagram));
}

QString ElectricalModel::encodeLegend(const LegendConfig &legend)
{
    return encodeObject(legendObject(legend));
}

QString ElectricalModel::encodeBoard(const BoardConfig &board)
{
    return encodeObject(boardObject(board));
}

bool ElectricalModel::decodeMarker(const QString &marker,
                                   QString *kind,
                                   ElectricalPoint *point,
                                   CircuitConfig *circuit,
                                   DiagramConfig *diagram,
                                   BoardConfig *board,
                                   ManualRoute *route,
                                   LegendConfig *legend,
                                   RoomConfig *room,
                                   SheetConfig *sheet)
{
    if (!marker.startsWith(kPrefix)) {
        return false;
    }

    const QByteArray encoded = marker.mid(kPrefix.size()).toLatin1();
    QJsonParseError error;
    const QJsonDocument document = QJsonDocument::fromJson(
        QByteArray::fromBase64(encoded, QByteArray::Base64UrlEncoding), &error);

    if (error.error != QJsonParseError::NoError || !document.isObject()) {
        return false;
    }

    const QJsonObject object = document.object();
    if (object.value(QStringLiteral("schema")).toInt() != 1) {
        return false;
    }

    const QString markerKind = object.value(QStringLiteral("kind")).toString();
    if (kind) {
        *kind = markerKind;
    }

    if (markerKind == QStringLiteral("point") && point) {
        point->id = object.value(QStringLiteral("id")).toString();
        point->type = object.value(QStringLiteral("type")).toString();
        point->symbolVariant =
            object.value(QStringLiteral("symbolVariant")).toString();
        if (point->symbolVariant.isEmpty()) {
            point->symbolVariant = defaultSymbolVariant(point->type);
        }
        point->circuit = object.value(QStringLiteral("circuit")).toString();
        point->description = object.value(QStringLiteral("description")).toString();
        point->room = object.value(QStringLiteral("room")).toString().trimmed();
        point->controlGroup = object.value(QStringLiteral("controlGroup")).toString();
        point->powerUnit = object.value(QStringLiteral("powerUnit"))
                               .toString(QStringLiteral("W"))
                               .trimmed().toUpper();
        if (point->powerUnit != QStringLiteral("VA")) {
            point->powerUnit = QStringLiteral("W");
        }
        point->powerWatts = object.value(QStringLiteral("powerWatts")).toDouble();
        point->x = object.value(QStringLiteral("x")).toDouble();
        point->y = object.value(QStringLiteral("y")).toDouble();
        point->symbolSize = object.value(QStringLiteral("symbolSize")).toDouble(0.20);
        point->rotationDegrees =
            object.value(QStringLiteral("rotationDegrees")).toDouble(0.0);
        point->deleted = object.value(QStringLiteral("deleted")).toBool(false);
        point->revision = static_cast<qint64>(object.value(QStringLiteral("revision")).toDouble());
        return !point->id.isEmpty() && !point->circuit.isEmpty();
    }

    if (markerKind == QStringLiteral("room") && room) {
        room->name = object.value(QStringLiteral("name")).toString().trimmed();
        room->category = object.value(QStringLiteral("category"))
                             .toString(QStringLiteral("GENERAL"))
                             .trimmed().toUpper();
        room->areaSquareMeters = std::max(
            0.0, object.value(QStringLiteral("areaSquareMeters")).toDouble());
        room->perimeterMeters = std::max(
            0.0, object.value(QStringLiteral("perimeterMeters")).toDouble());
        room->revision = static_cast<qint64>(
            object.value(QStringLiteral("revision")).toDouble());
        return !room->name.isEmpty();
    }
    if (markerKind == QStringLiteral("sheet") && sheet) {
        sheet->formatName =
            object.value(QStringLiteral("formatName")).toString(QStringLiteral("A1"));
        sheet->landscape = object.value(QStringLiteral("landscape")).toBool(true);
        sheet->scaleDenominator =
            object.value(QStringLiteral("scaleDenominator")).toDouble(50.0);
        sheet->drawingUnitToMeters =
            object.value(QStringLiteral("drawingUnitToMeters")).toDouble(1.0);
        sheet->x = object.value(QStringLiteral("x")).toDouble();
        sheet->y = object.value(QStringLiteral("y")).toDouble();
        sheet->placed = object.value(QStringLiteral("placed")).toBool(false);
        sheet->titleBlock.project = object.value(QStringLiteral("project")).toString();
        sheet->titleBlock.client = object.value(QStringLiteral("client")).toString();
        sheet->titleBlock.drawingTitle =
            object.value(QStringLiteral("drawingTitle")).toString();
        sheet->titleBlock.author = object.value(QStringLiteral("author")).toString();
        sheet->titleBlock.responsible =
            object.value(QStringLiteral("responsible")).toString();
        sheet->titleBlock.registration =
            object.value(QStringLiteral("registration")).toString();
        sheet->titleBlock.sheetNumber =
            object.value(QStringLiteral("sheetNumber")).toString();
        sheet->titleBlock.revision =
            object.value(QStringLiteral("sheetRevision")).toString();
        sheet->titleBlock.date = object.value(QStringLiteral("date")).toString();
        sheet->titleBlock.notes = object.value(QStringLiteral("notes")).toString();
        sheet->revision = static_cast<qint64>(
            object.value(QStringLiteral("revision")).toDouble());
        return sheet->scaleDenominator > 0.0;
    }
    if (markerKind == QStringLiteral("legend") && legend) {
        legend->x = object.value(QStringLiteral("x")).toDouble();
        legend->y = object.value(QStringLiteral("y")).toDouble();
        legend->unit = object.value(QStringLiteral("unit")).toDouble(0.20);
        legend->revision = static_cast<qint64>(
            object.value(QStringLiteral("revision")).toDouble());
        return legend->unit > 0.0;
    }

    if (markerKind == QStringLiteral("route") && route) {
        route->id = object.value(QStringLiteral("id")).toString();
        route->circuit = object.value(QStringLiteral("circuit")).toString();
        route->boardId = object.value(QStringLiteral("boardId")).toString();
        route->fromPointId =
            object.value(QStringLiteral("fromPointId")).toString();
        route->toPointId = object.value(QStringLiteral("toPointId")).toString();
        route->waypoints.clear();
        const QJsonArray waypoints =
            object.value(QStringLiteral("waypoints")).toArray();
        for (const QJsonValue &value : waypoints) {
            const QJsonObject waypoint = value.toObject();
            RouteVertex vertex;
            vertex.x = waypoint.value(QStringLiteral("x")).toDouble();
            vertex.y = waypoint.value(QStringLiteral("y")).toDouble();
            route->waypoints.append(vertex);
        }
        route->deleted = object.value(QStringLiteral("deleted")).toBool(false);
        route->revision = static_cast<qint64>(
            object.value(QStringLiteral("revision")).toDouble());
        // O percurso de alimentador liga dois quadros, sem circuito nem
        // pontos; o de circuito liga duas extremidades diferentes.
        if (!route->boardId.trimmed().isEmpty()) return !route->id.isEmpty();
        return !route->id.isEmpty() && !route->circuit.isEmpty() &&
               route->fromPointId != route->toPointId;
    }

    if (markerKind == QStringLiteral("circuit") && circuit) {
        circuit->id = object.value(QStringLiteral("id")).toString();
        circuit->boardId = object.value(QStringLiteral("boardId")).toString();
        circuit->description = object.value(QStringLiteral("description")).toString();
        circuit->voltage = object.value(QStringLiteral("voltage")).toInt();
        circuit->phases = object.value(QStringLiteral("phases")).toInt();
        circuit->powerFactor = object.value(QStringLiteral("powerFactor")).toDouble(1.0);
        circuit->efficiency = object.value(QStringLiteral("efficiency")).toDouble(1.0);
        circuit->automaticConductors =
            object.value(QStringLiteral("automaticConductors")).toBool(true);
        circuit->neutralRequired =
            object.value(QStringLiteral("neutralRequired"))
                .toBool(circuit->phases != 2);
        circuit->protectiveEarth =
            object.value(QStringLiteral("protectiveEarth")).toBool(true);
        circuit->breakerAmps = object.value(QStringLiteral("breakerAmps")).toDouble();
        circuit->cableSquareMm = object.value(QStringLiteral("cableSquareMm")).toDouble();
        circuit->conductors = object.value(QStringLiteral("conductors")).toString();
        circuit->revision = static_cast<qint64>(object.value(QStringLiteral("revision")).toDouble());
        return !circuit->id.isEmpty();
    }

    if (markerKind == QStringLiteral("board") && board) {
        board->id = object.value(QStringLiteral("id")).toString(QStringLiteral("QD1"));
        board->supplierId = object.value(QStringLiteral("supplierId")).toString();
        board->description = object.value(QStringLiteral("description")).toString();
        board->voltage = object.value(QStringLiteral("voltage")).toInt(220);
        board->phases = object.value(QStringLiteral("phases")).toInt(2);
        board->neutralRequired = object.value(QStringLiteral("neutralRequired"))
                                     .toBool(board->phases != 2);
        board->protectiveEarth = object.value(QStringLiteral("protectiveEarth")).toBool(true);
        board->mainBreakerAmps = object.value(QStringLiteral("mainBreakerAmps")).toDouble();
        board->feederPhaseSquareMm =
            object.value(QStringLiteral("feederPhaseSquareMm")).toDouble();
        board->feederNeutralSquareMm =
            object.value(QStringLiteral("feederNeutralSquareMm")).toDouble();
        board->feederProtectiveEarthSquareMm =
            object.value(QStringLiteral("feederProtectiveEarthSquareMm")).toDouble();
        board->feederLengthMeters =
            object.value(QStringLiteral("feederLengthMeters")).toDouble();
        board->feederPlanUnitToMeters = std::max(
            0.0, object.value(QStringLiteral("feederPlanUnitToMeters")).toDouble());
        board->feederVerticalMeters = std::max(
            0.0, object.value(QStringLiteral("feederVerticalMeters")).toDouble());
        if (!board->neutralRequired) board->feederNeutralSquareMm = 0.0;
        if (!board->protectiveEarth) {
            board->feederProtectiveEarthSquareMm = 0.0;
        }
        board->hasRcd = object.value(QStringLiteral("hasRcd")).toBool(true);
        board->rcdAmps = object.value(QStringLiteral("rcdAmps")).toDouble();
        board->rcdSensitivityMa = object.value(QStringLiteral("rcdSensitivityMa")).toDouble(30.0);
        board->hasSpd = object.value(QStringLiteral("hasSpd")).toBool(true);
        board->planPlaced = object.value(QStringLiteral("planPlaced")).toBool(false);
        board->planX = object.value(QStringLiteral("planX")).toDouble();
        board->planY = object.value(QStringLiteral("planY")).toDouble();
        board->diagramPlaced = object.value(QStringLiteral("diagramPlaced")).toBool(false);
        board->diagramX = object.value(QStringLiteral("diagramX")).toDouble();
        board->diagramY = object.value(QStringLiteral("diagramY")).toDouble();
        board->diagramUnit = object.value(QStringLiteral("diagramUnit")).toDouble(0.20);
        board->revision = static_cast<qint64>(object.value(QStringLiteral("revision")).toDouble());
        return !board->id.trimmed().isEmpty();
    }

    if (markerKind == QStringLiteral("diagram") && diagram) {
        diagram->x = object.value(QStringLiteral("x")).toDouble();
        diagram->y = object.value(QStringLiteral("y")).toDouble();
        diagram->unit = object.value(QStringLiteral("unit")).toDouble(0.20);
        diagram->walls.layer = object.value(QStringLiteral("wallLayer")).toString();
        diagram->walls.drawingUnitToMeters = object.value(QStringLiteral("wallUnit")).toDouble(1.0);
        diagram->walls.minimumThicknessMeters = object.value(QStringLiteral("wallMinThickness")).toDouble(0.08);
        diagram->walls.maximumThicknessMeters = object.value(QStringLiteral("wallMaxThickness")).toDouble(0.30);
        diagram->walls.maximumPointDistanceMeters = object.value(QStringLiteral("wallPointDistance")).toDouble(0.30);
        // Configurações antigas continuam usando as medidas informadas.
        diagram->walls.automaticLimits = object.value(QStringLiteral("wallAutomaticLimits")).toBool(false);
        diagram->walls.allowCeiling = object.value(QStringLiteral("allowCeiling")).toBool(false);
        const int preference = object.value(QStringLiteral("routingPreference")).toInt(0);
        diagram->walls.preference = preference >= 0 && preference <= 2
            ? static_cast<RoutingPreference>(preference) : RoutingPreference::Balanced;
        diagram->revision = static_cast<qint64>(object.value(QStringLiteral("revision")).toDouble());
        return diagram->unit > 0.0;
    }

    return false;
}

QList<CircuitSummary> ElectricalModel::summarize(const QList<ElectricalPoint> &points,
                                                 const QList<CircuitConfig> &configs)
{
    QMap<QString, CircuitConfig> newestConfigs;
    for (const CircuitConfig &config : configs) {
        const auto existing = newestConfigs.constFind(config.id);
        if (existing == newestConfigs.constEnd() || existing->revision <= config.revision) {
            newestConfigs.insert(config.id, config);
        }
    }

    QMap<QString, CircuitSummary> summaries;
    for (const ElectricalPoint &point : points) {
        CircuitSummary &summary = summaries[point.circuit];
        summary.id = point.circuit;
        if (point.type == QStringLiteral("CX")) continue;
        summary.pointCount += 1;
        if (point.powerUnit == QStringLiteral("VA")) {
            summary.totalApparentPowerVA += point.powerWatts;
        } else {
            summary.totalPowerWatts += point.powerWatts;
        }
        summary.pointTypes[point.type] += 1;
    }

    for (auto config = newestConfigs.constBegin();
         config != newestConfigs.constEnd(); ++config) {
        CircuitSummary &summary = summaries[config.key()];
        summary.id = config.key();
    }

    for (auto it = summaries.begin(); it != summaries.end(); ++it) {
        const auto config = newestConfigs.constFind(it.key());
        if (config == newestConfigs.constEnd()) {
            continue;
        }
        it->configured = true;
        it->boardId = config->boardId;
        it->description = config->description;
        it->voltage = config->voltage;
        it->phases = config->phases;
        it->powerFactor = config->powerFactor;
        it->efficiency = config->efficiency;
        it->automaticConductors = config->automaticConductors;
        it->neutralRequired = config->neutralRequired;
        it->protectiveEarth = config->protectiveEarth;
        it->breakerAmps = config->breakerAmps;
        it->cableSquareMm = config->cableSquareMm;
        it->conductors = config->conductors;
    }

    return summaries.values();
}

QString ElectricalModel::normalizedCircuitId(const QString &text,
                                             const QStringList &existingIds)
{
    const QString id = text.trimmed().toUpper();
    if (id.isEmpty()) return id;
    for (const QString &existing : existingIds) {
        if (existing.trimmed().toUpper() == id) return id;
    }
    for (const QChar character : id) {
        if (character < QLatin1Char('0') || character > QLatin1Char('9')) return id;
    }
    QString digits = id;
    while (digits.size() > 1 && digits.startsWith(QLatin1Char('0'))) {
        digits.remove(0, 1);
    }
    return QStringLiteral("C") + digits;
}

QString ElectricalModel::circuitAnnotation(const QString &circuit)
{
    QString reference = circuit.trimmed().toUpper();
    bool numericAfterC = reference.size() > 1 && reference.startsWith(QLatin1Char('C'));
    for (int index = 1; numericAfterC && index < reference.size(); ++index) {
        numericAfterC = reference.at(index).isDigit();
    }
    if (numericAfterC) reference = reference.mid(1);
    return QStringLiteral("-%1-").arg(reference);
}

QString ElectricalModel::typeLabel(const QString &type)
{
    if (type == QStringLiteral("TUG")) return QStringLiteral("Tomada");
    if (type == QStringLiteral("LUZ")) return QStringLiteral("Iluminação");
    if (type == QStringLiteral("INT")) return QStringLiteral("Interruptor");
    if (type == QStringLiteral("EQUIP")) return QStringLiteral("Equipamento");
    if (type == QStringLiteral("CX")) return QStringLiteral("Caixa de passagem");
    return type;
}

QString ElectricalModel::typeAbbreviation(const QString &type)
{
    if (type == QStringLiteral("LUZ")) return QStringLiteral("L");
    if (type == QStringLiteral("INT")) return QStringLiteral("S");
    if (type == QStringLiteral("EQUIP")) return QStringLiteral("E");
    if (type == QStringLiteral("CX")) return QStringLiteral("CP");
    return QStringLiteral("T");
}


QString ElectricalModel::defaultSymbolVariant(const QString &type)
{
    if (type == QStringLiteral("TUG")) return QStringLiteral("TUG_BAIXA");
    if (type == QStringLiteral("LUZ")) return QStringLiteral("LUZ_TETO");
    if (type == QStringLiteral("INT")) return QStringLiteral("INT_SIMPLES");
    if (type == QStringLiteral("CX")) return QStringLiteral("CX_PASSAGEM");
    return QStringLiteral("EQUIP_TUE");
}


double ElectricalModel::apparentPowerVA(const CircuitSummary &circuit)
{
    if (circuit.powerFactor <= 0.0 || circuit.efficiency <= 0.0) return 0.0;
    return circuit.totalApparentPowerVA +
           circuit.totalPowerWatts / (circuit.powerFactor * circuit.efficiency);
}

double ElectricalModel::phaseAngleDegrees(const CircuitSummary &circuit)
{
    const double factor = std::max(0.0, std::min(1.0, circuit.powerFactor));
    return std::acos(factor) * 180.0 / 3.14159265358979323846;
}

double ElectricalModel::reactivePowerVar(const CircuitSummary &circuit)
{
    return apparentPowerVA(circuit) *
           std::sin(phaseAngleDegrees(circuit) * 3.14159265358979323846 / 180.0);
}

double ElectricalModel::designCurrentAmps(const CircuitSummary &circuit)
{
    if (circuit.voltage <= 0) return 0.0;
    const double divisor = circuit.phases == 3
                               ? std::sqrt(3.0) * circuit.voltage
                               : circuit.voltage;
    return apparentPowerVA(circuit) / divisor;
}

QString ElectricalModel::boardConductorSet(const BoardConfig &board)
{
    QStringList parts;
    const int phases = std::max(1, std::min(3, board.phases));
    for (int index = 0; index < phases; ++index) parts << QStringLiteral("F");
    if (board.neutralRequired) parts << QStringLiteral("N");
    if (board.protectiveEarth) parts << QStringLiteral("T");
    return parts.join(QLatin1Char('+'));
}

QString ElectricalModel::boardFeederDescription(const BoardConfig &board)
{
    if (board.feederPhaseSquareMm <= 0.0) {
        return QStringLiteral("Seções a definir");
    }
    const auto section = [](double value) {
        QString result = QString::number(value, 'f', 2);
        while (result.contains(QLatin1Char('.')) &&
               result.endsWith(QLatin1Char('0'))) result.chop(1);
        if (result.endsWith(QLatin1Char('.'))) result.chop(1);
        return result;
    };

    QStringList parts;
    parts << QStringLiteral("%1F × %2 mm²")
                 .arg(std::max(1, std::min(3, board.phases)))
                 .arg(section(board.feederPhaseSquareMm));
    if (board.neutralRequired) {
        parts << QStringLiteral("N × %1 mm²")
                     .arg(board.feederNeutralSquareMm > 0.0
                              ? section(board.feederNeutralSquareMm)
                              : QStringLiteral("?"));
    }
    if (board.protectiveEarth) {
        parts << QStringLiteral("PE × %1 mm²")
                     .arg(board.feederProtectiveEarthSquareMm > 0.0
                              ? section(board.feederProtectiveEarthSquareMm)
                              : QStringLiteral("?"));
    }
    return parts.join(QStringLiteral(" + "));
}

PhaseBalanceResult ElectricalModel::balancePhases(
    const QList<CircuitSummary> &circuits,
    int supplyPhases)
{
    PhaseBalanceResult result;
    const int availablePhases = std::max(1, std::min(3, supplyPhases));
    const QStringList phaseNames = {QStringLiteral("A"),
                                    QStringLiteral("B"),
                                    QStringLiteral("C")};
    for (int index = 0; index < availablePhases; ++index) {
        result.phaseLoadsVA.insert(phaseNames.at(index), 0.0);
    }

    QList<CircuitSummary> ordered = circuits;
    std::sort(ordered.begin(), ordered.end(),
              [](const CircuitSummary &left, const CircuitSummary &right) {
                  const double leftLoad = ElectricalModel::apparentPowerVA(left);
                  const double rightLoad = ElectricalModel::apparentPowerVA(right);
                  if (std::abs(leftLoad - rightLoad) > 1.0e-9) return leftLoad > rightLoad;
                  return left.id < right.id;
              });

    for (const CircuitSummary &circuit : ordered) {
        const double load = apparentPowerVA(circuit);
        const int requestedPhases = std::max(1, std::min(3, circuit.phases));
        if (availablePhases == 1) {
            result.circuitPhases.insert(circuit.id, QStringLiteral("A"));
            result.phaseLoadsVA[QStringLiteral("A")] += load;
            continue;
        }

        if (requestedPhases >= availablePhases) {
            QStringList assigned;
            for (int index = 0; index < availablePhases; ++index) {
                const QString phase = phaseNames.at(index);
                assigned << phase;
                result.phaseLoadsVA[phase] += load / availablePhases;
            }
            result.circuitPhases.insert(circuit.id, assigned.join(QString()));
            continue;
        }

        if (requestedPhases == 2) {
            QList<QPair<int, int>> pairs;
            pairs << qMakePair(0, 1);
            if (availablePhases == 3) pairs << qMakePair(1, 2) << qMakePair(0, 2);
            QPair<int, int> selected = pairs.first();
            double selectedLoad = result.phaseLoadsVA.value(phaseNames.at(selected.first)) +
                                  result.phaseLoadsVA.value(phaseNames.at(selected.second));
            for (const auto &candidate : pairs) {
                const double candidateLoad =
                    result.phaseLoadsVA.value(phaseNames.at(candidate.first)) +
                    result.phaseLoadsVA.value(phaseNames.at(candidate.second));
                if (candidateLoad < selectedLoad - 1.0e-9) {
                    selected = candidate;
                    selectedLoad = candidateLoad;
                }
            }
            const QString first = phaseNames.at(selected.first);
            const QString second = phaseNames.at(selected.second);
            result.circuitPhases.insert(circuit.id, first + second);
            result.phaseLoadsVA[first] += load / 2.0;
            result.phaseLoadsVA[second] += load / 2.0;
            continue;
        }

        int selected = 0;
        for (int index = 1; index < availablePhases; ++index) {
            if (result.phaseLoadsVA.value(phaseNames.at(index)) <
                result.phaseLoadsVA.value(phaseNames.at(selected)) - 1.0e-9) {
                selected = index;
            }
        }
        const QString phase = phaseNames.at(selected);
        result.circuitPhases.insert(circuit.id, phase);
        result.phaseLoadsVA[phase] += load;
    }
    return result;
}

QString ElectricalModel::conductorSet(const CircuitSummary &circuit,
                                      bool switchReturn,
                                      int additionalReturns)
{
    QStringList parts;

    const auto appendReturns = [](QStringList *target, int count) {
        if (count <= 0) return;
        if (count == 1) {
            target->append(QStringLiteral("R"));
            return;
        }
        for (int index = 1; index <= count; ++index) {
            target->append(QStringLiteral("R%1").arg(index));
        }
    };

    if (switchReturn) {
        parts << QStringLiteral("F");
        appendReturns(&parts, 1 + std::max(0, additionalReturns));
        if (circuit.protectiveEarth) parts << QStringLiteral("T");
        return parts.join(QLatin1Char('+'));
    }

    if (!circuit.automaticConductors && !circuit.conductors.trimmed().isEmpty()) {
        parts = circuit.conductors.trimmed().toUpper().split(
            QLatin1Char('+'), Qt::SkipEmptyParts);
        appendReturns(&parts, std::max(0, additionalReturns));
        return parts.join(QLatin1Char('+'));
    }

    const int phases = std::max(1, std::min(3, circuit.phases));
    for (int index = 0; index < phases; ++index) {
        parts << QStringLiteral("F");
    }
    if (circuit.phases != 2 && circuit.neutralRequired) {
        parts << QStringLiteral("N");
    }
    appendReturns(&parts, std::max(0, additionalReturns));
    if (circuit.protectiveEarth) parts << QStringLiteral("T");
    return parts.join(QLatin1Char('+'));
}

QString ElectricalModel::encodeSheet(const SheetConfig &sheet)
{
    return encodeObject(sheetObject(sheet));
}

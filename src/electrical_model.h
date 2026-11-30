#ifndef ELECTRICAL_MODEL_H
#define ELECTRICAL_MODEL_H

#include <QList>
#include "sheet_layout.h"
#include "wall_routing.h"

#include <QMap>
#include <QString>
#include <QStringList>

struct ElectricalPoint {
    QString id;
    QString type;
    QString symbolVariant;
    QString circuit;
    QString description;
    QString room;
    QString controlGroup;
    QString powerUnit {QStringLiteral("W")};
    double powerWatts {0.0};
    double x {0.0};
    double y {0.0};
    double symbolSize {0.20};
    double rotationDegrees {0.0};
    bool deleted {false};
    qint64 revision {0};
};

struct RoomConfig {
    QString name;
    QString category {QStringLiteral("GENERAL")};
    double areaSquareMeters {0.0};
    double perimeterMeters {0.0};
    qint64 revision {0};
};

struct RouteVertex {
    double x {0.0};
    double y {0.0};
};

struct ManualRoute {
    QString id;
    QString circuit;
    // Preenchido no percurso do alimentador deste quadro, traçado do
    // quadro que o alimenta até ele; aí circuito e pontos ficam vazios.
    QString boardId;
    QString fromPointId;
    QString toPointId;
    QList<RouteVertex> waypoints;
    bool deleted {false};
    qint64 revision {0};
};

struct CircuitConfig {
    QString id;
    // Quadro a que o circuito pertence. Vazio significa o quadro principal.
    QString boardId;
    QString description;
    int voltage {127};
    int phases {1};
    double powerFactor {1.0};
    double efficiency {1.0};
    bool automaticConductors {true};
    bool neutralRequired {true};
    bool protectiveEarth {true};
    double breakerAmps {0.0};
    double cableSquareMm {0.0};
    QString conductors;
    qint64 revision {0};
};

struct CircuitSummary {
    QString id;
    // Quadro a que o circuito pertence; vazio significa o principal.
    QString boardId;
    QString description;
    int voltage {0};
    int phases {0};
    double powerFactor {1.0};
    double efficiency {1.0};
    bool automaticConductors {true};
    bool neutralRequired {true};
    bool protectiveEarth {true};
    double breakerAmps {0.0};
    double cableSquareMm {0.0};
    QString conductors;
    int pointCount {0};
    double totalPowerWatts {0.0};
    double totalApparentPowerVA {0.0};
    QMap<QString, int> pointTypes;
    bool configured {false};
};

struct BoardConfig {
    QString id {QStringLiteral("QD1")};
    // Quadro que alimenta este. Vazio significa alimentado pela origem
    // da instalação, isto é, pela entrada da concessionária.
    QString supplierId;
    QString description {QStringLiteral("Quadro de distribuição")};
    int voltage {220};
    int phases {2};
    bool neutralRequired {false};
    bool protectiveEarth {true};
    double mainBreakerAmps {0.0};
    double feederPhaseSquareMm {0.0};
    double feederNeutralSquareMm {0.0};
    double feederProtectiveEarthSquareMm {0.0};
    double feederLengthMeters {0.0};
    // Alimentador medido na planta, do símbolo do quadro alimentador até o
    // deste, com esta unidade do desenho em metros. Zero: vale o
    // comprimento informado.
    double feederPlanUnitToMeters {0.0};
    // Subidas e descidas do alimentador medido na planta, em metros,
    // somadas ao percurso do desenho.
    double feederVerticalMeters {0.0};
    bool hasRcd {true};
    double rcdAmps {0.0};
    double rcdSensitivityMa {30.0};
    bool hasSpd {true};
    // Posição do símbolo do quadro na planta, para a fiação.
    bool planPlaced {false};
    double planX {0.0};
    double planY {0.0};
    bool diagramPlaced {false};
    double diagramX {0.0};
    double diagramY {0.0};
    double diagramUnit {0.20};
    qint64 revision {0};
};

struct PhaseBalanceResult {
    QMap<QString, QString> circuitPhases;
    QMap<QString, double> phaseLoadsVA;
};
struct DiagramConfig {
    double x {0.0};
    double y {0.0};
    double unit {0.20};
    WallRoutingRules walls;
    qint64 revision {0};
};

struct LegendConfig {
    double x {0.0};
    double y {0.0};
    double unit {0.20};
    qint64 revision {0};
};

namespace ElectricalModel {

QString markerPrefix();
QString dataLayer();
QString pointsLayer();
QString diagramLayer();
QString panelLayer();
QString legendLayer();
QString sheetLayer();
QString roomContoursLayer();
QString roomAnnotationsLayer();

QString encodePoint(const ElectricalPoint &point);
QString encodeRoom(const RoomConfig &room);
QString encodeRoute(const ManualRoute &route);
QString encodeCircuit(const CircuitConfig &circuit);
QString encodeDiagram(const DiagramConfig &diagram);
QString encodeLegend(const LegendConfig &legend);
QString encodeSheet(const SheetConfig &sheet);
QString encodeBoard(const BoardConfig &board);

bool decodeMarker(const QString &marker,
                  QString *kind,
                  ElectricalPoint *point,
                  CircuitConfig *circuit,
                  DiagramConfig *diagram = nullptr,
                  BoardConfig *board = nullptr,
                  ManualRoute *route = nullptr,
                  LegendConfig *legend = nullptr,
                  RoomConfig *room = nullptr,
                  SheetConfig *sheet = nullptr);

QList<CircuitSummary> summarize(const QList<ElectricalPoint> &points,
                                const QList<CircuitConfig> &configs);

// Identificador de circuito como o plugin grava: sem espaços nas pontas e
// em maiúsculas. Só com algarismos, ganha o C na frente e perde os zeros à
// esquerda: 7 e 07 viram C7. Um circuito que já existe com esse nome fica
// como está, para não mudar o circuito de um ponto antigo.
QString normalizedCircuitId(const QString &text,
                            const QStringList &existingIds = {});
// Rótulo do circuito junto do símbolo na planta: C7 aparece como -7-.
QString circuitAnnotation(const QString &circuit);

QString typeLabel(const QString &type);
QString typeAbbreviation(const QString &type);
QString defaultSymbolVariant(const QString &type);

double apparentPowerVA(const CircuitSummary &circuit);
double phaseAngleDegrees(const CircuitSummary &circuit);
double reactivePowerVar(const CircuitSummary &circuit);
double designCurrentAmps(const CircuitSummary &circuit);
QString boardConductorSet(const BoardConfig &board);
QString boardFeederDescription(const BoardConfig &board);
PhaseBalanceResult balancePhases(const QList<CircuitSummary> &circuits,
                                 int supplyPhases);
QString conductorSet(const CircuitSummary &circuit,
                     bool switchReturn = false,
                     int additionalReturns = 0);

} // namespace ElectricalModel

#endif // ELECTRICAL_MODEL_H

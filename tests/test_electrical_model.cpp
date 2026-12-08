#include "batch_operations.h"
#include "board_hierarchy.h"
#include "circuit_planner.h"
#include "circuit_sizing.h"
#include "conduit_sizing.h"
#include "correction_factors.h"
#include "demand_analyzer.h"
#include "document_interface.h"
#include "drawing_service.h"
#include "electrical_model.h"
#include "feeder_sizing.h"
#include "material_estimator.h"
#include "memorial.h"
#include "odt_writer.h"
#include "project_validator.h"
#include "protection_devices.h"
#include "short_circuit.h"
#include "report_exporter.h"
#include "room_detector.h"
#include "room_annotations.h"
#include "room_containment.h"
#include "room_geometry.h"
#include "sheet_layout.h"
#include "room_requirements.h"
#include "service_entrance.h"
#include "wiring_plan.h"
#include "wiring_routes.h"
#include "voltage_drop.h"
#include "qc_plugininterface.h"

#include <QDir>
#include <QPluginLoader>
#include <QSet>
#include <QtTest>

#include <cmath>
#include <algorithm>
#include <limits>

// O LibreCAD entrega ao plugin entidades de outra classe, com a mesma
// tabela virtual, e nunca define este método. As entidades dos testes
// derivam de Plug_Entity e precisam dele para ligar.
int Plug_Entity::getEntityType()
{
    return 0;
}

namespace {

// Polilinha da planta, devolvida por FakeDocument::getAllEntities.
class FakeEntity final : public Plug_Entity
{
public:
    FakeEntity(const QHash<int, QVariant> &data,
               const QList<Plug_VertexData> &vertices)
        : m_data(data), m_vertices(vertices)
    {
    }

    void getData(QHash<int, QVariant> *data) override { *data = m_data; }
    void updateData(QHash<int, QVariant> *) override {}
    void getPolylineData(QList<Plug_VertexData> *data) override
    {
        *data = m_vertices;
    }
    void updatePolylineData(QList<Plug_VertexData> *) override {}
    void move(QPointF, DPI::Disposition) override {}
    void moveRotate(QPointF const &, QPointF const &, double,
                    DPI::Disposition) override {}
    void rotate(QPointF, double, DPI::Disposition) override {}
    void scale(QPointF, QPointF, DPI::Disposition) override {}
    QString intColor2str(int) override { return QString(); }

private:
    QHash<int, QVariant> m_data;
    QList<Plug_VertexData> m_vertices;
};

// Documento em memória para exercitar o DrawingService sem o LibreCAD:
// guarda as polilinhas fechadas da planta e os textos, que incluem os
// marcadores do projeto, e registra as linhas desenhadas em cada camada.
class FakeDocument final : public Document_Interface
{
public:
    struct Lines {
        QString layer;
        QList<QPointF> points;
        bool closed {false};
    };

    QList<Lines> drawn;

    void addPlanLine(const QString &layer, const QPointF &start, const QPointF &end)
    {
        PlanEntity entity;
        entity.data = {{DPI::ETYPE, DPI::LINE}, {DPI::LAYER, layer},
                       {DPI::STARTX, start.x()}, {DPI::STARTY, start.y()},
                       {DPI::ENDX, end.x()}, {DPI::ENDY, end.y()}};
        m_entities.append(entity);
        m_layers.insert(layer);
    }

    void addOpenPolyline(const QString &layer, const QList<Plug_VertexData> &vertices)
    {
        PlanEntity entity;
        entity.data = {{DPI::ETYPE, DPI::POLYLINE}, {DPI::LAYER, layer}, {DPI::CLOSEPOLY, 0}};
        entity.vertices = vertices;
        m_entities.append(entity);
        m_layers.insert(layer);
    }

    void addClosedPolyline(const QString &layer, const QList<QPointF> &vertices)
    {
        PlanEntity polyline;
        polyline.data.insert(DPI::ETYPE, DPI::POLYLINE);
        polyline.data.insert(DPI::EID,
                             static_cast<qulonglong>(m_entities.size() + 1));
        polyline.data.insert(DPI::LAYER, layer);
        polyline.data.insert(DPI::CLOSEPOLY, 1);
        for (const QPointF &vertex : vertices) {
            polyline.vertices.append(Plug_VertexData(vertex, 0.0));
        }
        m_entities.append(polyline);
        m_layers.insert(layer);
    }

    void updateView() override {}
    void addPoint(QPointF *) override {}
    void addLine(QPointF *start, QPointF *end) override
    {
        drawn.append(Lines{m_layer, {*start, *end}, false});
    }
    void addText(QString text, QString, QPointF *, double, double, DPI::HAlign,
                 DPI::VAlign) override
    {
        PlanEntity entity;
        entity.data.insert(DPI::ETYPE, DPI::TEXT);
        entity.data.insert(DPI::EID,
                           static_cast<qulonglong>(m_entities.size() + 1));
        entity.data.insert(DPI::LAYER, m_layer);
        entity.data.insert(DPI::TEXTCONTENT, text);
        m_entities.append(entity);
    }
    void addCircle(QPointF *, qreal) override {}
    void addArc(QPointF *, qreal, qreal, qreal) override {}
    void addEllipse(QPointF *, QPointF *, qreal, qreal, qreal) override {}
    void addLines(std::vector<QPointF> const &points, bool closed) override
    {
        drawn.append(Lines{m_layer,
                           QList<QPointF>(points.begin(), points.end()),
                           closed});
    }
    void addPolyline(std::vector<Plug_VertexData> const &, bool) override {}
    void addSplinePoints(std::vector<QPointF> const &, bool) override {}
    void addImage(int, QPointF *, QPointF *, QPointF *, int, int, QString, int,
                  int, int) override {}
    void addInsert(QString, QPointF, QPointF, qreal) override {}
    QString addBlockfromFromdisk(QString) override { return QString(); }
    void addEntity(Plug_Entity *) override {}
    Plug_Entity *newEntity(enum DPI::ETYPE) override { return nullptr; }
    void removeEntity(Plug_Entity *) override {}
    void setLayer(QString name) override
    {
        m_layer = name;
        m_layers.insert(name);
    }
    QString getCurrentLayer() override { return m_layer; }
    QStringList getAllLayer() override { return m_layers.values(); }
    QStringList getAllBlocks() override { return QStringList(); }
    bool deleteLayer(QString name) override
    {
        m_layers.remove(name);
        for (int index = drawn.size() - 1; index >= 0; --index) {
            if (drawn.at(index).layer == name) drawn.removeAt(index);
        }
        for (int index = m_entities.size() - 1; index >= 0; --index) {
            if (m_entities.at(index).data.value(DPI::LAYER).toString() == name) {
                m_entities.removeAt(index);
            }
        }
        return true;
    }
    void getCurrentLayerProperties(int *, DPI::LineWidth *,
                                   DPI::LineType *) override {}
    void getCurrentLayerProperties(int *, QString *, QString *) override {}
    void setCurrentLayerProperties(int, DPI::LineWidth, DPI::LineType) override {}
    void setCurrentLayerProperties(int, QString const &, QString const &) override {}
    bool getPoint(QPointF *, const QString &, QPointF *) override { return false; }
    Plug_Entity *getEnt(const QString &) override { return nullptr; }
    bool getSelect(QList<Plug_Entity *> *, const QString &) override
    {
        return false;
    }
    bool getSelectByType(QList<Plug_Entity *> *, enum DPI::ETYPE,
                         const QString &) override
    {
        return false;
    }
    // Quem pede as entidades as apaga depois, como no LibreCAD.
    bool getAllEntities(QList<Plug_Entity *> *entities, bool) override
    {
        for (const PlanEntity &entity : m_entities) {
            entities->append(new FakeEntity(entity.data, entity.vertices));
        }
        return true;
    }
    void unselectEntities() override {}
    bool getVariableInt(const QString &, int *) override { return false; }
    bool getVariableDouble(const QString &, double *) override { return false; }
    bool addVariable(const QString &, int, int) override { return false; }
    bool addVariable(const QString &, double, int) override { return false; }
    bool getInt(int *, const QString &, const QString &) override { return false; }
    bool getReal(qreal *, const QString &, const QString &) override
    {
        return false;
    }
    bool getString(QString *, const QString &, const QString &) override
    {
        return false;
    }
    QString realToStr(const qreal, const int, const int) override
    {
        return QString();
    }

private:
    struct PlanEntity {
        QHash<int, QVariant> data;
        QList<Plug_VertexData> vertices;
    };

    QList<PlanEntity> m_entities;
    QSet<QString> m_layers;
    QString m_layer {QStringLiteral("0")};
};

} // namespace

class ElectricalModelTest final : public QObject
{
    Q_OBJECT

private slots:
    void pointMarkerRoundTrip();
    void roomMarkerRoundTrip();
    void routeMarkerRoundTrip();
    void diagramMarkerRoundTrip();
    void legendMarkerRoundTrip();
    void boardMarkerRoundTripPreservesOptionalBiphaseNeutral();
    void circuitMarkerRoundTrip();
    void malformedMarkerIsRejected();
    void circuitsAreAggregatedAndNewestConfigurationWins();
    void configuredCircuitWithoutPointsIsListed();
    void circuitElectricalValuesMatchWorkbookLogic();
    void workbookProjectReproducesCircuitCurrents();
    void automaticConductorSetsIncludeReturns();
    void phaseBalanceDistributesLargestLoadsFirst();
    void wiringConnectionsBuildCircuitTrees();
    void multiSectionSwitchConnectsDistinctGroups();
    void junctionBoxBecomesCircuitHub();
    void manualRouteOverridesOnlyConnectionGeometry();
    void wiringKeepsAutomaticPathInsideRoom();
    void wiringConnectsEachCircuitToItsBoard();
    void wiringPlanStartsCircuitsAtTheirBoardsInsideRooms();
    void manualRouteEndpointsTellBoardsApart();
    void wiringDrawingFollowsAutomaticDetour();
    void wallOptionsPersistWithLegacyCompatibility();
    void automaticWallLimitsAdaptToGeometryAndUnits();
    void automaticWallLimitsKeepDistantPointsOnCeiling();
    void wallsReadOnlySelectedStraightGeometry();
    void wallPathsFollowCornersAndKeepOpenings();
    void wallPathsJoinUnevenFacesAtCorners();
    void wallCeilingBranchesUseReachableVisibleWalls();
    void wallCeilingDrawingAndMeasurementsUseSamePath();
    void wallWiringPreservesManualAndCeilingConnections();
    void wallDrawingAndMeasurementsUseSamePath();
    void wallRoutingScalesAndFlagsMissingGeometry();
    void mixedRoutesChoosePlaneAndRespectPreferences();
    void mixedWiringKeepsManualAndControlGroups();
    void mixedDrawingAndMeasurementsUseSamePath();
    void mixedConduitsKeepPlanesSeparate();
    void planFeedersReplaceTypedLength();
    void measuredFeederReachesProjectAndDrawing();
    void parallelSwitchesCreateTravelerChain();
    void incompleteParallelGroupIsLeftPending();
    void validatorFindsCircuitAndCommandErrors();
    void validatorAcceptsCompleteJunctionCircuit();
    void validatorChecksBoardHierarchy();
    void validatorFindsOrphanedManualRoute();
    void validatorMatchesManualRoutesAtEachBoard();
    void circuitIdsAcceptBareNumbers();
    void reportCsvIncludesProjectSections();
    void reportListsEveryBoard();
    void sheetLayoutFollowsFormatAndScale();
    void roomRequirementsFindMissingPoints();
    void roomDetectorRecognizesNearestLabels();
    void roomDetectorFlagsAmbiguousLabels();
    void roomContainmentAssignsPointsInsideNamedContours();
    void roomContainmentPrefersSmallestAndRejectsAmbiguous();
    void roomMeasurementFindsRectangle();
    void roomMeasurementConvertsUnitsAndUsesSmallestContour();
    void roomMeasurementFlagsSharedContour();
    void roomMeasurementIncludesCurvedSegments();
    void roomWallsMeasureSeparateRoomsAndUnits();
    void roomWallsSuggestOpeningsForReview();
    void roomWallsFlagNamesAndInteriorIslands();
    void roomWallsHandleGapsAndComplexityLimits();
    void roomAnnotationsMatchMeasuredRooms();
    void materialEstimateCountsDevicesAndLengths();
    void materialEstimateAddsVerticalRuns();
    void voltageDropUsesLongestManualPath();
    void voltageDropAccumulatesCurrentAlongBranches();
    void voltageDropRejectsDisconnectedLoad();
    void voltageDropAddsFeederShare();
    void boardHierarchyResolvesSupplyChain();
    void voltageDropUsesWholeBoardChain();
    void voltageDropUsesCircuitBoardAndDownstreamLoad();
    void circuitSizingCombinesAmpacityAndVoltageDrop();
    void conduitSizingSuggestsCommercialDiameter();
    void conduitSizingCombinesSharedPaths();
    void materialEstimateTakesSizedConduitsOnce();
    void materialEstimateCoversEveryBoard();
    void feederConduitsAreSized();
    void correctionFactorsCombineTemperatureAndGrouping();
    void groupingCountComesFromSharedConduits();
    void protectionFindsCircuitsRequiringRcd();
    void protectionFollowsBoardHierarchy();
    void shortCircuitChecksCapacityAndTripping();
    void selectivityComparesWithMainBreaker();
    void thermalWithstandChecksCableSection();
    void shortCircuitFollowsBoardHierarchy();
    void demandFactorsDriveMainBreakerSuggestion();
    void demandAccumulatesDownstreamBoards();
    void feederSizingCoversDownstreamBoards();
    void feederSizingUpsizesForVoltageDrop();
    void batchCircuitAssignmentMaintainsValidRoutes();
    void circuitPlannerKeepsSwitchGroupsTogether();
    void circuitPlannerSplitsLoadsWithoutBreakingCommands();
    void batchCircuitPlanUpdatesRoutesOnce();
    void memorialDescribesProjectFromAnalyses();
    void memorialHtmlEscapesTextAndAlignsNumbers();
    void memorialReportsMissingBoardAndSkippedAnalyses();
    void serviceEntranceReadsCategoryTable();
    void serviceEntranceChoosesCategoryAndChecksFeeder();
    void serviceEntranceSuggestsMorePhases();
    void memorialDescribesServiceEntrance();
    void odtPackageFollowsOpenDocumentLayout();
    void compiledPluginCanBeLoaded();
};

void ElectricalModelTest::pointMarkerRoundTrip()
{
    ElectricalPoint source;
    source.id = QStringLiteral("point-1");
    source.type = QStringLiteral("TUG");
    source.symbolVariant = QStringLiteral("TUG_MEDIA");
    source.circuit = QStringLiteral("C1");
    source.description = QStringLiteral("Tomada da sala");
    source.room = QStringLiteral("Sala");
    source.controlGroup = QStringLiteral("S1");
    source.powerWatts = 150.0;
    source.powerUnit = QStringLiteral("VA");
    source.x = 12.5;
    source.y = -3.25;
    source.symbolSize = 0.35;
    source.rotationDegrees = 135.0;
    source.deleted = true;
    source.revision = 123456789;

    QString kind;
    ElectricalPoint decoded;
    CircuitConfig ignored;
    QVERIFY(ElectricalModel::decodeMarker(ElectricalModel::encodePoint(source),
                                          &kind,
                                          &decoded,
                                          &ignored));
    QCOMPARE(kind, QStringLiteral("point"));
    QCOMPARE(decoded.id, source.id);
    QCOMPARE(decoded.type, source.type);
    QCOMPARE(decoded.symbolVariant, source.symbolVariant);
    QCOMPARE(decoded.circuit, source.circuit);
    QCOMPARE(decoded.description, source.description);
    QCOMPARE(decoded.room, source.room);
    QCOMPARE(decoded.controlGroup, source.controlGroup);
    QCOMPARE(decoded.powerWatts, source.powerWatts);
    QCOMPARE(decoded.powerUnit, source.powerUnit);
    QCOMPARE(decoded.x, source.x);
    QCOMPARE(decoded.y, source.y);
    QCOMPARE(decoded.symbolSize, source.symbolSize);
    QCOMPARE(decoded.rotationDegrees, source.rotationDegrees);
    QCOMPARE(decoded.deleted, source.deleted);
    QCOMPARE(decoded.revision, source.revision);
}

void ElectricalModelTest::roomMarkerRoundTrip()
{
    RoomConfig source;
    source.name = QStringLiteral("Cozinha");
    source.category = QStringLiteral("SERVICE");
    source.areaSquareMeters = 10.5;
    source.perimeterMeters = 13.6;
    source.revision = 555;

    QString kind;
    ElectricalPoint point;
    CircuitConfig circuit;
    DiagramConfig diagram;
    BoardConfig board;
    ManualRoute route;
    LegendConfig legend;
    RoomConfig decoded;
    QVERIFY(ElectricalModel::decodeMarker(
        ElectricalModel::encodeRoom(source),
        &kind, &point, &circuit, &diagram, &board, &route, &legend, &decoded));
    QCOMPARE(kind, QStringLiteral("room"));
    QCOMPARE(decoded.name, source.name);
    QCOMPARE(decoded.category, source.category);
    QCOMPARE(decoded.areaSquareMeters, source.areaSquareMeters);
    QCOMPARE(decoded.perimeterMeters, source.perimeterMeters);
    QCOMPARE(decoded.revision, source.revision);
}
void ElectricalModelTest::routeMarkerRoundTrip()
{
    ManualRoute source;
    source.id = QStringLiteral("route-1");
    source.circuit = QStringLiteral("C1");
    source.fromPointId = QStringLiteral("p1");
    source.toPointId = QStringLiteral("p2");
    source.waypoints = {{2.0, 3.0}, {4.0, 5.0}};
    source.revision = 321;

    QString kind;
    ElectricalPoint point;
    CircuitConfig circuit;
    DiagramConfig diagram;
    BoardConfig board;
    ManualRoute decoded;
    QVERIFY(ElectricalModel::decodeMarker(
        ElectricalModel::encodeRoute(source),
        &kind, &point, &circuit, &diagram, &board, &decoded));

    QCOMPARE(kind, QStringLiteral("route"));
    QCOMPARE(decoded.id, source.id);
    QCOMPARE(decoded.circuit, source.circuit);
    QCOMPARE(decoded.fromPointId, source.fromPointId);
    QCOMPARE(decoded.toPointId, source.toPointId);
    QCOMPARE(decoded.waypoints.size(), 2);
    QCOMPARE(decoded.waypoints.at(0).x, 2.0);
    QCOMPARE(decoded.waypoints.at(0).y, 3.0);
    QCOMPARE(decoded.waypoints.at(1).x, 4.0);
    QCOMPARE(decoded.waypoints.at(1).y, 5.0);
    QCOMPARE(decoded.revision, source.revision);
}

void ElectricalModelTest::diagramMarkerRoundTrip()
{
    DiagramConfig source;
    source.x = 40.0;
    source.y = 12.0;
    source.unit = 0.25;
    source.revision = 987654321;

    QString kind;
    ElectricalPoint point;
    CircuitConfig circuit;
    DiagramConfig decoded;
    QVERIFY(ElectricalModel::decodeMarker(ElectricalModel::encodeDiagram(source),
                                          &kind,
                                          &point,
                                          &circuit,
                                          &decoded));
    QCOMPARE(kind, QStringLiteral("diagram"));
    QCOMPARE(decoded.x, source.x);
    QCOMPARE(decoded.y, source.y);
    QCOMPARE(decoded.unit, source.unit);
    QCOMPARE(decoded.revision, source.revision);
}

void ElectricalModelTest::legendMarkerRoundTrip()
{
    LegendConfig source;
    source.x = 18.5;
    source.y = -7.25;
    source.unit = 0.35;
    source.revision = 987654321;

    QString kind;
    ElectricalPoint point;
    CircuitConfig circuit;
    DiagramConfig diagram;
    BoardConfig board;
    ManualRoute route;
    LegendConfig decoded;
    QVERIFY(ElectricalModel::decodeMarker(
        ElectricalModel::encodeLegend(source),
        &kind,
        &point,
        &circuit,
        &diagram,
        &board,
        &route,
        &decoded));
    QCOMPARE(kind, QStringLiteral("legend"));
    QCOMPARE(decoded.x, source.x);
    QCOMPARE(decoded.y, source.y);
    QCOMPARE(decoded.unit, source.unit);
    QCOMPARE(decoded.revision, source.revision);
}

void ElectricalModelTest::boardMarkerRoundTripPreservesOptionalBiphaseNeutral()
{
    BoardConfig source;
    source.id = QStringLiteral("QD1");
    source.description = QStringLiteral("Quadro principal");
    source.voltage = 220;
    source.phases = 2;
    source.neutralRequired = true;
    source.protectiveEarth = true;
    source.mainBreakerAmps = 63.0;
    source.feederPhaseSquareMm = 16.0;
    source.feederNeutralSquareMm = 16.0;
    source.feederProtectiveEarthSquareMm = 16.0;
    source.feederLengthMeters = 18.5;
    source.hasRcd = true;
    source.rcdAmps = 63.0;
    source.rcdSensitivityMa = 30.0;
    source.hasSpd = true;
    source.diagramPlaced = true;
    source.diagramX = 20.0;
    source.diagramY = 15.0;
    source.diagramUnit = 0.25;
    source.revision = 777;

    QString kind;
    ElectricalPoint point;
    CircuitConfig circuit;
    DiagramConfig diagram;
    BoardConfig decoded;
    QVERIFY(ElectricalModel::decodeMarker(ElectricalModel::encodeBoard(source),
                                          &kind, &point, &circuit,
                                          &diagram, &decoded));
    QCOMPARE(kind, QStringLiteral("board"));
    QCOMPARE(decoded.id, source.id);
    QCOMPARE(decoded.voltage, 220);
    QCOMPARE(decoded.phases, 2);
    QVERIFY(decoded.neutralRequired);
    QVERIFY(decoded.protectiveEarth);
    QCOMPARE(decoded.mainBreakerAmps, 63.0);
    QCOMPARE(decoded.feederPhaseSquareMm, 16.0);
    QCOMPARE(decoded.feederNeutralSquareMm, 16.0);
    QCOMPARE(decoded.feederProtectiveEarthSquareMm, 16.0);
    QCOMPARE(decoded.feederLengthMeters, 18.5);
    QVERIFY(decoded.diagramPlaced);
    QCOMPARE(decoded.diagramX, 20.0);
    QCOMPARE(decoded.diagramY, 15.0);
    QCOMPARE(ElectricalModel::boardConductorSet(decoded), QStringLiteral("F+F+N+T"));
    QCOMPARE(ElectricalModel::boardFeederDescription(decoded),
             QStringLiteral("2F × 16 mm² + N × 16 mm² + PE × 16 mm²"));
}
void ElectricalModelTest::circuitMarkerRoundTrip()
{
    CircuitConfig source;
    source.id = QStringLiteral("C1");
    source.description = QStringLiteral("Iluminação");
    source.voltage = 127;
    source.phases = 1;
    source.powerFactor = 0.92;
    source.efficiency = 0.95;
    source.automaticConductors = true;
    source.neutralRequired = false;
    source.protectiveEarth = true;
    source.breakerAmps = 10.0;
    source.cableSquareMm = 1.5;
    source.conductors = QStringLiteral("F+N+PE");
    source.revision = 42;

    QString kind;
    ElectricalPoint point;
    CircuitConfig decoded;
    QVERIFY(ElectricalModel::decodeMarker(ElectricalModel::encodeCircuit(source),
                                          &kind, &point, &decoded));
    QCOMPARE(kind, QStringLiteral("circuit"));
    QCOMPARE(decoded.id, source.id);
    QCOMPARE(decoded.powerFactor, source.powerFactor);
    QCOMPARE(decoded.efficiency, source.efficiency);
    QCOMPARE(decoded.automaticConductors, source.automaticConductors);
    QCOMPARE(decoded.neutralRequired, source.neutralRequired);
    QCOMPARE(decoded.protectiveEarth, source.protectiveEarth);
    QCOMPARE(decoded.breakerAmps, source.breakerAmps);
    QCOMPARE(decoded.cableSquareMm, source.cableSquareMm);
}

void ElectricalModelTest::malformedMarkerIsRejected()
{
    QString kind;
    ElectricalPoint point;
    CircuitConfig circuit;
    QVERIFY(!ElectricalModel::decodeMarker(QStringLiteral("texto normal"),
                                           &kind, &point, &circuit));
    QVERIFY(!ElectricalModel::decodeMarker(ElectricalModel::markerPrefix() +
                                               QStringLiteral("nao-e-base64"),
                                           &kind, &point, &circuit));
}

void ElectricalModelTest::circuitsAreAggregatedAndNewestConfigurationWins()
{
    ElectricalPoint first;
    first.id = QStringLiteral("p1");
    first.type = QStringLiteral("LUZ");
    first.circuit = QStringLiteral("C1");
    first.powerWatts = 60.0;

    ElectricalPoint second = first;
    second.id = QStringLiteral("p2");
    second.type = QStringLiteral("TUG");
    second.powerWatts = 100.0;
    second.powerUnit = QStringLiteral("VA");

    CircuitConfig oldConfig;
    oldConfig.id = QStringLiteral("C1");
    oldConfig.breakerAmps = 10.0;
    oldConfig.revision = 10;

    CircuitConfig newConfig = oldConfig;
    newConfig.description = QStringLiteral("Sala");
    newConfig.voltage = 127;
    newConfig.phases = 1;
    newConfig.powerFactor = 0.92;
    newConfig.efficiency = 0.95;
    newConfig.breakerAmps = 16.0;
    newConfig.cableSquareMm = 2.5;
    newConfig.conductors = QStringLiteral("F+N+PE");
    newConfig.revision = 20;

    const QList<CircuitSummary> summaries = ElectricalModel::summarize(
        {first, second}, {newConfig, oldConfig});

    QCOMPARE(summaries.size(), 1);
    const CircuitSummary summary = summaries.first();
    QCOMPARE(summary.id, QStringLiteral("C1"));
    QCOMPARE(summary.pointCount, 2);
    QCOMPARE(summary.totalPowerWatts, 60.0);
    QCOMPARE(summary.totalApparentPowerVA, 100.0);
    QCOMPARE(summary.pointTypes.value(QStringLiteral("LUZ")), 1);
    QCOMPARE(summary.pointTypes.value(QStringLiteral("TUG")), 1);
    QVERIFY(summary.configured);
    QCOMPARE(summary.description, QStringLiteral("Sala"));
    QCOMPARE(summary.powerFactor, 0.92);
    QCOMPARE(summary.efficiency, 0.95);
    QCOMPARE(summary.breakerAmps, 16.0);
    QCOMPARE(summary.cableSquareMm, 2.5);
}

void ElectricalModelTest::configuredCircuitWithoutPointsIsListed()
{
    CircuitConfig circuit;
    circuit.id = QStringLiteral("C7");
    circuit.description = QStringLiteral("Reserva");
    circuit.voltage = 220;
    circuit.phases = 2;
    circuit.revision = 10;

    const QList<CircuitSummary> summaries = ElectricalModel::summarize({}, {circuit});

    QCOMPARE(summaries.size(), 1);
    QCOMPARE(summaries.first().id, QStringLiteral("C7"));
    QCOMPARE(summaries.first().pointCount, 0);
    QVERIFY(summaries.first().configured);
    QCOMPARE(summaries.first().description, QStringLiteral("Reserva"));
}
void ElectricalModelTest::circuitElectricalValuesMatchWorkbookLogic()
{
    CircuitSummary circuit;
    circuit.configured = true;
    circuit.totalPowerWatts = 920.0;
    circuit.powerFactor = 0.92;
    circuit.efficiency = 1.0;
    circuit.voltage = 127;
    circuit.phases = 1;

    QVERIFY(qAbs(ElectricalModel::apparentPowerVA(circuit) - 1000.0) < 0.001);
    QVERIFY(qAbs(ElectricalModel::phaseAngleDegrees(circuit) - 23.0739) < 0.001);
    QVERIFY(qAbs(ElectricalModel::reactivePowerVar(circuit) - 391.9184) < 0.001);
    QVERIFY(qAbs(ElectricalModel::designCurrentAmps(circuit) - 7.8740) < 0.001);

    circuit.totalApparentPowerVA = 100.0;
    QVERIFY(qAbs(ElectricalModel::apparentPowerVA(circuit) - 1100.0) < 0.001);
}

void ElectricalModelTest::workbookProjectReproducesCircuitCurrents()
{
    // Gabarito real: planilha "QUADRO DE CARGAS E CIRCUITOS - COZINHA,
    // BANHO 1, BANHO 2" do projeto residencial "casa - projeto 1",
    // calculada de forma independente do plugin. Iluminação e TUG entram
    // em VA, conforme a NBR 5410 9.5.2.1.2 e 9.5.2.2.2; os TUE entram em
    // W com o seu fator de potência.
    struct Expected {
        const char *description;
        int voltage;
        double apparentVA;   // entrada em VA, ou zero
        double activeW;      // entrada em W, ou zero
        double powerFactor;
        double expectedVA;   // coluna S da planilha
        double expectedAmps; // coluna IB da planilha
    };

    const QList<Expected> workbook = {
        {"ILUMINAÇÃO — Banho 1 + Banho 2 + Cozinha", 127, 360.0, 0.0, 0.920, 360.0, 2.83},
        {"TUG — COZINHA (4 pontos)", 127, 1900.0, 0.0, 0.800, 1900.0, 14.96},
        {"TUG — BANHO 1 + BANHO 2", 127, 1200.0, 0.0, 0.800, 1200.0, 9.45},
        {"TUE — BANHO 1: chuveiro premium", 220, 0.0, 7500.0, 1.000, 7500.0, 34.09},
        {"TUE — BANHO 1: torneira elétrica", 220, 0.0, 3000.0, 1.000, 3000.0, 13.64},
        {"TUE — BANHO 1: secador de cabelo", 127, 0.0, 2000.0, 1.000, 2000.0, 15.75},
        {"TUE — BANHO 2: chuveiro premium", 220, 0.0, 7500.0, 1.000, 7500.0, 34.09},
        {"TUE — BANHO 2: torneira elétrica", 220, 0.0, 3000.0, 1.000, 3000.0, 13.64},
        {"TUE — BANHO 2: secador de cabelo", 127, 0.0, 2000.0, 1.000, 2000.0, 15.75},
        {"TUE — COZINHA: cooktop de indução", 220, 0.0, 7000.0, 1.000, 7000.0, 31.82},
        {"TUE — COZINHA: torneira elétrica", 220, 0.0, 4000.0, 1.000, 4000.0, 18.18},
        {"TUE — COZINHA: forno elétrico", 220, 0.0, 3500.0, 1.000, 3500.0, 15.91},
        {"TUE — COZINHA: lava-louças", 220, 0.0, 2000.0, 1.000, 2000.0, 9.09},
        {"TUE — COZINHA: air fryer", 127, 0.0, 1500.0, 1.000, 1500.0, 11.81},
        {"TUE — COZINHA: micro-ondas", 127, 0.0, 1500.0, 0.800, 1875.0, 14.76},
        {"TUE — COZINHA: geladeira", 127, 0.0, 500.0, 0.800, 625.0, 4.92}};

    QCOMPARE(workbook.size(), 16);

    double totalInstalledVA = 0.0;
    for (const Expected &entry : workbook) {
        CircuitSummary circuit;
        circuit.configured = true;
        circuit.description = QString::fromUtf8(entry.description);
        circuit.voltage = entry.voltage;
        circuit.phases = 1;
        circuit.powerFactor = entry.powerFactor;
        circuit.efficiency = 1.0;
        circuit.totalApparentPowerVA = entry.apparentVA;
        circuit.totalPowerWatts = entry.activeW;

        const double apparent = ElectricalModel::apparentPowerVA(circuit);
        const double current = ElectricalModel::designCurrentAmps(circuit);
        totalInstalledVA += apparent;

        QVERIFY2(qAbs(apparent - entry.expectedVA) < 0.5,
                 qPrintable(QStringLiteral("%1: S calculado %2 VA, planilha %3 VA")
                                .arg(circuit.description)
                                .arg(apparent, 0, 'f', 2)
                                .arg(entry.expectedVA, 0, 'f', 2)));
        QVERIFY2(qAbs(current - entry.expectedAmps) < 0.01,
                 qPrintable(QStringLiteral("%1: IB calculado %2 A, planilha %3 A")
                                .arg(circuit.description)
                                .arg(current, 0, 'f', 2)
                                .arg(entry.expectedAmps, 0, 'f', 2)));
    }

    // Carga instalada dos três ambientes: 48.960 VA na planilha.
    QVERIFY2(qAbs(totalInstalledVA - 48960.0) < 1.0,
             qPrintable(QStringLiteral("Carga instalada %1 VA, planilha 48960 VA")
                            .arg(totalInstalledVA, 0, 'f', 2)));

    // Os três ambientes do gabarito são reconhecidos pela classificação
    // que a detecção usa: banheiro e cozinha exigem DR de alta
    // sensibilidade, o que a verificação de proteções precisa apontar.
    QCOMPARE(RoomRequirementsAnalyzer::inferCategory(QStringLiteral("BANHO 1")),
             QStringLiteral("BATHROOM"));
    QCOMPARE(RoomRequirementsAnalyzer::inferCategory(QStringLiteral("BANHO 2")),
             QStringLiteral("BATHROOM"));
    QCOMPARE(RoomRequirementsAnalyzer::inferCategory(QStringLiteral("COZINHA")),
             QStringLiteral("SERVICE"));
}

void ElectricalModelTest::automaticConductorSetsIncludeReturns()
{
    CircuitSummary circuit;
    circuit.phases = 1;
    circuit.automaticConductors = true;
    circuit.neutralRequired = true;
    circuit.protectiveEarth = true;

    QCOMPARE(ElectricalModel::conductorSet(circuit), QStringLiteral("F+N+T"));
    QCOMPARE(ElectricalModel::conductorSet(circuit, true), QStringLiteral("F+R+T"));
    QCOMPARE(ElectricalModel::conductorSet(circuit, true, 1),
             QStringLiteral("F+R1+R2+T"));
    QCOMPARE(ElectricalModel::conductorSet(circuit, true, 2),
             QStringLiteral("F+R1+R2+R3+T"));
    QCOMPARE(ElectricalModel::conductorSet(circuit, false, 1),
             QStringLiteral("F+N+R+T"));

    circuit.phases = 2;
    circuit.neutralRequired = true;
    QCOMPARE(ElectricalModel::conductorSet(circuit), QStringLiteral("F+F+T"));
    circuit.neutralRequired = false;
    QCOMPARE(ElectricalModel::conductorSet(circuit), QStringLiteral("F+F+T"));

    circuit.automaticConductors = false;
    circuit.conductors = QStringLiteral("2F+N+T");
    QCOMPARE(ElectricalModel::conductorSet(circuit, false, 1),
             QStringLiteral("2F+N+T+R"));
}

void ElectricalModelTest::phaseBalanceDistributesLargestLoadsFirst()
{
    CircuitSummary c1;
    c1.id = QStringLiteral("C1");
    c1.configured = true;
    c1.phases = 1;
    c1.totalApparentPowerVA = 1000.0;

    CircuitSummary c2 = c1;
    c2.id = QStringLiteral("C2");
    c2.totalApparentPowerVA = 800.0;

    CircuitSummary c3 = c1;
    c3.id = QStringLiteral("C3");
    c3.totalApparentPowerVA = 600.0;

    CircuitSummary c4 = c1;
    c4.id = QStringLiteral("C4");
    c4.phases = 2;
    c4.totalApparentPowerVA = 400.0;

    const PhaseBalanceResult balance =
        ElectricalModel::balancePhases({c4, c3, c2, c1}, 3);

    QCOMPARE(balance.circuitPhases.value(QStringLiteral("C1")), QStringLiteral("A"));
    QCOMPARE(balance.circuitPhases.value(QStringLiteral("C2")), QStringLiteral("B"));
    QCOMPARE(balance.circuitPhases.value(QStringLiteral("C3")), QStringLiteral("C"));
    QCOMPARE(balance.circuitPhases.value(QStringLiteral("C4")), QStringLiteral("BC"));
    QCOMPARE(balance.phaseLoadsVA.value(QStringLiteral("A")), 1000.0);
    QCOMPARE(balance.phaseLoadsVA.value(QStringLiteral("B")), 1000.0);
    QCOMPARE(balance.phaseLoadsVA.value(QStringLiteral("C")), 800.0);
}
void ElectricalModelTest::wiringConnectionsBuildCircuitTrees()
{
    ElectricalPoint light1;
    light1.id = QStringLiteral("l1");
    light1.type = QStringLiteral("LUZ");
    light1.circuit = QStringLiteral("C1");
    light1.x = 1.0;
    light1.y = 0.0;

    ElectricalPoint light2 = light1;
    light2.id = QStringLiteral("l2");
    light2.x = 3.0;

    ElectricalPoint light3 = light1;
    light3.id = QStringLiteral("l3");
    light3.x = 1.0;
    light3.y = 2.0;

    ElectricalPoint switchPoint = light1;
    switchPoint.id = QStringLiteral("s1");
    switchPoint.type = QStringLiteral("INT");
    switchPoint.x = 1.0;
    switchPoint.y = 1.0;

    ElectricalPoint socket = light1;
    socket.id = QStringLiteral("t1");
    socket.type = QStringLiteral("TUG");
    socket.circuit = QStringLiteral("C2");
    socket.x = -2.0;
    socket.y = 0.0;

    const QList<WiringConnection> connections =
        WiringRoutes::build({light1, light2, light3, switchPoint, socket}, 0.0, 0.0);

    QCOMPARE(connections.size(), 5);
    int circuit1Connections = 0;
    int circuit2Connections = 0;
    int returnConnections = 0;
    int returnDistributionEdges = 0;
    QSet<QString> destinations;
    for (const WiringConnection &connection : connections) {
        destinations.insert(connection.toPointId);
        if (connection.circuit == QStringLiteral("C1")) ++circuit1Connections;
        if (connection.circuit == QStringLiteral("C2")) ++circuit2Connections;
        if (!connection.returnGroups.isEmpty()) {
            ++returnDistributionEdges;
            QVERIFY(connection.returnGroups.contains(QStringLiteral("AUTO")));
        }
        if (connection.switchReturn) {
            ++returnConnections;
            QCOMPARE(connection.toPointId, QStringLiteral("s1"));
            QCOMPARE(connection.fromPointId, QStringLiteral("l1"));
        }
    }

    QCOMPARE(circuit1Connections, 4);
    QCOMPARE(circuit2Connections, 1);
    QCOMPARE(returnConnections, 1);
    QVERIFY(returnDistributionEdges >= 1);
    QCOMPARE(destinations.size(), 5);
}

void ElectricalModelTest::multiSectionSwitchConnectsDistinctGroups()
{
    ElectricalPoint kitchenLight;
    kitchenLight.id = QStringLiteral("l1");
    kitchenLight.type = QStringLiteral("LUZ");
    kitchenLight.circuit = QStringLiteral("C1");
    kitchenLight.controlGroup = QStringLiteral("S1");
    kitchenLight.x = 1.0;
    kitchenLight.y = 0.0;

    ElectricalPoint bathroomLight = kitchenLight;
    bathroomLight.id = QStringLiteral("l2");
    bathroomLight.controlGroup = QStringLiteral("S2");
    bathroomLight.x = 3.0;

    ElectricalPoint doubleSwitch = kitchenLight;
    doubleSwitch.id = QStringLiteral("s1");
    doubleSwitch.type = QStringLiteral("INT");
    doubleSwitch.symbolVariant = QStringLiteral("INT_DUPLO");
    doubleSwitch.controlGroup = QStringLiteral("s1, s2");
    doubleSwitch.x = 2.0;
    doubleSwitch.y = 1.0;

    const QList<WiringConnection> connections = WiringRoutes::build(
        {kitchenLight, bathroomLight, doubleSwitch}, 0.0, 0.0);

    int multiSectionConnections = 0;
    for (const WiringConnection &connection : connections) {
        if (connection.conductorRole != WiringConductorRole::SimpleSwitch) continue;
        ++multiSectionConnections;
        QCOMPARE(connection.controlGroup, QStringLiteral("S1/S2"));
        QCOMPARE(connection.returnGroups.size(), 2);
        QVERIFY(connection.returnGroups.contains(QStringLiteral("S1")));
        QVERIFY(connection.returnGroups.contains(QStringLiteral("S2")));
    }

    QCOMPARE(connections.size(), 3);
    QCOMPARE(multiSectionConnections, 1);
}
void ElectricalModelTest::junctionBoxBecomesCircuitHub()
{
    ElectricalPoint junction;
    junction.id = QStringLiteral("box");
    junction.type = QStringLiteral("CX");
    junction.symbolVariant = QStringLiteral("CX_PASSAGEM");
    junction.circuit = QStringLiteral("C1");
    junction.x = 2.0;
    junction.y = 0.0;

    ElectricalPoint light;
    light.id = QStringLiteral("l1");
    light.type = QStringLiteral("LUZ");
    light.circuit = QStringLiteral("C1");
    light.controlGroup = QStringLiteral("S1");
    light.powerWatts = 100.0;
    light.x = 4.0;
    light.y = 0.0;

    ElectricalPoint switchPoint;
    switchPoint.id = QStringLiteral("s1");
    switchPoint.type = QStringLiteral("INT");
    switchPoint.symbolVariant = QStringLiteral("INT_SIMPLES");
    switchPoint.circuit = QStringLiteral("C1");
    switchPoint.controlGroup = QStringLiteral("S1");
    switchPoint.x = 2.0;
    switchPoint.y = 2.0;

    const QList<WiringConnection> connections =
        WiringRoutes::build({junction, light, switchPoint}, 0.0, 0.0);

    QCOMPARE(connections.size(), 3);
    bool boardToBox = false;
    bool boxToLight = false;
    bool boxToSwitch = false;
    for (const WiringConnection &edge : connections) {
        if (edge.fromPointId.isEmpty() &&
            edge.toPointId == QStringLiteral("box")) {
            boardToBox = true;
        }
        if (edge.fromPointId == QStringLiteral("box") &&
            edge.toPointId == QStringLiteral("l1")) {
            boxToLight = true;
            QVERIFY(edge.returnGroups.contains(QStringLiteral("S1")));
        }
        if (edge.fromPointId == QStringLiteral("box") &&
            edge.toPointId == QStringLiteral("s1")) {
            boxToSwitch = true;
            QCOMPARE(edge.conductorRole, WiringConductorRole::SimpleSwitch);
            QCOMPARE(edge.returnGroups, QStringList({QStringLiteral("S1")}));
        }
    }
    QVERIFY(boardToBox);
    QVERIFY(boxToLight);
    QVERIFY(boxToSwitch);

    const QList<CircuitSummary> summaries =
        ElectricalModel::summarize({junction, light}, {});
    QCOMPARE(summaries.size(), 1);
    QCOMPARE(summaries.first().pointCount, 1);
    QCOMPARE(summaries.first().totalPowerWatts, 100.0);
    QVERIFY(!summaries.first().pointTypes.contains(QStringLiteral("CX")));
}

void ElectricalModelTest::manualRouteOverridesOnlyConnectionGeometry()
{
    ElectricalPoint first;
    first.id = QStringLiteral("l1");
    first.type = QStringLiteral("LUZ");
    first.circuit = QStringLiteral("C1");
    first.x = 1.0;
    first.y = 0.0;

    ElectricalPoint second = first;
    second.id = QStringLiteral("l2");
    second.x = 3.0;

    ManualRoute route;
    route.id = QStringLiteral("route-1");
    route.circuit = QStringLiteral("C1");
    route.fromPointId = QStringLiteral("l1");
    route.toPointId = QStringLiteral("l2");
    route.waypoints = {{1.0, 1.0}, {3.0, 1.0}};

    const QList<WiringConnection> automatic =
        WiringRoutes::build({first, second}, 0.0, 0.0);
    const QList<WiringConnection> manual =
        WiringRoutes::build({first, second}, 0.0, 0.0, {route});

    QCOMPARE(manual.size(), automatic.size());
    int overridden = 0;
    for (const WiringConnection &connection : manual) {
        if (connection.manualRouteId != route.id) continue;
        ++overridden;
        QCOMPARE(connection.fromPointId, QStringLiteral("l1"));
        QCOMPARE(connection.toPointId, QStringLiteral("l2"));
        QCOMPARE(connection.conductorRole, WiringConductorRole::Circuit);
        QCOMPARE(connection.waypoints.size(), 2);
        QCOMPARE(connection.waypoints.at(0), QPointF(1.0, 1.0));
        QCOMPARE(connection.waypoints.at(1), QPointF(3.0, 1.0));
    }
    QCOMPARE(overridden, 1);
}

void ElectricalModelTest::wiringKeepsAutomaticPathInsideRoom()
{
    // Ambiente em L: o canto (10,10)-(20,20) está fora do cômodo.
    //
    //  20 +---------+
    //     |         |
    //  10 |    +----+  <- reentrância
    //     |    |
    //   0 +----+
    //     0   10    20
    const QList<QPointF> lShaped = {
        QPointF(0.0, 0.0), QPointF(10.0, 0.0), QPointF(10.0, 10.0),
        QPointF(20.0, 10.0), QPointF(20.0, 20.0), QPointF(0.0, 20.0)};

    ElectricalPoint light;
    light.id = QStringLiteral("l1");
    light.type = QStringLiteral("LUZ");
    light.circuit = QStringLiteral("C1");
    light.x = 18.0;
    light.y = 18.0;

    // QD no braço curto do L; a reta até a luminária corta a reentrância.
    const double boardX = 5.0;
    const double boardY = 2.0;

    const QList<WiringConnection> straight =
        WiringRoutes::build({light}, boardX, boardY);
    QCOMPARE(straight.size(), 1);
    QVERIFY(straight.first().waypoints.isEmpty());

    const QList<WiringConnection> routed =
        WiringRoutes::build({light}, boardX, boardY, {}, {lShaped});
    QCOMPARE(routed.size(), 1);
    const WiringConnection &connection = routed.first();

    // O percurso ganhou pelo menos um desvio e passa pelo canto interno.
    QVERIFY(!connection.waypoints.isEmpty());
    QVERIFY(connection.waypoints.contains(QPointF(10.0, 10.0)));

    // Todo o caminho, extremos incluídos, permanece dentro do ambiente.
    QList<QPointF> path;
    path.append(QPointF(connection.x1, connection.y1));
    path.append(connection.waypoints);
    path.append(QPointF(connection.x2, connection.y2));
    for (int index = 1; index < path.size(); ++index) {
        const QPointF middle(
            (path.at(index - 1).x() + path.at(index).x()) / 2.0,
            (path.at(index - 1).y() + path.at(index).y()) / 2.0);
        QVERIFY2(RoomGeometry::polygonContainsPoint(lShaped, middle),
                 "trecho do percurso saiu do ambiente");
    }

    // O desvio é mais longo que a reta, mas não absurdamente.
    double routedLength = 0.0;
    for (int index = 1; index < path.size(); ++index) {
        routedLength += std::hypot(path.at(index).x() - path.at(index - 1).x(),
                                   path.at(index).y() - path.at(index - 1).y());
    }
    const double directLength = std::hypot(light.x - boardX, light.y - boardY);
    QVERIFY(routedLength > directLength);
    QVERIFY(routedLength < directLength * 1.5);

    // Sala retangular: a reta já serve e nenhum desvio é criado.
    const QList<QPointF> rectangle = {
        QPointF(0.0, 0.0), QPointF(20.0, 0.0),
        QPointF(20.0, 20.0), QPointF(0.0, 20.0)};
    const QList<WiringConnection> inRectangle =
        WiringRoutes::build({light}, boardX, boardY, {}, {rectangle});
    QVERIFY(inRectangle.first().waypoints.isEmpty());

    // Pontos em ambientes diferentes não são roteados: sem contorno comum,
    // o traçado continua reto e o usuário resolve com Traçar eletroduto.
    const QList<QPointF> elsewhere = {
        QPointF(100.0, 100.0), QPointF(110.0, 100.0),
        QPointF(110.0, 110.0), QPointF(100.0, 110.0)};
    const QList<WiringConnection> unrelated =
        WiringRoutes::build({light}, boardX, boardY, {}, {elsewhere});
    QVERIFY(unrelated.first().waypoints.isEmpty());

    // Percurso manual tem precedência sobre o automático.
    ManualRoute manual;
    manual.id = QStringLiteral("r1");
    manual.circuit = QStringLiteral("C1");
    manual.fromPointId = QString();
    manual.toPointId = light.id;
    manual.waypoints = {RouteVertex{1.0, 19.0}};
    const QList<WiringConnection> manualWins =
        WiringRoutes::build({light}, boardX, boardY, {manual}, {lShaped});
    QCOMPARE(manualWins.first().manualRouteId, QStringLiteral("r1"));
    QCOMPARE(manualWins.first().waypoints,
             QList<QPointF>({QPointF(1.0, 19.0)}));
}

void ElectricalModelTest::wiringConnectsEachCircuitToItsBoard()
{
    // Dois circuitos com pontos próximos entre si, mas quadros distantes:
    // o que decide o traçado é o quadro do circuito, não a proximidade.
    ElectricalPoint first;
    first.id = QStringLiteral("p1");
    first.type = QStringLiteral("TUG");
    first.circuit = QStringLiteral("C1");
    first.x = 10.0;
    first.y = 0.0;

    ElectricalPoint second = first;
    second.id = QStringLiteral("p2");
    second.circuit = QStringLiteral("C2");
    second.x = 12.0;
    second.y = 0.0;

    // C1 liga no quadro da origem (0,0); C2 no quadro em (100,100).
    QMap<QString, QPointF> boardByCircuit;
    boardByCircuit.insert(QStringLiteral("C1"), QPointF(0.0, 0.0));
    boardByCircuit.insert(QStringLiteral("C2"), QPointF(100.0, 100.0));

    const QList<WiringConnection> connections = WiringRoutes::build(
        {first, second}, 0.0, 0.0, {}, {}, boardByCircuit);
    QCOMPARE(connections.size(), 2);

    const WiringConnection *toFirst = nullptr;
    const WiringConnection *toSecond = nullptr;
    for (const WiringConnection &connection : connections) {
        if (connection.toPointId == first.id) toFirst = &connection;
        if (connection.toPointId == second.id) toSecond = &connection;
    }
    QVERIFY(toFirst);
    QVERIFY(toSecond);

    // Cada trecho parte do quadro do seu circuito.
    QCOMPARE(toFirst->x1, 0.0);
    QCOMPARE(toFirst->y1, 0.0);
    QCOMPARE(toSecond->x1, 100.0);
    QCOMPARE(toSecond->y1, 100.0);

    // Sem o mapa, os dois voltam a partir do quadro único informado.
    const QList<WiringConnection> single =
        WiringRoutes::build({first, second}, 0.0, 0.0);
    for (const WiringConnection &connection : single) {
        QCOMPARE(connection.x1, 0.0);
        QCOMPARE(connection.y1, 0.0);
    }

    // Circuito ausente do mapa cai no quadro informado.
    QMap<QString, QPointF> partial;
    partial.insert(QStringLiteral("C2"), QPointF(100.0, 100.0));
    const QList<WiringConnection> mixed = WiringRoutes::build(
        {first, second}, 5.0, 5.0, {}, {}, partial);
    for (const WiringConnection &connection : mixed) {
        if (connection.toPointId == first.id) {
            QCOMPARE(connection.x1, 5.0);
            QCOMPARE(connection.y1, 5.0);
        } else {
            QCOMPARE(connection.x1, 100.0);
        }
    }
}

void ElectricalModelTest::wiringPlanStartsCircuitsAtTheirBoardsInsideRooms()
{
    // O QD1 fica na origem e o QD2, alimentado por ele, dentro de um
    // ambiente em L. O QD3 ainda não foi posicionado na planta. O marcador
    // da fiação, em (-3,-3), faz as vezes do quadro que não tem posição.
    //
    //  20 +---------+
    //     |      L1 |
    //  10 |    +----+  <- reentrância
    //     | QD2|
    //   0 +----+
    //    100  110   120
    BoardConfig mainBoard;
    mainBoard.id = QStringLiteral("QD1");
    mainBoard.planPlaced = true;

    BoardConfig subBoard = mainBoard;
    subBoard.id = QStringLiteral("QD2");
    subBoard.supplierId = QStringLiteral("QD1");
    subBoard.planX = 105.0;
    subBoard.planY = 2.0;

    BoardConfig unplacedBoard = subBoard;
    unplacedBoard.id = QStringLiteral("QD3");
    unplacedBoard.planPlaced = false;

    const QList<BoardConfig> boards = {mainBoard, subBoard, unplacedBoard};
    const QPointF marker(-3.0, -3.0);
    const QList<QPointF> lShaped = {
        QPointF(100.0, 0.0), QPointF(110.0, 0.0), QPointF(110.0, 10.0),
        QPointF(120.0, 10.0), QPointF(120.0, 20.0), QPointF(100.0, 20.0)};

    ElectricalPoint socket;
    socket.id = QStringLiteral("t1");
    socket.type = QStringLiteral("TUG");
    socket.circuit = QStringLiteral("C1");
    socket.x = 3.0;
    socket.y = 4.0;

    ElectricalPoint light = socket;
    light.id = QStringLiteral("l1");
    light.type = QStringLiteral("LUZ");
    light.circuit = QStringLiteral("C2");
    light.x = 118.0;
    light.y = 18.0;

    ElectricalPoint equipment = socket;
    equipment.id = QStringLiteral("e1");
    equipment.type = QStringLiteral("EQUIP");
    equipment.circuit = QStringLiteral("C3");
    equipment.x = 50.0;
    equipment.y = 50.0;

    // C1 não declara quadro e fica no principal.
    CircuitConfig first;
    first.id = QStringLiteral("C1");
    CircuitConfig second;
    second.id = QStringLiteral("C2");
    second.boardId = QStringLiteral("QD2");
    CircuitConfig third;
    third.id = QStringLiteral("C3");
    third.boardId = QStringLiteral("QD3");

    const QList<ElectricalPoint> points = {socket, light, equipment};
    const QList<CircuitSummary> circuits =
        ElectricalModel::summarize(points, {first, second, third});

    // O quadro de cada circuito, que Excluir eletroduto também mostra.
    const QMap<QString, QString> owners =
        WiringPlan::boardIdByCircuit(boards, circuits);
    QCOMPARE(owners.value(QStringLiteral("C1")), QStringLiteral("QD1"));
    QCOMPARE(owners.value(QStringLiteral("C2")), QStringLiteral("QD2"));
    QCOMPARE(owners.value(QStringLiteral("C3")), QStringLiteral("QD3"));

    // Um símbolo por quadro posicionado; sem nenhum, o marcador.
    const QList<BoardSymbol> symbols = WiringPlan::boardSymbols(boards, marker);
    QCOMPARE(symbols.size(), 2);
    QCOMPARE(symbols.at(0).position, QPointF(0.0, 0.0));
    QCOMPARE(symbols.at(0).boardId, QStringLiteral("QD1"));
    QCOMPARE(symbols.at(1).position, QPointF(105.0, 2.0));
    QCOMPARE(symbols.at(1).boardId, QStringLiteral("QD2"));
    const QList<BoardSymbol> markerOnly =
        WiringPlan::boardSymbols({unplacedBoard}, marker);
    QCOMPARE(markerOnly.size(), 1);
    QCOMPARE(markerOnly.first().position, marker);
    QVERIFY(markerOnly.first().boardId.isEmpty());

    const QList<WiringConnection> connections = WiringPlan::connections(
        points, circuits, boards, marker, {}, {lShaped});
    QCOMPARE(connections.size(), 3);
    QMap<QString, WiringConnection> byPoint;
    for (const WiringConnection &connection : connections) {
        QVERIFY(connection.fromPointId.isEmpty());
        byPoint.insert(connection.toPointId, connection);
    }

    const WiringConnection toSocket = byPoint.value(socket.id);
    QCOMPARE(QPointF(toSocket.x1, toSocket.y1), QPointF(0.0, 0.0));
    QVERIFY(toSocket.waypoints.isEmpty());

    // C2 sai do QD2 e contorna a reentrância por dentro do ambiente.
    const WiringConnection toLight = byPoint.value(light.id);
    QCOMPARE(QPointF(toLight.x1, toLight.y1), QPointF(105.0, 2.0));
    QCOMPARE(toLight.waypoints, QList<QPointF>({QPointF(110.0, 10.0)}));

    const WiringConnection toEquipment = byPoint.value(equipment.id);
    QCOMPARE(QPointF(toEquipment.x1, toEquipment.y1), marker);

    // É esse percurso que as análises medem: do QD2 ao canto interno e
    // dele à luminária, e não a reta de mais de cem unidades que sai do
    // marcador do quadro principal.
    QList<QPointF> path;
    path.append(QPointF(toLight.x1, toLight.y1));
    path.append(toLight.waypoints);
    path.append(QPointF(toLight.x2, toLight.y2));
    double length = 0.0;
    for (int index = 1; index < path.size(); ++index) {
        length += std::hypot(path.at(index).x() - path.at(index - 1).x(),
                             path.at(index).y() - path.at(index - 1).y());
    }
    QVERIFY(std::abs(length - (std::hypot(5.0, 8.0) + std::hypot(8.0, 8.0))) <
            1.0e-9);

    // O percurso manual continua valendo sobre o trecho que sai do QD2.
    ManualRoute manual;
    manual.id = QStringLiteral("r1");
    manual.circuit = QStringLiteral("C2");
    manual.toPointId = light.id;
    manual.waypoints = {RouteVertex{101.0, 19.0}};
    bool manualApplied = false;
    for (const WiringConnection &connection : WiringPlan::connections(
             points, circuits, boards, marker, {manual}, {lShaped})) {
        if (connection.toPointId != light.id) continue;
        QCOMPARE(connection.manualRouteId, manual.id);
        QCOMPARE(connection.waypoints, QList<QPointF>({QPointF(101.0, 19.0)}));
        QCOMPARE(QPointF(connection.x1, connection.y1), QPointF(105.0, 2.0));
        manualApplied = true;
    }
    QVERIFY(manualApplied);

    // Sem quadros cadastrados, todos os circuitos saem do marcador.
    QVERIFY(WiringPlan::boardPositionByCircuit({}, circuits, marker).isEmpty());
    for (const WiringConnection &connection :
         WiringPlan::connections(points, circuits, {}, marker)) {
        QCOMPARE(QPointF(connection.x1, connection.y1), marker);
    }
}

void ElectricalModelTest::manualRouteEndpointsTellBoardsApart()
{
    // Todo trecho que sai de um quadro tem origem vazia; o que diz de qual
    // quadro ele sai é o símbolo clicado. O QD1 fica na origem e o QD2 a
    // cem unidades, e cada um alimenta tomadas perto de si.
    BoardConfig mainBoard;
    mainBoard.id = QStringLiteral("QD1");
    mainBoard.planPlaced = true;

    BoardConfig subBoard = mainBoard;
    subBoard.id = QStringLiteral("QD2");
    subBoard.supplierId = QStringLiteral("QD1");
    subBoard.planX = 100.0;

    ElectricalPoint mainSocket;
    mainSocket.id = QStringLiteral("t1");
    mainSocket.type = QStringLiteral("TUG");
    mainSocket.circuit = QStringLiteral("C1");
    mainSocket.x = 10.0;

    ElectricalPoint subSocket = mainSocket;
    subSocket.id = QStringLiteral("t2");
    subSocket.circuit = QStringLiteral("C2");
    subSocket.x = 90.0;

    ElectricalPoint nextSocket = subSocket;
    nextSocket.id = QStringLiteral("t3");
    nextSocket.x = 80.0;

    CircuitConfig first;
    first.id = QStringLiteral("C1");
    CircuitConfig second;
    second.id = QStringLiteral("C2");
    second.boardId = QStringLiteral("QD2");

    const QList<ElectricalPoint> points = {mainSocket, subSocket, nextSocket};
    const QList<BoardConfig> boards = {mainBoard, subBoard};
    const QList<WiringConnection> connections = WiringPlan::connections(
        points, ElectricalModel::summarize(points, {first, second}), boards,
        QPointF(0.0, 0.0));

    const QList<BoardSymbol> symbols =
        WiringPlan::boardSymbols(boards, QPointF(0.0, 0.0));
    QCOMPARE(symbols.size(), 2);
    const QPointF mainSymbol = symbols.at(0).position;
    const QPointF subSymbol = symbols.at(1).position;
    QCOMPARE(subSymbol, QPointF(100.0, 0.0));

    // Do símbolo do QD2 até a tomada vizinha: o trecho de C2 que sai dele.
    const QPointF subSocketAt(subSocket.x, subSocket.y);
    bool reversed = true;
    const int fromSub = WiringPlan::findConnection(
        connections, QString(), subSymbol, subSocket.id, subSocketAt, &reversed);
    QVERIFY(fromSub >= 0);
    QVERIFY(!reversed);
    QCOMPARE(connections.at(fromSub).circuit, QStringLiteral("C2"));
    QVERIFY(connections.at(fromSub).fromPointId.isEmpty());

    // Clicando primeiro na tomada, a mesma ligação, no sentido inverso.
    QCOMPARE(WiringPlan::findConnection(connections, subSocket.id, subSocketAt,
                                        QString(), subSymbol, &reversed),
             fromSub);
    QVERIFY(reversed);

    // O símbolo do QD1 não alimenta C2, embora a origem também seja vazia.
    QCOMPARE(WiringPlan::findConnection(connections, QString(), mainSymbol,
                                        subSocket.id, subSocketAt),
             -1);
    QVERIFY(WiringPlan::findConnection(
                connections, QString(), mainSymbol, mainSocket.id,
                QPointF(mainSocket.x, mainSocket.y)) >= 0);

    // Entre pontos vale o identificador, e entre dois quadros não há trecho.
    QVERIFY(WiringPlan::findConnection(connections, subSocket.id, QPointF(),
                                       nextSocket.id, QPointF()) >= 0);
    QCOMPARE(WiringPlan::findConnection(connections, QString(), mainSymbol,
                                        QString(), subSymbol),
             -1);
}

void ElectricalModelTest::wiringDrawingFollowsAutomaticDetour()
{
    // A planta tem um ambiente em L desenhado como polilinha fechada. O QD2
    // fica no braço curto e a luminária do C2 no outro, e a reta entre os
    // dois atravessa a reentrância.
    FakeDocument document;
    document.addClosedPolyline(
        ElectricalModel::roomContoursLayer(),
        {QPointF(100.0, 0.0), QPointF(110.0, 0.0), QPointF(110.0, 10.0),
         QPointF(120.0, 10.0), QPointF(120.0, 20.0), QPointF(100.0, 20.0)});

    BoardConfig mainBoard;
    mainBoard.id = QStringLiteral("QD1");
    mainBoard.planPlaced = true;

    BoardConfig subBoard = mainBoard;
    subBoard.id = QStringLiteral("QD2");
    subBoard.supplierId = QStringLiteral("QD1");
    subBoard.planX = 105.0;
    subBoard.planY = 2.0;

    ElectricalPoint light;
    light.id = QStringLiteral("l1");
    light.type = QStringLiteral("LUZ");
    light.circuit = QStringLiteral("C2");
    light.x = 118.0;
    light.y = 18.0;

    CircuitConfig circuit;
    circuit.id = QStringLiteral("C2");
    circuit.boardId = QStringLiteral("QD2");

    // Marcador da fiação na origem, com a unidade padrão.
    ElectricalProjectData project;
    project.points = {light};
    project.circuits = {circuit};
    project.boards = {mainBoard, subBoard};
    project.hasDiagram = true;

    DrawingService::drawWiringPlan(&document, project);

    // As análises medem o trecho do QD2 à luminária pelo canto interno.
    const QList<WiringConnection> measured =
        DrawingService::wiringConnections(&document, project);
    QCOMPARE(measured.size(), 1);
    QCOMPARE(QPointF(measured.first().x1, measured.first().y1),
             QPointF(105.0, 2.0));
    QCOMPARE(measured.first().waypoints,
             QList<QPointF>({QPointF(110.0, 10.0)}));

    // O desenho passa pelo mesmo canto, em vez da curva direta que
    // atravessava a parede. Os contornos fechados da fiação são os QD.
    int throughCorner = 0;
    QList<QPointF> symbolCenters;
    for (const FakeDocument::Lines &lines : document.drawn) {
        if (lines.layer != ElectricalModel::diagramLayer()) continue;
        if (lines.closed) {
            QPointF center;
            for (const QPointF &corner : lines.points) center += corner;
            symbolCenters.append(center / lines.points.size());
        } else if (lines.points.contains(QPointF(110.0, 10.0))) {
            ++throughCorner;
        }
    }
    QCOMPARE(throughCorner, 1);
    QCOMPARE(symbolCenters,
             QList<QPointF>({QPointF(0.0, 0.0), QPointF(105.0, 2.0)}));
}

void ElectricalModelTest::wallOptionsPersistWithLegacyCompatibility()
{
    DiagramConfig original;
    original.walls.layer = QStringLiteral("ARQ — Paredes");
    original.walls.drawingUnitToMeters = 0.01;
    original.walls.minimumThicknessMeters = 0.12;
    original.walls.maximumThicknessMeters = 0.25;
    original.walls.maximumPointDistanceMeters = 0.40;
    original.walls.allowCeiling = true;
    original.walls.preference = RoutingPreference::PreferWalls;
    DiagramConfig decoded;
    QString kind;
    QVERIFY(ElectricalModel::decodeMarker(ElectricalModel::encodeDiagram(original),
                                          &kind, nullptr, nullptr, &decoded));
    QCOMPARE(decoded.walls.layer, original.walls.layer);
    QCOMPARE(decoded.walls.drawingUnitToMeters, 0.01);
    QCOMPARE(decoded.walls.minimumThicknessMeters, 0.12);
    QCOMPARE(decoded.walls.maximumThicknessMeters, 0.25);
    QCOMPARE(decoded.walls.maximumPointDistanceMeters, 0.40);
    QVERIFY(decoded.walls.allowCeiling);
    QVERIFY(decoded.walls.automaticLimits);
    QCOMPARE(decoded.walls.preference, RoutingPreference::PreferWalls);
    FakeDocument document;
    DrawingService::saveDiagramMarker(&document, original);
    const auto project = DrawingService::readProject(&document);
    QVERIFY(project.hasDiagram);
    QCOMPARE(project.diagram.walls.layer, original.walls.layer);
    QCOMPARE(project.diagram.walls.drawingUnitToMeters, 0.01);
    QVERIFY(project.diagram.walls.allowCeiling);
    QCOMPARE(project.diagram.walls.preference, RoutingPreference::PreferWalls);
    QVERIFY(project.diagram.walls.automaticLimits);
    original.walls.automaticLimits = false;
    QVERIFY(ElectricalModel::decodeMarker(ElectricalModel::encodeDiagram(original),
                                          &kind, nullptr, nullptr, &decoded));
    QVERIFY(!decoded.walls.automaticLimits);
    QCOMPARE(decoded.walls.maximumPointDistanceMeters, 0.40);
    const QByteArray oldJson = R"({"schema":1,"kind":"diagram","x":2,"y":3,"unit":0.2,"revision":1})";
    const QString oldMarker = QStringLiteral("ELECTRICAD1:") +
        QString::fromLatin1(oldJson.toBase64(QByteArray::Base64UrlEncoding));
    QVERIFY(ElectricalModel::decodeMarker(oldMarker, &kind, nullptr, nullptr, &decoded));
    QVERIFY(decoded.walls.layer.isEmpty());
    QVERIFY(!decoded.walls.allowCeiling);
    QVERIFY(!decoded.walls.automaticLimits);
    QCOMPARE(decoded.x, 2.0);
    QCOMPARE(decoded.walls.drawingUnitToMeters, 1.0);
}

void ElectricalModelTest::automaticWallLimitsAdaptToGeometryAndUnits()
{
    for (double unit : {1.0, 0.01, 0.001}) {
        for (double width : {0.10, 0.15, 0.25}) {
            const QList<WallSegment> faces = {
                {QPointF(0, 0), QPointF(10 / unit, 0)},
                {QPointF(10 / unit, width / unit), QPointF(0, width / unit)},
                // Detalhe isolado mais largo não deve controlar toda a planta.
                {QPointF(0, 4 / unit), QPointF(2 / unit, 4 / unit)},
                {QPointF(0, 4.5 / unit), QPointF(2 / unit, 4.5 / unit)}};
            WallRoutingRules rules;
            rules.layer = QStringLiteral("PAREDES");
            rules.drawingUnitToMeters = unit;
            // Os valores manuais são irrelevantes quando a estimativa está ativa.
            rules.minimumThicknessMeters = 1.0;
            rules.maximumThicknessMeters = 0.0;
            rules.maximumPointDistanceMeters = std::numeric_limits<double>::infinity();
            const auto effective = WallRouting::resolvedRules(faces, rules);
            QVERIFY(std::abs(effective.minimumThicknessMeters - width * 0.1) < 1e-8);
            QVERIFY(std::abs(effective.maximumThicknessMeters - width * 2.0) < 1e-8);
            QVERIFY(std::abs(effective.maximumPointDistanceMeters - std::min(0.6, width * 3.0)) < 1e-8);
            QList<WallSegment> reversed = faces;
            std::reverse(reversed.begin(), reversed.end());
            for (auto &face : reversed) std::swap(face.start, face.end);
            const auto again = WallRouting::resolvedRules(reversed, rules);
            QVERIFY(std::abs(again.maximumThicknessMeters - effective.maximumThicknessMeters) < 1e-8);
            rules.automaticLimits = false;
            const auto manual = WallRouting::resolvedRules(faces, rules);
            QCOMPARE(manual.minimumThicknessMeters, 1.0);
            QCOMPARE(manual.maximumThicknessMeters, 0.0);
        }
    }
    WallRoutingRules rules;
    rules.layer = QStringLiteral("PAREDES");
    // Sem pares plausíveis, não usa a largura de um cômodo de 4 m como parede.
    const QList<WallSegment> room = {
        {QPointF(0, 0), QPointF(20, 0)}, {QPointF(0, 4), QPointF(20, 4)}};
    const auto fallback = WallRouting::resolvedRules(room, rules);
    QCOMPARE(fallback.maximumThicknessMeters, 0.30);
    QVERIFY(WallRouting::centerlines(room, fallback.maximumThicknessMeters,
                                     fallback.minimumThicknessMeters).isEmpty());
    const auto empty = WallRouting::resolvedRules({}, rules);
    QVERIFY(std::isfinite(empty.maximumPointDistanceMeters));
    QVERIFY(empty.maximumPointDistanceMeters > 0.0);
}

void ElectricalModelTest::automaticWallLimitsKeepDistantPointsOnCeiling()
{
    for (double unit : {1.0, 0.01, 0.001}) {
        const QList<WallSegment> faces = {
            {QPointF(0, 0), QPointF(6 / unit, 0)},
            {QPointF(0, 0.15 / unit), QPointF(6 / unit, 0.15 / unit)}};
        WallRoutingRules rules;
        rules.layer = QStringLiteral("PAREDES");
        rules.drawingUnitToMeters = unit;
        rules.allowCeiling = true;
        ElectricalPoint socket;
        socket.id = QStringLiteral("T1"); socket.circuit = QStringLiteral("C1");
        socket.type = QStringLiteral("TUG");
        socket.x = 5 / unit; socket.y = -0.325 / unit; // 40 cm do eixo.
        auto edges = WiringRoutes::build({socket}, 1 / unit, 0.075 / unit, {}, {}, {}, faces, rules);
        QVERIFY(edges.first().wallRouted);
        QVERIFY(!edges.first().ceilingSegments.contains(true));
        // Uma tomada distante não é puxada para uma parede através do cômodo.
        socket.y = 3 / unit;
        edges = WiringRoutes::build({socket}, 1 / unit, 0.075 / unit, {}, {}, {}, faces, rules);
        QVERIFY(edges.first().automaticRoute);
        QVERIFY(edges.first().ceilingSegments.contains(true));
        QVERIFY(edges.first().wallWarning.isEmpty());
        // No modo manual continua valendo a aproximação informada (30 cm).
        rules.automaticLimits = false;
        rules.allowCeiling = false;
        socket.y = -0.325 / unit;
        edges = WiringRoutes::build({socket}, 1 / unit, 0.075 / unit, {}, {}, {}, faces, rules);
        QVERIFY(!edges.first().wallRouted);
        QVERIFY(!edges.first().wallWarning.isEmpty());
    }
}

void ElectricalModelTest::wallsReadOnlySelectedStraightGeometry()
{
    FakeDocument document;
    document.addPlanLine(QStringLiteral("PAREDES"), QPointF(0, 0), QPointF(5, 0));
    document.addPlanLine(QStringLiteral("MÓVEIS"), QPointF(0, 0.15), QPointF(5, 0.15));
    document.addClosedPolyline(QStringLiteral("PAREDES"),
        {QPointF(0, 2), QPointF(5, 2), QPointF(5, 2.2), QPointF(0, 2.2)});
    document.addOpenPolyline(QStringLiteral("PAREDES"),
        {Plug_VertexData(QPointF(0, 4), 1.0), Plug_VertexData(QPointF(1, 4), 0.0),
         Plug_VertexData(QPointF(5, 4), 0.0)});
    document.addPlanLine(ElectricalModel::diagramLayer(), QPointF(), QPointF(7, 0));
    const auto faces = DrawingService::readWallSegments(&document, QStringLiteral("PAREDES"));
    QCOMPARE(faces.size(), 6); // Uma linha, quatro lados e um segmento sem arco.
    const auto layers = DrawingService::readWallLayers(&document);
    QVERIFY(layers.contains(QStringLiteral("PAREDES")));
    QVERIFY(layers.contains(QStringLiteral("MÓVEIS")));
    QVERIFY(!layers.contains(ElectricalModel::diagramLayer()));
    QVERIFY(DrawingService::readWallSegments(&document, ElectricalModel::diagramLayer()).isEmpty());
    QVERIFY(DrawingService::readWallSegments(&document, QStringLiteral("INEXISTENTE")).isEmpty());
    QCOMPARE(WallRouting::centerlines(faces, 0.30, 0.08).size(), 1);
}

void ElectricalModelTest::wallPathsFollowCornersAndKeepOpenings()
{
    const QList<WallSegment> faces = {
        {QPointF(0, 0), QPointF(4.2, 0)}, {QPointF(4.2, 0.2), QPointF(0, 0.2)},
        {QPointF(4, 0), QPointF(4, 3.2)}, {QPointF(4.2, 3.2), QPointF(4.2, 0)}};
    const auto axes = WallRouting::centerlines(faces, 0.30, 0.08);
    QCOMPARE(axes.size(), 2);
    QList<QPointF> path;
    QVERIFY(WallRouting::route(axes, QPointF(1, 0), QPointF(4.2, 2.5), 0.30, &path, 0.30));
    QVERIFY(path.contains(QPointF(4.1, 0.1)));
    QVERIFY(!WallRouting::route(axes, QPointF(1, 2), QPointF(4.2, 2.5), 0.30, &path, 0.30));
    const QList<WallSegment> opening = {
        {QPointF(0, 0.1), QPointF(2, 0.1)}, {QPointF(2.8, 0.1), QPointF(5, 0.1)}};
    QVERIFY(!WallRouting::route(opening, QPointF(1, 0), QPointF(4, 0), 0.30, &path, 0.30));
    const QList<WallSegment> overlapping = {
        {QPointF(0, 0.1), QPointF(3, 0.1)}, {QPointF(2, 0.1), QPointF(5, 0.1)}};
    QVERIFY(WallRouting::route(overlapping, QPointF(1, 0), QPointF(4, 0), 0.30, &path, 0.30));
    // O mesmo reconhecimento funciona em paredes inclinadas.
    const double diagonal = std::sqrt(0.5);
    const auto rotate = [diagonal](QPointF point) {
        return QPointF((point.x() - point.y()) * diagonal,
                       (point.x() + point.y()) * diagonal);
    };
    QList<WallSegment> angled;
    for (const auto &face : faces) angled.append({rotate(face.start), rotate(face.end)});
    const auto angledAxes = WallRouting::centerlines(angled, 0.30, 0.08);
    QCOMPARE(angledAxes.size(), 2);
    QVERIFY(WallRouting::route(angledAxes, rotate(QPointF(1, 0)), rotate(QPointF(4.2, 2.5)),
                              0.30, &path, 0.30));
}

void ElectricalModelTest::wallPathsJoinUnevenFacesAtCorners()
{
    // Canto recortado: a face interna da parede vertical termina 10 cm
    // antes da externa. A parede horizontal continua pelo lado do cômodo.
    const QList<WallSegment> faces = {
        {QPointF(0, 0), QPointF(0, 3.30)}, {QPointF(0.15, 0.15), QPointF(0.15, 3.20)},
        {QPointF(-5.05, 3.45), QPointF(0.254, 3.45)},
        {QPointF(-3.75, 3.30), QPointF(0, 3.30)},
        {QPointF(0, 0), QPointF(2.33, 0)}, {QPointF(0.15, 0.15), QPointF(2.33, 0.15)}};
    for (double scale : {1.0, 100.0, 1000.0}) {
        QList<WallSegment> scaled;
        for (const auto &face : faces) scaled.append({face.start * scale, face.end * scale});
        auto axes = WallRouting::centerlines(scaled, 0.30 * scale, 0.08 * scale);
        QCOMPARE(axes.size(), 3);
        QList<QPointF> path;
        const QPointF start = QPointF(1.48, -0.027) * scale;
        const QPointF end = QPointF(-1.69, 2.976) * scale;
        // A tomada está a 39,9 cm do eixo: não pode burlar o limite de 30 cm.
        QVERIFY(!WallRouting::route(axes, start, end, 0.30 * scale, &path, 0.30 * scale));
        QVERIFY(WallRouting::route(axes, start, end, 0.30 * scale, &path, 0.45 * scale));
        QVERIFY(path.contains(QPointF(0.075, 3.375) * scale));
        QVERIFY(path.contains(QPointF(0.075, 0.075) * scale));
        // A ordem das faces e o sentido de desenho não alteram a união.
        std::reverse(scaled.begin(), scaled.end());
        for (auto &face : scaled) std::swap(face.start, face.end);
        axes = WallRouting::centerlines(scaled, 0.30 * scale, 0.08 * scale);
        QVERIFY(WallRouting::route(axes, end, start, 0.30 * scale, &path, 0.45 * scale));
        QVERIFY(path.contains(QPointF(0.075, 3.375) * scale));
    }
    // Faces recortadas perto de uma abertura não autorizam fechá-la.
    const QList<WallSegment> opening = {
        {QPointF(0, 0), QPointF(2.10, 0)}, {QPointF(0, 0.15), QPointF(2, 0.15)},
        {QPointF(2.80, 0), QPointF(5, 0)}, {QPointF(2.90, 0.15), QPointF(5, 0.15)}};
    QList<QPointF> path;
    QVERIFY(!WallRouting::route(WallRouting::centerlines(opening, 0.30, 0.08),
                               QPointF(1, 0), QPointF(4, 0), 0.30, &path, 0.45));
}

void ElectricalModelTest::wallWiringPreservesManualAndCeilingConnections()
{
    const QList<WallSegment> faces = {
        {QPointF(0, 0), QPointF(5, 0)}, {QPointF(0, 0.2), QPointF(5, 0.2)}};
    WallRoutingRules rules;
    rules.layer = QStringLiteral("PAREDES");
    ElectricalPoint socket;
    socket.id = QStringLiteral("T1");
    socket.type = QStringLiteral("TUG");
    socket.circuit = QStringLiteral("C1");
    socket.x = 4;
    ManualRoute manual;
    manual.id = QStringLiteral("manual");
    manual.circuit = socket.circuit;
    manual.toPointId = socket.id;
    manual.waypoints = {{2, 3}};
    auto edges = WiringRoutes::build({socket}, 1, 0, {manual}, {}, {}, faces, rules);
    QCOMPARE(edges.size(), 1);
    QCOMPARE(edges.first().waypoints, QList<QPointF>({QPointF(2, 3)}));
    QCOMPARE(edges.first().manualRouteId, manual.id);
    QVERIFY(!edges.first().wallRouted);
    QVERIFY(edges.first().wallWarning.isEmpty());

    ElectricalPoint light = socket;
    light.id = QStringLiteral("L1");
    light.type = QStringLiteral("LUZ");
    light.symbolVariant = QStringLiteral("LUZ_TETO");
    light.controlGroup = QStringLiteral("S1");
    light.x = 2;
    light.y = 2;
    ElectricalPoint switchPoint = socket;
    switchPoint.id = QStringLiteral("S1");
    switchPoint.type = QStringLiteral("INT");
    switchPoint.symbolVariant = QStringLiteral("INT_SIMPLES");
    switchPoint.controlGroup = QStringLiteral("S1");
    edges = WiringRoutes::build({light, switchPoint}, 1, 0, {}, {}, {}, faces, rules);
    QCOMPARE(edges.size(), 2);
    bool foundReturn = false;
    for (const auto &edge : edges) {
        QVERIFY(edge.wallRouted);
        QVERIFY(edge.waypoints.contains(QPointF(2, 0.1)));
        QVERIFY(edge.wallWarning.isEmpty());
        if (edge.toPointId == switchPoint.id) {
            foundReturn = true;
            QCOMPARE(edge.conductorRole, WiringConductorRole::SimpleSwitch);
            QVERIFY(edge.returnGroups.contains(QStringLiteral("S1")));
        }
    }
    QVERIFY(foundReturn);

    // A prioridade manual também vale para luminárias, e tomadas de piso
    // continuam fora do roteamento pelas paredes.
    manual.toPointId = light.id;
    edges = WiringRoutes::build({light}, 1, 0, {manual}, {}, {}, faces, rules);
    QCOMPARE(edges.first().manualRouteId, manual.id);
    QCOMPARE(edges.first().waypoints, QList<QPointF>({QPointF(2, 3)}));
    QVERIFY(!edges.first().wallRouted);
    socket.symbolVariant = QStringLiteral("TUG_PISO");
    edges = WiringRoutes::build({socket}, 1, 0, {}, {}, {}, faces, rules);
    QVERIFY(!edges.first().wallRouted);
    QVERIFY(edges.first().wallWarning.isEmpty());

    // Luzes de teto não podem mais falhar silenciosamente se faltam paredes.
    edges = WiringRoutes::build({light}, 1, 0, {}, {}, {}, {}, rules);
    QVERIFY(!edges.first().wallRouted);
    QVERIFY(!edges.first().wallWarning.isEmpty());
    // Arandelas respeitam a distância máxima dos pontos de parede.
    light.symbolVariant = QStringLiteral("LUZ_PAREDE");
    edges = WiringRoutes::build({light}, 1, 0, {}, {}, {}, faces, rules);
    QVERIFY(!edges.first().wallRouted);
    QVERIFY(!edges.first().wallWarning.isEmpty());
}

void ElectricalModelTest::wallCeilingBranchesUseReachableVisibleWalls()
{
    for (double scale : {1.0, 100.0, 1000.0}) {
        // A parede mais próxima da luminária é isolada. Há outra parede
        // visível, ligada ao quadro, que pode receber o ramal de teto.
        QList<WallSegment> axes = {
            {QPointF(0, 0), QPointF(6, 0)}, {QPointF(6, 0), QPointF(6, 4)},
            {QPointF(1, 3.5), QPointF(3, 3.5)}};
        for (auto &axis : axes) { axis.start *= scale; axis.end *= scale; }
        QList<QPointF> path;
        QVERIFY(WallRouting::route(axes, QPointF(6, 1) * scale, QPointF(2, 3) * scale,
                                  0.30 * scale, &path, 0.30 * scale, false, true));
        QCOMPARE(path, QList<QPointF>({QPointF(6, 3) * scale}));
        QList<QPointF> reverse;
        QVERIFY(WallRouting::route(axes, QPointF(2, 3) * scale, QPointF(6, 1) * scale,
                                  0.30 * scale, &reverse, 0.30 * scale, true, false));
        QCOMPARE(reverse, path);
        // Liberar o ramal de teto não libera um quadro afastado da parede.
        QVERIFY(!WallRouting::route(axes, QPointF(3, 1) * scale, QPointF(2, 3) * scale,
                                   0.30 * scale, &path, 0.30 * scale, false, true));
    }
    QList<QPointF> path;
    const QList<WallSegment> hiddenWall = {
        {QPointF(6, 0), QPointF(6, 4)}, {QPointF(4, 0), QPointF(4, 4)}};
    // O ramal não pode cruzar a parede de x=4 para alcançar a de x=6.
    QVERIFY(!WallRouting::route(hiddenWall, QPointF(6, 1), QPointF(2, 3),
                               0.30, &path, 0.30, false, true));
    const QList<WallSegment> room = {
        {QPointF(0, 0), QPointF(6, 0)}, {QPointF(6, 0), QPointF(6, 4)},
        {QPointF(6, 4), QPointF(0, 4)}, {QPointF(0, 4), QPointF(0, 0)}};
    // Duas luminárias também devem usar a parede entre os dois ramais.
    QVERIFY(WallRouting::route(room, QPointF(2, 1), QPointF(4, 1),
                              0.30, &path, 0.30, true, true));
    QCOMPARE(path, QList<QPointF>({QPointF(2, 0), QPointF(4, 0)}));
}

void ElectricalModelTest::wallCeilingDrawingAndMeasurementsUseSamePath()
{
    FakeDocument document;
    const QString layer = QStringLiteral("PAREDES");
    document.addClosedPolyline(layer,
        {QPointF(0, 0), QPointF(4.2, 0), QPointF(4.2, 0.2), QPointF(0, 0.2)});
    document.addClosedPolyline(layer,
        {QPointF(4, 0.2), QPointF(4.2, 0.2), QPointF(4.2, 4.2), QPointF(4, 4.2)});
    ElectricalProjectData project;
    project.hasDiagram = true;
    project.diagram.walls.layer = layer;
    project.diagram.x = 4.2;
    project.diagram.y = 0.5;
    ElectricalPoint light;
    light.id = QStringLiteral("L1");
    light.type = QStringLiteral("LUZ");
    light.symbolVariant = QStringLiteral("LUZ_TETO");
    light.circuit = QStringLiteral("C1");
    light.controlGroup = QStringLiteral("S1");
    light.x = 2;
    light.y = 2.5;
    ElectricalPoint switchPoint = light;
    switchPoint.id = QStringLiteral("S1");
    switchPoint.type = QStringLiteral("INT");
    switchPoint.symbolVariant = QStringLiteral("INT_SIMPLES");
    switchPoint.x = 4.2;
    switchPoint.y = 3.5;
    project.points = {light, switchPoint};
    const auto edges = DrawingService::wiringConnections(&document, project);
    QCOMPARE(edges.size(), 2);
    for (const auto &edge : edges) {
        QVERIFY(edge.wallRouted);
        QVERIFY(edge.wallWarning.isEmpty());
        QVERIFY(edge.waypoints.contains(QPointF(4.1, 2.5)));
    }
    // QD -> parede -> luz: 0,1 + 2 + 2,1 = 4,2 m.
    // Luz -> parede -> interruptor: 2,1 + 1 + 0,1 = 3,2 m.
    const double loadLength = CircuitSizingAnalyzer::longestCircuitPathMeters(
        light.circuit, project.points, edges, 1.0);
    QVERIFY(std::abs(loadLength - 4.2) < 1.0e-8);
    const auto quantities = MaterialEstimator::estimate(project.points,
        ElectricalModel::summarize(project.points, {}), edges, {}, true, 1.0, 0.0);
    QVERIFY(std::abs(quantities.routeLengthMeters - 7.4) < 1.0e-8);
    DrawingService::drawWiringPlan(&document, project);
    int drawnThroughWall = 0;
    for (const auto &lines : document.drawn) {
        if (lines.layer == ElectricalModel::diagramLayer() && !lines.closed &&
            lines.points.contains(QPointF(4.1, 2.5))) ++drawnThroughWall;
    }
    QCOMPARE(drawnThroughWall, 2);
}

void ElectricalModelTest::wallDrawingAndMeasurementsUseSamePath()
{
    FakeDocument document;
    const QString layer = QStringLiteral("PAREDES");
    document.addClosedPolyline(layer,
        {QPointF(0, 0), QPointF(4.2, 0), QPointF(4.2, 0.2), QPointF(0, 0.2)});
    document.addClosedPolyline(layer,
        {QPointF(4, 0.2), QPointF(4.2, 0.2), QPointF(4.2, 3.2), QPointF(4, 3.2)});
    ElectricalProjectData project;
    project.hasDiagram = true;
    project.diagram.x = -100;
    project.diagram.walls.layer = layer;
    BoardConfig board;
    board.id = QStringLiteral("QD2");
    board.planPlaced = true;
    board.planX = 1;
    board.planY = 0;
    project.boards = {board};
    ElectricalPoint socket;
    socket.id = QStringLiteral("T1");
    socket.circuit = QStringLiteral("C1");
    socket.type = QStringLiteral("TUG");
    socket.x = 4.2;
    socket.y = 2.5;
    project.points = {socket};
    CircuitConfig config;
    config.id = socket.circuit;
    config.boardId = board.id;
    project.circuits = {config};
    const auto edges = DrawingService::wiringConnections(&document, project);
    QCOMPARE(edges.size(), 1);
    QVERIFY(edges.first().wallRouted);
    QCOMPARE(edges.first().x1, 1.0);
    QVERIFY(edges.first().waypoints.contains(QPointF(4.1, 0.1)));
    const double length = CircuitSizingAnalyzer::longestCircuitPathMeters(
        socket.circuit, project.points, edges, 1.0);
    QVERIFY(std::abs(length - 5.7) < 1.0e-8);
    const auto quantities = MaterialEstimator::estimate(project.points,
        ElectricalModel::summarize(project.points, project.circuits), edges, {}, true, 1.0, 0.0);
    QVERIFY(std::abs(quantities.routeLengthMeters - 5.7) < 1.0e-8);
    DrawingService::drawWiringPlan(&document, project);
    bool drawnThroughWall = false;
    for (const auto &lines : document.drawn) {
        if (lines.layer == ElectricalModel::diagramLayer() && !lines.closed &&
            lines.points.contains(QPointF(4.1, 0.1))) drawnThroughWall = true;
    }
    QVERIFY(drawnThroughWall);

    // Um eixo reto também deve ser desenhado reto, sem a curva ornamental.
    project.boards.first().planY = 0.1;
    project.points.first().x = 3;
    project.points.first().y = 0.1;
    const auto straight = DrawingService::wiringConnections(&document, project);
    QVERIFY(straight.first().wallRouted);
    QVERIFY(straight.first().waypoints.isEmpty());
    document.drawn.clear();
    DrawingService::drawWiringPlan(&document, project);
    bool straightLine = false;
    for (const auto &lines : document.drawn) {
        if (!lines.closed && lines.points.size() == 2 &&
            std::abs(lines.points.first().y() - 0.1) < 1.0e-8 &&
            std::abs(lines.points.last().y() - 0.1) < 1.0e-8 &&
            lines.points.last().x() - lines.points.first().x() > 1.0) straightLine = true;
    }
    QVERIFY(straightLine);
}

void ElectricalModelTest::wallRoutingScalesAndFlagsMissingGeometry()
{
    for (double unit : {1.0, 0.01, 0.001}) {
        FakeDocument document;
        document.addPlanLine(QStringLiteral("PAREDES"), QPointF(0, 0), QPointF(5 / unit, 0));
        document.addPlanLine(QStringLiteral("PAREDES"), QPointF(5 / unit, 0.2 / unit), QPointF(0, 0.2 / unit));
        ElectricalProjectData project;
        project.diagram.walls.layer = QStringLiteral("PAREDES");
        project.diagram.walls.drawingUnitToMeters = unit;
        project.diagram.x = 1 / unit;
        ElectricalPoint socket;
        socket.id = QStringLiteral("T1");
        socket.circuit = QStringLiteral("C1");
        socket.type = QStringLiteral("TUG");
        socket.x = 4 / unit;
        project.points = {socket};
        auto edges = DrawingService::wiringConnections(&document, project);
        QVERIFY(edges.first().wallRouted);
        const double length = CircuitSizingAnalyzer::longestCircuitPathMeters(
            socket.circuit, project.points, edges, unit);
        QVERIFY(std::abs(length - 3.2) < 1.0e-8);
        project.points.first().y = 2 / unit;
        edges = DrawingService::wiringConnections(&document, project);
        QVERIFY(!edges.first().wallRouted);
        QVERIFY(!edges.first().wallWarning.isEmpty());
        project.diagram.walls.layer = QStringLiteral("AUSENTE");
        edges = DrawingService::wiringConnections(&document, project);
        QVERIFY(!edges.first().wallWarning.isEmpty());
        project.diagram.walls.layer.clear();
        // A pendência também precisa chegar à anotação gráfica, não só ao resumo.
        ElectricalProjectData pending = project;
        pending.diagram.walls.layer = QStringLiteral("AUSENTE");
        DrawingService::drawWiringPlan(&document, pending);
        bool annotated = false;
        for (const auto &label : DrawingService::readDrawingTexts(&document)) {
            if (label.text.contains(QStringLiteral("REVISAR PAREDES"))) annotated = true;
        }
        QVERIFY(annotated);
        edges = DrawingService::wiringConnections(&document, project);
        QVERIFY(edges.first().wallWarning.isEmpty());
    }
}

void ElectricalModelTest::mixedRoutesChoosePlaneAndRespectPreferences()
{
    for (double scale : {1.0, 100.0, 1000.0}) {
        MixedRoutingOptions mixed;
        mixed.enabled = true;
        mixed.transitionCost = 2.0 * scale;
        QList<QPointF> path;
        QList<bool> levels;
        const QList<WallSegment> straight = {{QPointF(0, 0), QPointF(10, 0) * scale}};
        QVERIFY(WallRouting::route(straight, QPointF(1, 0) * scale, QPointF(4, 0) * scale,
                                   0.3 * scale, &path, 0.3 * scale, false, false, mixed, &levels));
        QVERIFY(!levels.contains(true));
        const QList<WallSegment> gap = {{QPointF(0, 0), QPointF(4, 0) * scale},
                                        {QPointF(5, 0) * scale, QPointF(10, 0) * scale}};
        QVERIFY(WallRouting::route(gap, QPointF(), QPointF(10, 0) * scale,
                                   0.3 * scale, &path, 0.3 * scale, false, false, mixed, &levels));
        QCOMPARE(path, QList<QPointF>({QPointF(4, 0) * scale, QPointF(5, 0) * scale}));
        QCOMPARE(levels, QList<bool>({false, true, false}));
        QList<QPointF> reverse;
        QVERIFY(WallRouting::route(gap, QPointF(10, 0) * scale, QPointF(),
                                   0.3 * scale, &reverse, 0.3 * scale, false, false, mixed, &levels));
        std::reverse(path.begin(), path.end());
        QCOMPARE(reverse, path);
        QVERIFY(!WallRouting::route(gap, QPointF(), QPointF(10, 0) * scale,
                                    0.3 * scale, &path, 0.3 * scale));
        // Sem geometria de paredes, a escolha é explicitamente teto.
        QVERIFY(WallRouting::route({}, QPointF(), QPointF(3, 4) * scale,
                                   0.3 * scale, &path, 0.3 * scale, false, false, mixed, &levels));
        QVERIFY(path.isEmpty());
        QCOMPARE(levels, QList<bool>({true}));
        // Duas luminárias no teto não recebem subidas/descidas fictícias.
        QVERIFY(WallRouting::route(straight, QPointF(2, 2) * scale, QPointF(4, 2) * scale,
                                   0.3 * scale, &path, 0.3 * scale, true, true, mixed, &levels));
        QVERIFY(path.isEmpty());
        QCOMPARE(levels, QList<bool>({true}));
    }
    const QList<WallSegment> faces = {
        {QPointF(0, 0), QPointF(0, 3.2)}, {QPointF(0.2, 0), QPointF(0.2, 3)},
        {QPointF(0, 3.2), QPointF(6.2, 3.2)}, {QPointF(0.2, 3), QPointF(6, 3)},
        {QPointF(6, 0), QPointF(6, 3)}, {QPointF(6.2, 0), QPointF(6.2, 3.2)}};
    WallRoutingRules rules;
    rules.layer = QStringLiteral("PAREDES");
    rules.allowCeiling = true;
    ElectricalPoint socket;
    socket.id = QStringLiteral("T1"); socket.circuit = QStringLiteral("C1");
    socket.type = QStringLiteral("TUG"); socket.x = 6.1;
    auto edges = WiringRoutes::build({socket}, 0.1, 0, {}, {}, {}, faces, rules);
    QVERIFY(!edges.first().ceilingSegments.contains(true));
    rules.preference = RoutingPreference::Shortest;
    edges = WiringRoutes::build({socket}, 0.1, 0, {}, {}, {}, faces, rules);
    QVERIFY(edges.first().ceilingSegments.contains(true));
    rules.preference = RoutingPreference::PreferWalls;
    edges = WiringRoutes::build({socket}, 0.1, 0, {}, {}, {}, faces, rules);
    QVERIFY(!edges.first().ceilingSegments.contains(true));
}

void ElectricalModelTest::mixedWiringKeepsManualAndControlGroups()
{
    WallRoutingRules rules;
    rules.allowCeiling = true;
    QList<ElectricalPoint> points;
    for (int index = 0; index < 3; ++index) {
        ElectricalPoint light;
        light.id = QStringLiteral("L%1").arg(index);
        light.type = QStringLiteral("LUZ"); light.symbolVariant = QStringLiteral("LUZ_TETO");
        light.circuit = QStringLiteral("C1"); light.controlGroup = QStringLiteral("S%1").arg(index);
        light.x = index * 4 + 2; light.y = 3;
        points.append(light);
        ElectricalPoint command = light;
        command.id = light.controlGroup; command.type = QStringLiteral("INT");
        command.symbolVariant = QStringLiteral("INT_SIMPLES"); command.y = 0;
        points.append(command);
    }
    auto edges = WiringRoutes::build(points, 0, 0, {}, {}, {}, {}, rules);
    QCOMPARE(edges.size(), 6);
    int returns = 0;
    for (const auto &edge : edges) {
        QVERIFY(edge.automaticRoute);
        QVERIFY(edge.wallWarning.isEmpty());
        QCOMPARE(edge.ceilingSegments.size(), edge.waypoints.size() + 1);
        if (edge.conductorRole == WiringConductorRole::SimpleSwitch) {
            ++returns;
            QVERIFY(edge.returnGroups.contains(edge.controlGroup));
            QCOMPARE(edge.fromPointId.mid(1), edge.toPointId.mid(1));
        }
    }
    QCOMPARE(returns, 3);
    ManualRoute manual;
    manual.id = QStringLiteral("M1"); manual.circuit = QStringLiteral("C1");
    manual.fromPointId = edges.first().fromPointId; manual.toPointId = edges.first().toPointId;
    manual.waypoints = {{1, 7}};
    edges = WiringRoutes::build(points, 0, 0, {manual}, {}, {}, {}, rules);
    QCOMPARE(edges.first().manualRouteId, manual.id);
    QCOMPARE(edges.first().waypoints, QList<QPointF>({QPointF(1, 7)}));
    QVERIFY(edges.first().ceilingSegments.isEmpty());
    QVERIFY(!edges.first().automaticRoute);
}

void ElectricalModelTest::mixedDrawingAndMeasurementsUseSamePath()
{
    FakeDocument document;
    const QString layer = QStringLiteral("PAREDES");
    for (double y : {0.0, 0.2}) {
        document.addPlanLine(layer, QPointF(0, y), QPointF(4, y));
        document.addPlanLine(layer, QPointF(5, y), QPointF(10, y));
    }
    ElectricalProjectData project;
    project.hasDiagram = true; project.diagram.y = 0.1;
    project.diagram.walls.layer = layer; project.diagram.walls.allowCeiling = true;
    ElectricalPoint socket;
    socket.id = QStringLiteral("T1"); socket.circuit = QStringLiteral("C1");
    socket.type = QStringLiteral("TUG"); socket.x = 10; socket.y = 0.1;
    project.points = {socket};
    const auto edges = DrawingService::wiringConnections(&document, project);
    QCOMPARE(edges.size(), 1);
    QCOMPARE(edges.first().ceilingSegments, QList<bool>({false, true, false}));
    QCOMPARE(CircuitSizingAnalyzer::longestCircuitPathMeters(socket.circuit, project.points, edges, 1.0), 10.0);
    const auto estimate = MaterialEstimator::estimate(project.points,
        ElectricalModel::summarize(project.points, {}), edges, {}, true, 1.0, 0.0);
    QCOMPARE(estimate.routeLengthMeters, 10.0); // Os custos de preferência não viram metros de cabo.
    DrawingService::drawWiringPlan(&document, project);
    QStringList labels;
    for (const auto &label : DrawingService::readDrawingTexts(&document)) labels.append(label.text);
    QVERIFY(labels.join(QLatin1Char(' ')).contains(QStringLiteral("PAREDE+TETO")));
    QVERIFY(labels.contains(QStringLiteral("SOBE")));
    QVERIFY(labels.contains(QStringLiteral("DESCE")));
    QVERIFY(!labels.join(QLatin1Char(' ')).contains(QStringLiteral("REVISAR PAREDES")));
    int dashes = 0;
    for (const auto &line : document.drawn) {
        if (line.closed || line.points.size() != 2) continue;
        const auto a = line.points.first(); const auto b = line.points.last();
        if (qAbs(a.y() - 0.1) < 1e-8 && qAbs(b.y() - 0.1) < 1e-8 &&
            a.x() >= 4 && b.x() <= 5 && b.x() > a.x()) {
            QVERIFY(b.x() - a.x() < 1.0);
            ++dashes;
        }
    }
    QVERIFY(dashes > 1);
    project.diagram.walls.layer.clear();
    const auto ceiling = DrawingService::wiringConnections(&document, project);
    QCOMPARE(ceiling.first().ceilingSegments, QList<bool>({true}));
    QVERIFY(ceiling.first().wallWarning.isEmpty());
}

void ElectricalModelTest::mixedConduitsKeepPlanesSeparate()
{
    WiringConnection wall;
    wall.circuit = QStringLiteral("C1"); wall.x2 = 10; wall.ceilingSegments = {false};
    WiringConnection ceiling = wall;
    ceiling.circuit = QStringLiteral("C2"); ceiling.ceilingSegments = {true};
    auto counts = ConduitSizingAnalyzer::groupedCircuitCounts({wall, ceiling}, 1.0, 0.1);
    QCOMPARE(counts.value(wall.circuit), 1);
    QCOMPARE(counts.value(ceiling.circuit), 1);
    QCOMPARE(ConduitSizingAnalyzer::exclusiveLengths({wall, ceiling}, {25, 25}, 1.0, 0.1),
             QList<double>({10, 10}));
    CircuitSummary first;
    first.id = wall.circuit; first.configured = true; first.cableSquareMm = 2.5; first.phases = 1;
    CircuitSummary second = first; second.id = ceiling.circuit;
    const auto sizes = ConduitSizingAnalyzer::analyze({}, {first, second}, {wall, ceiling},
        1.0, 40.0, 0.0, 0.1,
        ConduitSizingAnalyzer::parseCableDiameters(ConduitSizingAnalyzer::defaultCableDiameterTable()),
        ConduitSizingAnalyzer::parseConduitDiameters(ConduitSizingAnalyzer::defaultConduitDiameterTable()));
    QCOMPARE(sizes.size(), 2);
    for (const auto &size : sizes) {
        QVERIFY(size.calculated);
        QVERIFY(size.sharedCircuits.isEmpty());
        QCOMPARE(size.bundleConductorCount, size.conductorCount);
    }
    ceiling.ceilingSegments = {false};
    counts = ConduitSizingAnalyzer::groupedCircuitCounts({wall, ceiling}, 1.0, 0.1);
    QCOMPARE(counts.value(wall.circuit), 2);
    QCOMPARE(ConduitSizingAnalyzer::exclusiveLengths({wall, ceiling}, {25, 25}, 1.0, 0.1),
             QList<double>({10, 0}));
    wall.waypoints = {QPointF(5, 0)}; wall.ceilingSegments = {false, true};
    QCOMPARE(ConduitSizingAnalyzer::exclusiveLengths({wall, ceiling}, {25, 25}, 1.0, 0.1),
             QList<double>({10, 5}));
}

void ElectricalModelTest::planFeedersReplaceTypedLength()
{
    // O QD1, na origem da planta, alimenta quatro quadros. O QD2 pede o
    // alimentador medido em metros e está a 50 m; o QD3, em centímetros, a
    // 500 cm; o QD4 pede a medida mas não foi posicionado; o QD5 fica com o
    // comprimento informado.
    BoardConfig mainBoard;
    mainBoard.id = QStringLiteral("QD1");
    mainBoard.planPlaced = true;
    mainBoard.feederLengthMeters = 8.0;

    BoardConfig metric = mainBoard;
    metric.id = QStringLiteral("QD2");
    metric.supplierId = QStringLiteral("QD1");
    metric.planX = 30.0;
    metric.planY = 40.0;
    metric.feederPlanUnitToMeters = 1.0;
    metric.feederLengthMeters = 99.0;

    BoardConfig centimetric = metric;
    centimetric.id = QStringLiteral("QD3");
    centimetric.planX = 300.0;
    centimetric.planY = 400.0;
    centimetric.feederPlanUnitToMeters = 0.01;

    BoardConfig unplaced = metric;
    unplaced.id = QStringLiteral("QD4");
    unplaced.planPlaced = false;
    unplaced.feederLengthMeters = 12.0;

    BoardConfig typed = metric;
    typed.id = QStringLiteral("QD5");
    typed.feederPlanUnitToMeters = 0.0;
    typed.feederLengthMeters = 7.0;

    const QList<BoardConfig> boards = {mainBoard, metric, centimetric,
                                       unplaced, typed};

    // Sem percurso manual, em linha reta entre os símbolos.
    const QList<FeederPath> straight = WiringPlan::feederPaths(boards, {});
    QCOMPARE(straight.size(), 2);
    QCOMPARE(straight.at(0).boardId, QStringLiteral("QD2"));
    QCOMPARE(straight.at(0).supplierId, QStringLiteral("QD1"));
    QCOMPARE(straight.at(0).from, QPointF(0.0, 0.0));
    QCOMPARE(straight.at(0).to, QPointF(30.0, 40.0));
    QCOMPARE(straight.at(0).lengthMeters, 50.0);
    QCOMPARE(straight.at(1).boardId, QStringLiteral("QD3"));
    QCOMPARE(straight.at(1).lengthMeters, 5.0);

    // O percurso manual do alimentador dá os desvios: 40 m subindo e 30 m
    // na horizontal. Percurso excluído não conta.
    ManualRoute route;
    route.id = QStringLiteral("r1");
    route.boardId = QStringLiteral("qd2");
    route.waypoints = {RouteVertex{0.0, 40.0}};
    ManualRoute removed = route;
    removed.id = QStringLiteral("r2");
    removed.boardId = QStringLiteral("QD3");
    removed.waypoints = {RouteVertex{300.0, 0.0}};
    removed.deleted = true;
    const QList<FeederPath> routed =
        WiringPlan::feederPaths(boards, {route, removed});
    QCOMPARE(routed.at(0).waypoints, QList<QPointF>({QPointF(0.0, 40.0)}));
    QCOMPARE(routed.at(0).manualRouteId, QStringLiteral("r1"));
    QCOMPARE(routed.at(0).lengthMeters, 70.0);
    QCOMPARE(routed.at(1).lengthMeters, 5.0);

    // Só quem foi medido troca o comprimento informado; o alimentador da
    // origem nunca é medido.
    const QList<BoardConfig> measured =
        WiringPlan::withPlanFeederLengths(boards, {route});
    QCOMPARE(measured.at(0).feederLengthMeters, 8.0);
    QCOMPARE(measured.at(1).feederLengthMeters, 70.0);
    QCOMPARE(measured.at(2).feederLengthMeters, 5.0);
    QCOMPARE(measured.at(3).feederLengthMeters, 12.0);
    QCOMPARE(measured.at(4).feederLengthMeters, 7.0);

    // As subidas e descidas informadas no quadro somam à medida da planta.
    QList<BoardConfig> climbing = boards;
    climbing[1].feederVerticalMeters = 3.0;
    QCOMPARE(WiringPlan::feederPaths(climbing, {route}).at(0).lengthMeters, 73.0);

    // Os dois símbolos de um alimentador, em qualquer ordem. Entre quadros
    // irmãos não há alimentador.
    bool reversed = true;
    QCOMPARE(WiringPlan::findFeeder(routed, QPointF(0.0, 0.0),
                                    QPointF(30.0, 40.0), &reversed), 0);
    QVERIFY(!reversed);
    QCOMPARE(WiringPlan::findFeeder(routed, QPointF(30.0, 40.0),
                                    QPointF(0.0, 0.0), &reversed), 0);
    QVERIFY(reversed);
    QCOMPARE(WiringPlan::findFeeder(routed, QPointF(30.0, 40.0),
                                    QPointF(300.0, 400.0)), -1);

    // O quadro e o percurso guardam a escolha no DXF.
    QString kind;
    ElectricalPoint ignoredPoint;
    CircuitConfig ignoredCircuit;
    BoardConfig stored = centimetric;
    stored.feederVerticalMeters = 2.5;
    BoardConfig decodedBoard;
    QVERIFY(ElectricalModel::decodeMarker(
        ElectricalModel::encodeBoard(stored), &kind, &ignoredPoint,
        &ignoredCircuit, nullptr, &decodedBoard));
    QCOMPARE(decodedBoard.feederPlanUnitToMeters, 0.01);
    QCOMPARE(decodedBoard.feederVerticalMeters, 2.5);
    ManualRoute decodedRoute;
    QVERIFY(ElectricalModel::decodeMarker(
        ElectricalModel::encodeRoute(route), &kind, &ignoredPoint,
        &ignoredCircuit, nullptr, nullptr, &decodedRoute));
    QCOMPARE(decodedRoute.boardId, QStringLiteral("qd2"));
    QVERIFY(decodedRoute.circuit.isEmpty());
    QCOMPARE(decodedRoute.waypoints.size(), 1);

    // Na verificação, o percurso vale enquanto o alimentador for medido.
    const auto orphaned = [&](const QList<BoardConfig> &candidates) {
        const ProjectValidationResult validation = ProjectValidator::validate(
            {}, {}, {route}, mainBoard, DiagramConfig(), true, true, candidates);
        for (const ProjectIssue &entry : validation.issues) {
            if (entry.code == QStringLiteral("MANUAL_ROUTE_ORPHANED")) return true;
        }
        return false;
    };
    QVERIFY(!orphaned(boards));
    QList<BoardConfig> retyped = boards;
    retyped[1].feederPlanUnitToMeters = 0.0;
    QVERIFY(orphaned(retyped));
}

void ElectricalModelTest::measuredFeederReachesProjectAndDrawing()
{
    // O projeto é lido de um documento com os marcadores gravados pelo
    // próprio DrawingService, como no LibreCAD.
    FakeDocument document;

    BoardConfig mainBoard;
    mainBoard.id = QStringLiteral("QD1");
    mainBoard.planPlaced = true;

    BoardConfig subBoard = mainBoard;
    subBoard.id = QStringLiteral("QD2");
    subBoard.supplierId = QStringLiteral("QD1");
    subBoard.planX = 30.0;
    subBoard.planY = 40.0;
    subBoard.feederLengthMeters = 99.0;
    subBoard.feederPlanUnitToMeters = 1.0;
    subBoard.feederPhaseSquareMm = 16.0;

    ElectricalPoint socket;
    socket.id = QStringLiteral("t1");
    socket.type = QStringLiteral("TUG");
    socket.circuit = QStringLiteral("C1");
    socket.x = 5.0;

    ManualRoute route;
    route.id = QStringLiteral("r1");
    route.boardId = QStringLiteral("QD2");
    route.waypoints = {RouteVertex{0.0, 40.0}};

    DrawingService::saveBoardMarker(&document, mainBoard);
    DrawingService::saveBoardMarker(&document, subBoard);
    DrawingService::savePointMarker(&document, socket, 0.2);
    DrawingService::saveRouteMarker(&document, route, 0.2);
    DrawingService::saveDiagramMarker(&document, DiagramConfig());

    // Quem lê o projeto já recebe o comprimento medido, 40 m + 30 m, no
    // lugar dos 99 m informados.
    const ElectricalProjectData project = DrawingService::readProject(&document);
    QVERIFY(project.hasDiagram);
    QCOMPARE(project.routes.size(), 1);
    double feederLength = -1.0;
    for (const BoardConfig &board : project.boards) {
        if (board.id == QStringLiteral("QD2")) feederLength = board.feederLengthMeters;
    }
    QCOMPARE(feederLength, 70.0);

    // A fiação desenha o alimentador pelo desvio do percurso manual.
    DrawingService::drawWiringPlan(&document, project);
    int throughWaypoint = 0;
    for (const FakeDocument::Lines &lines : document.drawn) {
        if (lines.layer == ElectricalModel::diagramLayer() && !lines.closed &&
            lines.points.contains(QPointF(0.0, 40.0))) {
            ++throughWaypoint;
        }
    }
    QCOMPARE(throughWaypoint, 1);
}

void ElectricalModelTest::parallelSwitchesCreateTravelerChain()
{
    ElectricalPoint light1;
    light1.id = QStringLiteral("l1");
    light1.type = QStringLiteral("LUZ");
    light1.circuit = QStringLiteral("C1");
    light1.controlGroup = QStringLiteral("s1");
    light1.x = 4.0;
    light1.y = 0.0;

    ElectricalPoint light2 = light1;
    light2.id = QStringLiteral("l2");
    light2.x = 6.0;

    ElectricalPoint parallel1 = light1;
    parallel1.id = QStringLiteral("p1");
    parallel1.type = QStringLiteral("INT");
    parallel1.symbolVariant = QStringLiteral("INT_PARALELO");
    parallel1.x = 2.0;
    parallel1.y = 2.0;

    ElectricalPoint intermediate = parallel1;
    intermediate.id = QStringLiteral("i1");
    intermediate.symbolVariant = QStringLiteral("INT_INTERMEDIARIO");
    intermediate.x = 4.0;

    ElectricalPoint parallel2 = parallel1;
    parallel2.id = QStringLiteral("p2");
    parallel2.x = 6.0;

    const QList<WiringConnection> connections = WiringRoutes::build(
        {light1, light2, parallel1, intermediate, parallel2}, 0.0, 0.0);

    int phaseEdges = 0;
    int travelerEdges = 0;
    int returnEdges = 0;
    for (const WiringConnection &connection : connections) {
        if (connection.conductorRole == WiringConductorRole::ParallelPhase) {
            ++phaseEdges;
            QCOMPARE(connection.toPointId, QStringLiteral("p1"));
        } else if (connection.conductorRole == WiringConductorRole::ParallelTravelers) {
            ++travelerEdges;
            QCOMPARE(connection.controlGroup, QStringLiteral("S1"));
        } else if (connection.conductorRole == WiringConductorRole::ParallelReturn) {
            ++returnEdges;
            QCOMPARE(connection.fromPointId, QStringLiteral("p2"));
        }
    }

    QCOMPARE(phaseEdges, 1);
    QCOMPARE(travelerEdges, 2);
    QCOMPARE(returnEdges, 1);
    QCOMPARE(connections.size(), 6);
}
void ElectricalModelTest::incompleteParallelGroupIsLeftPending()
{
    ElectricalPoint light;
    light.id = QStringLiteral("l1");
    light.type = QStringLiteral("LUZ");
    light.circuit = QStringLiteral("C1");
    light.controlGroup = QStringLiteral("S1");
    light.x = 3.0;

    ElectricalPoint parallel = light;
    parallel.id = QStringLiteral("p1");
    parallel.type = QStringLiteral("INT");
    parallel.symbolVariant = QStringLiteral("INT_PARALELO");
    parallel.x = 2.0;
    parallel.y = 2.0;

    const QList<WiringConnection> connections =
        WiringRoutes::build({light, parallel}, 0.0, 0.0);

    QCOMPARE(connections.size(), 1);
    QCOMPARE(connections.first().conductorRole, WiringConductorRole::Circuit);
    QCOMPARE(connections.first().toPointId, QStringLiteral("l1"));
}
void ElectricalModelTest::validatorFindsCircuitAndCommandErrors()
{
    ElectricalPoint light;
    light.id = QStringLiteral("l1");
    light.type = QStringLiteral("LUZ");
    light.circuit = QStringLiteral("C1");
    light.controlGroup = QStringLiteral("S1");
    light.powerWatts = 100.0;

    ElectricalPoint switchPoint;
    switchPoint.id = QStringLiteral("s1");
    switchPoint.type = QStringLiteral("INT");
    switchPoint.symbolVariant = QStringLiteral("INT_SIMPLES");
    switchPoint.circuit = QStringLiteral("C1");
    switchPoint.controlGroup = QStringLiteral("S2");

    const ProjectValidationResult validation = ProjectValidator::validate(
        {light, switchPoint}, {}, {}, BoardConfig(), DiagramConfig(), false, false);

    QSet<QString> codes;
    for (const ProjectIssue &entry : validation.issues) codes.insert(entry.code);
    QVERIFY(codes.contains(QStringLiteral("CIRCUIT_UNCONFIGURED")));
    QVERIFY(codes.contains(QStringLiteral("COMMAND_WITHOUT_LIGHT")));
    QVERIFY(codes.contains(QStringLiteral("LIGHT_WITHOUT_COMMAND")));
    QVERIFY(codes.contains(QStringLiteral("BOARD_MISSING")));
    QVERIFY(codes.contains(QStringLiteral("WIRING_NOT_GENERATED")));
    QVERIFY(validation.errorCount >= 2);
}

void ElectricalModelTest::validatorAcceptsCompleteJunctionCircuit()
{
    ElectricalPoint junction;
    junction.id = QStringLiteral("box");
    junction.type = QStringLiteral("CX");
    junction.circuit = QStringLiteral("C1");

    ElectricalPoint light;
    light.id = QStringLiteral("l1");
    light.type = QStringLiteral("LUZ");
    light.circuit = QStringLiteral("C1");
    light.controlGroup = QStringLiteral("S1");
    light.powerWatts = 100.0;

    ElectricalPoint switchPoint;
    switchPoint.id = QStringLiteral("s1");
    switchPoint.type = QStringLiteral("INT");
    switchPoint.symbolVariant = QStringLiteral("INT_SIMPLES");
    switchPoint.circuit = QStringLiteral("C1");
    switchPoint.controlGroup = QStringLiteral("S1");

    CircuitConfig circuit;
    circuit.id = QStringLiteral("C1");
    circuit.voltage = 127;
    circuit.phases = 1;
    circuit.breakerAmps = 10.0;
    circuit.cableSquareMm = 1.5;

    BoardConfig board;
    board.phases = 2;
    // Quadro 127/220: o circuito monofásico do teste precisa de neutro.
    board.neutralRequired = true;
    board.mainBreakerAmps = 50.0;
    board.hasRcd = true;
    board.rcdAmps = 40.0;
    board.rcdSensitivityMa = 30.0;

    const ProjectValidationResult validation = ProjectValidator::validate(
        {junction, light, switchPoint},
        {circuit},
        {},
        board,
        DiagramConfig(),
        true,
        true);

    QCOMPARE(validation.errorCount, 0);
    QCOMPARE(validation.warningCount, 0);
    QCOMPARE(validation.informationCount, 0);
    QVERIFY(validation.issues.isEmpty());
}

void ElectricalModelTest::validatorChecksBoardHierarchy()
{
    ElectricalPoint first;
    first.id = QStringLiteral("p1");
    first.type = QStringLiteral("TUG");
    first.circuit = QStringLiteral("C1");
    first.powerWatts = 220.0;
    ElectricalPoint second = first;
    second.id = QStringLiteral("p2");
    second.circuit = QStringLiteral("C2");

    BoardConfig main;
    main.id = QStringLiteral("QGBT");
    main.phases = 3;
    main.mainBreakerAmps = 63.0;
    main.hasRcd = false;
    BoardConfig sub;
    sub.id = QStringLiteral("QD1");
    sub.supplierId = main.id;
    sub.phases = 1;
    sub.mainBreakerAmps = 32.0;
    sub.hasRcd = false;

    CircuitConfig onSub;
    onSub.id = QStringLiteral("C1");
    onSub.boardId = sub.id;
    onSub.voltage = 220;
    onSub.phases = 2;
    onSub.breakerAmps = 16.0;
    onSub.cableSquareMm = 2.5;
    onSub.neutralRequired = false;
    CircuitConfig unknown = onSub;
    unknown.id = QStringLiteral("C2");
    unknown.boardId = QStringLiteral("QD404");
    unknown.phases = 1;

    CircuitConfig needsNeutral = onSub;
    needsNeutral.id = QStringLiteral("C3");
    needsNeutral.boardId = main.id;
    needsNeutral.voltage = 127;
    needsNeutral.phases = 1;
    needsNeutral.neutralRequired = true;

    const ProjectValidationResult validation = ProjectValidator::validate(
        {first, second}, {onSub, unknown, needsNeutral}, {}, main, DiagramConfig(),
        true, true, {main, sub});
    QSet<QString> codes;
    for (const ProjectIssue &entry : validation.issues) {
        codes.insert(entry.code);
    }
    QVERIFY(codes.contains(QStringLiteral("CIRCUIT_PHASES_EXCEED_BOARD")));
    QVERIFY(codes.contains(QStringLiteral("CIRCUIT_BOARD_INVALID")));
    QVERIFY(codes.contains(QStringLiteral("CIRCUIT_NEUTRAL_UNAVAILABLE")));

    BoardConfig orphan = sub;
    orphan.supplierId = QStringLiteral("INEXISTENTE");
    const ProjectValidationResult invalidHierarchy = ProjectValidator::validate(
        {first}, {onSub}, {}, main, DiagramConfig(),
        true, true, {main, orphan});
    bool hierarchyReported = false;
    for (const ProjectIssue &entry : invalidHierarchy.issues) {
        if (entry.code == QStringLiteral("BOARD_HIERARCHY_INVALID")) {
            hierarchyReported = true;
            QCOMPARE(entry.severity, ProjectIssueSeverity::Error);
        }
    }
    QVERIFY(hierarchyReported);
}

void ElectricalModelTest::validatorFindsOrphanedManualRoute()
{
    ElectricalPoint light;
    light.id = QStringLiteral("l1");
    light.type = QStringLiteral("LUZ");
    light.circuit = QStringLiteral("C1");
    light.powerWatts = 60.0;

    CircuitConfig circuit;
    circuit.id = QStringLiteral("C1");
    circuit.voltage = 127;
    circuit.phases = 1;
    circuit.breakerAmps = 10.0;
    circuit.cableSquareMm = 1.5;

    BoardConfig board;
    board.mainBreakerAmps = 50.0;
    board.hasRcd = false;

    ManualRoute route;
    route.id = QStringLiteral("route-1");
    route.circuit = QStringLiteral("C1");
    route.fromPointId = QStringLiteral("l1");
    route.toPointId = QStringLiteral("missing");

    const ProjectValidationResult validation = ProjectValidator::validate(
        {light}, {circuit}, {route}, board, DiagramConfig(), true, true);

    bool found = false;
    for (const ProjectIssue &entry : validation.issues) {
        if (entry.code == QStringLiteral("MANUAL_ROUTE_ORPHANED")) {
            found = true;
            QCOMPARE(entry.severity, ProjectIssueSeverity::Warning);
        }
    }
    QVERIFY(found);
}

void ElectricalModelTest::validatorMatchesManualRoutesAtEachBoard()
{
    // C2 pertence ao QD2, na outra ponta da planta. Na fiação desenhada o
    // trecho do quadro chega à tomada vizinha do QD2, e não à vizinha do
    // principal, onde fica o marcador da fiação.
    BoardConfig mainBoard;
    mainBoard.id = QStringLiteral("QD1");
    mainBoard.mainBreakerAmps = 50.0;
    mainBoard.hasRcd = false;
    mainBoard.planPlaced = true;

    BoardConfig subBoard = mainBoard;
    subBoard.id = QStringLiteral("QD2");
    subBoard.supplierId = QStringLiteral("QD1");
    subBoard.planX = 100.0;

    CircuitConfig circuit;
    circuit.id = QStringLiteral("C2");
    circuit.boardId = QStringLiteral("QD2");
    circuit.voltage = 127;
    circuit.phases = 1;
    circuit.breakerAmps = 20.0;
    circuit.cableSquareMm = 2.5;

    ElectricalPoint nearMain;
    nearMain.id = QStringLiteral("t1");
    nearMain.type = QStringLiteral("TUG");
    nearMain.circuit = QStringLiteral("C2");
    nearMain.powerWatts = 100.0;
    nearMain.x = 10.0;

    ElectricalPoint nearSub = nearMain;
    nearSub.id = QStringLiteral("t2");
    nearSub.x = 90.0;

    const auto orphaned = [&](const ManualRoute &route) {
        const ProjectValidationResult validation = ProjectValidator::validate(
            {nearMain, nearSub}, {circuit}, {route}, mainBoard, DiagramConfig(),
            true, true, {mainBoard, subBoard});
        for (const ProjectIssue &entry : validation.issues) {
            if (entry.code == QStringLiteral("MANUAL_ROUTE_ORPHANED")) return true;
        }
        return false;
    };

    // Origem vazia é o quadro do circuito.
    ManualRoute route;
    route.id = QStringLiteral("r1");
    route.circuit = QStringLiteral("C2");
    route.toPointId = nearSub.id;
    QVERIFY(!orphaned(route));

    route.toPointId = nearMain.id;
    QVERIFY(orphaned(route));
}

void ElectricalModelTest::reportCsvIncludesProjectSections()
{
    ElectricalPoint point;
    point.id = QStringLiteral("point-1");
    point.type = QStringLiteral("TUG");
    point.symbolVariant = QStringLiteral("TUG_BAIXA");
    point.circuit = QStringLiteral("C1");
    point.description = QStringLiteral("Cozinha; apoio");
    point.room = QStringLiteral("Cozinha");
    point.powerWatts = 300.5;
    point.powerUnit = QStringLiteral("VA");
    point.x = 12.25;
    point.y = 4.5;

    CircuitConfig circuit;
    circuit.id = QStringLiteral("C1");
    circuit.description = QStringLiteral("Tomadas da cozinha");
    circuit.voltage = 127;
    circuit.phases = 1;
    circuit.breakerAmps = 20.0;
    circuit.cableSquareMm = 2.5;

    BoardConfig board;
    board.id = QStringLiteral("QD1");
    board.description = QStringLiteral("Quadro principal");
    board.voltage = 220;
    board.phases = 2;
    board.mainBreakerAmps = 50.0;
    board.feederPhaseSquareMm = 10.0;
    board.feederProtectiveEarthSquareMm = 10.0;
    board.feederLengthMeters = 12.0;

    ManualRoute route;
    route.id = QStringLiteral("route-1");
    route.circuit = QStringLiteral("C1");
    route.fromPointId = point.id;
    route.waypoints = {{10.0, 4.5}};

    ProjectIssue issue;
    issue.severity = ProjectIssueSeverity::Warning;
    issue.code = QStringLiteral("TEST_WARNING");
    issue.circuit = QStringLiteral("C1");
    issue.message = QStringLiteral("Conferir percurso");
    ProjectValidationResult validation;
    validation.issues.append(issue);
    validation.warningCount = 1;

    const QList<CircuitSummary> summaries =
        ElectricalModel::summarize({point}, {circuit});
    const QString csv = ReportExporter::buildCsv(
        {point}, summaries, {route}, {board}, validation);

    QVERIFY(csv.contains(QStringLiteral("QUADROS\r\n")));
    QVERIFY(csv.contains(QStringLiteral("2F × 10 mm² + PE × 10 mm²")));
    QVERIFY(csv.contains(QStringLiteral("12")));
    QVERIFY(csv.contains(QStringLiteral("CIRCUITOS\r\n")));
    QVERIFY(csv.contains(QStringLiteral("AMBIENTES\r\n")));
    QVERIFY(csv.contains(QStringLiteral("Cozinha;1;C1;0;300,5")));
    QVERIFY(csv.contains(QStringLiteral("PONTOS\r\n")));
    QVERIFY(csv.contains(QStringLiteral("ELETRODUTOS MANUAIS\r\n")));
    QVERIFY(csv.contains(QStringLiteral("VERIFICAÇÃO DO PROJETO\r\n")));
    QVERIFY(csv.contains(QStringLiteral("\"Cozinha; apoio\"")));
    QVERIFY(csv.contains(QStringLiteral("300,5")));
    QVERIFY(csv.contains(QStringLiteral("route-1;C1;point-1;QD;1")));
    QVERIFY(csv.contains(QStringLiteral("Atenção;C1;;TEST_WARNING;Conferir percurso")));
}

void ElectricalModelTest::circuitIdsAcceptBareNumbers()
{
    // Basta o número: o C entra na frente e os zeros à esquerda saem.
    QCOMPARE(ElectricalModel::normalizedCircuitId(QStringLiteral("7")),
             QStringLiteral("C7"));
    QCOMPARE(ElectricalModel::normalizedCircuitId(QStringLiteral(" 07 ")),
             QStringLiteral("C7"));
    QCOMPARE(ElectricalModel::normalizedCircuitId(QStringLiteral("0")),
             QStringLiteral("C0"));
    QCOMPARE(ElectricalModel::normalizedCircuitId(QStringLiteral("c12")),
             QStringLiteral("C12"));

    // Outros nomes ficam como foram digitados, em maiúsculas.
    QCOMPARE(ElectricalModel::normalizedCircuitId(QStringLiteral("ilum")),
             QStringLiteral("ILUM"));
    QCOMPARE(ElectricalModel::normalizedCircuitId(QStringLiteral("C07")),
             QStringLiteral("C07"));
    QVERIFY(ElectricalModel::normalizedCircuitId(QStringLiteral("  ")).isEmpty());

    // Um circuito que já existe só com o número continua o mesmo.
    const QStringList existing = {QStringLiteral("1"), QStringLiteral("C2")};
    QCOMPARE(ElectricalModel::normalizedCircuitId(QStringLiteral("1"), existing),
             QStringLiteral("1"));
    QCOMPARE(ElectricalModel::normalizedCircuitId(QStringLiteral("2"), existing),
             QStringLiteral("C2"));

    // Na planta, 1 e C1 têm o mesmo rótulo.
    QCOMPARE(ElectricalModel::circuitAnnotation(QStringLiteral("C1")),
             QStringLiteral("-1-"));
    QCOMPARE(ElectricalModel::circuitAnnotation(QStringLiteral("1")),
             QStringLiteral("-1-"));
    QCOMPARE(ElectricalModel::circuitAnnotation(QStringLiteral("ILUM")),
             QStringLiteral("-ILUM-"));

    // A verificação avisa quando dois circuitos parecem um só na planta.
    ElectricalPoint legacy;
    legacy.id = QStringLiteral("p1");
    legacy.type = QStringLiteral("TUG");
    legacy.circuit = QStringLiteral("1");
    legacy.powerWatts = 100.0;
    ElectricalPoint current = legacy;
    current.id = QStringLiteral("p2");
    current.circuit = QStringLiteral("C1");
    ElectricalPoint other = legacy;
    other.id = QStringLiteral("p3");
    other.circuit = QStringLiteral("C2");

    const auto ambiguous = [](const QList<ElectricalPoint> &points) {
        QStringList messages;
        const ProjectValidationResult validation = ProjectValidator::validate(
            points, {}, {}, BoardConfig(), DiagramConfig(), false, false);
        for (const ProjectIssue &entry : validation.issues) {
            if (entry.code == QStringLiteral("CIRCUIT_LABEL_AMBIGUOUS")) {
                messages << entry.message;
            }
        }
        return messages;
    };
    const QStringList found = ambiguous({legacy, current, other});
    QCOMPARE(found.size(), 1);
    QVERIFY(found.first().contains(QStringLiteral("1 e C1")));
    QVERIFY(found.first().contains(QStringLiteral("-1-")));
    QVERIFY(ambiguous({current, other}).isEmpty());
}

void ElectricalModelTest::reportListsEveryBoard()
{
    // C1 fica no QD1, que vem da entrada; C2 no QD2, trifásico, alimentado
    // pelo QD1.
    BoardConfig mainBoard;
    mainBoard.id = QStringLiteral("QD1");
    mainBoard.phases = 2;

    BoardConfig subBoard = mainBoard;
    subBoard.id = QStringLiteral("QD2");
    subBoard.supplierId = QStringLiteral("QD1");
    subBoard.phases = 3;

    ElectricalPoint kitchen;
    kitchen.id = QStringLiteral("p1");
    kitchen.type = QStringLiteral("TUG");
    kitchen.circuit = QStringLiteral("C1");
    kitchen.powerWatts = 1200.0;

    ElectricalPoint workshop = kitchen;
    workshop.id = QStringLiteral("p2");
    workshop.circuit = QStringLiteral("C2");
    workshop.powerWatts = 600.0;

    CircuitConfig first;
    first.id = QStringLiteral("C1");
    CircuitConfig second = first;
    second.id = QStringLiteral("C2");
    second.boardId = QStringLiteral("QD2");

    const QList<CircuitSummary> summaries =
        ElectricalModel::summarize({kitchen, workshop}, {first, second});
    const QString csv = ReportExporter::buildCsv(
        {kitchen, workshop}, summaries, {}, {mainBoard, subBoard},
        ProjectValidationResult());

    // Uma linha por quadro, com quem o alimenta.
    QVERIFY(csv.contains(QStringLiteral("QUADROS\r\n")));
    QVERIFY(csv.contains(QStringLiteral("\r\nQD1;Quadro de distribuição;Origem;220;2F;")));
    QVERIFY(csv.contains(QStringLiteral("\r\nQD2;Quadro de distribuição;QD1;220;3F;")));

    // Cada circuito com o seu quadro. Sozinho no QD2, C2 fica na primeira
    // fase dele, e não na fase que sobraria no QD1 depois de C1.
    QVERIFY(csv.contains(QStringLiteral("\r\nC1;QD1;;Configurado;127;1F;A;")));
    QVERIFY(csv.contains(QStringLiteral("\r\nC2;QD2;;Configurado;127;1F;A;")));
}

void ElectricalModelTest::sheetLayoutFollowsFormatAndScale()
{
    // Cinco formatos da série A, com as margens da NBR 10068.
    QCOMPARE(SheetLayout::formats().size(), 5);
    const SheetFormat a1 = SheetLayout::formatByName(QStringLiteral("A1"));
    QCOMPARE(a1.widthMm, 841.0);
    QCOMPARE(a1.heightMm, 594.0);
    QCOMPARE(a1.bindingMarginMm, 25.0);
    QCOMPARE(a1.marginMm, 10.0);
    // O A4 tem a margem menor de 7 mm e também é armazenado em paisagem.
    const SheetFormat a4 = SheetLayout::formatByName(QStringLiteral("A4"));
    QCOMPARE(a4.widthMm, 297.0);
    QCOMPARE(a4.heightMm, 210.0);
    QCOMPARE(a4.marginMm, 7.0);
    // Nome desconhecido cai no A1.
    QCOMPARE(SheetLayout::formatByName(QStringLiteral("A9")).name,
             QStringLiteral("A1"));
    // A busca não depende de caixa.
    QCOMPARE(SheetLayout::formatByName(QStringLiteral("a3")).name,
             QStringLiteral("A3"));

    // Um milímetro de papel em 1:50, com a planta em metros, vale 0,05 m.
    QVERIFY(qAbs(SheetLayout::unitsPerMillimetre(50.0, 1.0) - 0.05) < 1.0e-12);
    // Em centímetros, cem vezes mais unidades.
    QVERIFY(qAbs(SheetLayout::unitsPerMillimetre(50.0, 0.01) - 5.0) < 1.0e-12);
    // Escala inválida não produz geometria.
    QCOMPARE(SheetLayout::unitsPerMillimetre(0.0, 1.0), 0.0);

    SheetConfig config;
    config.formatName = QStringLiteral("A1");
    config.landscape = true;
    config.scaleDenominator = 50.0;
    config.drawingUnitToMeters = 1.0;
    config.x = 10.0;
    config.y = 20.0;

    const SheetGeometry geometry = SheetLayout::geometry(config);
    QVERIFY(geometry.valid);

    // A1 em 1:50 com planta em metros: 841 mm x 0,05 = 42,05 m de largura.
    QVERIFY(qAbs(geometry.border.width() - 42.05) < 1.0e-9);
    QVERIFY(qAbs(geometry.border.height() - 29.7) < 1.0e-9);
    QCOMPARE(geometry.border.left, 10.0);
    QCOMPARE(geometry.border.bottom, 20.0);

    // Quadro interno: 25 mm à esquerda e 10 mm nos demais lados.
    QVERIFY(qAbs(geometry.frame.left - (10.0 + 25.0 * 0.05)) < 1.0e-9);
    QVERIFY(qAbs(geometry.frame.bottom - (20.0 + 10.0 * 0.05)) < 1.0e-9);
    QVERIFY(qAbs(geometry.frame.right -
                 (10.0 + 42.05 - 10.0 * 0.05)) < 1.0e-9);

    // Carimbo encostado no canto inferior direito do quadro.
    QCOMPARE(geometry.titleBlock.right, geometry.frame.right);
    QCOMPARE(geometry.titleBlock.bottom, geometry.frame.bottom);
    QVERIFY(qAbs(geometry.titleBlock.width() - 175.0 * 0.05) < 1.0e-9);
    QVERIFY(geometry.titleBlock.top < geometry.frame.top);

    // A4 respeita a orientação indicada.
    SheetConfig a4Config = config;
    a4Config.formatName = QStringLiteral("A4");
    const SheetGeometry a4Landscape = SheetLayout::geometry(a4Config);
    QVERIFY(a4Landscape.border.width() > a4Landscape.border.height());
    a4Config.landscape = false;
    const SheetGeometry a4Portrait = SheetLayout::geometry(a4Config);
    QVERIFY(a4Portrait.border.width() < a4Portrait.border.height());
    QVERIFY(qAbs(a4Landscape.border.width() -
                 a4Portrait.border.height()) < 1.0e-9);
    QVERIFY(qAbs(a4Landscape.border.height() -
                 a4Portrait.border.width()) < 1.0e-9);

    // Retrato troca largura e altura.
    SheetConfig portrait = config;
    portrait.landscape = false;
    const SheetGeometry rotated = SheetLayout::geometry(portrait);
    QVERIFY(qAbs(rotated.border.width() - geometry.border.height()) < 1.0e-9);
    QVERIFY(qAbs(rotated.border.height() - geometry.border.width()) < 1.0e-9);

    // Num A4 em retrato o carimbo não pode ultrapassar a área útil.
    SheetConfig small = config;
    small.formatName = QStringLiteral("A4");
    small.landscape = false;
    const SheetGeometry tight = SheetLayout::geometry(small);
    QVERIFY(tight.valid);
    QVERIFY(tight.titleBlock.left >= tight.frame.left - 1.0e-9);
    QVERIFY(tight.titleBlock.width() <= tight.frame.width() + 1.0e-9);

    // Escala inválida invalida a geometria inteira.
    SheetConfig broken = config;
    broken.scaleDenominator = 0.0;
    QVERIFY(!SheetLayout::geometry(broken).valid);

    // O carimbo traz a escala montada e o formato resolvido.
    config.titleBlock.project = QStringLiteral("Residência Silva");
    config.titleBlock.responsible = QStringLiteral("Eng. Fulano");
    const QList<QPair<QString, QString>> fields =
        SheetLayout::titleBlockFields(config);
    QCOMPARE(fields.size(), 12);
    QCOMPARE(fields.at(0).first, QStringLiteral("Obra"));
    QCOMPARE(fields.at(0).second, QStringLiteral("Residência Silva"));
    bool foundScale = false;
    for (const QPair<QString, QString> &field : fields) {
        if (field.first == QStringLiteral("Escala")) {
            QCOMPARE(field.second, QStringLiteral("1:50"));
            foundScale = true;
        }
    }
    QVERIFY(foundScale);
}

void ElectricalModelTest::roomRequirementsFindMissingPoints()
{
    ElectricalPoint kitchenLight;
    kitchenLight.id = QStringLiteral("l1");
    kitchenLight.type = QStringLiteral("LUZ");
    kitchenLight.circuit = QStringLiteral("C1");
    kitchenLight.room = QStringLiteral("Cozinha");

    ElectricalPoint kitchenOutlet = kitchenLight;
    kitchenOutlet.id = QStringLiteral("t1");
    kitchenOutlet.type = QStringLiteral("TUG");
    ElectricalPoint secondKitchenOutlet = kitchenOutlet;
    secondKitchenOutlet.id = QStringLiteral("t2");

    ElectricalPoint bathroomLight = kitchenLight;
    bathroomLight.id = QStringLiteral("l2");
    bathroomLight.room = QStringLiteral("Banho 1");
    ElectricalPoint bathroomOutlet = bathroomLight;
    bathroomOutlet.id = QStringLiteral("t3");
    bathroomOutlet.type = QStringLiteral("TUG");

    RoomConfig kitchen;
    kitchen.name = QStringLiteral("Cozinha");
    kitchen.category = RoomRequirementsAnalyzer::inferCategory(kitchen.name);
    kitchen.areaSquareMeters = 10.0;
    kitchen.perimeterMeters = 13.6;

    RoomConfig bathroom;
    bathroom.name = QStringLiteral("Banho 1");
    bathroom.category = RoomRequirementsAnalyzer::inferCategory(bathroom.name);
    bathroom.areaSquareMeters = 4.0;

    RoomConfig pending;
    pending.name = QStringLiteral("Sala");
    pending.category = QStringLiteral("GENERAL");
    pending.areaSquareMeters = 10.0;

    RoomRequirementRules rules;
    const RoomRequirementsAnalysis analysis = RoomRequirementsAnalyzer::analyze(
        {kitchenLight, kitchenOutlet, secondKitchenOutlet,
         bathroomLight, bathroomOutlet},
        {kitchen, bathroom, pending}, rules);

    QCOMPARE(RoomRequirementsAnalyzer::inferCategory(QStringLiteral("Cozinha")),
             QStringLiteral("SERVICE"));
    QCOMPARE(RoomRequirementsAnalyzer::inferCategory(QStringLiteral("Banho 2")),
             QStringLiteral("BATHROOM"));
    QCOMPARE(analysis.results.size(), 3);
    QCOMPARE(analysis.configuredRoomCount, 2);
    QCOMPARE(analysis.compliantRoomCount, 1);
    QCOMPARE(analysis.pendingRoomCount, 1);
    QCOMPARE(analysis.missingLightingPoints, 0);
    QCOMPARE(analysis.missingOutletPoints, 2);

    const RoomRequirementResult kitchenResult = analysis.results.at(1);
    QCOMPARE(kitchenResult.room, QStringLiteral("Cozinha"));
    QCOMPARE(kitchenResult.requiredLightingPoints, 1);
    QCOMPARE(kitchenResult.requiredOutletPoints, 4);
    QCOMPARE(kitchenResult.installedOutletPoints, 2);
    QCOMPARE(kitchenResult.referenceLightingLoadVA, 160.0);
    QCOMPARE(kitchenResult.referenceOutletLoadVA, 1900.0);
    QVERIFY(!kitchenResult.meetsRequirements);
    QVERIFY(kitchenResult.status.contains(QStringLiteral("2 tomada")));

    const QString csv = RoomRequirementsAnalyzer::buildCsv(analysis, rules);
    QVERIFY(csv.contains(QStringLiteral("VERIFICAÇÃO DE AMBIENTES ELECTRICAD")));
    QVERIFY(csv.contains(QStringLiteral("Cozinha")));
    QVERIFY(csv.contains(QStringLiteral("TUG faltantes;2")));
}
void ElectricalModelTest::roomDetectorRecognizesNearestLabels()
{
    ElectricalPoint kitchen;
    kitchen.id = QStringLiteral("p1");
    kitchen.type = QStringLiteral("TUG");
    kitchen.x = 1.0;
    kitchen.y = 0.0;
    ElectricalPoint bathroom = kitchen;
    bathroom.id = QStringLiteral("p2");
    bathroom.x = 9.0;
    ElectricalPoint far = kitchen;
    far.id = QStringLiteral("p3");
    far.x = 30.0;
    ElectricalPoint assigned = kitchen;
    assigned.id = QStringLiteral("p4");
    assigned.room = QStringLiteral("Sala");

    DrawingTextLabel kitchenLabel;
    kitchenLabel.text = QStringLiteral("{\\fArial;COZINHA}\\P12,5 m²");
    kitchenLabel.layer = QStringLiteral("ARQUITETURA");
    DrawingTextLabel bathroomLabel;
    bathroomLabel.text = QStringLiteral("Banho 1");
    bathroomLabel.layer = QStringLiteral("ARQUITETURA");
    bathroomLabel.x = 10.0;
    DrawingTextLabel ignoredText;
    ignoredText.text = QStringLiteral("PORTA 80 x 210");
    ignoredText.layer = QStringLiteral("ESQUADRIAS");
    DrawingTextLabel generatedText;
    generatedText.text = QStringLiteral("Sala");
    generatedText.layer = QStringLiteral("ELECTRICAD_QUADRO");
    generatedText.x = 30.0;

    RoomDetectionRules rules;
    rules.maximumDistance = 5.0;
    const RoomDetectionResult detection = RoomDetector::analyze(
        {kitchen, bathroom, far, assigned},
        {kitchenLabel, bathroomLabel, ignoredText, generatedText}, rules);

    QVERIFY(RoomDetector::isLikelyRoomLabel(QStringLiteral("DORM. 2")));
    QVERIFY(RoomDetector::isLikelyRoomLabel(QStringLiteral("BWC")));
    QCOMPARE(RoomDetector::cleanRoomLabel(kitchenLabel.text),
             QStringLiteral("COZINHA"));
    QCOMPARE(detection.candidates.size(), 2);
    QCOMPARE(detection.eligiblePointCount, 3);
    QCOMPARE(detection.recommendedPointCount, 2);
    QCOMPARE(detection.unmatchedPointCount, 1);
    QCOMPARE(detection.ignoredAssignedPointCount, 1);
    QMap<QString, RoomDetectionAssignment> assignments;
    for (const RoomDetectionAssignment &assignment : detection.assignments) {
        assignments.insert(assignment.pointId, assignment);
    }
    QCOMPARE(assignments.value(kitchen.id).suggestedRoom,
             QStringLiteral("COZINHA"));
    QCOMPARE(assignments.value(bathroom.id).suggestedRoom,
             QStringLiteral("Banho 1"));
    QVERIFY(!assignments.value(far.id).hasSuggestion);
    const QString csv = RoomDetector::buildCsv(detection, rules);
    QVERIFY(csv.contains(QStringLiteral("TEXTOS DE AMBIENTE")));
    QVERIFY(csv.contains(QStringLiteral("COZINHA")));
}

void ElectricalModelTest::roomDetectorFlagsAmbiguousLabels()
{
    ElectricalPoint point;
    point.id = QStringLiteral("p1");
    point.type = QStringLiteral("LUZ");
    point.x = 1.0;

    DrawingTextLabel roomA;
    roomA.text = QStringLiteral("Sala");
    roomA.layer = QStringLiteral("TEXTOS");
    DrawingTextLabel roomB;
    roomB.text = QStringLiteral("Banho 1");
    roomB.layer = QStringLiteral("TEXTOS");
    roomB.x = 2.0;
    ElectricalPoint studioPoint = point;
    studioPoint.id = QStringLiteral("p2");
    studioPoint.x = 20.0;
    DrawingTextLabel studio;
    studio.text = QStringLiteral("Ateliê");
    studio.layer = QStringLiteral("TEXTOS");
    studio.x = 20.0;

    RoomDetectionRules rules;
    rules.maximumDistance = 10.0;
    rules.additionalRoomNames.append(QStringLiteral("Ateliê"));
    const RoomDetectionResult detection = RoomDetector::analyze(
        {point, studioPoint}, {roomA, roomB, studio}, rules);

    QCOMPARE(detection.assignments.size(), 2);
    QVERIFY(detection.assignments.first().hasSuggestion);
    QVERIFY(!detection.assignments.first().recommended);
    QCOMPARE(detection.ambiguousPointCount, 1);
    QCOMPARE(detection.recommendedPointCount, 1);
    QVERIFY(detection.assignments.first().status.startsWith(
        QStringLiteral("Revisar")));
    QCOMPARE(detection.assignments.at(1).suggestedRoom, QStringLiteral("Ateliê"));
    QVERIFY(detection.assignments.at(1).recommended);
}

void ElectricalModelTest::roomContainmentAssignsPointsInsideNamedContours()
{
    DrawingPolyline kitchen;
    kitchen.id = QStringLiteral("kitchen");
    kitchen.layer = ElectricalModel::roomContoursLayer();
    kitchen.closed = true;
    kitchen.vertices = {QPointF(0.0, 0.0), QPointF(4.0, 0.0),
                        QPointF(4.0, 4.0), QPointF(0.0, 4.0)};
    DrawingPolyline bathroom = kitchen;
    bathroom.id = QStringLiteral("bathroom");
    bathroom.vertices = {QPointF(5.0, 0.0), QPointF(8.0, 0.0),
                         QPointF(8.0, 4.0), QPointF(5.0, 4.0)};

    DrawingTextLabel kitchenLabel;
    kitchenLabel.text = QStringLiteral("Cozinha");
    kitchenLabel.layer = QStringLiteral("TEXTOS");
    kitchenLabel.x = 2.0;
    kitchenLabel.y = 2.0;
    DrawingTextLabel bathroomLabel;
    bathroomLabel.text = QStringLiteral("Banho 1");
    bathroomLabel.layer = QStringLiteral("TEXTOS");
    bathroomLabel.x = 6.0;
    bathroomLabel.y = 2.0;

    ElectricalPoint kitchenPoint;
    kitchenPoint.id = QStringLiteral("p-kitchen");
    kitchenPoint.type = QStringLiteral("TUG");
    kitchenPoint.x = 1.0;
    kitchenPoint.y = 1.0;
    ElectricalPoint bathroomPoint = kitchenPoint;
    bathroomPoint.id = QStringLiteral("p-bathroom");
    bathroomPoint.x = 7.0;
    ElectricalPoint outsidePoint = kitchenPoint;
    outsidePoint.id = QStringLiteral("p-outside");
    outsidePoint.x = 20.0;
    ElectricalPoint assignedPoint = kitchenPoint;
    assignedPoint.id = QStringLiteral("p-assigned");
    assignedPoint.room = QStringLiteral("Sala");

    RoomContainmentRules rules;
    rules.layerFilter = ElectricalModel::roomContoursLayer();
    const RoomContainmentResult result = RoomContainment::analyze(
        {kitchenPoint, bathroomPoint, outsidePoint, assignedPoint},
        {kitchen, bathroom}, {kitchenLabel, bathroomLabel}, rules);

    QCOMPARE(result.validContourCount, 2);
    QCOMPARE(result.namedContourCount, 2);
    QCOMPARE(result.eligiblePointCount, 3);
    QCOMPARE(result.recommendedPointCount, 2);
    QCOMPARE(result.unmatchedPointCount, 1);
    QCOMPARE(result.ignoredAssignedPointCount, 1);
    QMap<QString, RoomContainmentAssignment> assignments;
    for (const RoomContainmentAssignment &assignment : result.assignments) {
        assignments.insert(assignment.pointId, assignment);
    }
    QCOMPARE(assignments.value(kitchenPoint.id).suggestedRoom,
             QStringLiteral("Cozinha"));
    QCOMPARE(assignments.value(bathroomPoint.id).suggestedRoom,
             QStringLiteral("Banho 1"));
    QVERIFY(!assignments.value(outsidePoint.id).hasSuggestion);
    const QString csv = RoomContainment::buildCsv(result, rules);
    QVERIFY(csv.contains(QStringLiteral("CONTORNOS IDENTIFICADOS")));
    QVERIFY(csv.contains(QStringLiteral("p-kitchen")));
}

void ElectricalModelTest::roomContainmentPrefersSmallestAndRejectsAmbiguous()
{
    DrawingPolyline outer;
    outer.id = QStringLiteral("outer");
    outer.layer = QStringLiteral("AMBIENTES");
    outer.closed = true;
    outer.vertices = {QPointF(0.0, 0.0), QPointF(10.0, 0.0),
                      QPointF(10.0, 10.0), QPointF(0.0, 10.0)};
    DrawingPolyline inner = outer;
    inner.id = QStringLiteral("inner");
    inner.vertices = {QPointF(2.0, 2.0), QPointF(4.0, 2.0),
                      QPointF(4.0, 4.0), QPointF(2.0, 4.0)};
    DrawingPolyline ambiguous = outer;
    ambiguous.id = QStringLiteral("ambiguous");
    ambiguous.vertices = {QPointF(12.0, 0.0), QPointF(16.0, 0.0),
                          QPointF(16.0, 4.0), QPointF(12.0, 4.0)};

    DrawingTextLabel sala;
    sala.text = QStringLiteral("Sala");
    sala.x = 8.0;
    sala.y = 8.0;
    DrawingTextLabel banho;
    banho.text = QStringLiteral("Banho 1");
    banho.x = 3.0;
    banho.y = 3.0;
    DrawingTextLabel cozinha;
    cozinha.text = QStringLiteral("Cozinha");
    cozinha.x = 13.0;
    cozinha.y = 1.0;
    DrawingTextLabel lavanderia;
    lavanderia.text = QStringLiteral("Lavanderia");
    lavanderia.x = 15.0;
    lavanderia.y = 1.0;

    ElectricalPoint innerPoint;
    innerPoint.id = QStringLiteral("p-inner");
    innerPoint.type = QStringLiteral("LUZ");
    innerPoint.x = 3.0;
    innerPoint.y = 3.5;
    ElectricalPoint outerPoint = innerPoint;
    outerPoint.id = QStringLiteral("p-outer");
    outerPoint.x = 8.0;
    outerPoint.y = 2.0;
    ElectricalPoint ambiguousPoint = innerPoint;
    ambiguousPoint.id = QStringLiteral("p-ambiguous");
    ambiguousPoint.x = 14.0;
    ambiguousPoint.y = 2.0;

    RoomContainmentRules rules;
    rules.layerFilter = QStringLiteral("AMBIENTES");
    const RoomContainmentResult result = RoomContainment::analyze(
        {innerPoint, outerPoint, ambiguousPoint},
        {outer, inner, ambiguous},
        {sala, banho, cozinha, lavanderia}, rules);

    QCOMPARE(result.namedContourCount, 3);
    QCOMPARE(result.ambiguousContourCount, 1);
    QCOMPARE(result.recommendedPointCount, 2);
    QCOMPARE(result.ambiguousPointCount, 1);
    QMap<QString, RoomContainmentAssignment> assignments;
    for (const RoomContainmentAssignment &assignment : result.assignments) {
        assignments.insert(assignment.pointId, assignment);
    }
    QCOMPARE(assignments.value(innerPoint.id).suggestedRoom,
             QStringLiteral("Banho 1"));
    QCOMPARE(assignments.value(outerPoint.id).suggestedRoom,
             QStringLiteral("Sala"));
    QVERIFY(!assignments.value(ambiguousPoint.id).hasSuggestion);
    QVERIFY(assignments.value(ambiguousPoint.id).status.startsWith(
        QStringLiteral("Revisar")));
}
void ElectricalModelTest::roomWallsMeasureSeparateRoomsAndUnits()
{
    for (double unit : {1.0, 0.01, 0.001}) for (double angle : {0.0, 0.4}) {
        const auto transform = [=](QPointF p) {
            return (QPointF(p.x() * std::cos(angle) - p.y() * std::sin(angle),
                             p.x() * std::sin(angle) + p.y() * std::cos(angle)) + QPointF(57, 11)) / unit;
        };
        QList<WallSegment> lines = {
            {{0, 0}, {8, 0}}, {{8, 0}, {8, 3}}, {{8, 3}, {0, 3}}, {{0, 3}, {0, 0}},
            {{4, 0}, {4, 3}}, {{1, 0}, {3, 0}}, // Sobreposição e junções em T.
            {{1, 3}, {1, 2.5}}}; // Ramo solto não reduz a área do cômodo.
        for (auto &s : lines) { s.start = transform(s.start); s.end = transform(s.end); }
        const auto kitchen = transform({2, 1}), bath = transform({6, 1});
        QList<DrawingTextLabel> labels = {{QStringLiteral("COZINHA"), QStringLiteral("TEXTOS"), kitchen.x(), kitchen.y()},
                                         {QStringLiteral("BANHO 1"), QStringLiteral("TEXTOS"), bath.x(), bath.y()}};
        RoomMeasurementRules rules;
        rules.drawingUnitToMeters = unit; rules.layerFilter = QStringLiteral("PAREDES");
        rules.closeAlignedOpenings = false;
        const auto result = RoomGeometry::analyzeWalls(lines, labels, {}, rules);
        QVERIFY(result.geometryWarning.isEmpty());
        QCOMPARE(result.recommendedRoomCount, 2);
        for (const auto &measurement : result.measurements) {
            QVERIFY(measurement.hasContour);
            QVERIFY(std::abs(measurement.areaSquareMeters - 12.0) < 1e-7);
            QVERIFY(std::abs(measurement.perimeterMeters - 14.0) < 1e-7);
        }
        std::reverse(lines.begin(), lines.end());
        for (auto &line : lines) std::swap(line.start, line.end);
        const auto reverse = RoomGeometry::analyzeWalls(lines, labels, {}, rules);
        QCOMPARE(reverse.recommendedRoomCount, 2);
        QVERIFY(std::abs(reverse.measurements.first().areaSquareMeters - 12.0) < 1e-7);
    }
}

void ElectricalModelTest::roomWallsSuggestOpeningsForReview()
{
    RoomMeasurementRules rules;
    rules.layerFilter = QStringLiteral("PAREDES");
    QList<WallSegment> lines = {
        {{0, 0}, {1.5, 0}}, {{2.3, 0}, {4, 0}}, {{4, 0}, {4, 3}},
        {{4, 3}, {0, 3}}, {{0, 3}, {0, 0}}};
    const QList<DrawingTextLabel> labels = {{QStringLiteral("COZINHA"), QStringLiteral("TEXTOS"), 2, 1}};
    rules.closeAlignedOpenings = false;
    auto result = RoomGeometry::analyzeWalls(lines, labels, {}, rules);
    QCOMPARE(result.unmatchedRoomCount, 1);
    QVERIFY(!result.measurements.first().hasContour);
    rules.closeAlignedOpenings = true;
    result = RoomGeometry::analyzeWalls(lines, labels, {}, rules);
    QCOMPARE(result.inferredSegments.size(), 1);
    QCOMPARE(result.ambiguousRoomCount, 1);
    QCOMPARE(result.recommendedRoomCount, 0);
    QVERIFY(result.measurements.first().hasContour);
    QCOMPARE(result.measurements.first().areaSquareMeters, 12.0);
    QCOMPARE(result.measurements.first().perimeterMeters, 14.0);
    QVERIFY(result.measurements.first().status.contains(QStringLiteral("fechamento sugerido")));
    QVERIFY(RoomGeometry::buildCsv(result, rules).contains(QStringLiteral("Automático pelas linhas")));
    // Vão largo não recebe uma parede inventada.
    lines[0].end = QPointF(1, 0); lines[1].start = QPointF(3, 0);
    result = RoomGeometry::analyzeWalls(lines, labels, {}, rules);
    QCOMPARE(result.unmatchedRoomCount, 1);
    QVERIFY(result.inferredSegments.isEmpty());
}

void ElectricalModelTest::roomWallsFlagNamesAndInteriorIslands()
{
    RoomMeasurementRules rules;
    rules.layerFilter = QStringLiteral("PAREDES"); rules.closeAlignedOpenings = false;
    QList<WallSegment> lines = {{{0, 0}, {4, 0}}, {{4, 0}, {4, 3}}, {{4, 3}, {0, 3}}, {{0, 3}, {0, 0}}};
    QList<DrawingTextLabel> labels = {{QStringLiteral("COZINHA"), {}, 2, 1}, {QStringLiteral("SALA"), {}, 3, 1}};
    RoomConfig existing;
    existing.name = QStringLiteral("COZINHA"); existing.areaSquareMeters = 12; existing.perimeterMeters = 14;
    auto result = RoomGeometry::analyzeWalls(lines, labels, {existing}, rules);
    QCOMPARE(result.ignoredMeasuredRoomCount, 1);
    QCOMPARE(result.ambiguousRoomCount, 1);
    QVERIFY(!result.measurements.first().recommended);
    QVERIFY(result.measurements.first().status.contains(QStringLiteral("2 nomes")));
    labels.removeLast();
    // Pilar de 0,04 m²: menor que o filtro de área dos cômodos, mas relevante.
    lines.append({{1, 1}, {1.2, 1}}); lines.append({{1.2, 1}, {1.2, 1.2}});
    lines.append({{1.2, 1.2}, {1, 1.2}}); lines.append({{1, 1.2}, {1, 1}});
    result = RoomGeometry::analyzeWalls(lines, labels, {}, rules);
    QCOMPARE(result.ambiguousRoomCount, 1);
    QVERIFY(result.measurements.first().status.contains(QStringLiteral("área bruta")));
}

void ElectricalModelTest::roomWallsHandleGapsAndComplexityLimits()
{
    RoomMeasurementRules rules;
    rules.layerFilter = QStringLiteral("PAREDES"); rules.closeAlignedOpenings = false;
    const QList<DrawingTextLabel> labels = {{QStringLiteral("COZINHA"), {}, 2, 1}};
    QList<WallSegment> lines = {{{0, 0}, {4, 0}}, {{4, 0.003}, {4, 3}}, {{4, 3}, {0, 3}}, {{0, 3}, {0, 0}}};
    auto result = RoomGeometry::analyzeWalls(lines, labels, {}, rules);
    QCOMPARE(result.recommendedRoomCount, 1);
    QVERIFY(std::abs(result.measurements.first().areaSquareMeters - 12.0) < 0.01);
    // Leitura da camada não depende de existir uma polilinha fechada.
    FakeDocument document;
    for (const auto &line : lines) document.addPlanLine(rules.layerFilter, line.start, line.end);
    document.addPlanLine(QStringLiteral("MOVEIS"), QPointF(0, 1), QPointF(4, 1));
    QVERIFY(DrawingService::readClosedPolylines(&document).isEmpty());
    result = RoomGeometry::analyzeWalls(DrawingService::readWallSegments(&document, rules.layerFilter), labels, {}, rules);
    QCOMPARE(result.recommendedRoomCount, 1);
    while (lines.size() <= 1200) lines.append({{0, 0}, {4, 0}});
    result = RoomGeometry::analyzeWalls(lines, labels, {}, rules);
    QVERIFY(!result.geometryWarning.isEmpty());
    QCOMPARE(result.recommendedRoomCount, 0);
    rules.drawingUnitToMeters = 0.0;
    result = RoomGeometry::analyzeWalls({}, labels, {}, rules);
    QVERIFY(!result.geometryWarning.isEmpty());
}

void ElectricalModelTest::roomMeasurementFindsRectangle()
{
    DrawingPolyline contour;
    contour.id = QStringLiteral("room-1");
    contour.layer = ElectricalModel::roomContoursLayer();
    contour.closed = true;
    contour.vertices = {QPointF(0.0, 0.0), QPointF(4.0, 0.0),
                        QPointF(4.0, 3.0), QPointF(0.0, 3.0)};
    contour.bulges = {0.0, 0.0, 0.0, 0.0};
    DrawingTextLabel label;
    label.text = QStringLiteral("Cozinha");
    label.layer = QStringLiteral("TEXTOS");
    label.x = 2.0;
    label.y = 1.0;

    const RoomMeasurementResult result = RoomGeometry::analyze(
        {contour}, {label}, {}, RoomMeasurementRules {});
    double directArea = 0.0;
    double directPerimeter = 0.0;
    QVERIFY(RoomGeometry::measurePolyline(
        contour, 1.0, &directArea, &directPerimeter));
    QVERIFY(std::abs(directArea - 12.0) < 0.000001);
    QVERIFY(std::abs(directPerimeter - 14.0) < 0.000001);

    QCOMPARE(result.closedContourCount, 1);
    QCOMPARE(result.recommendedRoomCount, 1);
    QCOMPARE(result.measurements.size(), 1);
    const RoomContourMeasurement measured = result.measurements.first();
    QVERIFY(measured.recommended);
    QVERIFY(std::abs(measured.areaSquareMeters - 12.0) < 0.000001);
    QVERIFY(std::abs(measured.perimeterMeters - 14.0) < 0.000001);
    QVERIFY(RoomGeometry::buildCsv(result, RoomMeasurementRules {})
                .contains(QStringLiteral("12.000;14.000")));
}

void ElectricalModelTest::roomMeasurementConvertsUnitsAndUsesSmallestContour()
{
    DrawingPolyline outer;
    outer.id = QStringLiteral("outer");
    outer.layer = QStringLiteral("PAREDES");
    outer.closed = true;
    outer.vertices = {QPointF(-1000.0, -1000.0), QPointF(10000.0, -1000.0),
                      QPointF(10000.0, 8000.0), QPointF(-1000.0, 8000.0)};
    DrawingPolyline room = outer;
    room.id = QStringLiteral("inner");
    room.vertices = {QPointF(0.0, 0.0), QPointF(4000.0, 0.0),
                     QPointF(4000.0, 3000.0), QPointF(0.0, 3000.0)};
    DrawingTextLabel label;
    label.text = QStringLiteral("Banho 1");
    label.x = 2000.0;
    label.y = 1500.0;
    RoomMeasurementRules rules;
    rules.drawingUnitToMeters = 0.001;
    rules.drawingUnitLabel = QStringLiteral("milímetros");

    const RoomMeasurementResult result = RoomGeometry::analyze(
        {outer, room}, {label}, {}, rules);

    QCOMPARE(result.closedContourCount, 2);
    QCOMPARE(result.measurements.first().contourId, QStringLiteral("inner"));    QCOMPARE(RoomGeometry::findSmallestContainingPolyline(
                 {outer, room}, QPointF(2000.0, 1500.0),
                 QStringLiteral("PAREDES")),
             1);
    QCOMPARE(RoomGeometry::findSmallestContainingPolyline(
                 {outer, room}, QPointF(2000.0, 1500.0),
                 QStringLiteral("OUTRA_CAMADA")),
             -1);
    QVERIFY(std::abs(result.measurements.first().areaSquareMeters - 12.0) < 0.000001);
    QVERIFY(std::abs(result.measurements.first().perimeterMeters - 14.0) < 0.000001);

    RoomConfig configured;
    configured.name = QStringLiteral("Banho 1");
    configured.areaSquareMeters = 12.0;
    configured.perimeterMeters = 14.0;
    const RoomMeasurementResult ignored = RoomGeometry::analyze(
        {room}, {label}, {configured}, rules);
    QCOMPARE(ignored.ignoredMeasuredRoomCount, 1);
    QVERIFY(ignored.measurements.isEmpty());
}

void ElectricalModelTest::roomMeasurementFlagsSharedContour()
{
    DrawingPolyline contour;
    contour.id = QStringLiteral("shared");
    contour.closed = true;
    contour.vertices = {QPointF(0.0, 0.0), QPointF(5.0, 0.0),
                        QPointF(5.0, 4.0), QPointF(0.0, 4.0)};
    DrawingTextLabel sala;
    sala.text = QStringLiteral("Sala");
    sala.x = 1.0;
    sala.y = 1.0;
    DrawingTextLabel banho;
    banho.text = QStringLiteral("Banho 1");
    banho.x = 4.0;
    banho.y = 1.0;

    const RoomMeasurementResult result = RoomGeometry::analyze(
        {contour}, {sala, banho}, {}, RoomMeasurementRules {});

    QCOMPARE(result.measurements.size(), 2);
    QCOMPARE(result.recommendedRoomCount, 0);
    QCOMPARE(result.ambiguousRoomCount, 2);
    QVERIFY(!result.measurements.first().recommended);
    QVERIFY(result.measurements.first().status.contains(QStringLiteral("2 nomes")));
}

void ElectricalModelTest::roomMeasurementIncludesCurvedSegments()
{
    DrawingPolyline sector;
    sector.id = QStringLiteral("curved");
    sector.closed = true;
    sector.vertices = {QPointF(0.0, 0.0), QPointF(1.0, 0.0),
                       QPointF(0.0, 1.0)};
    sector.bulges = {0.0, std::tan(3.14159265358979323846 / 8.0), 0.0};
    DrawingTextLabel label;
    label.text = QStringLiteral("Lavabo");
    label.x = 0.3;
    label.y = 0.3;

    const RoomMeasurementResult result = RoomGeometry::analyze(
        {sector}, {label}, {}, RoomMeasurementRules {});

    QCOMPARE(result.recommendedRoomCount, 1);
    QVERIFY(std::abs(result.measurements.first().areaSquareMeters -
                     3.14159265358979323846 / 4.0) < 0.000001);
    QVERIFY(std::abs(result.measurements.first().perimeterMeters -
                     (2.0 + 3.14159265358979323846 / 2.0)) < 0.000001);
}
void ElectricalModelTest::roomAnnotationsMatchMeasuredRooms()
{
    RoomConfig olderKitchen;
    olderKitchen.name = QStringLiteral("Cozinha");
    olderKitchen.areaSquareMeters = 12.0;
    olderKitchen.perimeterMeters = 14.0;
    olderKitchen.revision = 1;
    RoomConfig kitchen = olderKitchen;
    kitchen.areaSquareMeters = 13.0;
    kitchen.revision = 2;
    RoomConfig unmatched;
    unmatched.name = QStringLiteral("Sala");
    unmatched.areaSquareMeters = 18.0;
    unmatched.perimeterMeters = 17.0;
    DrawingTextLabel label;
    label.text = QStringLiteral("{\\fArial;COZINHA}\\P12,5 m²");
    label.layer = QStringLiteral("TEXTOS");
    label.x = 4.0;
    label.y = 3.0;

    const RoomAnnotationResult result = RoomAnnotations::build(
        {label}, {olderKitchen, kitchen, unmatched}, {}, true);

    QCOMPARE(result.measuredRoomCount, 2);
    QCOMPARE(result.matchedRoomCount, 1);
    QCOMPARE(result.unmatchedRoomCount, 1);
    QCOMPARE(result.annotations.size(), 1);
    QCOMPARE(result.annotations.first().room, QStringLiteral("Cozinha"));
    QCOMPARE(result.annotations.first().label,
             QStringLiteral("A=13 m²  P=14 m"));
    QCOMPARE(result.annotations.first().x, 4.0);
    QCOMPARE(result.annotations.first().y, 3.0);
    const RoomAnnotationResult areaOnly = RoomAnnotations::build(
        {label}, {kitchen}, {}, false);
    QCOMPARE(areaOnly.annotations.first().label, QStringLiteral("A=13 m²"));
}
void ElectricalModelTest::materialEstimateCountsDevicesAndLengths()
{
    ElectricalPoint point;
    point.id = QStringLiteral("p1");
    point.type = QStringLiteral("TUG");
    point.symbolVariant = QStringLiteral("TUG_BAIXA");
    point.circuit = QStringLiteral("C1");
    point.room = QStringLiteral("Cozinha");
    point.powerWatts = 300.0;
    point.powerUnit = QStringLiteral("VA");

    CircuitConfig config;
    config.id = QStringLiteral("C1");
    config.voltage = 127;
    config.phases = 1;
    config.breakerAmps = 20.0;
    config.cableSquareMm = 2.5;
    const QList<CircuitSummary> circuits =
        ElectricalModel::summarize({point}, {config});

    WiringConnection connection;
    connection.circuit = QStringLiteral("C1");
    connection.toPointId = point.id;
    connection.x1 = 0.0;
    connection.y1 = 0.0;
    connection.x2 = 3.0;
    connection.y2 = 4.0;
    connection.waypoints.append(QPointF(0.0, 4.0));
    connection.manualRouteId = QStringLiteral("route-1");
    connection.returnGroups = QStringList({QStringLiteral("S1")});

    BoardConfig board;
    board.id = QStringLiteral("QD1");
    board.phases = 2;
    board.mainBreakerAmps = 50.0;
    board.hasRcd = true;
    board.rcdAmps = 40.0;
    board.hasSpd = true;
    board.feederPhaseSquareMm = 16.0;
    board.feederProtectiveEarthSquareMm = 16.0;
    board.feederLengthMeters = 10.0;

    const MaterialEstimate estimate = MaterialEstimator::estimate(
        {point}, circuits, {connection}, {board}, true, 1.0, 10.0);

    QCOMPARE(estimate.connectionCount, 1);
    QCOMPARE(estimate.routeLengthMeters, 7.0);
    bool pointFound = false;
    bool conduitFound = false;
    bool phaseFound = false;
    bool returnFound = false;
    bool feederPhaseFound = false;
    bool feederProtectiveEarthFound = false;
    for (const MaterialItem &item : estimate.items) {
        if (item.description == QStringLiteral("Tomada baixa")) {
            pointFound = true;
            QCOMPARE(item.room, QStringLiteral("Cozinha"));
            QCOMPARE(item.quantity, 1.0);
        } else if (item.description == QStringLiteral("Eletroduto")) {
            conduitFound = true;
            QCOMPARE(item.quantity, 7.7);
        } else if (item.description == QStringLiteral("Condutor fase")) {
            phaseFound = true;
            QCOMPARE(item.quantity, 7.7);
        } else if (item.description == QStringLiteral("Condutor de retorno")) {
            returnFound = true;
            QCOMPARE(item.quantity, 7.7);
        } else if (item.description ==
                   QStringLiteral("Condutor fase do alimentador")) {
            feederPhaseFound = true;
            QCOMPARE(item.specification, QStringLiteral("16 mm²"));
            QCOMPARE(item.quantity, 22.0);
        } else if (item.description ==
                   QStringLiteral("Condutor de proteção do alimentador")) {
            feederProtectiveEarthFound = true;
            QCOMPARE(item.quantity, 11.0);
        }
    }
    QVERIFY(pointFound);
    QVERIFY(conduitFound);
    QVERIFY(phaseFound);
    QVERIFY(returnFound);
    QVERIFY(feederPhaseFound);
    QVERIFY(feederProtectiveEarthFound);

    const QString csv = MaterialEstimator::buildCsv(estimate, QStringLiteral("m"), 10.0);
    QVERIFY(csv.contains(QStringLiteral("LISTA DE MATERIAIS ELECTRICAD")));
    QVERIFY(csv.contains(QStringLiteral("Tomada baixa")));
    QVERIFY(csv.contains(QStringLiteral("Percurso sem reserva (m);7")));
    QVERIFY(csv.contains(QStringLiteral(";m;7,7;")));
}

void ElectricalModelTest::materialEstimateAddsVerticalRuns()
{
    ElectricalPoint outlet;
    outlet.id = QStringLiteral("p1");
    outlet.type = QStringLiteral("TUG");
    outlet.circuit = QStringLiteral("C1");
    outlet.symbolVariant = QStringLiteral("TUG_MEDIA");

    ElectricalPoint light;
    light.id = QStringLiteral("p2");
    light.type = QStringLiteral("LUZ");
    light.circuit = QStringLiteral("C1");
    light.symbolVariant = QStringLiteral("LUZ_TETO");

    CircuitSummary circuit;
    circuit.id = QStringLiteral("C1");
    circuit.configured = true;
    circuit.phases = 1;
    circuit.neutralRequired = true;
    circuit.protectiveEarth = true;
    circuit.automaticConductors = true;
    circuit.cableSquareMm = 2.5;

    WiringConnection toOutlet;
    toOutlet.circuit = QStringLiteral("C1");
    toOutlet.toPointId = outlet.id;
    toOutlet.x1 = 0.0;
    toOutlet.y1 = 0.0;
    toOutlet.x2 = 10.0;
    toOutlet.y2 = 0.0;

    WiringConnection toLight;
    toLight.circuit = QStringLiteral("C1");
    toLight.fromPointId = outlet.id;
    toLight.toPointId = light.id;
    toLight.x1 = 10.0;
    toLight.y1 = 0.0;
    toLight.x2 = 20.0;
    toLight.y2 = 0.0;

    bool tableOk = false;
    const QMap<QString, double> runs = MaterialEstimator::parseVerticalRuns(
        MaterialEstimator::defaultVerticalRunTable(), &tableOk);
    QVERIFY(tableOk);
    QCOMPARE(runs.value(QStringLiteral("TUG_MEDIA")), 1.3);
    QCOMPARE(runs.value(QStringLiteral("LUZ_TETO")), 0.0);

    // Sem a tabela, o comportamento é o anterior: só o plano do desenho.
    const MaterialEstimate flat = MaterialEstimator::estimate(
        {outlet, light}, {circuit}, {toOutlet, toLight},
        {}, true, 1.0, 0.0);
    QCOMPARE(flat.routeLengthMeters, 20.0);
    QCOMPARE(flat.verticalLengthMeters, 0.0);

    // Com a tabela, a tomada média acrescenta 1,3 m e a luz de teto nada.
    const MaterialEstimate withRuns = MaterialEstimator::estimate(
        {outlet, light}, {circuit}, {toOutlet, toLight},
        {}, true, 1.0, 0.0, runs);
    QCOMPARE(withRuns.routeLengthMeters, 20.0);
    QCOMPARE(withRuns.verticalLengthMeters, 1.3);

    // O eletroduto passa a somar percurso mais desnível.
    double conduitMeters = 0.0;
    for (const MaterialItem &item : withRuns.items) {
        if (item.category == QStringLiteral("Eletrodutos")) {
            conduitMeters += item.quantity;
        }
    }
    QVERIFY(qAbs(conduitMeters - 21.3) < 1.0e-9);

    // Um ponto ligado por mais de uma ligação conta o desnível uma vez só.
    WiringConnection duplicate = toOutlet;
    duplicate.x1 = 0.0;
    duplicate.y1 = 5.0;
    const MaterialEstimate repeated = MaterialEstimator::estimate(
        {outlet, light}, {circuit}, {toOutlet, duplicate, toLight},
        {}, true, 1.0, 0.0, runs);
    QCOMPARE(repeated.verticalLengthMeters, 1.3);

    // A reserva incide também sobre o desnível.
    const MaterialEstimate reserved = MaterialEstimator::estimate(
        {outlet, light}, {circuit}, {toOutlet, toLight},
        {}, true, 1.0, 10.0, runs);
    double reservedConduit = 0.0;
    for (const MaterialItem &item : reserved.items) {
        if (item.category == QStringLiteral("Eletrodutos")) {
            reservedConduit += item.quantity;
        }
    }
    QVERIFY(qAbs(reservedConduit - 21.3 * 1.1) < 1.0e-9);

    // Variante desconhecida não quebra: desnível zero.
    ElectricalPoint odd = outlet;
    odd.id = QStringLiteral("p3");
    odd.symbolVariant = QStringLiteral("INEXISTENTE");
    WiringConnection toOdd = toOutlet;
    toOdd.toPointId = odd.id;
    toOdd.x2 = 30.0;
    const MaterialEstimate unknown = MaterialEstimator::estimate(
        {odd}, {circuit}, {toOdd}, {}, true, 1.0, 0.0, runs);
    QCOMPARE(unknown.verticalLengthMeters, 0.0);

    // Tabela malformada é rejeitada.
    bool badOk = true;
    MaterialEstimator::parseVerticalRuns(QStringLiteral("TUG_MEDIA"), &badOk);
    QVERIFY(!badOk);

    const QString csv = MaterialEstimator::buildCsv(
        withRuns, QStringLiteral("m"), 0.0,
        MaterialEstimator::defaultVerticalRunTable());
    QVERIFY(csv.contains(QStringLiteral("Desnível vertical somado (m);1,3")));
    QVERIFY(csv.contains(QStringLiteral("TUG_MEDIA=1,3")));
}

void ElectricalModelTest::voltageDropUsesLongestManualPath()
{
    ElectricalPoint first;
    first.id = QStringLiteral("p1");
    first.type = QStringLiteral("TUG");
    first.circuit = QStringLiteral("C1");

    ElectricalPoint second = first;
    second.id = QStringLiteral("p2");

    CircuitSummary circuit;
    circuit.id = QStringLiteral("C1");
    circuit.description = QStringLiteral("Tomadas");
    circuit.configured = true;
    circuit.voltage = 127;
    circuit.phases = 1;
    circuit.powerFactor = 1.0;
    circuit.efficiency = 1.0;
    circuit.cableSquareMm = 2.5;
    circuit.totalPowerWatts = 1270.0;

    WiringConnection manual;
    manual.circuit = QStringLiteral("C1");
    manual.toPointId = first.id;
    manual.x1 = 0.0;
    manual.y1 = 0.0;
    manual.x2 = 3.0;
    manual.y2 = 4.0;
    manual.waypoints.append(QPointF(0.0, 4.0));
    manual.manualRouteId = QStringLiteral("manual-1");

    WiringConnection shorter;
    shorter.circuit = QStringLiteral("C1");
    shorter.toPointId = second.id;
    shorter.x1 = 0.0;
    shorter.y1 = 0.0;
    shorter.x2 = 3.0;
    shorter.y2 = 4.0;

    // Dois ramais saindo do quadro: cada um leva metade dos 10 A, porque
    // os pontos não têm potência própria declarada. O percurso manual de
    // 7 m é o mais desfavorável; o outro tem 5 m.
    const QList<VoltageDropResult> results = VoltageDropAnalyzer::analyze(
        {first, second}, {circuit}, {manual, shorter}, 1.0, 0.020, 0.0, 4.0);

    QCOMPARE(results.size(), 1);
    const VoltageDropResult result = results.first();
    QVERIFY(result.calculated);
    QVERIFY(result.withinLimit);
    QCOMPARE(result.lengthMeters, 7.0);
    QCOMPARE(result.currentAmps, 10.0);
    // Momento: 5 A no ramal de 7 m.
    QCOMPARE(result.currentMomentAmpMeters, 35.0);
    // 2 x 35 x (0,020 / 2,5) = 0,56 V
    QVERIFY(qAbs(result.voltageDropVolts - 0.56) < 1.0e-9);
    QCOMPARE(result.reactiveDropVolts, 0.0);
    QVERIFY(qAbs(result.voltageDropPercent - (0.56 / 127.0 * 100.0)) < 1.0e-9);
    QVERIFY(qAbs(result.minimumSectionSquareMm -
                 (2.0 * 0.020 * 35.0 / (127.0 * 0.04))) < 1.0e-9);

    // A reatância entra ponderada pelo seno, então só pesa com FP < 1.
    // Com fator unitário ela não altera nada.
    const VoltageDropResult unity = VoltageDropAnalyzer::analyze(
        {first, second}, {circuit}, {manual, shorter},
        1.0, 0.020, 0.0005, 4.0).first();
    QCOMPARE(unity.voltageDropVolts, result.voltageDropVolts);
    QCOMPARE(unity.reactiveDropVolts, 0.0);

    CircuitSummary inductive = circuit;
    inductive.powerFactor = 0.8;
    const VoltageDropResult withoutReactance = VoltageDropAnalyzer::analyze(
        {first, second}, {inductive}, {manual, shorter},
        1.0, 0.020, 0.0, 4.0).first();
    const VoltageDropResult withReactance = VoltageDropAnalyzer::analyze(
        {first, second}, {inductive}, {manual, shorter},
        1.0, 0.020, 0.0005, 4.0).first();
    QVERIFY(withReactance.reactiveDropVolts > 0.0);
    QVERIFY(withReactance.voltageDropVolts > withoutReactance.voltageDropVolts);
    QVERIFY(qAbs(withReactance.voltageDropVolts -
                 withoutReactance.voltageDropVolts -
                 withReactance.reactiveDropVolts) < 1.0e-9);

    const QString csv = VoltageDropAnalyzer::buildCsv(
        results, QStringLiteral("m"), 0.020, 0.0, 4.0);
    QVERIFY(csv.contains(QStringLiteral("ANÁLISE DE QUEDA DE TENSÃO ELECTRICAD")));
    QVERIFY(csv.contains(QStringLiteral("Reatância do condutor (ohm/m)")));
    QVERIFY(csv.contains(QStringLiteral("C1;;Tomadas;127;1;7;10;1;2,5;35;0,56")));
}

void ElectricalModelTest::voltageDropAccumulatesCurrentAlongBranches()
{
    // Cargas em cadeia: o trecho junto ao quadro carrega as duas, e só o
    // último trecho carrega uma. O modelo antigo levava a corrente cheia
    // por todo o percurso e superestimava a queda.
    ElectricalPoint near;
    near.id = QStringLiteral("p1");
    near.type = QStringLiteral("TUG");
    near.circuit = QStringLiteral("C1");

    ElectricalPoint far = near;
    far.id = QStringLiteral("p2");

    CircuitSummary circuit;
    circuit.id = QStringLiteral("C1");
    circuit.description = QStringLiteral("Tomadas");
    circuit.configured = true;
    circuit.voltage = 127;
    circuit.phases = 1;
    circuit.powerFactor = 1.0;
    circuit.efficiency = 1.0;
    circuit.cableSquareMm = 2.5;
    circuit.totalPowerWatts = 1270.0;

    WiringConnection boardToNear;
    boardToNear.circuit = QStringLiteral("C1");
    boardToNear.toPointId = near.id;
    boardToNear.x1 = 0.0;
    boardToNear.y1 = 0.0;
    boardToNear.x2 = 10.0;
    boardToNear.y2 = 0.0;

    WiringConnection nearToFar;
    nearToFar.circuit = QStringLiteral("C1");
    nearToFar.fromPointId = near.id;
    nearToFar.toPointId = far.id;
    nearToFar.x1 = 10.0;
    nearToFar.y1 = 0.0;
    nearToFar.x2 = 20.0;
    nearToFar.y2 = 0.0;

    const VoltageDropResult result = VoltageDropAnalyzer::analyze(
        {near, far}, {circuit}, {boardToNear, nearToFar},
        1.0, 0.020, 0.0, 10.0).first();

    QVERIFY(result.calculated);
    QCOMPARE(result.lengthMeters, 20.0);
    QCOMPARE(result.currentAmps, 10.0);
    // 10 A nos primeiros 10 m e 5 A nos 10 m seguintes: 100 + 50 = 150 A.m.
    // O modelo antigo daria 10 A x 20 m = 200 A.m.
    QCOMPARE(result.currentMomentAmpMeters, 150.0);
    // 2 x 150 x (0,020 / 2,5) = 2,4 V
    QVERIFY(qAbs(result.voltageDropVolts - 2.4) < 1.0e-9);
}

void ElectricalModelTest::voltageDropRejectsDisconnectedLoad()
{
    ElectricalPoint near;
    near.id = QStringLiteral("p1");
    near.type = QStringLiteral("TUG");
    near.circuit = QStringLiteral("C1");
    ElectricalPoint far = near;
    far.id = QStringLiteral("p2");

    CircuitSummary circuit;
    circuit.id = QStringLiteral("C1");
    circuit.configured = true;
    circuit.voltage = 127;
    circuit.phases = 1;
    circuit.powerFactor = 1.0;
    circuit.efficiency = 1.0;
    circuit.cableSquareMm = 2.5;
    circuit.totalPowerWatts = 1270.0;

    WiringConnection boardToNear;
    boardToNear.circuit = circuit.id;
    boardToNear.toPointId = near.id;
    boardToNear.x1 = 0.0;
    boardToNear.y1 = 0.0;
    boardToNear.x2 = 10.0;
    boardToNear.y2 = 0.0;

    const auto result = VoltageDropAnalyzer::analyze(
        {near, far}, {circuit}, {boardToNear},
        1.0, 0.020, 0.0, 10.0).first();
    QVERIFY(!result.calculated);
    QVERIFY(!result.withinLimit);
    QVERIFY(result.status.contains(QStringLiteral("sem percurso")));

    const auto connected = VoltageDropAnalyzer::analyze(
        {near}, {circuit}, {boardToNear},
        1.0, 0.020, 0.0, 10.0).first();
    QVERIFY(connected.calculated);
    QVERIFY(qAbs(connected.voltageDropVolts - 1.6) < 1.0e-9);
}

void ElectricalModelTest::voltageDropAddsFeederShare()
{
    ElectricalPoint load;
    load.id = QStringLiteral("p1");
    load.type = QStringLiteral("TUG");
    load.circuit = QStringLiteral("C1");

    CircuitSummary circuit;
    circuit.id = QStringLiteral("C1");
    circuit.description = QStringLiteral("Tomadas");
    circuit.configured = true;
    circuit.voltage = 127;
    circuit.phases = 1;
    circuit.powerFactor = 1.0;
    circuit.efficiency = 1.0;
    circuit.cableSquareMm = 2.5;
    circuit.totalPowerWatts = 1270.0;

    WiringConnection run;
    run.circuit = QStringLiteral("C1");
    run.toPointId = load.id;
    run.x1 = 0.0;
    run.y1 = 0.0;
    run.x2 = 10.0;
    run.y2 = 0.0;

    // Sem quadro configurado, o alimentador não contribui e a queda
    // acumulada é só a do circuito — comportamento anterior preservado.
    const VoltageDropResult alone = VoltageDropAnalyzer::analyze(
        {load}, {circuit}, {run}, 1.0, 0.020, 0.0, 4.0).first();
    QCOMPARE(alone.feederDropVolts, 0.0);
    QCOMPARE(alone.feederDropPercent, 0.0);
    QCOMPARE(alone.totalDropPercent, alone.voltageDropPercent);
    // Circuito: 10 A x 10 m = 100 A.m; 2 x 100 x 0,020 / 2,5 = 1,6 V
    QVERIFY(qAbs(alone.voltageDropVolts - 1.6) < 1.0e-9);
    QVERIFY(alone.withinLimit);

    BoardConfig board;
    board.voltage = 220;
    board.phases = 2;
    board.feederPhaseSquareMm = 10.0;
    board.feederLengthMeters = 30.0;

    const VoltageDropResult withFeeder = VoltageDropAnalyzer::analyze(
        {load}, {circuit}, {run}, 1.0, 0.020, 0.0, 4.0, board).first();

    // Alimentador: 10 A x 30 m = 300 A.m; 2 x 300 x 0,020 / 10 = 1,2 V
    // sobre 220 V, ou seja 0,545...%
    QVERIFY(qAbs(withFeeder.feederDropVolts - 1.2) < 1.0e-9);
    QVERIFY(qAbs(withFeeder.feederDropPercent - (1.2 / 220.0 * 100.0)) < 1.0e-9);

    // A parcela do circuito não muda; o acumulado é a soma dos percentuais.
    QCOMPARE(withFeeder.voltageDropVolts, alone.voltageDropVolts);
    QVERIFY(qAbs(withFeeder.totalDropPercent -
                 (withFeeder.voltageDropPercent +
                  withFeeder.feederDropPercent)) < 1.0e-9);
    QVERIFY(withFeeder.totalDropPercent > withFeeder.voltageDropPercent);

    // A seção mínima passa a mirar o que sobra do limite depois do
    // alimentador, então precisa ser maior que a calculada sem ele.
    QVERIFY(withFeeder.minimumSectionSquareMm >
            alone.minimumSectionSquareMm);

    // Um alimentador subdimensionado consome o limite inteiro sozinho.
    BoardConfig starved = board;
    starved.feederPhaseSquareMm = 1.5;
    starved.feederLengthMeters = 80.0;
    const VoltageDropResult overrun = VoltageDropAnalyzer::analyze(
        {load}, {circuit}, {run}, 1.0, 0.020, 0.0, 4.0, starved).first();
    QVERIFY(overrun.feederDropPercent > 4.0);
    QVERIFY(!overrun.withinLimit);
    QCOMPARE(overrun.minimumSectionSquareMm, 0.0);
    QVERIFY(overrun.status.contains(QStringLiteral("alimentador sozinho")));

    const QString csv = VoltageDropAnalyzer::buildCsv(
        {withFeeder}, QStringLiteral("m"), 0.020, 0.0, 4.0, board);
    QVERIFY(csv.contains(QStringLiteral("Alimentador: comprimento (m);30")));
    QVERIFY(csv.contains(QStringLiteral("Queda acumulada (%)")));
}

void ElectricalModelTest::boardHierarchyResolvesSupplyChain()
{
    // QGBT na origem, QD1 pendurado nele e QD2 pendurado no QD1.
    BoardConfig main;
    main.id = QStringLiteral("QGBT");
    main.feederLengthMeters = 12.0;

    BoardConfig first;
    first.id = QStringLiteral("QD1");
    first.supplierId = QStringLiteral("QGBT");
    first.feederLengthMeters = 20.0;

    BoardConfig second;
    second.id = QStringLiteral("QD2");
    second.supplierId = QStringLiteral("QD1");
    second.feederLengthMeters = 8.0;

    const QList<BoardConfig> boards = {main, first, second};

    const QList<BoardConfig> chain =
        BoardHierarchy::supplyChain(boards, QStringLiteral("QD2"));
    QCOMPARE(chain.size(), 3);
    QCOMPARE(chain.at(0).id, QStringLiteral("QD2"));
    QCOMPARE(chain.at(1).id, QStringLiteral("QD1"));
    QCOMPARE(chain.at(2).id, QStringLiteral("QGBT"));

    // O comprimento a montante do QD2 soma os três trechos.
    QCOMPARE(BoardHierarchy::totalFeederLengthMeters(
                 boards, QStringLiteral("QD2")), 40.0);
    QCOMPARE(BoardHierarchy::totalFeederLengthMeters(
                 boards, QStringLiteral("QD1")), 32.0);
    QCOMPARE(BoardHierarchy::totalFeederLengthMeters(
                 boards, QStringLiteral("QGBT")), 12.0);

    // Identificador em caixa diferente resolve igual.
    QCOMPARE(BoardHierarchy::supplyChain(boards, QStringLiteral("qd2")).size(), 3);

    const BoardHierarchyResult ok = BoardHierarchy::validate(boards);
    QVERIFY(ok.valid);
    QCOMPARE(ok.rootIds, QStringList({QStringLiteral("QGBT")}));

    // Circuito sem quadro declarado cai no principal.
    CircuitConfig loose;
    loose.id = QStringLiteral("C1");
    QCOMPARE(BoardHierarchy::boardIdForCircuit(boards, loose),
             QStringLiteral("QGBT"));
    CircuitConfig assigned = loose;
    assigned.boardId = QStringLiteral("QD2");
    QCOMPARE(BoardHierarchy::boardIdForCircuit(boards, assigned),
             QStringLiteral("QD2"));

    // Ciclo: QD1 alimentado pelo QD2 e QD2 pelo QD1.
    BoardConfig looped = first;
    looped.supplierId = QStringLiteral("QD2");
    const QList<BoardConfig> cyclic = {main, looped, second};
    QVERIFY(BoardHierarchy::supplyChain(cyclic, QStringLiteral("QD2")).isEmpty());
    QCOMPARE(BoardHierarchy::totalFeederLengthMeters(
                 cyclic, QStringLiteral("QD2")), 0.0);
    const BoardHierarchyResult cycle = BoardHierarchy::validate(cyclic);
    QVERIFY(!cycle.valid);

    // Alimentador inexistente é apontado.
    BoardConfig orphan = second;
    orphan.supplierId = QStringLiteral("QD9");
    const BoardHierarchyResult missing =
        BoardHierarchy::validate({main, first, orphan});
    QVERIFY(!missing.valid);
    QVERIFY(missing.issues.first().message.contains(QStringLiteral("não existe")));

    // Duas raízes: cada instalação tem uma entrada.
    BoardConfig secondRoot;
    secondRoot.id = QStringLiteral("QGBT2");
    const BoardHierarchyResult twoRoots =
        BoardHierarchy::validate({main, secondRoot});
    QVERIFY(!twoRoots.valid);
    QCOMPARE(twoRoots.rootIds.size(), 2);

    // Nenhuma raiz: todo quadro aponta para outro.
    BoardConfig hanging = main;
    hanging.supplierId = QStringLiteral("QD1");
    const BoardHierarchyResult rootless =
        BoardHierarchy::validate({hanging, first});
    QVERIFY(!rootless.valid);
    QVERIFY(rootless.rootIds.isEmpty());

    // Identificador repetido.
    const BoardHierarchyResult duplicated =
        BoardHierarchy::validate({main, main});
    QVERIFY(!duplicated.valid);
    QVERIFY(duplicated.issues.first().message.contains(
        QStringLiteral("repetido")));

    // Sem quadro nenhum.
    QVERIFY(!BoardHierarchy::validate({}).valid);
}

void ElectricalModelTest::voltageDropUsesWholeBoardChain()
{
    ElectricalPoint load;
    load.id = QStringLiteral("p1");
    load.type = QStringLiteral("TUG");
    load.circuit = QStringLiteral("C1");

    CircuitSummary circuit;
    circuit.id = QStringLiteral("C1");
    circuit.boardId = QStringLiteral("QD1");
    circuit.configured = true;
    circuit.voltage = 127;
    circuit.phases = 1;
    circuit.powerFactor = 1.0;
    circuit.efficiency = 1.0;
    circuit.cableSquareMm = 2.5;
    circuit.totalPowerWatts = 1270.0;

    WiringConnection run;
    run.circuit = QStringLiteral("C1");
    run.toPointId = load.id;
    run.x1 = 0.0;
    run.y1 = 0.0;
    run.x2 = 10.0;
    run.y2 = 0.0;

    BoardConfig main;
    main.id = QStringLiteral("QGBT");
    main.voltage = 220;
    main.phases = 2;
    main.feederPhaseSquareMm = 10.0;
    main.feederLengthMeters = 30.0;

    BoardConfig sub;
    sub.id = QStringLiteral("QD1");
    sub.supplierId = QStringLiteral("QGBT");
    sub.voltage = 220;
    sub.phases = 2;
    sub.feederPhaseSquareMm = 10.0;
    sub.feederLengthMeters = 30.0;

    // Só o quadro, como antes: conta 30 m de alimentador.
    const VoltageDropResult single = VoltageDropAnalyzer::analyze(
        {load}, {circuit}, {run}, 1.0, 0.020, 0.0, 4.0, sub).first();

    // Com a cadeia, os 30 m do QD1 mais os 30 m do QGBT.
    const VoltageDropResult chained = VoltageDropAnalyzer::analyze(
        {load}, {circuit}, {run}, 1.0, 0.020, 0.0, 4.0, sub,
        {main, sub}).first();

    QVERIFY(chained.feederDropVolts > single.feederDropVolts);
    QVERIFY(qAbs(chained.feederDropVolts - 2.0 * single.feederDropVolts)
            < 1.0e-9);
    QVERIFY(chained.totalDropPercent > single.totalDropPercent);
    // A parcela do circuito não muda; só a de montante.
    QCOMPARE(chained.voltageDropVolts, single.voltageDropVolts);
}

void ElectricalModelTest::voltageDropUsesCircuitBoardAndDownstreamLoad()
{
    ElectricalPoint rootLoad;
    rootLoad.id = QStringLiteral("p1");
    rootLoad.type = QStringLiteral("TUG");
    rootLoad.circuit = QStringLiteral("C1");
    ElectricalPoint subLoad = rootLoad;
    subLoad.id = QStringLiteral("p2");
    subLoad.circuit = QStringLiteral("C2");

    CircuitSummary rootCircuit;
    rootCircuit.id = QStringLiteral("C1");
    rootCircuit.boardId = QStringLiteral("QGBT");
    rootCircuit.configured = true;
    rootCircuit.voltage = 220;
    rootCircuit.phases = 2;
    rootCircuit.powerFactor = 1.0;
    rootCircuit.efficiency = 1.0;
    rootCircuit.cableSquareMm = 2.5;
    rootCircuit.totalPowerWatts = 2200.0;
    CircuitSummary subCircuit = rootCircuit;
    subCircuit.id = QStringLiteral("C2");
    subCircuit.boardId = QStringLiteral("QD1");

    WiringConnection rootRun;
    rootRun.circuit = rootCircuit.id;
    rootRun.toPointId = rootLoad.id;
    rootRun.x2 = 1.0;
    WiringConnection subRun = rootRun;
    subRun.circuit = subCircuit.id;
    subRun.toPointId = subLoad.id;

    BoardConfig main;
    main.id = QStringLiteral("QGBT");
    main.voltage = 220;
    main.phases = 2;
    main.feederPhaseSquareMm = 10.0;
    main.feederLengthMeters = 10.0;
    BoardConfig sub;
    sub.id = QStringLiteral("QD1");
    sub.supplierId = main.id;
    sub.voltage = 220;
    sub.phases = 2;
    sub.feederPhaseSquareMm = 5.0;
    sub.feederLengthMeters = 20.0;

    const QList<VoltageDropResult> results = VoltageDropAnalyzer::analyze(
        {rootLoad, subLoad}, {rootCircuit, subCircuit}, {rootRun, subRun},
        1.0, 0.020, 0.0, 4.0, main, {main, sub});
    QCOMPARE(results.size(), 2);
    const VoltageDropResult atRoot = results.at(0);
    const VoltageDropResult atSub = results.at(1);

    QCOMPARE(atRoot.boardId, QStringLiteral("QGBT"));
    QCOMPARE(atSub.boardId, QStringLiteral("QD1"));
    // O trecho da origem ao QGBT carrega C1 e C2: 20 A.
    QVERIFY(qAbs(atRoot.feederDropVolts - 0.8) < 1.0e-9);
    // C2 soma o trecho do QGBT (0,8 V) e o do QD1 (1,6 V).
    QVERIFY(qAbs(atSub.feederDropVolts - 2.4) < 1.0e-9);
    QVERIFY(atSub.feederDropPercent > atRoot.feederDropPercent);
    QVERIFY(atSub.voltageAtLoad < atRoot.voltageAtLoad);

    const QString csv = VoltageDropAnalyzer::buildCsv(
        results, QStringLiteral("m"), 0.020, 0.0, 4.0, main, {main, sub});
    QVERIFY(csv.contains(QStringLiteral("ALIMENTADORES DOS QUADROS")));
    QVERIFY(csv.contains(QStringLiteral(
        "QD1;QGBT;220;2;5;20;30")));
    QVERIFY(csv.contains(QStringLiteral(
        "C2;QD1;")));
}

void ElectricalModelTest::circuitSizingCombinesAmpacityAndVoltageDrop()
{
    ElectricalPoint point;
    point.id = QStringLiteral("p1");
    point.type = QStringLiteral("TUG");
    point.circuit = QStringLiteral("C1");
    point.powerWatts = 2540.0;
    point.powerUnit = QStringLiteral("VA");

    CircuitConfig config;
    config.id = QStringLiteral("C1");
    config.description = QStringLiteral("Tomadas");
    config.voltage = 127;
    config.phases = 1;
    config.powerFactor = 1.0;
    config.efficiency = 1.0;
    config.cableSquareMm = 1.5;
    config.breakerAmps = 25.0;
    const QList<CircuitSummary> circuits =
        ElectricalModel::summarize({point}, {config});

    WiringConnection connection;
    connection.circuit = QStringLiteral("C1");
    connection.toPointId = point.id;
    connection.x1 = 0.0;
    connection.y1 = 0.0;
    connection.x2 = 10.0;
    connection.y2 = 0.0;

    bool ampacityOk = false;
    bool breakerOk = false;
    const QList<AmpacityOption> ampacities =
        CircuitSizingAnalyzer::parseAmpacityTable(
            CircuitSizingAnalyzer::defaultAmpacityTable(), &ampacityOk);
    const QList<double> breakers = CircuitSizingAnalyzer::parseBreakerTable(
        CircuitSizingAnalyzer::defaultBreakerTable(), &breakerOk);
    QVERIFY(ampacityOk);
    QVERIFY(breakerOk);

    const QList<CircuitSizingResult> results = CircuitSizingAnalyzer::analyze(
        {point}, circuits, {connection}, 1.0, 0.0237, 4.0,
        1.0, {}, {}, 0.0, 1.5, 2.5, ampacities, breakers);
    QCOMPARE(results.size(), 1);
    const CircuitSizingResult result = results.first();
    QVERIFY(result.calculated);
    QVERIFY(result.suggestionAvailable);
    QVERIFY(result.voltageDropCalculated);
    QVERIFY(!result.currentConfigurationOk);
    QCOMPARE(result.designCurrentAmps, 20.0);
    QCOMPARE(result.requiredCurrentAmps, 20.0);
    QCOMPARE(result.pathLengthMeters, 10.0);
    QCOMPARE(result.minimumUseSectionSquareMm, 2.5);
    QVERIFY(qAbs(result.minimumVoltageDropSectionSquareMm -
                 (2.0 * 0.0237 * 10.0 * 20.0 / (127.0 * 0.04))) < 1.0e-9);
    QCOMPARE(result.suggestedCableSquareMm, 2.5);
    QCOMPARE(result.suggestedCorrectedAmpacityAmps, 24.0);
    QCOMPARE(result.suggestedBreakerAmps, 20.0);
    QVERIFY(result.suggestedVoltageDropPercent < 4.0);

    const CircuitSizingResult derated = CircuitSizingAnalyzer::analyze(
        {point}, circuits, {connection}, 1.0, 0.0237, 4.0,
        0.70, {}, {}, 0.0, 1.5, 2.5, ampacities, breakers).first();
    QVERIFY(derated.suggestionAvailable);
    QCOMPARE(derated.suggestedCableSquareMm, 4.0);
    QVERIFY(qAbs(derated.suggestedCorrectedAmpacityAmps - 22.4) < 1.0e-9);
    QCOMPARE(derated.suggestedBreakerAmps, 20.0);

    // Fator por circuito tem precedência sobre o geral do diálogo.
    const CircuitSizingResult perCircuit = CircuitSizingAnalyzer::analyze(
        {point}, circuits, {connection}, 1.0, 0.0237, 4.0,
        1.0, {{QStringLiteral("C1"), 0.70}}, {{QStringLiteral("C1"), 3}},
        0.0, 1.5, 2.5, ampacities, breakers).first();
    QCOMPARE(perCircuit.appliedCorrectionFactor, 0.70);
    QCOMPARE(perCircuit.groupedCircuitCount, 3);
    QCOMPARE(perCircuit.suggestedCableSquareMm, derated.suggestedCableSquareMm);

    const QString csv = CircuitSizingAnalyzer::buildCsv(
        results, QStringLiteral("m"), 0.0237, 4.0, 1.0, 0.0,
        1.5, 2.5,
        CircuitSizingAnalyzer::defaultAmpacityTable(),
        CircuitSizingAnalyzer::defaultBreakerTable());
    QVERIFY(csv.contains(QStringLiteral("DIMENSIONAMENTO ASSISTIDO DE CIRCUITOS ELECTRICAD")));
    QVERIFY(csv.contains(QStringLiteral("C1;Tomadas;127;1;2540;20;20;10;1,5;25;17,5;2,5")));
}

void ElectricalModelTest::conduitSizingSuggestsCommercialDiameter()
{
    ElectricalPoint point;
    point.id = QStringLiteral("p1");
    point.type = QStringLiteral("ILUM");
    point.description = QStringLiteral("Luz da cozinha");
    point.room = QStringLiteral("Cozinha");
    point.circuit = QStringLiteral("C1");

    CircuitSummary circuit;
    circuit.id = QStringLiteral("C1");
    circuit.configured = true;
    circuit.phases = 1;
    circuit.neutralRequired = true;
    circuit.protectiveEarth = true;
    circuit.automaticConductors = true;
    circuit.cableSquareMm = 6.0;

    WiringConnection connection;
    connection.circuit = QStringLiteral("C1");
    connection.toPointId = point.id;
    connection.x1 = 0.0;
    connection.y1 = 0.0;
    connection.x2 = 3.0;
    connection.y2 = 4.0;
    connection.returnGroups = QStringList({
        QStringLiteral("S1"), QStringLiteral("S2"), QStringLiteral("S3")});

    bool cableTableOk = false;
    bool conduitTableOk = false;
    const QList<CableDiameterOption> cables =
        ConduitSizingAnalyzer::parseCableDiameters(
            ConduitSizingAnalyzer::defaultCableDiameterTable(), &cableTableOk);
    const QList<ConduitDiameterOption> conduits =
        ConduitSizingAnalyzer::parseConduitDiameters(
            ConduitSizingAnalyzer::defaultConduitDiameterTable(), &conduitTableOk);
    QVERIFY(cableTableOk);
    QVERIFY(conduitTableOk);

    const QList<ConduitSizingResult> results =
        ConduitSizingAnalyzer::analyze(
            {point}, {circuit}, {connection}, 1.0, 40.0, 0.0, 0.10,
            cables, conduits);
    QCOMPARE(results.size(), 1);
    const ConduitSizingResult result = results.first();
    QVERIFY(result.calculated);
    QVERIFY(result.withinLimit);
    QCOMPARE(result.conductors, QStringLiteral("F+N+R1+R2+R3+T"));
    QCOMPARE(result.conductorCount, 6);
    QCOMPARE(result.cableOuterDiameterMm, 5.0);
    QCOMPARE(result.nominalConduitDiameterMm, 25.0);
    QCOMPARE(result.innerConduitDiameterMm, 19.4);
    QCOMPARE(result.lengthMeters, 5.0);
    QVERIFY(result.fillPercent <= 40.0);
    QVERIFY(result.requiredInnerDiameterMm > 19.3);

    CircuitSummary oversized = circuit;
    oversized.cableSquareMm = 35.0;
    const ConduitSizingResult oversizedResult =
        ConduitSizingAnalyzer::analyze(
            {point}, {oversized}, {connection}, 1.0, 40.0, 0.0, 0.10,
            cables, conduits).first();
    QVERIFY(oversizedResult.calculated);
    QVERIFY(!oversizedResult.withinLimit);
    QCOMPARE(oversizedResult.nominalConduitDiameterMm, 32.0);
    QVERIFY(oversizedResult.fillPercent > 40.0);

    const QString csv = ConduitSizingAnalyzer::buildCsv(
        results, QStringLiteral("m"), 40.0, 0.0, 0.10,
        ConduitSizingAnalyzer::defaultCableDiameterTable(),
        ConduitSizingAnalyzer::defaultConduitDiameterTable());
    QVERIFY(csv.contains(QStringLiteral("DIMENSIONAMENTO DE ELETRODUTOS ELECTRICAD")));
    QVERIFY(csv.contains(QStringLiteral("C1;QD;Luz da cozinha (Cozinha);F+N+R1+R2+R3+T;6;6;5")));
    QVERIFY(csv.contains(QStringLiteral("DN25")));
    QVERIFY(csv.contains(QStringLiteral("RESUMO DE ELETRODUTOS DIMENSIONADOS")));
    QVERIFY(csv.contains(QStringLiteral("Condutores no feixe")));
}

void ElectricalModelTest::conduitSizingCombinesSharedPaths()
{
    ElectricalPoint first;
    first.id = QStringLiteral("p1");
    first.type = QStringLiteral("ILUM");
    first.description = QStringLiteral("Luz da sala");
    first.circuit = QStringLiteral("C1");

    ElectricalPoint second;
    second.id = QStringLiteral("p2");
    second.type = QStringLiteral("TUG");
    second.description = QStringLiteral("Tomada da sala");
    second.circuit = QStringLiteral("C2");

    CircuitSummary lighting;
    lighting.id = QStringLiteral("C1");
    lighting.configured = true;
    lighting.phases = 1;
    lighting.neutralRequired = true;
    lighting.protectiveEarth = true;
    lighting.automaticConductors = true;
    lighting.cableSquareMm = 6.0;

    CircuitSummary outlets = lighting;
    outlets.id = QStringLiteral("C2");

    // Dois circuitos descendo o mesmo corredor, a 5 cm um do outro.
    WiringConnection along;
    along.circuit = QStringLiteral("C1");
    along.toPointId = first.id;
    along.x1 = 0.0;
    along.y1 = 0.0;
    along.x2 = 10.0;
    along.y2 = 0.0;

    WiringConnection beside;
    beside.circuit = QStringLiteral("C2");
    beside.toPointId = second.id;
    beside.x1 = 0.0;
    beside.y1 = 0.05;
    beside.x2 = 10.0;
    beside.y2 = 0.05;

    bool cableTableOk = false;
    bool conduitTableOk = false;
    const QList<CableDiameterOption> cables =
        ConduitSizingAnalyzer::parseCableDiameters(
            ConduitSizingAnalyzer::defaultCableDiameterTable(), &cableTableOk);
    const QList<ConduitDiameterOption> conduits =
        ConduitSizingAnalyzer::parseConduitDiameters(
            ConduitSizingAnalyzer::defaultConduitDiameterTable(), &conduitTableOk);
    QVERIFY(cableTableOk);
    QVERIFY(conduitTableOk);

    // Cabo de 6 mm² tem Ø 5 mm: cada condutor ocupa 19,63 mm².
    // F+N+T são 3 condutores, 58,90 mm² por circuito.
    const QList<ConduitSizingResult> shared =
        ConduitSizingAnalyzer::analyze(
            {first, second}, {lighting, outlets}, {along, beside},
            1.0, 40.0, 0.0, 0.10, cables, conduits);
    QCOMPARE(shared.size(), 2);

    const ConduitSizingResult &sharedFirst = shared.at(0);
    QVERIFY(sharedFirst.calculated);
    QCOMPARE(sharedFirst.conductors, QStringLiteral("F+N+T"));
    QCOMPARE(sharedFirst.conductorCount, 3);
    // O feixe soma os dois circuitos: 6 condutores, 117,81 mm².
    QCOMPARE(sharedFirst.bundleConductorCount, 6);
    QCOMPARE(sharedFirst.sharedCircuits, QStringList({QStringLiteral("C2")}));
    QVERIFY(sharedFirst.bundleOccupiedAreaSquareMm >
            sharedFirst.occupiedAreaSquareMm * 1.9);
    // DN20 a 40% comporta 78,43 mm²; o feixe exige DN25.
    QCOMPARE(sharedFirst.nominalConduitDiameterMm, 25.0);
    QVERIFY(sharedFirst.withinLimit);
    QVERIFY(sharedFirst.status.contains(QStringLiteral("C2")));

    // O outro circuito enxerga o mesmo duto e o mesmo DN.
    const ConduitSizingResult &sharedSecond = shared.at(1);
    QCOMPARE(sharedSecond.sharedCircuits, QStringList({QStringLiteral("C1")}));
    QCOMPARE(sharedSecond.nominalConduitDiameterMm, 25.0);
    QCOMPARE(sharedSecond.bundleOccupiedAreaSquareMm,
             sharedFirst.bundleOccupiedAreaSquareMm);

    // O duto dividido é um só: os 10 m entram uma vez nos metros de
    // eletroduto e no resumo por diâmetro.
    QCOMPARE(sharedFirst.exclusiveLengthMeters, 10.0);
    QCOMPARE(sharedSecond.exclusiveLengthMeters, 0.0);
    const QString sharedCsv = ConduitSizingAnalyzer::buildCsv(
        shared, QStringLiteral("m"), 40.0, 0.0, 0.10,
        ConduitSizingAnalyzer::defaultCableDiameterTable(),
        ConduitSizingAnalyzer::defaultConduitDiameterTable());
    QVERIFY(sharedCsv.contains(QStringLiteral("\r\nDN25;10\r\n")));

    // Afastando o segundo circuito, cada um volta a ter duto próprio.
    WiringConnection apart = beside;
    apart.y1 = 5.0;
    apart.y2 = 5.0;
    const QList<ConduitSizingResult> separate =
        ConduitSizingAnalyzer::analyze(
            {first, second}, {lighting, outlets}, {along, apart},
            1.0, 40.0, 0.0, 0.10, cables, conduits);
    QCOMPARE(separate.size(), 2);
    const ConduitSizingResult &alone = separate.at(0);
    QVERIFY(alone.sharedCircuits.isEmpty());
    QCOMPARE(alone.bundleConductorCount, 3);
    QCOMPARE(alone.bundleOccupiedAreaSquareMm, alone.occupiedAreaSquareMm);
    QCOMPARE(alone.nominalConduitDiameterMm, 20.0);
    QVERIFY(alone.withinLimit);

    // Encostar só na origem, como circuitos saindo do QD, não é duto dividido.
    WiringConnection diverging;
    diverging.circuit = QStringLiteral("C2");
    diverging.toPointId = second.id;
    diverging.x1 = 0.0;
    diverging.y1 = 0.0;
    diverging.x2 = 0.0;
    diverging.y2 = 10.0;
    const QList<ConduitSizingResult> crossing =
        ConduitSizingAnalyzer::analyze(
            {first, second}, {lighting, outlets}, {along, diverging},
            1.0, 40.0, 0.0, 0.10, cables, conduits);
    QVERIFY(crossing.at(0).sharedCircuits.isEmpty());
    QCOMPARE(crossing.at(0).nominalConduitDiameterMm, 20.0);

    // Tolerância zero desliga o agrupamento.
    const QList<ConduitSizingResult> disabled =
        ConduitSizingAnalyzer::analyze(
            {first, second}, {lighting, outlets}, {along, beside},
            1.0, 40.0, 0.0, 0.0, cables, conduits);
    QVERIFY(disabled.at(0).sharedCircuits.isEmpty());
    QCOMPARE(disabled.at(0).nominalConduitDiameterMm, 20.0);
    QCOMPARE(disabled.at(0).exclusiveLengthMeters, 10.0);
    QCOMPARE(disabled.at(1).exclusiveLengthMeters, 10.0);
}

void ElectricalModelTest::materialEstimateTakesSizedConduitsOnce()
{
    // C1 e C2 saem juntos pela mesma parede por 10 m; C2 segue sozinho
    // mais 5 m. C3 tem duto próprio de 10 m. Cabos de 6 mm² em C1 e C2 e
    // de 1,5 mm² em C3, todos F+N+T.
    ElectricalPoint light;
    light.id = QStringLiteral("p1");
    light.type = QStringLiteral("LUZ");
    light.circuit = QStringLiteral("C1");

    ElectricalPoint socket = light;
    socket.id = QStringLiteral("p2");
    socket.type = QStringLiteral("TUG");
    socket.circuit = QStringLiteral("C2");

    ElectricalPoint spare = socket;
    spare.id = QStringLiteral("p3");
    spare.circuit = QStringLiteral("C3");

    CircuitSummary lighting;
    lighting.id = QStringLiteral("C1");
    lighting.configured = true;
    lighting.phases = 1;
    lighting.neutralRequired = true;
    lighting.protectiveEarth = true;
    lighting.automaticConductors = true;
    lighting.cableSquareMm = 6.0;

    CircuitSummary outlets = lighting;
    outlets.id = QStringLiteral("C2");

    CircuitSummary thin = lighting;
    thin.id = QStringLiteral("C3");
    thin.cableSquareMm = 1.5;

    WiringConnection along;
    along.circuit = QStringLiteral("C1");
    along.toPointId = light.id;
    along.x2 = 10.0;

    WiringConnection further;
    further.circuit = QStringLiteral("C2");
    further.toPointId = socket.id;
    further.waypoints = {QPointF(10.0, 0.0)};
    further.x2 = 10.0;
    further.y2 = 5.0;

    WiringConnection alone;
    alone.circuit = QStringLiteral("C3");
    alone.toPointId = spare.id;
    alone.y1 = 20.0;
    alone.x2 = 10.0;
    alone.y2 = 20.0;

    const QList<ElectricalPoint> points = {light, socket, spare};
    const QList<CircuitSummary> circuits = {lighting, outlets, thin};
    const QList<WiringConnection> connections = {along, further, alone};

    // O trecho dividido fica com o maior diâmetro que passa por ele, e
    // quem ainda não tem diâmetro vem por último.
    QCOMPARE(ConduitSizingAnalyzer::exclusiveLengths(
                 {along, further}, {20.0, 25.0}, 1.0, 0.10),
             QList<double>({0.0, 15.0}));
    QCOMPARE(ConduitSizingAnalyzer::exclusiveLengths(
                 {along, further}, {25.0, 20.0}, 1.0, 0.10),
             QList<double>({10.0, 5.0}));
    QCOMPARE(ConduitSizingAnalyzer::exclusiveLengths(
                 {along, further}, {0.0, 20.0}, 1.0, 0.10),
             QList<double>({0.0, 15.0}));

    bool cableTableOk = false;
    bool conduitTableOk = false;
    const QList<ConduitSizingResult> sizing = ConduitSizingAnalyzer::analyze(
        points, circuits, connections, 1.0, 40.0, 0.0, 0.10,
        ConduitSizingAnalyzer::parseCableDiameters(
            ConduitSizingAnalyzer::defaultCableDiameterTable(), &cableTableOk),
        ConduitSizingAnalyzer::parseConduitDiameters(
            ConduitSizingAnalyzer::defaultConduitDiameterTable(), &conduitTableOk));
    QVERIFY(cableTableOk);
    QVERIFY(conduitTableOk);
    QCOMPARE(sizing.at(0).nominalConduitDiameterMm, 25.0);
    QCOMPARE(sizing.at(1).nominalConduitDiameterMm, 25.0);
    QCOMPARE(sizing.at(2).nominalConduitDiameterMm, 20.0);

    // O eletroduto é do projeto: um circuito na linha aparece na chave e
    // desfaz a comparação.
    const auto conduitMeters = [](const MaterialEstimate &estimate) {
        QMap<QString, double> result;
        for (const MaterialItem &item : estimate.items) {
            if (item.category != QStringLiteral("Eletrodutos")) continue;
            result[item.circuit + item.specification] += item.quantity;
        }
        return result;
    };

    // Metros por diâmetro, com os 10 m divididos por C1 e C2 contados uma vez.
    const MaterialEstimate sized = MaterialEstimator::estimate(
        points, circuits, connections, {}, true, 1.0, 0.0,
        {}, sizing, 0.10);
    QVERIFY(sized.conduitsSized);
    QCOMPARE(sized.routeLengthMeters, 35.0);
    QCOMPARE(sized.conduitLengthMeters, 25.0);
    QMap<QString, double> expected;
    expected.insert(QStringLiteral("DN 25"), 15.0);
    expected.insert(QStringLiteral("DN 20"), 10.0);
    QCOMPARE(conduitMeters(sized), expected);

    // Cada circuito continua com os seus condutores em todo o percurso.
    bool secondPhase = false;
    for (const MaterialItem &item : sized.items) {
        if (item.circuit == QStringLiteral("C2") &&
            item.description == QStringLiteral("Condutor fase")) {
            secondPhase = true;
            QCOMPARE(item.quantity, 15.0);
        }
    }
    QVERIFY(secondPhase);

    // Sem o dimensionamento, o diâmetro fica a definir, mas o duto dividido
    // ainda entra uma vez só.
    const MaterialEstimate unsized = MaterialEstimator::estimate(
        points, circuits, connections, {}, true, 1.0, 0.0,
        {}, {}, 0.10);
    QVERIFY(!unsized.conduitsSized);
    QMap<QString, double> pending;
    pending.insert(QStringLiteral("Diâmetro a definir"), 25.0);
    QCOMPARE(conduitMeters(unsized), pending);

    // O resumo do dimensionamento traz os mesmos metros por diâmetro.
    const QString csv = ConduitSizingAnalyzer::buildCsv(
        sizing, QStringLiteral("m"), 40.0, 0.0, 0.10,
        ConduitSizingAnalyzer::defaultCableDiameterTable(),
        ConduitSizingAnalyzer::defaultConduitDiameterTable());
    QVERIFY(csv.contains(QStringLiteral("\r\nDN20;10\r\n")));
    QVERIFY(csv.contains(QStringLiteral("\r\nDN25;15\r\n")));

    const QString list = MaterialEstimator::buildCsv(sized, QStringLiteral("m"), 0.0);
    QVERIFY(list.contains(QStringLiteral("Eletroduto sem reserva, trecho dividido uma vez (m);25")));
    QVERIFY(list.contains(QStringLiteral("Eletrodutos;;;Eletroduto;DN 25;m;15;")));
}

void ElectricalModelTest::materialEstimateCoversEveryBoard()
{
    // O QD1 vem da entrada, com DR e DPS. O QD2, alimentado por ele, tem
    // DPS e alimentador com neutro. O QD3 ainda não tem disjuntor geral
    // nem as seções do alimentador.
    BoardConfig mainBoard;
    mainBoard.id = QStringLiteral("QD1");
    mainBoard.phases = 2;
    mainBoard.mainBreakerAmps = 63.0;
    mainBoard.hasRcd = true;
    mainBoard.rcdAmps = 63.0;
    mainBoard.hasSpd = true;
    mainBoard.neutralRequired = false;
    mainBoard.protectiveEarth = true;
    mainBoard.feederPhaseSquareMm = 16.0;
    mainBoard.feederProtectiveEarthSquareMm = 16.0;
    mainBoard.feederLengthMeters = 10.0;

    BoardConfig subBoard = mainBoard;
    subBoard.id = QStringLiteral("QD2");
    subBoard.supplierId = QStringLiteral("QD1");
    subBoard.mainBreakerAmps = 40.0;
    subBoard.hasRcd = false;
    subBoard.neutralRequired = true;
    subBoard.feederPhaseSquareMm = 10.0;
    subBoard.feederNeutralSquareMm = 10.0;
    subBoard.feederProtectiveEarthSquareMm = 10.0;
    subBoard.feederLengthMeters = 20.0;

    BoardConfig pendingBoard = subBoard;
    pendingBoard.id = QStringLiteral("QD3");
    pendingBoard.mainBreakerAmps = 0.0;
    pendingBoard.hasSpd = false;
    pendingBoard.feederPhaseSquareMm = 0.0;
    pendingBoard.feederNeutralSquareMm = 0.0;
    pendingBoard.feederProtectiveEarthSquareMm = 0.0;
    pendingBoard.feederLengthMeters = 15.0;

    const MaterialEstimate estimate = MaterialEstimator::estimate(
        {}, {}, {}, {mainBoard, subBoard, pendingBoard}, false, 1.0, 10.0);

    const auto quantity = [&estimate](const QString &board,
                                      const QString &description) {
        double total = 0.0;
        for (const MaterialItem &item : estimate.items) {
            if (item.circuit == board && item.description == description) {
                total += item.quantity;
            }
        }
        return total;
    };
    const auto specification = [&estimate](const QString &board,
                                           const QString &description) {
        for (const MaterialItem &item : estimate.items) {
            if (item.circuit == board && item.description == description) {
                return item.specification;
            }
        }
        return QString();
    };

    // As proteções gerais de cada quadro, e não só as do principal.
    QCOMPARE(specification(QStringLiteral("QD1"), QStringLiteral("Disjuntor geral")),
             QStringLiteral("2P • 63 A"));
    QCOMPARE(specification(QStringLiteral("QD2"), QStringLiteral("Disjuntor geral")),
             QStringLiteral("2P • 40 A"));
    QCOMPARE(specification(QStringLiteral("QD3"), QStringLiteral("Disjuntor geral")),
             QStringLiteral("2P • corrente a definir"));
    QCOMPARE(quantity(QStringLiteral("QD1"), QStringLiteral("Dispositivo DR")), 1.0);
    QCOMPARE(quantity(QStringLiteral("QD2"), QStringLiteral("Dispositivo DR")), 0.0);
    QCOMPARE(quantity(QStringLiteral("QD2"), QStringLiteral("Conjunto DPS")), 1.0);
    QCOMPARE(quantity(QStringLiteral("QD3"), QStringLiteral("Conjunto DPS")), 0.0);

    // O alimentador de cada quadro, com 10 % de reserva: condutores e
    // eletroduto.
    QCOMPARE(quantity(QStringLiteral("QD1"),
                      QStringLiteral("Condutor fase do alimentador")), 22.0);
    QCOMPARE(quantity(QStringLiteral("QD2"),
                      QStringLiteral("Condutor fase do alimentador")), 44.0);
    QCOMPARE(quantity(QStringLiteral("QD2"),
                      QStringLiteral("Condutor neutro do alimentador")), 22.0);
    QCOMPARE(quantity(QStringLiteral("QD2"),
                      QStringLiteral("Condutor de proteção do alimentador")), 22.0);
    QCOMPARE(quantity(QStringLiteral("QD1"),
                      QStringLiteral("Eletroduto do alimentador")), 11.0);
    QCOMPARE(quantity(QStringLiteral("QD2"),
                      QStringLiteral("Eletroduto do alimentador")), 22.0);

    // Sem as seções, os condutores ficam pendentes, e o eletroduto entra.
    QCOMPARE(quantity(QStringLiteral("QD3"), QStringLiteral("Condutores a definir")),
             16.5);
    QCOMPARE(quantity(QStringLiteral("QD3"),
                      QStringLiteral("Eletroduto do alimentador")), 16.5);
}

void ElectricalModelTest::feederConduitsAreSized()
{
    // O QD1 vem da entrada em 2F+T, com fases de 25 mm² e PE de 16 mm². O
    // QD2, alimentado por ele, tem 2F+N+T de 10 mm². O QD3 ainda não tem as
    // seções do alimentador.
    BoardConfig mainBoard;
    mainBoard.id = QStringLiteral("QD1");
    mainBoard.phases = 2;
    mainBoard.neutralRequired = false;
    mainBoard.protectiveEarth = true;
    mainBoard.feederPhaseSquareMm = 25.0;
    mainBoard.feederProtectiveEarthSquareMm = 16.0;
    mainBoard.feederLengthMeters = 12.0;

    BoardConfig subBoard = mainBoard;
    subBoard.id = QStringLiteral("QD2");
    subBoard.supplierId = QStringLiteral("QD1");
    subBoard.neutralRequired = true;
    subBoard.feederPhaseSquareMm = 10.0;
    subBoard.feederNeutralSquareMm = 10.0;
    subBoard.feederProtectiveEarthSquareMm = 10.0;
    subBoard.feederLengthMeters = 20.0;

    BoardConfig pendingBoard = subBoard;
    pendingBoard.id = QStringLiteral("QD3");
    pendingBoard.feederPhaseSquareMm = 0.0;

    bool cableTableOk = false;
    bool conduitTableOk = false;
    const QList<CableDiameterOption> cables =
        ConduitSizingAnalyzer::parseCableDiameters(
            ConduitSizingAnalyzer::defaultCableDiameterTable(), &cableTableOk);
    const QList<ConduitDiameterOption> conduits =
        ConduitSizingAnalyzer::parseConduitDiameters(
            ConduitSizingAnalyzer::defaultConduitDiameterTable(), &conduitTableOk);
    QVERIFY(cableTableOk);
    QVERIFY(conduitTableOk);

    const QList<BoardConfig> boards = {mainBoard, subBoard, pendingBoard};
    const QList<ConduitSizingResult> feeders = ConduitSizingAnalyzer::analyzeFeeders(
        boards, 40.0, 0.0, cables, conduits);
    QCOMPARE(feeders.size(), 3);

    // Cada condutor entra com a sua seção: duas fases de Ø 9 mm e o PE de
    // Ø 7 mm somam 165,7 mm², acima dos 118,2 mm² do DN 25 a 40 %.
    const ConduitSizingResult &entrance = feeders.at(0);
    QCOMPARE(entrance.feederBoardId, QStringLiteral("QD1"));
    QCOMPARE(entrance.circuit, QStringLiteral("ALIM. QD1"));
    QCOMPARE(entrance.fromLabel, QStringLiteral("Entrada"));
    QCOMPARE(entrance.conductorCount, 3);
    const double pi = 3.14159265358979323846;
    QVERIFY(std::abs(entrance.occupiedAreaSquareMm -
                     (2.0 * pi * 81.0 / 4.0 + pi * 49.0 / 4.0)) < 1.0e-9);
    QCOMPARE(entrance.nominalConduitDiameterMm, 32.0);
    QVERIFY(entrance.withinLimit);
    QCOMPARE(entrance.lengthMeters, 12.0);

    // Quatro condutores de 10 mm² cabem no DN 25.
    QCOMPARE(feeders.at(1).fromLabel, QStringLiteral("QD1"));
    QCOMPARE(feeders.at(1).conductorCount, 4);
    QCOMPARE(feeders.at(1).nominalConduitDiameterMm, 25.0);

    QVERIFY(!feeders.at(2).calculated);
    QCOMPARE(feeders.at(2).status, QStringLiteral("Seções do alimentador pendentes"));

    // A lista de materiais leva o DN de cada alimentador.
    const MaterialEstimate estimate = MaterialEstimator::estimate(
        {}, {}, {}, boards, false, 1.0, 0.0, {}, feeders);
    QVERIFY(estimate.conduitsSized);
    QMap<QString, QString> specification;
    for (const MaterialItem &item : estimate.items) {
        if (item.description == QStringLiteral("Eletroduto do alimentador")) {
            specification.insert(item.circuit, item.specification);
        }
    }
    QCOMPARE(specification.value(QStringLiteral("QD1")), QStringLiteral("DN 32"));
    QCOMPARE(specification.value(QStringLiteral("QD2")), QStringLiteral("DN 25"));
    QCOMPARE(specification.value(QStringLiteral("QD3")),
             QStringLiteral("Diâmetro a definir"));

    // E o resumo do dimensionamento soma os metros de cada alimentador.
    const QString csv = ConduitSizingAnalyzer::buildCsv(
        feeders, QStringLiteral("m"), 40.0, 0.0, 0.10,
        ConduitSizingAnalyzer::defaultCableDiameterTable(),
        ConduitSizingAnalyzer::defaultConduitDiameterTable());
    QVERIFY(csv.contains(QStringLiteral("\r\nDN25;20\r\n")));
    QVERIFY(csv.contains(QStringLiteral("\r\nDN32;12\r\n")));
}

void ElectricalModelTest::correctionFactorsCombineTemperatureAndGrouping()
{
    bool temperatureOk = false;
    bool groupingOk = false;
    const QList<TemperatureFactorOption> temperatures =
        CorrectionFactors::parseTemperatureTable(
            CorrectionFactors::defaultTemperatureTable(), &temperatureOk);
    const QList<GroupingFactorOption> groupings =
        CorrectionFactors::parseGroupingTable(
            CorrectionFactors::defaultGroupingTable(), &groupingOk);
    QVERIFY(temperatureOk);
    QVERIFY(groupingOk);

    // Condição de referência: 30 graus e circuito sozinho, sem correção.
    const CorrectionFactorResult reference =
        CorrectionFactors::combine(30.0, 1, temperatures, groupings);
    QCOMPARE(reference.temperatureFactor, 1.0);
    QCOMPARE(reference.groupingFactor, 1.0);
    QCOMPARE(reference.combinedFactor, 1.0);

    // 38 graus cai na faixa de 40, não na de 35: arredondar para baixo
    // superestimaria a capacidade do cabo.
    const CorrectionFactorResult warm =
        CorrectionFactors::combine(38.0, 1, temperatures, groupings);
    QCOMPARE(warm.temperatureFactor, 0.87);
    QVERIFY(warm.temperatureMatched);

    // Três circuitos no mesmo eletroduto: 0,7.
    const CorrectionFactorResult grouped =
        CorrectionFactors::combine(30.0, 3, temperatures, groupings);
    QCOMPARE(grouped.groupingFactor, 0.7);
    QCOMPARE(grouped.combinedFactor, 0.7);

    // Os dois efeitos se multiplicam.
    const CorrectionFactorResult both =
        CorrectionFactors::combine(40.0, 3, temperatures, groupings);
    QVERIFY(qAbs(both.combinedFactor - 0.87 * 0.7) < 1.0e-9);

    // Acima da última faixa aplica-se a mais severa cadastrada.
    const CorrectionFactorResult hot =
        CorrectionFactors::combine(80.0, 20, temperatures, groupings);
    QCOMPARE(hot.temperatureFactor, 0.5);
    QCOMPARE(hot.groupingFactor, 0.5);

    // Tabelas malformadas são rejeitadas.
    bool badOk = true;
    CorrectionFactors::parseTemperatureTable(QStringLiteral("30"), &badOk);
    QVERIFY(!badOk);
    badOk = true;
    CorrectionFactors::parseGroupingTable(QStringLiteral("x=1"), &badOk);
    QVERIFY(!badOk);
}

void ElectricalModelTest::groupingCountComesFromSharedConduits()
{
    // Três circuitos descendo o mesmo corredor, a 5 cm um do outro, e um
    // quarto isolado longe deles.
    WiringConnection first;
    first.circuit = QStringLiteral("C1");
    first.x1 = 0.0;
    first.y1 = 0.0;
    first.x2 = 10.0;
    first.y2 = 0.0;

    WiringConnection second = first;
    second.circuit = QStringLiteral("C2");
    second.y1 = 0.05;
    second.y2 = 0.05;

    WiringConnection third = first;
    third.circuit = QStringLiteral("C3");
    third.y1 = 0.10;
    third.y2 = 0.10;

    WiringConnection apart = first;
    apart.circuit = QStringLiteral("C4");
    apart.y1 = 50.0;
    apart.y2 = 50.0;

    const QMap<QString, int> counts =
        ConduitSizingAnalyzer::groupedCircuitCounts(
            {first, second, third, apart}, 1.0, 0.10);

    QCOMPARE(counts.value(QStringLiteral("C1")), 3);
    QCOMPARE(counts.value(QStringLiteral("C2")), 3);
    QCOMPARE(counts.value(QStringLiteral("C3")), 3);
    // O circuito isolado continua sozinho.
    QCOMPARE(counts.value(QStringLiteral("C4")), 1);

    // Tolerância zero desliga a detecção e todos ficam sozinhos.
    const QMap<QString, int> disabled =
        ConduitSizingAnalyzer::groupedCircuitCounts(
            {first, second, third, apart}, 1.0, 0.0);
    QCOMPARE(disabled.value(QStringLiteral("C1")), 1);
    QCOMPARE(disabled.value(QStringLiteral("C3")), 1);
}

void ElectricalModelTest::protectionFindsCircuitsRequiringRcd()
{
    ElectricalPoint bathroomOutlet;
    bathroomOutlet.id = QStringLiteral("p1");
    bathroomOutlet.type = QStringLiteral("TUG");
    bathroomOutlet.circuit = QStringLiteral("C1");
    bathroomOutlet.room = QStringLiteral("Banho 1");
    bathroomOutlet.symbolVariant = QStringLiteral("TUG_ALTA");

    ElectricalPoint bedroomOutlet;
    bedroomOutlet.id = QStringLiteral("p2");
    bedroomOutlet.type = QStringLiteral("TUG");
    bedroomOutlet.circuit = QStringLiteral("C2");
    bedroomOutlet.room = QStringLiteral("Quarto 1");
    bedroomOutlet.symbolVariant = QStringLiteral("TUG_BAIXA");

    // Chuveiro num ambiente que não é banheiro: a exigência vem do
    // equipamento, não do cômodo.
    ElectricalPoint shower;
    shower.id = QStringLiteral("p3");
    shower.type = QStringLiteral("EQUIP");
    shower.circuit = QStringLiteral("C3");
    shower.room = QStringLiteral("Depósito");
    shower.symbolVariant = QStringLiteral("EQUIP_CHUVEIRO");

    CircuitSummary base;
    base.configured = true;
    base.voltage = 127;
    base.phases = 1;
    base.powerFactor = 1.0;
    base.efficiency = 1.0;
    base.totalPowerWatts = 1270.0;

    CircuitSummary first = base;
    first.id = QStringLiteral("C1");
    first.description = QStringLiteral("Tomadas do banho");
    CircuitSummary second = base;
    second.id = QStringLiteral("C2");
    second.description = QStringLiteral("Tomadas do quarto");
    CircuitSummary third = base;
    third.id = QStringLiteral("C3");
    third.description = QStringLiteral("Chuveiro");

    RoomConfig bathroom;
    bathroom.name = QStringLiteral("Banho 1");
    bathroom.category = QStringLiteral("BATHROOM");
    RoomConfig bedroom;
    bedroom.name = QStringLiteral("Quarto 1");
    bedroom.category = QStringLiteral("GENERAL");

    BoardConfig board;
    board.hasRcd = true;
    board.rcdSensitivityMa = 30.0;
    board.rcdAmps = 40.0;
    board.hasSpd = true;

    ProtectionRules rules;
    const ProtectionAnalysis analysis = ProtectionDevices::analyze(
        {bathroomOutlet, bedroomOutlet, shower},
        {first, second, third},
        {bathroom, bedroom},
        board, {}, true, rules);

    QCOMPARE(analysis.circuits.size(), 3);
    QCOMPARE(analysis.circuitsRequiringRcd, 2);
    QCOMPARE(analysis.circuitsUncovered, 0);

    // O circuito do banheiro exige por categoria de ambiente.
    QVERIFY(analysis.circuits.at(0).requiresRcd);
    QVERIFY(analysis.circuits.at(0).covered);
    QVERIFY(analysis.circuits.at(0).reasons.first().contains(
        QStringLiteral("Banho 1")));
    // O do quarto não exige.
    QVERIFY(!analysis.circuits.at(1).requiresRcd);
    // O do chuveiro exige pelo equipamento, mesmo fora de área molhada.
    QVERIFY(analysis.circuits.at(2).requiresRcd);
    QVERIFY(analysis.circuits.at(2).reasons.first().contains(
        QStringLiteral("EQUIP_CHUVEIRO")));

    QVERIFY(analysis.rcdSensitivityOk);
    QVERIFY(analysis.rcdRatingOk);

    // Quadro sem DR: os dois circuitos ficam descobertos.
    BoardConfig without = board;
    without.hasRcd = false;
    const ProtectionAnalysis missing = ProtectionDevices::analyze(
        {bathroomOutlet, bedroomOutlet, shower}, {first, second, third},
        {bathroom, bedroom}, without, {}, true, rules);
    QCOMPARE(missing.circuitsUncovered, 2);
    QVERIFY(missing.circuits.at(0).status.contains(
        QStringLiteral("não tem")));

    // Sensibilidade de 300 mA protege instalação, não pessoas.
    BoardConfig insensitive = board;
    insensitive.rcdSensitivityMa = 300.0;
    const ProtectionAnalysis coarse = ProtectionDevices::analyze(
        {bathroomOutlet, bedroomOutlet, shower}, {first, second, third},
        {bathroom, bedroom}, insensitive, {}, true, rules);
    QVERIFY(!coarse.rcdSensitivityOk);
    QCOMPARE(coarse.circuitsUncovered, 2);

    // DR de corrente inferior à soma protegida é apontado.
    BoardConfig undersized = board;
    undersized.rcdAmps = 5.0;
    const ProtectionAnalysis small = ProtectionDevices::analyze(
        {bathroomOutlet, bedroomOutlet, shower}, {first, second, third},
        {bathroom, bedroom}, undersized, {}, true, rules);
    QVERIFY(!small.rcdRatingOk);

    // DPS exigido pela linha aérea e ausente no quadro.
    BoardConfig noSpd = board;
    noSpd.hasSpd = false;
    const ProtectionAnalysis surge = ProtectionDevices::analyze(
        {bathroomOutlet}, {first}, {bathroom}, noSpd, {}, true, rules);
    QVERIFY(surge.spdRequired);
    QVERIFY(!surge.spdPresent);

    // Alimentação subterrânea sem proteção externa não exige DPS.
    ProtectionRules buried = rules;
    buried.overheadSupply = false;
    const ProtectionAnalysis underground = ProtectionDevices::analyze(
        {bathroomOutlet}, {first}, {bathroom}, noSpd, {}, true, buried);
    QVERIFY(!underground.spdRequired);

    const QString csv = ProtectionDevices::buildCsv(analysis, rules);
    QVERIFY(csv.contains(QStringLiteral("VERIFICAÇÃO DE DR E DPS ELECTRICAD")));
    QVERIFY(csv.contains(QStringLiteral("Corrente protegida somada (A)")));
    QVERIFY(csv.contains(QStringLiteral("não dimensiona os dispositivos")));
}

void ElectricalModelTest::protectionFollowsBoardHierarchy()
{
    BoardConfig main;
    main.id = QStringLiteral("QGBT");
    main.hasRcd = false;
    main.hasSpd = true;

    BoardConfig sub;
    sub.id = QStringLiteral("QD1");
    sub.supplierId = QStringLiteral("QGBT");
    sub.hasRcd = true;
    sub.rcdSensitivityMa = 30.0;
    sub.rcdAmps = 40.0;
    sub.hasSpd = false;

    ElectricalPoint bathAtMain;
    bathAtMain.id = QStringLiteral("p1");
    bathAtMain.type = QStringLiteral("TUG");
    bathAtMain.circuit = QStringLiteral("C1");
    bathAtMain.room = QStringLiteral("Banho 1");

    ElectricalPoint bathAtSub = bathAtMain;
    bathAtSub.id = QStringLiteral("p2");
    bathAtSub.circuit = QStringLiteral("C2");
    bathAtSub.room = QStringLiteral("Banho 2");

    CircuitSummary base;
    base.configured = true;
    base.voltage = 127;
    base.phases = 1;
    base.powerFactor = 1.0;
    base.efficiency = 1.0;
    base.totalPowerWatts = 1270.0;

    CircuitSummary onMain = base;
    onMain.id = QStringLiteral("C1");
    onMain.boardId = QStringLiteral("QGBT");
    CircuitSummary onSub = base;
    onSub.id = QStringLiteral("C2");
    onSub.boardId = QStringLiteral("QD1");

    RoomConfig first;
    first.name = QStringLiteral("Banho 1");
    first.category = QStringLiteral("BATHROOM");
    RoomConfig second;
    second.name = QStringLiteral("Banho 2");
    second.category = QStringLiteral("BATHROOM");

    const ProtectionAnalysis analysis = ProtectionDevices::analyze(
        {bathAtMain, bathAtSub}, {onMain, onSub}, {first, second},
        main, {main, sub}, true, ProtectionRules());

    // Os dois circuitos exigem DR, mas só o do QD1 está coberto: o DR é
    // do quadro a que o circuito pertence, não do principal.
    QCOMPARE(analysis.circuitsRequiringRcd, 2);
    QCOMPARE(analysis.circuitsUncovered, 1);
    QCOMPARE(analysis.circuits.at(0).boardId, QStringLiteral("QGBT"));
    QVERIFY(!analysis.circuits.at(0).covered);
    QVERIFY(analysis.circuits.at(0).status.contains(QStringLiteral("QGBT")));
    QCOMPARE(analysis.circuits.at(1).boardId, QStringLiteral("QD1"));
    QVERIFY(analysis.circuits.at(1).covered);

    // Uma linha por quadro, com o que cada um precisa proteger.
    QCOMPARE(analysis.boards.size(), 2);
    const BoardProtectionResult atSub = analysis.boards.at(0);
    const BoardProtectionResult atMain = analysis.boards.at(1);
    QCOMPARE(atSub.boardId, QStringLiteral("QD1"));
    QVERIFY(atSub.hasRcd);
    QCOMPARE(atSub.circuitsRequiringRcd, 1);
    QCOMPARE(atSub.circuitsUncovered, 0);
    QVERIFY(atSub.ratingOk);
    QVERIFY(!atSub.spdPresent);

    QCOMPARE(atMain.boardId, QStringLiteral("QGBT"));
    QVERIFY(!atMain.hasRcd);
    QCOMPARE(atMain.circuitsUncovered, 1);
    QVERIFY(atMain.status.contains(QStringLiteral("não tem")));
    QVERIFY(atMain.spdPresent);

    // Sem hierarquia, tudo volta a ser referido ao quadro único.
    const ProtectionAnalysis flat = ProtectionDevices::analyze(
        {bathAtMain, bathAtSub}, {onMain, onSub}, {first, second},
        sub, {}, true, ProtectionRules());
    QCOMPARE(flat.boards.size(), 1);
    QCOMPARE(flat.circuitsUncovered, 0);
}

void ElectricalModelTest::shortCircuitChecksCapacityAndTripping()
{
    ElectricalPoint load;
    load.id = QStringLiteral("p1");
    load.type = QStringLiteral("TUG");
    load.circuit = QStringLiteral("C1");

    CircuitSummary circuit;
    circuit.id = QStringLiteral("C1");
    circuit.description = QStringLiteral("Tomadas");
    circuit.configured = true;
    circuit.voltage = 220;
    circuit.phases = 1;
    circuit.powerFactor = 1.0;
    circuit.efficiency = 1.0;
    circuit.cableSquareMm = 2.5;
    circuit.breakerAmps = 20.0;
    circuit.totalPowerWatts = 2200.0;

    WiringConnection run;
    run.circuit = QStringLiteral("C1");
    run.toPointId = load.id;
    run.x1 = 0.0;
    run.y1 = 0.0;
    run.x2 = 20.0;
    run.y2 = 0.0;

    BoardConfig board;
    board.voltage = 220;
    board.phases = 1;
    board.feederLengthMeters = 0.0;
    board.feederPhaseSquareMm = 0.0;

    ShortCircuitRules rules;
    rules.presumedOriginKiloamps = 5.0;
    rules.maximumVoltageFactor = 1.0;
    rules.minimumVoltageFactor = 1.0;
    rules.hotResistivityFactor = 1.0;
    rules.resistivityOhmSquareMmPerMeter = 0.02;
    rules.reactanceOhmPerMeter = 0.0;
    rules.breakingCapacityKiloamps = 6.0;
    rules.magneticTripMultiple = 10.0;

    const ShortCircuitAnalysis analysis = ShortCircuit::analyze(
        {load}, {circuit}, {run}, board, {}, true, 1.0, rules);

    // Sem alimentador, o Icc no quadro é o presumido na origem.
    QVERIFY(analysis.boardCalculated);
    QVERIFY(qAbs(analysis.boardKiloamps - 5.0) < 1.0e-9);
    QVERIFY(analysis.mainBreakingCapacityOk);

    QCOMPARE(analysis.circuits.size(), 1);
    const CircuitShortCircuitResult result = analysis.circuits.first();
    QVERIFY(result.calculated);
    QCOMPARE(result.pathLengthMeters, 20.0);

    // Máximo junto ao disjuntor: sem cabo do ramal, é o da origem.
    QVERIFY(qAbs(result.maximumKiloamps - 5.0) < 1.0e-9);
    QVERIFY(result.breakingCapacityOk);

    // Impedância da origem: 1,0 x 220 / (2 x 5000) = 0,022 ohm.
    // Cabo: 20 m x 0,02 / 2,5 = 0,16 ohm. Total 0,182 ohm.
    // Mínimo: 220 / (2 x 0,182) = 604,4 A = 0,6044 kA.
    QVERIFY(qAbs(result.minimumKiloamps - (220.0 / (2.0 * 0.182) / 1000.0))
            < 1.0e-9);
    // Atuação magnética: 20 A x 10 = 200 A = 0,2 kA.
    QCOMPARE(result.requiredTripKiloamps, 0.2);
    QVERIFY(result.tripsOnFault);
    QCOMPARE(analysis.circuitsNotTripping, 0);

    // Capacidade de interrupção insuficiente é apontada.
    ShortCircuitRules weak = rules;
    weak.breakingCapacityKiloamps = 3.0;
    const ShortCircuitAnalysis overCapacity = ShortCircuit::analyze(
        {load}, {circuit}, {run}, board, {}, true, 1.0, weak);
    QCOMPARE(overCapacity.circuitsOverCapacity, 1);
    QVERIFY(!overCapacity.circuits.first().breakingCapacityOk);
    QVERIFY(overCapacity.circuits.first().status.contains(
        QStringLiteral("capacidade de interrupção")));

    // Percurso muito longo derruba o Icc mínimo abaixo da atuação.
    WiringConnection distant = run;
    distant.x2 = 400.0;
    const ShortCircuitAnalysis remote = ShortCircuit::analyze(
        {load}, {circuit}, {distant}, board, {}, true, 1.0, rules);
    QCOMPARE(remote.circuits.first().pathLengthMeters, 400.0);
    QVERIFY(!remote.circuits.first().tripsOnFault);
    QCOMPARE(remote.circuitsNotTripping, 1);
    QVERIFY(remote.circuits.first().status.contains(
        QStringLiteral("atuação magnética")));

    // O alimentador reduz o Icc que chega ao quadro.
    BoardConfig withFeeder = board;
    withFeeder.feederLengthMeters = 50.0;
    withFeeder.feederPhaseSquareMm = 10.0;
    const ShortCircuitAnalysis attenuated = ShortCircuit::analyze(
        {load}, {circuit}, {run}, withFeeder, {}, true, 1.0, rules);
    QVERIFY(attenuated.boardKiloamps < analysis.boardKiloamps);

    // Sem corrente presumida não há ponto de partida.
    ShortCircuitRules blind = rules;
    blind.presumedOriginKiloamps = 0.0;
    const ShortCircuitAnalysis unknown = ShortCircuit::analyze(
        {load}, {circuit}, {run}, board, {}, true, 1.0, blind);
    QVERIFY(!unknown.boardCalculated);
    QVERIFY(!unknown.circuits.first().calculated);
    QVERIFY(unknown.circuits.first().status.contains(
        QStringLiteral("corrente presumida")));

    const QString csv = ShortCircuit::buildCsv(analysis, rules);
    QVERIFY(csv.contains(QStringLiteral("ANÁLISE DE CURTO-CIRCUITO ELECTRICAD")));
    QVERIFY(csv.contains(QStringLiteral("Icc presumido na origem (kA);5")));
    QVERIFY(csv.contains(QStringLiteral("contribuição de motores")));
}

void ElectricalModelTest::selectivityComparesWithMainBreaker()
{
    ElectricalPoint load;
    load.id = QStringLiteral("p1");
    load.type = QStringLiteral("TUG");
    load.circuit = QStringLiteral("C1");

    CircuitSummary circuit;
    circuit.id = QStringLiteral("C1");
    circuit.description = QStringLiteral("Tomadas");
    circuit.configured = true;
    circuit.voltage = 220;
    circuit.phases = 1;
    circuit.powerFactor = 1.0;
    circuit.efficiency = 1.0;
    circuit.cableSquareMm = 2.5;
    circuit.breakerAmps = 20.0;
    circuit.totalPowerWatts = 2200.0;

    WiringConnection run;
    run.circuit = QStringLiteral("C1");
    run.toPointId = load.id;
    run.x1 = 0.0;
    run.y1 = 0.0;
    run.x2 = 20.0;
    run.y2 = 0.0;

    BoardConfig board;
    board.voltage = 220;
    board.phases = 1;
    board.mainBreakerAmps = 63.0;

    ShortCircuitRules rules;
    rules.maximumVoltageFactor = 1.0;
    rules.minimumVoltageFactor = 1.0;
    rules.hotResistivityFactor = 1.0;
    rules.resistivityOhmSquareMmPerMeter = 0.02;
    rules.reactanceOhmPerMeter = 0.0;
    rules.breakingCapacityKiloamps = 10.0;
    rules.magneticTripMultiple = 10.0;
    rules.mainMagneticTripMultiple = 10.0;
    rules.minimumBreakerRatio = 1.6;

    // Icc baixo na origem: a falta no ramal não chega a fazer o geral
    // atuar por curto, então a proteção é seletiva.
    rules.presumedOriginKiloamps = 0.5;
    const ShortCircuitAnalysis selective = ShortCircuit::analyze(
        {load}, {circuit}, {run}, board, {}, true, 1.0, rules);
    const CircuitShortCircuitResult ok = selective.circuits.first();
    QCOMPARE(ok.upstreamBreakerAmps, 63.0);
    // Limite: 63 A x 10 = 630 A = 0,63 kA.
    QVERIFY(qAbs(ok.selectivityLimitKiloamps - 0.63) < 1.0e-9);
    // Relação 63 / 20 = 3,15, acima do mínimo de 1,6.
    QVERIFY(ok.breakerRatioOk);
    QVERIFY(ok.maximumKiloamps < ok.selectivityLimitKiloamps);
    QVERIFY(ok.selective);
    QCOMPARE(selective.circuitsNotSelective, 0);
    QVERIFY(ok.selectivityStatus.contains(QStringLiteral("Seletivo")));

    // Icc alto: a falta no ramal ultrapassa o limite e o geral também
    // desarma, derrubando o quadro inteiro por um defeito local.
    rules.presumedOriginKiloamps = 5.0;
    const ShortCircuitAnalysis lost = ShortCircuit::analyze(
        {load}, {circuit}, {run}, board, {}, true, 1.0, rules);
    const CircuitShortCircuitResult over = lost.circuits.first();
    QVERIFY(over.breakerRatioOk);
    QVERIFY(over.maximumKiloamps > over.selectivityLimitKiloamps);
    QVERIFY(!over.selective);
    QCOMPARE(lost.circuitsNotSelective, 1);
    QVERIFY(over.selectivityStatus.contains(QStringLiteral("também atua")));

    // Geral pequeno demais em relação ao ramal reprova pela relação,
    // ainda que o Icc esteja abaixo do limite.
    BoardConfig tight = board;
    tight.mainBreakerAmps = 25.0;
    rules.presumedOriginKiloamps = 0.2;
    const ShortCircuitAnalysis narrow = ShortCircuit::analyze(
        {load}, {circuit}, {run}, tight, {}, true, 1.0, rules);
    const CircuitShortCircuitResult ratio = narrow.circuits.first();
    // 25 / 20 = 1,25, abaixo de 1,6.
    QVERIFY(!ratio.breakerRatioOk);
    QVERIFY(!ratio.selective);
    QVERIFY(ratio.selectivityStatus.contains(QStringLiteral("relação")));

    // Sem disjuntor geral cadastrado a seletividade não é avaliada.
    BoardConfig noMain = board;
    noMain.mainBreakerAmps = 0.0;
    const ShortCircuitAnalysis unknown = ShortCircuit::analyze(
        {load}, {circuit}, {run}, noMain, {}, true, 1.0, rules);
    const CircuitShortCircuitResult pending = unknown.circuits.first();
    QCOMPARE(pending.upstreamBreakerAmps, 0.0);
    QVERIFY(!pending.selective);
    QCOMPARE(unknown.circuitsNotSelective, 0);
    QVERIFY(pending.selectivityStatus.contains(QStringLiteral("geral do quadro")));

    const QString csv = ShortCircuit::buildCsv(lost, rules);
    QVERIFY(csv.contains(QStringLiteral("Limite de seletividade (kA)")));
    QVERIFY(csv.contains(QStringLiteral("Relação mínima entre nominais")));
    QVERIFY(csv.contains(QStringLiteral("apenas amperimétrica")));
}

void ElectricalModelTest::thermalWithstandChecksCableSection()
{
    ElectricalPoint load;
    load.id = QStringLiteral("p1");
    load.type = QStringLiteral("TUG");
    load.circuit = QStringLiteral("C1");

    CircuitSummary circuit;
    circuit.id = QStringLiteral("C1");
    circuit.description = QStringLiteral("Tomadas");
    circuit.configured = true;
    circuit.voltage = 220;
    circuit.phases = 1;
    circuit.powerFactor = 1.0;
    circuit.efficiency = 1.0;
    circuit.cableSquareMm = 2.5;
    circuit.breakerAmps = 20.0;
    circuit.totalPowerWatts = 2200.0;

    WiringConnection run;
    run.circuit = QStringLiteral("C1");
    run.toPointId = load.id;
    run.x1 = 0.0;
    run.y1 = 0.0;
    run.x2 = 20.0;
    run.y2 = 0.0;

    BoardConfig board;
    board.voltage = 220;
    board.phases = 1;
    board.mainBreakerAmps = 63.0;

    ShortCircuitRules rules;
    rules.presumedOriginKiloamps = 2.0;
    rules.maximumVoltageFactor = 1.0;
    rules.minimumVoltageFactor = 1.0;
    rules.hotResistivityFactor = 1.0;
    rules.resistivityOhmSquareMmPerMeter = 0.02;
    rules.reactanceOhmPerMeter = 0.0;
    rules.breakingCapacityKiloamps = 10.0;
    rules.thermalConstantK = 115.0;

    // Tempo curto: 2000 A x raiz(0,01) / 115 = 1,739 mm², abaixo dos
    // 2,5 mm² instalados, então o cabo suporta.
    rules.clearingTimeSeconds = 0.01;
    const ShortCircuitAnalysis fast = ShortCircuit::analyze(
        {load}, {circuit}, {run}, board, {}, true, 1.0, rules);
    const CircuitShortCircuitResult ok = fast.circuits.first();
    QVERIFY(qAbs(ok.maximumKiloamps - 2.0) < 1.0e-9);
    QVERIFY(qAbs(ok.thermalMinimumSectionSquareMm -
                 (2000.0 * std::sqrt(0.01) / 115.0)) < 1.0e-9);
    QVERIFY(ok.thermalOk);
    QCOMPARE(fast.circuitsThermallyUndersized, 0);
    // Tempo suportado pela seção instalada: (115 x 2,5 / 2000)^2.
    QVERIFY(qAbs(ok.withstandTimeSeconds -
                 std::pow(115.0 * 2.5 / 2000.0, 2.0)) < 1.0e-9);
    QVERIFY(ok.thermalStatus.contains(QStringLiteral("Suporta")));

    // Tempo longo: 2000 A x raiz(0,4) / 115 = 11 mm², muito acima dos
    // 2,5 mm² instalados. O cabo não sobrevive até a proteção abrir.
    rules.clearingTimeSeconds = 0.4;
    const ShortCircuitAnalysis slow = ShortCircuit::analyze(
        {load}, {circuit}, {run}, board, {}, true, 1.0, rules);
    const CircuitShortCircuitResult undersized = slow.circuits.first();
    QVERIFY(!undersized.thermalOk);
    QCOMPARE(slow.circuitsThermallyUndersized, 1);
    QVERIFY(undersized.thermalMinimumSectionSquareMm > 2.5);
    QVERIFY(undersized.thermalStatus.contains(
        QStringLiteral("solicitação térmica")));

    // A constante maior do EPR/XLPE alivia a exigência.
    ShortCircuitRules epr = rules;
    epr.thermalConstantK = 143.0;
    const ShortCircuitAnalysis better = ShortCircuit::analyze(
        {load}, {circuit}, {run}, board, {}, true, 1.0, epr);
    QVERIFY(better.circuits.first().thermalMinimumSectionSquareMm <
            undersized.thermalMinimumSectionSquareMm);

    // O alimentador passa pela mesma conta.
    BoardConfig withFeeder = board;
    withFeeder.feederLengthMeters = 10.0;
    withFeeder.feederPhaseSquareMm = 4.0;
    rules.clearingTimeSeconds = 0.4;
    const ShortCircuitAnalysis feeder = ShortCircuit::analyze(
        {load}, {circuit}, {run}, withFeeder, {}, true, 1.0, rules);
    QVERIFY(feeder.feederThermalMinimumSquareMm > 0.0);
    QVERIFY(!feeder.feederThermalOk);

    const QString csv = ShortCircuit::buildCsv(slow, rules);
    QVERIFY(csv.contains(QStringLiteral("Constante k do condutor;115")));
    QVERIFY(csv.contains(QStringLiteral("Seção térmica mínima (mm²)")));
}

void ElectricalModelTest::shortCircuitFollowsBoardHierarchy()
{
    // QGBT na origem, QD1 pendurado nele. Um circuito em cada quadro.
    BoardConfig main;
    main.id = QStringLiteral("QGBT");
    main.voltage = 220;
    main.phases = 1;
    main.mainBreakerAmps = 63.0;
    main.feederLengthMeters = 0.0;
    main.feederPhaseSquareMm = 16.0;

    BoardConfig sub;
    sub.id = QStringLiteral("QD1");
    sub.supplierId = QStringLiteral("QGBT");
    sub.voltage = 220;
    sub.phases = 1;
    sub.mainBreakerAmps = 40.0;
    sub.feederLengthMeters = 50.0;
    sub.feederPhaseSquareMm = 10.0;

    const QList<BoardConfig> boards = {main, sub};

    ElectricalPoint atMain;
    atMain.id = QStringLiteral("p1");
    atMain.type = QStringLiteral("TUG");
    atMain.circuit = QStringLiteral("C1");

    ElectricalPoint atSub = atMain;
    atSub.id = QStringLiteral("p2");
    atSub.circuit = QStringLiteral("C2");

    CircuitSummary base;
    base.configured = true;
    base.voltage = 220;
    base.phases = 1;
    base.powerFactor = 1.0;
    base.efficiency = 1.0;
    base.cableSquareMm = 2.5;
    base.breakerAmps = 20.0;
    base.totalPowerWatts = 2200.0;

    CircuitSummary onMain = base;
    onMain.id = QStringLiteral("C1");
    onMain.boardId = QStringLiteral("QGBT");
    CircuitSummary onSub = base;
    onSub.id = QStringLiteral("C2");
    onSub.boardId = QStringLiteral("QD1");

    WiringConnection runMain;
    runMain.circuit = QStringLiteral("C1");
    runMain.toPointId = atMain.id;
    runMain.x1 = 0.0;
    runMain.y1 = 0.0;
    runMain.x2 = 10.0;
    runMain.y2 = 0.0;

    WiringConnection runSub = runMain;
    runSub.circuit = QStringLiteral("C2");
    runSub.toPointId = atSub.id;

    ShortCircuitRules rules;
    rules.presumedOriginKiloamps = 5.0;
    rules.maximumVoltageFactor = 1.0;
    rules.minimumVoltageFactor = 1.0;
    rules.hotResistivityFactor = 1.0;
    rules.resistivityOhmSquareMmPerMeter = 0.02;
    rules.reactanceOhmPerMeter = 0.0;
    rules.breakingCapacityKiloamps = 10.0;
    rules.clearingTimeSeconds = 0.01;

    const ShortCircuitAnalysis analysis = ShortCircuit::analyze(
        {atMain, atSub}, {onMain, onSub}, {runMain, runSub},
        main, boards, true, 1.0, rules);

    // Um resultado por quadro, ordenado por identificador.
    QCOMPARE(analysis.boards.size(), 2);
    QCOMPARE(analysis.boards.at(0).boardId, QStringLiteral("QD1"));
    QCOMPARE(analysis.boards.at(1).boardId, QStringLiteral("QGBT"));

    // O QGBT não tem alimentador, então vê o Icc da origem.
    QVERIFY(qAbs(analysis.boards.at(1).kiloamps - 5.0) < 1.0e-9);
    QCOMPARE(analysis.boards.at(1).upstreamLengthMeters, 0.0);

    // O QD1 está 50 m abaixo: o Icc cai.
    QCOMPARE(analysis.boards.at(0).upstreamLengthMeters, 50.0);
    QVERIFY(analysis.boards.at(0).kiloamps < analysis.boards.at(1).kiloamps);

    // Cada circuito herda o Icc do seu quadro.
    QCOMPARE(analysis.circuits.size(), 2);
    const CircuitShortCircuitResult first = analysis.circuits.at(0);
    const CircuitShortCircuitResult second = analysis.circuits.at(1);
    QCOMPARE(first.circuit, QStringLiteral("C1"));
    QCOMPARE(first.boardId, QStringLiteral("QGBT"));
    QCOMPARE(second.circuit, QStringLiteral("C2"));
    QCOMPARE(second.boardId, QStringLiteral("QD1"));
    QVERIFY(second.maximumKiloamps < first.maximumKiloamps);

    // A seletividade compara com o geral do próprio quadro: 63 A no C1 e
    // 40 A no C2, e não os 63 A do principal para os dois.
    QCOMPARE(first.upstreamBreakerAmps, 63.0);
    QCOMPARE(second.upstreamBreakerAmps, 40.0);

    // Sem hierarquia informada, tudo continua referido ao quadro único.
    const ShortCircuitAnalysis flat = ShortCircuit::analyze(
        {atMain, atSub}, {onMain, onSub}, {runMain, runSub},
        main, {}, true, 1.0, rules);
    QCOMPARE(flat.boards.size(), 1);
    QCOMPARE(flat.circuits.at(0).upstreamBreakerAmps, 63.0);
    QCOMPARE(flat.circuits.at(1).upstreamBreakerAmps, 63.0);
    QVERIFY(qAbs(flat.circuits.at(0).maximumKiloamps -
                 flat.circuits.at(1).maximumKiloamps) < 1.0e-9);
}

void ElectricalModelTest::demandFactorsDriveMainBreakerSuggestion()
{
    ElectricalPoint light;
    light.id = QStringLiteral("l1");
    light.type = QStringLiteral("LUZ");
    light.circuit = QStringLiteral("C1");
    light.powerWatts = 1270.0;
    light.powerUnit = QStringLiteral("VA");

    ElectricalPoint outlet;
    outlet.id = QStringLiteral("t1");
    outlet.type = QStringLiteral("TUG");
    outlet.circuit = QStringLiteral("C2");
    outlet.powerWatts = 1270.0;
    outlet.powerUnit = QStringLiteral("VA");

    CircuitConfig lightingCircuit;
    lightingCircuit.id = QStringLiteral("C1");
    lightingCircuit.description = QStringLiteral("Iluminação");
    lightingCircuit.voltage = 127;
    lightingCircuit.phases = 1;
    lightingCircuit.powerFactor = 1.0;
    lightingCircuit.efficiency = 1.0;

    CircuitConfig outletCircuit = lightingCircuit;
    outletCircuit.id = QStringLiteral("C2");
    outletCircuit.description = QStringLiteral("Tomadas");

    const QList<CircuitSummary> circuits =
        ElectricalModel::summarize({light, outlet},
                                   {lightingCircuit, outletCircuit});

    BoardConfig board;
    board.phases = 2;
    board.voltage = 220;
    board.mainBreakerAmps = 10.0;

    DemandFactors factors;
    factors.lightingPercent = 100.0;
    factors.generalOutletPercent = 50.0;

    bool breakerTableOk = false;
    const QList<double> breakers = CircuitSizingAnalyzer::parseBreakerTable(
        CircuitSizingAnalyzer::defaultBreakerTable(), &breakerTableOk);
    QVERIFY(breakerTableOk);

    const DemandAnalysisResult result = DemandAnalyzer::analyze(
        {light, outlet}, circuits, board, factors, 20.0, breakers);

    QCOMPARE(result.circuits.size(), 2);
    QCOMPARE(result.installedApparentPowerVA, 2540.0);
    QCOMPARE(result.demandedApparentPowerVA, 1905.0);
    QCOMPARE(result.overallDemandPercent, 75.0);
    QCOMPARE(result.phaseLoadsVA.value(QStringLiteral("A")), 1270.0);
    QCOMPARE(result.phaseLoadsVA.value(QStringLiteral("B")), 635.0);
    QCOMPARE(result.phaseCurrentsAmps.value(QStringLiteral("A")), 10.0);
    QCOMPARE(result.phaseCurrentsAmps.value(QStringLiteral("B")), 5.0);
    QCOMPARE(result.maximumPhaseCurrentAmps, 10.0);
    QCOMPARE(result.requiredMainCurrentAmps, 12.0);
    QVERIFY(result.suggestionAvailable);
    QCOMPARE(result.suggestedMainBreakerAmps, 16.0);
    QVERIFY(!result.configuredMainBreakerOk);

    const QString csv = DemandAnalyzer::buildCsv(
        result, factors, 20.0, CircuitSizingAnalyzer::defaultBreakerTable());
    QVERIFY(csv.contains(
        QStringLiteral("DEMANDA E SIMULTANEIDADE DO QUADRO ELECTRICAD")));
    QVERIFY(csv.contains(QStringLiteral("Carga instalada (VA);2540")));
    QVERIFY(csv.contains(QStringLiteral("Demanda calculada (VA);1905")));
    QVERIFY(csv.contains(QStringLiteral("Corrente requerida com margem (A);12")));
    QVERIFY(csv.contains(QStringLiteral("Disjuntor geral sugerido (A);16")));

    CircuitSummary incompleteCircuit = circuits.first();
    incompleteCircuit.configured = false;
    incompleteCircuit.voltage = 0;
    const DemandAnalysisResult incomplete = DemandAnalyzer::analyze(
        {light}, {incompleteCircuit}, board, factors, 20.0, breakers);
    QVERIFY(!incomplete.calculationComplete);
    QVERIFY(!incomplete.suggestionAvailable);
    QVERIFY(!incomplete.configuredMainBreakerOk);
    QVERIFY(incomplete.status.contains(QStringLiteral("Configure tensão e fases")));
}

void ElectricalModelTest::demandAccumulatesDownstreamBoards()
{
    BoardConfig main;
    main.id = QStringLiteral("QGBT");
    main.voltage = 220;
    main.phases = 2;
    main.mainBreakerAmps = 63.0;

    BoardConfig sub;
    sub.id = QStringLiteral("QD1");
    sub.supplierId = QStringLiteral("QGBT");
    sub.voltage = 220;
    sub.phases = 2;
    sub.mainBreakerAmps = 25.0;

    ElectricalPoint atMain;
    atMain.id = QStringLiteral("p1");
    atMain.type = QStringLiteral("TUG");
    atMain.circuit = QStringLiteral("C1");
    atMain.powerWatts = 2200.0;
    atMain.powerUnit = QStringLiteral("VA");

    ElectricalPoint atSub = atMain;
    atSub.id = QStringLiteral("p2");
    atSub.circuit = QStringLiteral("C2");

    CircuitSummary base;
    base.configured = true;
    base.voltage = 220;
    base.phases = 1;
    base.powerFactor = 1.0;
    base.efficiency = 1.0;
    base.totalApparentPowerVA = 2200.0;

    CircuitSummary onMain = base;
    onMain.id = QStringLiteral("C1");
    onMain.boardId = QStringLiteral("QGBT");
    CircuitSummary onSub = base;
    onSub.id = QStringLiteral("C2");
    onSub.boardId = QStringLiteral("QD1");

    bool tableOk = false;
    const QList<double> breakers = CircuitSizingAnalyzer::parseBreakerTable(
        CircuitSizingAnalyzer::defaultBreakerTable(), &tableOk);
    QVERIFY(tableOk);

    DemandFactors factors;
    const QList<BoardDemandResult> results = DemandAnalyzer::analyzeHierarchy(
        {atMain, atSub}, {onMain, onSub}, {main, sub}, factors, 0.0, breakers);

    QCOMPARE(results.size(), 2);
    const BoardDemandResult atSubBoard = results.at(0);
    const BoardDemandResult atMainBoard = results.at(1);
    QCOMPARE(atSubBoard.boardId, QStringLiteral("QD1"));
    QCOMPARE(atMainBoard.boardId, QStringLiteral("QGBT"));

    // O QD1 tem só a própria carga.
    QCOMPARE(atSubBoard.downstreamDemandedVA, 0.0);
    QCOMPARE(atSubBoard.totalDemandedVA, 2200.0);

    // O QGBT soma a sua carga mais a do QD1.
    QCOMPARE(atMainBoard.downstreamDemandedVA, 2200.0);
    QCOMPARE(atMainBoard.totalDemandedVA, 4400.0);
    QVERIFY(atMainBoard.status.contains(QStringLiteral("a jusante")));

    // Corrente do QGBT: 4400 VA / 220 V = 20 A, dentro do geral de 63 A.
    QVERIFY(qAbs(atMainBoard.requiredCurrentAmps - 20.0) < 1.0e-9);
    QVERIFY(atMainBoard.mainBreakerOk);

    // Um geral pequeno no pai é apontado, mesmo que a carga própria dele
    // coubesse — é a soma com os filhos que estoura.
    BoardConfig tight = main;
    tight.mainBreakerAmps = 16.0;
    const QList<BoardDemandResult> narrow = DemandAnalyzer::analyzeHierarchy(
        {atMain, atSub}, {onMain, onSub}, {tight, sub}, factors, 0.0, breakers);
    const BoardDemandResult strained = narrow.at(1);
    QVERIFY(!strained.mainBreakerOk);
    QVERIFY(strained.status.contains(QStringLiteral("abaixo")));
    QCOMPARE(strained.suggestedMainBreakerAmps, 20.0);

    // Circuito sem quadro declarado cai no principal.
    CircuitSummary loose = base;
    loose.id = QStringLiteral("C3");
    ElectricalPoint atLoose = atMain;
    atLoose.id = QStringLiteral("p3");
    atLoose.circuit = QStringLiteral("C3");
    const QList<BoardDemandResult> withLoose = DemandAnalyzer::analyzeHierarchy(
        {atMain, atSub, atLoose}, {onMain, onSub, loose}, {main, sub},
        factors, 0.0, breakers);
    QCOMPARE(withLoose.at(1).boardId, QStringLiteral("QGBT"));
    QCOMPARE(withLoose.at(1).totalDemandedVA, 6600.0);
}

void ElectricalModelTest::feederSizingCoversDownstreamBoards()
{
    BoardConfig main;
    main.id = QStringLiteral("QGBT");
    main.voltage = 220;
    main.phases = 2;
    main.protectiveEarth = true;
    main.mainBreakerAmps = 63.0;
    main.feederLengthMeters = 15.0;

    BoardConfig sub;
    sub.id = QStringLiteral("QD1");
    sub.supplierId = QStringLiteral("QGBT");
    sub.voltage = 220;
    sub.phases = 2;
    sub.protectiveEarth = true;
    sub.mainBreakerAmps = 32.0;
    sub.feederLengthMeters = 25.0;

    ElectricalPoint atMain;
    atMain.id = QStringLiteral("p1");
    atMain.type = QStringLiteral("TUG");
    atMain.circuit = QStringLiteral("C1");
    atMain.powerWatts = 4400.0;
    atMain.powerUnit = QStringLiteral("VA");

    ElectricalPoint atSub = atMain;
    atSub.id = QStringLiteral("p2");
    atSub.circuit = QStringLiteral("C2");

    CircuitSummary base;
    base.configured = true;
    base.voltage = 220;
    base.phases = 1;
    base.powerFactor = 1.0;
    base.efficiency = 1.0;
    base.totalApparentPowerVA = 4400.0;

    CircuitSummary onMain = base;
    onMain.id = QStringLiteral("C1");
    onMain.boardId = QStringLiteral("QGBT");
    CircuitSummary onSub = base;
    onSub.id = QStringLiteral("C2");
    onSub.boardId = QStringLiteral("QD1");

    bool breakerOk = false;
    bool ampacityOk = false;
    const QList<double> breakers = CircuitSizingAnalyzer::parseBreakerTable(
        CircuitSizingAnalyzer::defaultBreakerTable(), &breakerOk);
    const QList<AmpacityOption> ampacities =
        CircuitSizingAnalyzer::parseAmpacityTable(
            CircuitSizingAnalyzer::defaultAmpacityTable(), &ampacityOk);
    QVERIFY(breakerOk);
    QVERIFY(ampacityOk);

    const QList<BoardDemandResult> demands = DemandAnalyzer::analyzeHierarchy(
        {atMain, atSub}, {onMain, onSub}, {main, sub},
        DemandFactors(), 0.0, breakers);
    const QList<BoardFeederResult> feeders =
        FeederSizingAnalyzer::analyzeHierarchy(
            demands, {main, sub}, 0.0237, 2.0, 1.0, 6.0, ampacities, breakers);

    QCOMPARE(feeders.size(), 2);
    const BoardFeederResult forSub = feeders.at(0);
    const BoardFeederResult forMain = feeders.at(1);
    QCOMPARE(forSub.boardId, QStringLiteral("QD1"));
    QCOMPARE(forMain.boardId, QStringLiteral("QGBT"));
    QCOMPARE(forMain.supplierId, QString());
    QCOMPARE(forSub.supplierId, QStringLiteral("QGBT"));

    // Cada alimentador usa o comprimento do seu próprio quadro.
    QCOMPARE(forSub.sizing.lengthMeters, 25.0);
    QCOMPARE(forMain.sizing.lengthMeters, 15.0);

    // O do QGBT carrega os dois quadros: 8800 VA contra 4400 do QD1.
    QCOMPARE(forSub.sizing.demandedApparentPowerVA, 4400.0);
    QCOMPARE(forMain.sizing.demandedApparentPowerVA, 8800.0);
    QVERIFY(forMain.sizing.requiredCurrentAmps >
            forSub.sizing.requiredCurrentAmps);

    // E por isso pede seção maior ou igual à do subquadro.
    QVERIFY(forMain.sizing.suggestionAvailable);
    QVERIFY(forSub.sizing.suggestionAvailable);
    QVERIFY(forMain.sizing.suggestedPhaseSectionSquareMm >=
            forSub.sizing.suggestedPhaseSectionSquareMm);
}

void ElectricalModelTest::feederSizingUpsizesForVoltageDrop()
{
    ElectricalPoint light;
    light.id = QStringLiteral("l1");
    light.type = QStringLiteral("LUZ");
    light.circuit = QStringLiteral("C1");
    light.powerWatts = 1270.0;
    light.powerUnit = QStringLiteral("VA");

    ElectricalPoint outlet;
    outlet.id = QStringLiteral("t1");
    outlet.type = QStringLiteral("TUG");
    outlet.circuit = QStringLiteral("C2");
    outlet.powerWatts = 1270.0;
    outlet.powerUnit = QStringLiteral("VA");

    CircuitConfig lightingCircuit;
    lightingCircuit.id = QStringLiteral("C1");
    lightingCircuit.description = QStringLiteral("Iluminação");
    lightingCircuit.voltage = 127;
    lightingCircuit.phases = 1;
    lightingCircuit.powerFactor = 1.0;
    lightingCircuit.efficiency = 1.0;

    CircuitConfig outletCircuit = lightingCircuit;
    outletCircuit.id = QStringLiteral("C2");
    outletCircuit.description = QStringLiteral("Tomadas");

    const QList<CircuitSummary> circuits =
        ElectricalModel::summarize({light, outlet},
                                   {lightingCircuit, outletCircuit});

    BoardConfig board;
    board.phases = 2;
    board.voltage = 220;
    board.neutralRequired = false;
    board.protectiveEarth = true;
    board.mainBreakerAmps = 10.0;

    DemandFactors factors;
    factors.lightingPercent = 100.0;
    factors.generalOutletPercent = 50.0;

    bool breakerTableOk = false;
    const QList<double> breakers = CircuitSizingAnalyzer::parseBreakerTable(
        CircuitSizingAnalyzer::defaultBreakerTable(), &breakerTableOk);
    QVERIFY(breakerTableOk);

    bool ampacityTableOk = false;
    const QList<AmpacityOption> ampacities =
        CircuitSizingAnalyzer::parseAmpacityTable(
            CircuitSizingAnalyzer::defaultAmpacityTable(), &ampacityTableOk);
    QVERIFY(ampacityTableOk);

    const DemandAnalysisResult demand = DemandAnalyzer::analyze(
        {light, outlet}, circuits, board, factors, 20.0, breakers);
    QCOMPARE(demand.requiredMainCurrentAmps, 12.0);

    // Percurso curto: a seção mínima de uso (6 mm²) domina.
    // Queda: 2 x 0,0178 x 5 x 12 / (220 x 0,02) = 0,49 mm², abaixo do mínimo.
    const FeederSizingResult shortRun = FeederSizingAnalyzer::analyze(
        demand, board, 5.0, 0.0178, 2.0, 1.0, 6.0, ampacities, breakers);

    QVERIFY(shortRun.calculationComplete);
    QVERIFY(shortRun.suggestionAvailable);
    QCOMPARE(shortRun.requiredCurrentAmps, 12.0);
    QCOMPARE(shortRun.suggestedBreakerAmps, 16.0);
    QCOMPARE(shortRun.suggestedPhaseSectionSquareMm, 6.0);
    // Bifásico sem neutro: neutro zerado e PE acompanhando a fase.
    QCOMPARE(shortRun.suggestedNeutralSectionSquareMm, 0.0);
    QCOMPARE(shortRun.suggestedProtectiveEarthSectionSquareMm, 6.0);

    // Percurso longo: a queda de tensão passa a mandar e força seção maior.
    // Queda: 2 x 0,0178 x 120 x 12 / (220 x 0,02) = 11,65 mm² -> 16 mm².
    const FeederSizingResult longRun = FeederSizingAnalyzer::analyze(
        demand, board, 120.0, 0.0178, 2.0, 1.0, 6.0, ampacities, breakers);

    QVERIFY(longRun.calculationComplete);
    QVERIFY(longRun.suggestionAvailable);
    QCOMPARE(longRun.suggestedBreakerAmps, 16.0);
    QVERIFY(longRun.minimumVoltageDropSectionSquareMm >
            longRun.minimumUseSectionSquareMm);
    QCOMPARE(longRun.suggestedPhaseSectionSquareMm, 16.0);
    QVERIFY(longRun.suggestedPhaseSectionSquareMm >
            shortRun.suggestedPhaseSectionSquareMm);

    // Parâmetros inválidos não produzem sugestão.
    const FeederSizingResult invalid = FeederSizingAnalyzer::analyze(
        demand, board, 0.0, 0.0178, 2.0, 1.0, 6.0, ampacities, breakers);
    QVERIFY(!invalid.calculationComplete);
    QVERIFY(!invalid.suggestionAvailable);
    QCOMPARE(invalid.status,
             QStringLiteral("Parâmetros do alimentador inválidos"));

    const QString csv = FeederSizingAnalyzer::buildCsv(
        longRun, board, factors, 20.0, 0.0178, 2.0, 1.0, 6.0,
        CircuitSizingAnalyzer::defaultAmpacityTable(),
        CircuitSizingAnalyzer::defaultBreakerTable());
    QVERIFY(!csv.isEmpty());
}

void ElectricalModelTest::batchCircuitAssignmentMaintainsValidRoutes()
{
    ElectricalPoint first;
    first.id = QStringLiteral("a");
    first.circuit = QStringLiteral("C1");
    ElectricalPoint second = first;
    second.id = QStringLiteral("b");
    ElectricalPoint third = first;
    third.id = QStringLiteral("c");

    ManualRoute boardToFirst;
    boardToFirst.id = QStringLiteral("r1");
    boardToFirst.circuit = QStringLiteral("C1");
    boardToFirst.toPointId = first.id;
    ManualRoute betweenSelected;
    betweenSelected.id = QStringLiteral("r2");
    betweenSelected.circuit = QStringLiteral("C1");
    betweenSelected.fromPointId = first.id;
    betweenSelected.toPointId = second.id;
    ManualRoute becomesInvalid;
    becomesInvalid.id = QStringLiteral("r3");
    becomesInvalid.circuit = QStringLiteral("C1");
    becomesInvalid.fromPointId = second.id;
    becomesInvalid.toPointId = third.id;

    const CircuitAssignmentResult result = BatchOperations::assignCircuit(
        {first, second, third},
        {boardToFirst, betweenSelected, becomesInvalid},
        QSet<QString>({first.id, second.id}),
        QStringLiteral("c3"),
        100);

    QCOMPARE(result.changedPoints.size(), 2);
    for (const ElectricalPoint &point : result.changedPoints) {
        QCOMPARE(point.circuit, QStringLiteral("C3"));
    }
    QCOMPARE(result.changedRoutes.size(), 3);
    QCOMPARE(result.updatedRouteCount, 2);
    QCOMPARE(result.removedRouteCount, 1);

    QMap<QString, ManualRoute> routes;
    for (const ManualRoute &route : result.changedRoutes) routes.insert(route.id, route);
    QCOMPARE(routes.value(QStringLiteral("r1")).circuit, QStringLiteral("C3"));
    QVERIFY(!routes.value(QStringLiteral("r1")).deleted);
    QCOMPARE(routes.value(QStringLiteral("r2")).circuit, QStringLiteral("C3"));
    QVERIFY(!routes.value(QStringLiteral("r2")).deleted);
    QVERIFY(routes.value(QStringLiteral("r3")).deleted);
}

void ElectricalModelTest::circuitPlannerKeepsSwitchGroupsTogether()
{
    const auto point = [](const QString &id, const QString &type,
                          const QString &room, const QString &group,
                          double load, const QString &description = QString()) {
        ElectricalPoint result;
        result.id = id;
        result.type = type;
        result.room = room;
        result.controlGroup = group;
        result.powerWatts = load;
        result.powerUnit = QStringLiteral("VA");
        result.description = description;
        result.circuit = QStringLiteral("C9");
        return result;
    };

    const QList<ElectricalPoint> points = {
        point(QStringLiteral("luz-cozinha"), QStringLiteral("LUZ"),
              QStringLiteral("Cozinha"), QStringLiteral("S1"), 100.0),
        point(QStringLiteral("int-cozinha"), QStringLiteral("INT"),
              QStringLiteral("Cozinha"), QStringLiteral("S1"), 0.0),
        point(QStringLiteral("luz-banho1"), QStringLiteral("LUZ"),
              QStringLiteral("Banho 1"), QStringLiteral("S2"), 100.0),
        point(QStringLiteral("int-banho1"), QStringLiteral("INT"),
              QStringLiteral("Banho 1"), QStringLiteral("S2"), 0.0),
        point(QStringLiteral("luz-banho2"), QStringLiteral("LUZ"),
              QStringLiteral("Banho 2"), QStringLiteral("S3"), 100.0),
        point(QStringLiteral("int-banho2"), QStringLiteral("INT"),
              QStringLiteral("Banho 2"), QStringLiteral("S3"), 0.0),
        point(QStringLiteral("tug-banho"), QStringLiteral("TUG"),
              QStringLiteral("Banho 1"), QString(), 600.0),
        point(QStringLiteral("tug-cozinha"), QStringLiteral("TUG"),
              QStringLiteral("Cozinha"), QString(), 600.0),
        point(QStringLiteral("forno"), QStringLiteral("EQUIP"),
              QStringLiteral("Cozinha"), QString(), 1800.0, QStringLiteral("Forno")),
        point(QStringLiteral("chuveiro"), QStringLiteral("EQUIP"),
              QStringLiteral("Banho 1"), QString(), 5500.0, QStringLiteral("Chuveiro"))};

    CircuitPlanningRules rules;
    const CircuitPlanResult plan = CircuitPlanner::analyze(points, {}, {}, rules);
    const QMap<QString, QString> assignments = CircuitPlanner::assignmentMap(plan);

    QCOMPARE(plan.circuits.size(), 5);
    QCOMPARE(assignments.value(QStringLiteral("luz-cozinha")), QStringLiteral("C1"));
    QCOMPARE(assignments.value(QStringLiteral("int-cozinha")), QStringLiteral("C1"));
    QCOMPARE(assignments.value(QStringLiteral("luz-banho1")), QStringLiteral("C1"));
    QCOMPARE(assignments.value(QStringLiteral("int-banho1")), QStringLiteral("C1"));
    QCOMPARE(assignments.value(QStringLiteral("luz-banho2")), QStringLiteral("C1"));
    QCOMPARE(assignments.value(QStringLiteral("int-banho2")), QStringLiteral("C1"));
    QCOMPARE(assignments.value(QStringLiteral("tug-banho")), QStringLiteral("C2"));
    QCOMPARE(assignments.value(QStringLiteral("tug-cozinha")), QStringLiteral("C3"));
    QVERIFY(assignments.value(QStringLiteral("forno")) !=
            assignments.value(QStringLiteral("chuveiro")));
    QCOMPARE(plan.pendingPointCount, 0);
    QCOMPARE(plan.circuits.first().config.cableSquareMm, 1.5);
    QCOMPARE(plan.circuits.at(1).config.cableSquareMm, 2.5);
    QVERIFY(plan.circuits.first().config.neutralRequired);

    const QString csv = CircuitPlanner::buildCsv(plan, rules);
    QVERIFY(csv.contains(QStringLiteral("CIRCUITOS SUGERIDOS")));
    QVERIFY(csv.contains(QStringLiteral("PONTOS")));
    QVERIFY(csv.contains(QStringLiteral("tug-cozinha")));
}

void ElectricalModelTest::circuitPlannerSplitsLoadsWithoutBreakingCommands()
{
    ElectricalPoint first;
    first.id = QStringLiteral("l1");
    first.type = QStringLiteral("LUZ");
    first.controlGroup = QStringLiteral("S1");
    first.powerWatts = 700.0;
    first.powerUnit = QStringLiteral("VA");
    ElectricalPoint second = first;
    second.id = QStringLiteral("l2");
    second.controlGroup = QStringLiteral("S2");
    ElectricalPoint combinedSwitch = first;
    combinedSwitch.id = QStringLiteral("i1");
    combinedSwitch.type = QStringLiteral("INT");
    combinedSwitch.controlGroup = QStringLiteral("S1, S2");
    combinedSwitch.powerWatts = 0.0;
    ElectricalPoint third = first;
    third.id = QStringLiteral("l3");
    third.controlGroup = QStringLiteral("S3");
    third.powerWatts = 400.0;

    CircuitPlanningRules rules;
    rules.lightingMaxVA = 1000.0;
    rules.firstCircuitNumber = 7;
    rules.branchVoltage = 220;
    const CircuitPlanResult plan = CircuitPlanner::analyze(
        {first, second, combinedSwitch, third}, {}, {}, rules);
    const QMap<QString, QString> assignments = CircuitPlanner::assignmentMap(plan);

    QCOMPARE(plan.circuits.size(), 2);
    QCOMPARE(assignments.value(first.id), assignments.value(second.id));
    QCOMPARE(assignments.value(first.id), assignments.value(combinedSwitch.id));
    QVERIFY(assignments.value(third.id) != assignments.value(first.id));
    QCOMPARE(plan.circuits.first().config.id, QStringLiteral("C7"));
    QCOMPARE(plan.circuits.first().config.phases, 2);
    QVERIFY(!plan.circuits.first().config.neutralRequired);
}

void ElectricalModelTest::batchCircuitPlanUpdatesRoutesOnce()
{
    ElectricalPoint first;
    first.id = QStringLiteral("a");
    first.circuit = QStringLiteral("C1");
    ElectricalPoint second = first;
    second.id = QStringLiteral("b");
    ElectricalPoint third = first;
    third.id = QStringLiteral("c");

    ManualRoute boardToFirst;
    boardToFirst.id = QStringLiteral("r1");
    boardToFirst.circuit = QStringLiteral("C1");
    boardToFirst.toPointId = first.id;
    ManualRoute betweenFirstAndSecond;
    betweenFirstAndSecond.id = QStringLiteral("r2");
    betweenFirstAndSecond.circuit = QStringLiteral("C1");
    betweenFirstAndSecond.fromPointId = first.id;
    betweenFirstAndSecond.toPointId = second.id;
    ManualRoute betweenSecondAndThird;
    betweenSecondAndThird.id = QStringLiteral("r3");
    betweenSecondAndThird.circuit = QStringLiteral("C1");
    betweenSecondAndThird.fromPointId = second.id;
    betweenSecondAndThird.toPointId = third.id;

    QMap<QString, QString> assignments;
    assignments.insert(first.id, QStringLiteral("C3"));
    assignments.insert(second.id, QStringLiteral("C3"));
    assignments.insert(third.id, QStringLiteral("C4"));
    const CircuitAssignmentResult result = BatchOperations::applyCircuitPlan(
        {first, second, third},
        {boardToFirst, betweenFirstAndSecond, betweenSecondAndThird},
        assignments, 200);

    QCOMPARE(result.changedPoints.size(), 3);
    QCOMPARE(result.updatedRouteCount, 2);
    QCOMPARE(result.removedRouteCount, 1);
    QMap<QString, ManualRoute> routes;
    for (const ManualRoute &route : result.changedRoutes) routes.insert(route.id, route);
    QCOMPARE(routes.value(QStringLiteral("r1")).circuit, QStringLiteral("C3"));
    QCOMPARE(routes.value(QStringLiteral("r2")).circuit, QStringLiteral("C3"));
    QVERIFY(routes.value(QStringLiteral("r3")).deleted);
}

namespace {

ElectricalPoint memorialPoint(const QString &id,
                              const QString &type,
                              const QString &variant,
                              const QString &circuit,
                              const QString &room,
                              double power,
                              const QString &unit)
{
    ElectricalPoint point;
    point.id = id;
    point.type = type;
    point.symbolVariant = variant;
    point.circuit = circuit;
    point.room = room;
    point.powerWatts = power;
    point.powerUnit = unit;
    return point;
}

// Casa pequena: iluminação na sala e no banheiro, tomadas na sala e um
// chuveiro. O circuito C10 confere a ordem natural (C2 antes de C10).
MemorialInputs sampleMemorialInputs()
{
    MemorialInputs inputs;
    inputs.points = {
        memorialPoint(QStringLiteral("l1"), QStringLiteral("LUZ"), QStringLiteral("LUZ_TETO"),
                      QStringLiteral("C1"), QStringLiteral("Sala"), 100.0, QStringLiteral("W")),
        memorialPoint(QStringLiteral("l2"), QStringLiteral("LUZ"), QStringLiteral("LUZ_TETO"),
                      QStringLiteral("C1"), QStringLiteral("Sala"), 100.0, QStringLiteral("W")),
        memorialPoint(QStringLiteral("l3"), QStringLiteral("LUZ"), QStringLiteral("LUZ_TETO"),
                      QStringLiteral("C1"), QStringLiteral("Banheiro"), 100.0, QStringLiteral("W")),
        memorialPoint(QStringLiteral("t1"), QStringLiteral("TUG"), QStringLiteral("TUG_BAIXA"),
                      QStringLiteral("C2"), QStringLiteral("Sala"), 100.0, QStringLiteral("VA")),
        memorialPoint(QStringLiteral("t2"), QStringLiteral("TUG"), QStringLiteral("TUG_BAIXA"),
                      QStringLiteral("C2"), QStringLiteral("Sala"), 100.0, QStringLiteral("VA")),
        memorialPoint(QStringLiteral("t3"), QStringLiteral("TUG"), QStringLiteral("TUG_BAIXA"),
                      QStringLiteral("C2"), QStringLiteral("Sala"), 100.0, QStringLiteral("VA")),
        memorialPoint(QStringLiteral("t4"), QStringLiteral("TUG"), QStringLiteral("TUG_BAIXA"),
                      QStringLiteral("C2"), QStringLiteral("Sala"), 100.0, QStringLiteral("VA")),
        memorialPoint(QStringLiteral("e1"), QStringLiteral("EQUIP"), QStringLiteral("EQUIP_CHUVEIRO"),
                      QStringLiteral("C10"), QStringLiteral("Banheiro"), 5400.0, QStringLiteral("W"))};

    CircuitConfig lighting;
    lighting.id = QStringLiteral("C1");
    lighting.description = QStringLiteral("Iluminação");
    lighting.cableSquareMm = 1.5;
    lighting.breakerAmps = 10.0;
    CircuitConfig outlets;
    outlets.id = QStringLiteral("C2");
    outlets.description = QStringLiteral("Tomadas da sala");
    outlets.cableSquareMm = 2.5;
    outlets.breakerAmps = 16.0;
    CircuitConfig shower;
    shower.id = QStringLiteral("C10");
    shower.description = QStringLiteral("Chuveiro");
    shower.voltage = 220;
    shower.phases = 2;
    shower.neutralRequired = false;
    shower.cableSquareMm = 6.0;
    shower.breakerAmps = 32.0;
    inputs.circuits = ElectricalModel::summarize(inputs.points, {lighting, outlets, shower});

    BoardConfig board;
    board.voltage = 220;
    board.phases = 2;
    board.neutralRequired = true;
    board.protectiveEarth = true;
    board.mainBreakerAmps = 50.0;
    board.feederPhaseSquareMm = 10.0;
    board.feederNeutralSquareMm = 10.0;
    board.feederProtectiveEarthSquareMm = 10.0;
    board.feederLengthMeters = 15.0;
    board.hasRcd = true;
    board.rcdAmps = 40.0;
    board.rcdSensitivityMa = 30.0;
    board.hasSpd = true;
    inputs.boards = {board};

    RoomConfig livingRoom;
    livingRoom.name = QStringLiteral("Sala");
    livingRoom.category = QStringLiteral("GENERAL");
    livingRoom.areaSquareMeters = 12.0;
    livingRoom.perimeterMeters = 14.0;
    RoomConfig bathroom;
    bathroom.name = QStringLiteral("Banheiro");
    bathroom.category = QStringLiteral("BATHROOM");
    bathroom.areaSquareMeters = 3.0;
    bathroom.perimeterMeters = 7.0;
    const QList<RoomConfig> rooms = {livingRoom, bathroom};
    inputs.rooms = RoomRequirementsAnalyzer::analyze(inputs.points, rooms, inputs.roomRules);

    inputs.demand = DemandAnalyzer::analyzeHierarchy(
        inputs.points, inputs.circuits, inputs.boards, inputs.demandFactors, 0.0,
        {10.0, 16.0, 20.0, 25.0, 32.0, 40.0, 50.0, 63.0});
    inputs.demandAvailable = true;
    inputs.protection = ProtectionDevices::analyze(
        inputs.points, inputs.circuits, rooms, board, inputs.boards, true,
        inputs.protectionRules);
    inputs.validation = ProjectValidator::validate(
        inputs.points, {lighting, outlets, shower}, {}, board, DiagramConfig(),
        true, false, inputs.boards);
    return inputs;
}

MemorialInfo sampleMemorialInfo()
{
    MemorialInfo info;
    info.project = QStringLiteral("Casa Teste");
    info.client = QStringLiteral("Maria");
    info.responsible = QStringLiteral("Técnico Responsável");
    info.registration = QStringLiteral("123456");
    info.utility = QStringLiteral("Concessionária Local");
    info.earthingScheme = QStringLiteral("TN-S");
    info.conductorSpecification = QStringLiteral("cobre, isolação de PVC");
    return info;
}

const MemorialSection *memorialSection(const MemorialDocument &document,
                                       const QString &title)
{
    for (const MemorialSection &section : document.sections) {
        if (section.title == title) return &section;
    }
    return nullptr;
}

// Todo o texto de uma seção, para conferir trechos sem depender da
// posição de cada bloco.
QString memorialSectionText(const MemorialSection &section)
{
    QStringList parts;
    for (const MemorialBlock &block : section.blocks) {
        parts << block.text << block.items;
        parts << block.table.header;
        for (const QStringList &row : block.table.rows) parts << row;
    }
    return parts.join(QLatin1Char('\n'));
}

const MemorialTable *memorialTable(const MemorialSection &section, int index = 0)
{
    int found = 0;
    for (const MemorialBlock &block : section.blocks) {
        if (block.kind != MemorialBlock::Kind::Table) continue;
        if (found++ == index) return &block.table;
    }
    return nullptr;
}

} // namespace

void ElectricalModelTest::memorialDescribesProjectFromAnalyses()
{
    const MemorialDocument document =
        Memorial::build(sampleMemorialInfo(), sampleMemorialInputs());

    QCOMPARE(document.title, QStringLiteral("Memorial descritivo"));
    QCOMPARE(document.sections.first().title, QStringLiteral("Identificação"));
    QCOMPARE(document.sections.last().title, QStringLiteral("Responsabilidade técnica"));

    const MemorialSection *identification =
        memorialSection(document, QStringLiteral("Identificação"));
    QVERIFY(identification);
    const MemorialTable *identity = memorialTable(*identification);
    QVERIFY(identity);
    QCOMPARE(identity->rows.first(),
             (QStringList{QStringLiteral("Obra"), QStringLiteral("Casa Teste")}));

    // A alimentação vem do quadro de origem, com os condutores cadastrados.
    const MemorialSection *supply =
        memorialSection(document, QStringLiteral("Fornecimento de energia e aterramento"));
    QVERIFY(supply);
    const QString supplyText = memorialSectionText(*supply);
    // Número e unidade unidos por espaço inseparável.
    QVERIFY(supplyText.contains(QStringLiteral("em 220") + QChar(0x00A0) +
                                QStringLiteral("V")));
    QVERIFY(supplyText.contains(QStringLiteral("F+F+N+T")));
    QVERIFY(supplyText.contains(QStringLiteral("Concessionária Local")));
    QVERIFY(supplyText.contains(QStringLiteral("Esquema de aterramento: TN-S.")));

    // Quadro de cargas em ordem natural, com a corrente de cada circuito e
    // o total do quadro.
    const MemorialSection *schedule =
        memorialSection(document, QStringLiteral("Circuitos terminais"));
    QVERIFY(schedule);
    const MemorialTable *loads = memorialTable(*schedule);
    QVERIFY(loads);
    QCOMPARE(loads->rows.size(), 4);
    QCOMPARE(loads->rows.at(0).first(), QStringLiteral("C1"));
    QCOMPARE(loads->rows.at(1).first(), QStringLiteral("C2"));
    QCOMPARE(loads->rows.at(2).first(), QStringLiteral("C10"));
    QCOMPARE(loads->rows.at(0).at(5), QStringLiteral("2,36"));    // 300 VA / 127 V
    QCOMPARE(loads->rows.at(2).at(4), QStringLiteral("2F (AB)"));
    QCOMPARE(loads->rows.at(2).at(5), QStringLiteral("24,55"));   // 5400 VA / 220 V
    QCOMPARE(loads->rows.at(2).at(8), QStringLiteral("F+F+T"));
    QCOMPARE(loads->rows.at(3).first(), QStringLiteral("Total"));
    QCOMPARE(loads->rows.at(3).at(2), QStringLiteral("6.100"));
    QVERIFY(memorialSectionText(*schedule).contains(QStringLiteral("Carga por fase")));

    // O banheiro tem iluminação mas nenhuma tomada: a tabela mostra e a
    // pendência aparece no fim.
    const MemorialSection *rooms =
        memorialSection(document, QStringLiteral("Previsão de cargas por ambiente"));
    QVERIFY(rooms);
    const MemorialTable *roomTable = memorialTable(*rooms);
    QVERIFY(roomTable);
    bool bathroomChecked = false;
    for (const QStringList &row : roomTable->rows) {
        if (row.first() != QStringLiteral("Banheiro")) continue;
        QCOMPARE(row.at(6), QStringLiteral("0 / 1"));
        bathroomChecked = true;
    }
    QVERIFY(bathroomChecked);

    // DR: o banheiro e o chuveiro exigem; as tomadas da sala, não.
    const MemorialSection *protection = memorialSection(
        document, QStringLiteral("Proteção diferencial-residual e contra surtos"));
    QVERIFY(protection);
    const MemorialTable *required = memorialTable(*protection, 1);
    QVERIFY(required);
    QStringList requiredCircuits;
    for (const QStringList &row : required->rows) requiredCircuits << row.first();
    QCOMPARE(requiredCircuits, (QStringList{QStringLiteral("C1"), QStringLiteral("C10")}));
    QVERIFY(memorialSectionText(*protection).contains(
        QStringLiteral("exige DPS, previsto no quadro")));

    // Demanda com fatores de 100 %: 6.100 VA em 220 V pedem 27,73 A, e o
    // geral de 50 A atende.
    const MemorialSection *boards =
        memorialSection(document, QStringLiteral("Quadros de distribuição"));
    QVERIFY(boards);
    const MemorialTable *demand = memorialTable(*boards, 1);
    QVERIFY(demand);
    QCOMPARE(demand->rows.first().at(3), QStringLiteral("6.100"));
    QCOMPARE(demand->rows.first().at(4), QStringLiteral("27,73"));

    // Sem fiação e sem Icc na origem, as seções dizem o que falta em vez
    // de inventar valores.
    QVERIFY(memorialSectionText(*memorialSection(document, QStringLiteral("Queda de tensão")))
                .contains(QStringLiteral("ainda não foi gerada")));
    QVERIFY(memorialSectionText(*memorialSection(document,
                                                 QStringLiteral("Curto-circuito e seletividade")))
                .startsWith(QStringLiteral("Não calculado")));

    const MemorialSection *pending = memorialSection(document, QStringLiteral("Pendências"));
    QVERIFY(pending);
    QStringList pendingItems;
    for (const MemorialBlock &block : pending->blocks) pendingItems << block.items;
    QCOMPARE(document.pendingCount, pendingItems.size());
    bool bathroomPending = false;
    for (const QString &item : pendingItems) {
        bathroomPending = bathroomPending || item.startsWith(QStringLiteral("Ambiente Banheiro"));
    }
    QVERIFY(bathroomPending);
}

void ElectricalModelTest::memorialHtmlEscapesTextAndAlignsNumbers()
{
    MemorialInfo info = sampleMemorialInfo();
    info.project = QStringLiteral("Casa <A&B>");
    info.notes = QStringLiteral("Primeira linha\nSegunda linha");
    const QString html = Memorial::toHtml(Memorial::build(info, sampleMemorialInputs()));

    QVERIFY(html.startsWith(QStringLiteral("<!DOCTYPE html>")));
    QVERIFY(html.contains(QStringLiteral("Casa &lt;A&amp;B&gt;")));
    QVERIFY(!html.contains(QStringLiteral("Casa <A&B>")));
    QVERIFY(html.contains(QStringLiteral("<h2>1. Identificação</h2>")));
    QVERIFY(html.contains(QStringLiteral("<td align=\"right\">6.100</td>")));
    QVERIFY(html.contains(QStringLiteral("<td>Chuveiro</td>")));
    // Observações viram um parágrafo por linha.
    QVERIFY(html.contains(QStringLiteral("<p>Primeira linha</p>")));
    QVERIFY(html.contains(QStringLiteral("<p>Segunda linha</p>")));
}

void ElectricalModelTest::memorialReportsMissingBoardAndSkippedAnalyses()
{
    MemorialInputs inputs = sampleMemorialInputs();
    inputs.boards.clear();
    inputs.demand.clear();
    inputs.demandAvailable = false;
    inputs.protection = ProtectionAnalysis();
    inputs.skippedAnalyses << QStringLiteral(
        "Dimensionamento não incluído: revise as tabelas em Dimensionar circuitos.");

    const MemorialDocument document = Memorial::build(MemorialInfo(), inputs);

    QVERIFY(memorialSectionText(*memorialSection(
                document, QStringLiteral("Fornecimento de energia e aterramento")))
                .contains(QStringLiteral("ainda não foi configurado")));
    QVERIFY(memorialSectionText(*memorialSection(
                document, QStringLiteral("Curto-circuito e seletividade")))
                .contains(QStringLiteral("ainda não foi configurado")));
    QVERIFY(memorialSectionText(*memorialSection(
                document, QStringLiteral("Proteção diferencial-residual e contra surtos")))
                .contains(QStringLiteral("não pôde ser verificada")));

    // Os circuitos continuam listados, num grupo próprio, em vez de sumirem.
    const MemorialSection *schedule =
        memorialSection(document, QStringLiteral("Circuitos terminais"));
    QVERIFY(schedule);
    QVERIFY(memorialSectionText(*schedule).contains(
        QStringLiteral("Circuitos sem quadro configurado")));
    QCOMPARE(memorialTable(*schedule)->rows.size(), 4);

    // Sem dados da obra, a identificação mostra traços, e a análise
    // deixada de fora vira pendência.
    const MemorialTable *identity =
        memorialTable(*memorialSection(document, QStringLiteral("Identificação")));
    QCOMPARE(identity->rows.first().at(1), QStringLiteral("—"));
    const QString pending =
        memorialSectionText(*memorialSection(document, QStringLiteral("Pendências")));
    QVERIFY(pending.contains(QStringLiteral("Dimensionamento não incluído")));
}

namespace {

BoardDemandResult entranceDemand(const QString &board,
                                 const QString &supplier,
                                 double totalVA)
{
    BoardDemandResult entry;
    entry.boardId = board;
    entry.supplierId = supplier;
    entry.totalDemandedVA = totalVA;
    return entry;
}

BoardConfig entranceBoard(const QString &id, int phases, int voltage,
                          double mainBreaker, double feederSection)
{
    BoardConfig board;
    board.id = id;
    board.phases = phases;
    board.voltage = voltage;
    board.mainBreakerAmps = mainBreaker;
    board.feederPhaseSquareMm = feederSection;
    return board;
}

} // namespace

void ElectricalModelTest::serviceEntranceReadsCategoryTable()
{
    // O exemplo do plugin é lido inteiro e se identifica como exemplo.
    bool ok = false;
    const QList<ServiceCategory> example = ServiceEntrance::parseCategories(
        ServiceEntrance::defaultCategoryTable(), &ok);
    QVERIFY(ok);
    QCOMPARE(example.size(), 7);
    QVERIFY(ServiceEntrance::isExampleTable(ServiceEntrance::defaultCategoryTable()));

    // Unidades opcionais, vírgula decimal, kW para a carga instalada, cabo
    // e eletroduto em branco e comentários no meio.
    QString invalid = QStringLiteral("resto de antes");
    const QString own = QStringLiteral(
        "# Norma da concessionária, tabela 1\n"
        "A1; 1; 10 kW; 40 A; 10 mm²; DN 25\n"
        "\n"
        "B1;2F;15,5 kVA;63;16;\n"
        "T1; 3; 23; 63");
    const QList<ServiceCategory> table =
        ServiceEntrance::parseCategories(own, &ok, &invalid);
    QVERIFY(ok);
    QVERIFY(invalid.isEmpty());
    QVERIFY(!ServiceEntrance::isExampleTable(own));
    QCOMPARE(table.size(), 3);
    QCOMPARE(table.at(0).name, QStringLiteral("A1"));
    QCOMPARE(table.at(0).phases, 1);
    QVERIFY(table.at(0).installedLoadLimit);
    QCOMPARE(table.at(0).limit, 10.0);
    QCOMPARE(table.at(0).breakerAmps, 40.0);
    QCOMPARE(table.at(0).cableSquareMm, 10.0);
    QCOMPARE(table.at(0).conduitNominalMm, 25.0);
    QCOMPARE(table.at(1).phases, 2);
    QVERIFY(!table.at(1).installedLoadLimit);
    QCOMPARE(table.at(1).limit, 15.5);
    QCOMPARE(table.at(1).cableSquareMm, 16.0);
    QCOMPARE(table.at(1).conduitNominalMm, 0.0);
    QCOMPARE(table.at(2).phases, 3);
    QVERIFY(!table.at(2).installedLoadLimit);
    QCOMPARE(table.at(2).limit, 23.0);
    QCOMPARE(table.at(2).cableSquareMm, 0.0);
    QCOMPARE(ServiceEntrance::limitText(table.at(0)), QStringLiteral("10 kW"));
    QCOMPARE(ServiceEntrance::limitText(table.at(1)), QStringLiteral("15,5 kVA"));

    // A primeira linha que não pôde ser lida volta para o aviso, e as boas
    // continuam lidas: quatro fases, kV em vez de kVA e campo faltando.
    const QList<ServiceCategory> partial = ServiceEntrance::parseCategories(
        QStringLiteral("M1; 1; 5 kVA; 40\n"
                       "T1; 4; 23 kVA; 63\n"
                       "T2; 3; 38 kV; 100\n"
                       "T3; 3; 57 kVA"),
        &ok, &invalid);
    QVERIFY(!ok);
    QCOMPARE(invalid, QStringLiteral("T1; 4; 23 kVA; 63"));
    QCOMPARE(partial.size(), 1);
    ServiceEntrance::parseCategories(QStringLiteral("; 1; 5; 40"), &ok, &invalid);
    QVERIFY(!ok);
    QCOMPARE(invalid, QStringLiteral("; 1; 5; 40"));
    ServiceEntrance::parseCategories(QStringLiteral("M1; 1; 5; 0"), &ok, &invalid);
    QVERIFY(!ok);
    QCOMPARE(invalid, QStringLiteral("M1; 1; 5; 0"));

    // Só comentários: nenhuma categoria e nenhuma linha a apontar.
    ServiceEntrance::parseCategories(
        ServiceEntrance::defaultCategoryTable().section(QLatin1Char('\n'), 0, 1),
        &ok, &invalid);
    QVERIFY(!ok);
    QVERIFY(invalid.isEmpty());
}

void ElectricalModelTest::serviceEntranceChoosesCategoryAndChecksFeeder()
{
    const QList<ServiceCategory> categories =
        ServiceEntrance::parseCategories(ServiceEntrance::defaultCategoryTable());
    const QList<AmpacityOption> ampacities = CircuitSizingAnalyzer::parseAmpacityTable(
        CircuitSizingAnalyzer::defaultAmpacityTable());

    // Carga instalada em potência ativa: o que está em W entra como está,
    // o que está em VA, pelo fator de potência do circuito.
    CircuitSummary heaters;
    heaters.totalPowerWatts = 5000.0;
    CircuitSummary motors;
    motors.totalApparentPowerVA = 2000.0;
    motors.powerFactor = 0.8;
    const QList<CircuitSummary> circuits = {heaters, motors};

    // A demanda do subquadro já está no total do QGBT e não soma de novo.
    BoardConfig main = entranceBoard(QStringLiteral("QGBT"), 3, 220, 50.0, 10.0);
    BoardConfig annex = entranceBoard(QStringLiteral("QD2"), 3, 220, 32.0, 6.0);
    annex.supplierId = QStringLiteral("QGBT");
    const QList<BoardDemandResult> demand = {
        entranceDemand(QStringLiteral("QGBT"), QString(), 20000.0),
        entranceDemand(QStringLiteral("QD2"), QStringLiteral("QGBT"), 5000.0)};

    ServiceEntranceAnalysis analysis = ServiceEntrance::analyze(
        circuits, {main, annex}, demand, categories, ampacities, 1.0);
    QCOMPARE(analysis.installedPowerKw, 6.6);
    QCOMPARE(analysis.demandKva, 20.0);
    QCOMPARE(analysis.supplyPhases, 3);
    QCOMPARE(analysis.voltage, 220);
    QVERIFY(std::abs(analysis.demandCurrentAmps -
                     20000.0 / (std::sqrt(3.0) * 220.0)) < 1.0e-9);
    // A primeira trifásica que comporta 20 kVA é a T1, até 23 kVA.
    QVERIFY(analysis.categoryFound);
    QVERIFY(!analysis.alternativeFound);
    QCOMPARE(analysis.category.name, QStringLiteral("T1"));
    QCOMPARE(analysis.category.breakerAmps, 63.0);

    // Só o QGBT sai da entrada. O geral de 50 A cabe nos 63 A do padrão,
    // mas o alimentador de 10 mm², com 57 A, não fica protegido por ele.
    QCOMPARE(analysis.boards.size(), 1);
    EntranceBoardCheck check = analysis.boards.first();
    QCOMPARE(check.boardId, QStringLiteral("QGBT"));
    QVERIFY(check.breakerChecked);
    QVERIFY(check.breakerOk);
    QVERIFY(check.feederChecked);
    QVERIFY(!check.feederOk);
    QCOMPARE(check.feederAmpacityAmps, 57.0);
    QCOMPARE(check.minimumFeederSectionSquareMm, 16.0);
    QVERIFY(!analysis.ok);
    QCOMPARE(analysis.issues, QStringList{QStringLiteral(
        "Quadro QGBT: alimentador de 10 mm² (57 A) sem proteção do disjuntor "
        "de 63 A da entrada; use ao menos 16 mm².")});
    QCOMPARE(analysis.status, analysis.issues.first());

    // Com 16 mm², 76 A, tudo fecha.
    main.feederPhaseSquareMm = 16.0;
    analysis = ServiceEntrance::analyze(
        circuits, {main, annex}, demand, categories, ampacities, 1.0);
    QVERIFY(analysis.ok);
    QVERIFY(analysis.issues.isEmpty());
    QCOMPARE(analysis.boards.first().status, QStringLiteral("Coordenado com a entrada."));
    QCOMPARE(analysis.status, QStringLiteral(
        "Categoria T1, até 23 kVA: disjuntor de 63 A para 20 kVA de demanda (52,49 A)."));

    const QString csv = ServiceEntrance::buildCsv(
        analysis, categories, QStringLiteral("Concessionária Local"), true);
    QVERIFY(csv.contains(QStringLiteral("Concessionária;Concessionária Local\r\n")));
    QVERIFY(csv.contains(QStringLiteral(
        "Tabela de categorias;exemplo do plugin, sem valor normativo\r\n")));
    QVERIFY(csv.contains(QStringLiteral("Categoria;T1\r\n")));
    QVERIFY(csv.contains(QStringLiteral("Disjuntor da entrada (A);63\r\n")));
    QVERIFY(csv.contains(QStringLiteral("Eletroduto da entrada (DN);32\r\n")));
    QVERIFY(csv.contains(QStringLiteral("QGBT;50;16;76;16;Coordenado com a entrada.\r\n")));
    QVERIFY(csv.contains(QStringLiteral("T3;3;57 kVA;150;70;60\r\n")));

    // O fator de correção reduz a capacidade: 16 mm² ficam com 60,8 A, e a
    // seção mínima sobe para 25 mm².
    analysis = ServiceEntrance::analyze(
        circuits, {main, annex}, demand, categories, ampacities, 0.8);
    QVERIFY(!analysis.boards.first().feederOk);
    QCOMPARE(analysis.boards.first().feederAmpacityAmps, 60.8);
    QCOMPARE(analysis.boards.first().minimumFeederSectionSquareMm, 25.0);

    // Geral acima do disjuntor da entrada e seção que a tabela não tem.
    main.mainBreakerAmps = 70.0;
    main.feederPhaseSquareMm = 12.0;
    analysis = ServiceEntrance::analyze(
        circuits, {main, annex}, demand, categories, ampacities, 1.0);
    QCOMPARE(analysis.issues, (QStringList{
        QStringLiteral("Quadro QGBT: disjuntor geral de 70 A acima do disjuntor "
                       "de 63 A da entrada."),
        QStringLiteral("Quadro QGBT: alimentador de 12 mm², seção fora da tabela "
                       "de capacidade.")}));
    QVERIFY(!analysis.boards.first().breakerOk);

    // Sem tabela de capacidade o alimentador fica sem verificar, e sem
    // geral informado o disjuntor também; nenhum dos dois vira pendência.
    main.mainBreakerAmps = 0.0;
    main.feederPhaseSquareMm = 16.0;
    analysis = ServiceEntrance::analyze(
        circuits, {main, annex}, demand, categories, {}, 1.0);
    QVERIFY(analysis.ok);
    check = analysis.boards.first();
    QVERIFY(!check.breakerChecked);
    QVERIFY(!check.feederChecked);
    QCOMPARE(check.minimumFeederSectionSquareMm, 0.0);
    QCOMPARE(check.status, QStringLiteral(
        "Não verificado: disjuntor geral não informado; sem tabela de capacidade "
        "do alimentador."));
    main.mainBreakerAmps = 50.0;

    // Circuito com carga ainda sem configuração deixa a demanda incompleta.
    QList<BoardDemandResult> partial = demand;
    partial[1].own.calculationComplete = false;
    analysis = ServiceEntrance::analyze(
        circuits, {main, annex}, partial, categories, ampacities, 1.0);
    QVERIFY(!analysis.demandComplete);
    QVERIFY(!analysis.ok);
    QCOMPARE(analysis.issues.size(), 1);
    QVERIFY(analysis.issues.first().startsWith(
        QStringLiteral("Há circuitos com carga ainda sem configuração")));

    // Tabela incoerente: a corrente de demanda passa do disjuntor.
    analysis = ServiceEntrance::analyze(
        circuits, {main, annex}, demand,
        ServiceEntrance::parseCategories(QStringLiteral("X; 3; 50 kVA; 50")),
        ampacities, 1.0);
    QVERIFY(analysis.categoryFound);
    QVERIFY(!analysis.ok);
    QCOMPARE(analysis.issues.first(), QStringLiteral(
        "A corrente de demanda, 52,49 A, passa do disjuntor de 50 A da categoria X; "
        "confira a tabela."));
}

void ElectricalModelTest::serviceEntranceSuggestsMorePhases()
{
    const QList<ServiceCategory> categories =
        ServiceEntrance::parseCategories(ServiceEntrance::defaultCategoryTable());
    const BoardConfig single = entranceBoard(QStringLiteral("QD1"), 1, 127, 63.0, 16.0);

    // 9 kVA não cabem em nenhuma monofásica, que vão até 8 kVA; a primeira
    // com mais fases que comporta é a B1.
    ServiceEntranceAnalysis analysis = ServiceEntrance::analyze(
        {}, {single}, {entranceDemand(QStringLiteral("QD1"), QString(), 9000.0)},
        categories, {}, 1.0);
    QVERIFY(!analysis.categoryFound);
    QVERIFY(analysis.alternativeFound);
    QCOMPARE(analysis.alternative.name, QStringLiteral("B1"));
    QVERIFY(!analysis.ok);
    QVERIFY(analysis.boards.isEmpty());
    QCOMPARE(analysis.status, QStringLiteral(
        "Nenhuma categoria monofásica da tabela comporta 9 kVA de demanda e 0 kW "
        "instalados; a primeira que comporta é B1, bifásica. Mude a alimentação "
        "do quadro QD1 ou confira a tabela."));

    // Acima de todas as categorias, nem com mais fases.
    analysis = ServiceEntrance::analyze(
        {}, {entranceBoard(QStringLiteral("QD1"), 3, 220, 150.0, 70.0)},
        {entranceDemand(QStringLiteral("QD1"), QString(), 60000.0)},
        categories, {}, 1.0);
    QVERIFY(!analysis.categoryFound);
    QVERIFY(!analysis.alternativeFound);
    QCOMPARE(analysis.status, QStringLiteral(
        "Nenhuma categoria da tabela comporta 60 kVA de demanda e 0 kW instalados; "
        "consulte a concessionária sobre a forma de atendimento."));

    // Limite em kW compara com a carga instalada, e vale a ordem da tabela:
    // 12 kW passam da A e cabem na B, mesmo com demanda de só 7 kVA.
    const QList<ServiceCategory> byLoad = ServiceEntrance::parseCategories(
        QStringLiteral("A; 1; 10 kW; 40; 10; 25\nB; 1; 15 kW; 63; 16; 32"));
    CircuitSummary load;
    load.totalPowerWatts = 12000.0;
    analysis = ServiceEntrance::analyze(
        {load}, {single}, {entranceDemand(QStringLiteral("QD1"), QString(), 7000.0)},
        byLoad, {}, 1.0);
    QVERIFY(analysis.categoryFound);
    QCOMPARE(analysis.category.name, QStringLiteral("B"));
    QVERIFY(analysis.ok);
    QCOMPARE(analysis.status, QStringLiteral(
        "Categoria B, até 15 kW: disjuntor de 63 A para 12 kW instalados "
        "(7 kVA de demanda, 55,12 A)."));

    // Sem quadro ligado à entrada não há o que enquadrar.
    BoardConfig fed = single;
    fed.supplierId = QStringLiteral("QGBT");
    analysis = ServiceEntrance::analyze({}, {fed}, {}, categories, {}, 1.0);
    QVERIFY(!analysis.ok);
    QVERIFY(!analysis.categoryFound);
    QCOMPARE(analysis.issues.size(), 1);
    QVERIFY(analysis.status.startsWith(
        QStringLiteral("Configure o quadro alimentado pela entrada")));
}

void ElectricalModelTest::memorialDescribesServiceEntrance()
{
    // Sem a análise, o memorial não fala de entrada de serviço.
    MemorialInputs inputs = sampleMemorialInputs();
    const QString title = QStringLiteral("Fornecimento de energia e aterramento");
    QVERIFY(!memorialSectionText(*memorialSection(
                Memorial::build(sampleMemorialInfo(), inputs), title))
                 .contains(QStringLiteral("Entrada de serviço")));

    inputs.entrance = ServiceEntrance::analyze(
        inputs.circuits, inputs.boards, inputs.demand,
        ServiceEntrance::parseCategories(ServiceEntrance::defaultCategoryTable()),
        CircuitSizingAnalyzer::parseAmpacityTable(
            CircuitSizingAnalyzer::defaultAmpacityTable()),
        1.0);
    inputs.entranceAvailable = true;
    inputs.entranceExampleTable = true;
    const MemorialDocument document = Memorial::build(sampleMemorialInfo(), inputs);
    const MemorialSection *supply = memorialSection(document, title);
    QVERIFY(supply);
    const QString text = memorialSectionText(*supply);
    const QString nbsp(QChar(0x00A0));

    // 6.100 VA em 220 V bifásico: a primeira bifásica que comporta é a B1.
    QVERIFY(text.contains(QStringLiteral("Entrada de serviço")));
    QVERIFY(text.contains(
        QStringLiteral("Pela tabela de categorias da concessionária (Concessionária "
                       "Local), o atendimento se enquadra na categoria B1, bifásica, "
                       "que vai até 12") + nbsp + QStringLiteral("kVA de demanda; "
                       "o projeto demanda 6,1") + nbsp + QStringLiteral("kVA, ou 27,73") +
        nbsp + QStringLiteral("A em 220") + nbsp + QStringLiteral("V.")));
    QVERIFY(text.contains(
        QStringLiteral("O padrão de entrada leva disjuntor de 63") + nbsp +
        QStringLiteral("A, ramal de entrada em cabo de 16") + nbsp +
        QStringLiteral("mm² e eletroduto DN 32.")));
    QVERIFY(text.contains(QStringLiteral("exemplo do plugin, sem valor normativo")));

    // O alimentador de 10 mm², com 57 A, não fica protegido pelos 63 A do
    // padrão.
    const MemorialTable *coordination = memorialTable(*supply);
    QVERIFY(coordination);
    QCOMPARE(coordination->rows.size(), 1);
    QCOMPARE(QStringList(coordination->rows.first().mid(0, 4)),
             (QStringList{QStringLiteral("QD1"), QStringLiteral("50"),
                          QStringLiteral("10"), QStringLiteral("57")}));
    QVERIFY(coordination->rows.first().at(4).contains(QStringLiteral("use ao menos 16")));

    const QString pending =
        memorialSectionText(*memorialSection(document, QStringLiteral("Pendências")));
    QVERIFY(pending.contains(QStringLiteral(
        "Entrada de serviço: a tabela de categorias é o exemplo do plugin")));
    QVERIFY(pending.contains(QStringLiteral(
        "Entrada de serviço: Quadro QD1: alimentador de 10")));

    // Sem categoria que comporte a carga, o memorial diz isso em vez de
    // inventar um padrão.
    inputs.entrance = ServiceEntrance::analyze(
        inputs.circuits, inputs.boards, inputs.demand,
        ServiceEntrance::parseCategories(QStringLiteral("M1; 1; 5 kVA; 40")), {}, 1.0);
    inputs.entranceExampleTable = false;
    const MemorialDocument without = Memorial::build(sampleMemorialInfo(), inputs);
    const QString withoutText = memorialSectionText(*memorialSection(without, title));
    QVERIFY(withoutText.contains(QStringLiteral(
        "Nenhuma categoria da tabela da concessionária (Concessionária Local) "
        "comporta a carga do projeto")));
    QVERIFY(withoutText.contains(QStringLiteral("precisa ser definida com a concessionária")));
    QVERIFY(!withoutText.contains(QStringLiteral("O padrão de entrada leva")));
    const QString withoutPending =
        memorialSectionText(*memorialSection(without, QStringLiteral("Pendências")));
    QVERIFY(!withoutPending.contains(QStringLiteral("exemplo do plugin")));
    QVERIFY(withoutPending.contains(QStringLiteral("Entrada de serviço: Nenhuma categoria")));
}

void ElectricalModelTest::odtPackageFollowsOpenDocumentLayout()
{
    // Valor de verificação padrão do CRC-32.
    QCOMPARE(OdtWriter::crc32(QByteArrayLiteral("123456789")), quint32(0xCBF43926u));

    MemorialInfo info = sampleMemorialInfo();
    info.project = QStringLiteral("Casa <A&B>");
    const MemorialDocument document = Memorial::build(info, sampleMemorialInputs());
    const QString footer = QStringLiteral("Memorial descritivo — Casa");
    const QByteArray package = OdtWriter::write(document, footer);

    // O tipo do documento é a primeira entrada, sem compressão: o nome
    // começa no byte 30 e o conteúdo vem logo em seguida.
    QVERIFY(package.startsWith(QByteArray("PK\x03\x04", 4)));
    QCOMPARE(package.mid(8, 2), QByteArray(2, '\0'));
    QCOMPARE(package.mid(30, 8), QByteArrayLiteral("mimetype"));
    QCOMPARE(package.mid(38, 39),
             QByteArrayLiteral("application/vnd.oasis.opendocument.text"));
    QVERIFY(package.contains("META-INF/manifest.xml"));
    QVERIFY(package.contains("styles.xml"));
    QVERIFY(package.contains("content.xml"));
    // O diretório central fecha o pacote com as quatro entradas.
    const int end = package.lastIndexOf(QByteArray("PK\x05\x06", 4));
    QVERIFY(end > 0);
    QCOMPARE(quint8(package.at(end + 10)), quint8(4));

    const QByteArray content = OdtWriter::contentXml(document);
    // A descrição do quadro de cargas ocupa 25 % da largura, e o
    // cabeçalho de cada tabela se repete no alto das páginas.
    QVERIFY(content.contains("style:rel-column-width=\"2500*\""));
    QVERIFY(content.contains("<table:table-header-rows>"));
    QVERIFY(content.contains("Casa &lt;A&amp;B&gt;"));
    QVERIFY(!content.contains("Casa <A&B>"));
    QVERIFY(content.contains("text:style-name=\"ConteudoNumero\">6.100<"));
    QVERIFY(content.contains("text:style-name=\"Conteudo\">Chuveiro<"));

    const QByteArray styles = OdtWriter::stylesXml(footer);
    QVERIFY(styles.contains("fo:page-width=\"21cm\""));
    QVERIFY(styles.contains("<text:page-number"));
    QVERIFY(styles.contains(footer.toUtf8()));
}

void ElectricalModelTest::compiledPluginCanBeLoaded()
{
    const QString pluginPath = QDir(QCoreApplication::applicationDirPath())
                                   .absoluteFilePath(QStringLiteral("../electricad1.dll"));
    QPluginLoader loader(pluginPath);
    QObject *instance = loader.instance();
    QVERIFY2(instance, qPrintable(loader.errorString()));

    auto *plugin = qobject_cast<QC_PluginInterface *>(instance);
    QVERIFY(plugin);
    QCOMPARE(plugin->name(), QStringLiteral("ElectriCAD Libre"));
    const PluginCapabilities capabilities = plugin->getCapabilities();
    QCOMPARE(capabilities.menuEntryPoints.size(), 1);
    QCOMPARE(capabilities.menuEntryPoints.first().menuEntryPoint,
             QStringLiteral("plugins_menu"));
    QCOMPARE(capabilities.menuEntryPoints.first().menuEntryActionName,
             QStringLiteral("Elétrica — Central ElectriCAD"));
    QVERIFY(loader.unload());
}

QTEST_GUILESS_MAIN(ElectricalModelTest)

#include "test_electrical_model.moc"




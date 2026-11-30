#include "electricad_plugin.h"

#include "batch_operations.h"
#include "circuit_planner.h"
#include "circuit_sizing.h"
#include "conduit_sizing.h"
#include "correction_factors.h"
#include "demand_analyzer.h"
#include "dialogs.h"
#include "drawing_service.h"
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
#include "room_requirements.h"
#include "service_entrance.h"
#include "wiring_plan.h"
#include "wiring_routes.h"
#include "voltage_drop.h"

#include "document_interface.h"

#include <QDateTime>
#include <QDir>
#include <QFileDialog>
#include <QInputDialog>
#include <QMap>
#include <QMessageBox>
#include <QPointF>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <QSettings>
#include <QTextStream>
#include <QUuid>

#include <algorithm>
#include <cmath>
#include <limits>

namespace {

const QString kDashboardCommand = QStringLiteral("Elétrica — Central ElectriCAD");
const QString kCheckCommand = QStringLiteral("Elétrica — Verificar projeto");
const QString kInsertCommand = QStringLiteral("Elétrica — Inserir ponto");
const QString kInsertJunctionCommand =
    QStringLiteral("Elétrica — Inserir caixa de passagem");
const QString kCopyCommand = QStringLiteral("Elétrica — Copiar ponto");
const QString kEditCommand = QStringLiteral("Elétrica — Editar ponto");
const QString kRoomCommand = QStringLiteral("Elétrica — Atribuir ambiente");
const QString kRoomDetectionCommand =
    QStringLiteral("Elétrica — Detectar ambientes na planta");
const QString kRoomContainmentCommand =
    QStringLiteral("Elétrica — Atribuir ambientes por contorno");
const QString kRoomContourCommand =
    QStringLiteral("Elétrica — Criar contorno de ambiente");
const QString kRoomContourDeleteCommand =
    QStringLiteral("Elétrica — Excluir contorno de ambiente");
const QString kRoomMeasurementCommand =
    QStringLiteral("Elétrica — Medir ambientes na planta");
const QString kRoomAnnotationsCommand =
    QStringLiteral("Elétrica — Gerar etiquetas de ambientes");
const QString kRoomCheckCommand = QStringLiteral("Elétrica — Verificar ambientes");
const QString kCircuitPlanningCommand = QStringLiteral("Elétrica — Sugerir circuitos");
const QString kMoveCommand = QStringLiteral("Elétrica — Mover ponto");
const QString kRotateCommand = QStringLiteral("Elétrica — Girar ponto");
const QString kRemoveCommand = QStringLiteral("Elétrica — Excluir ponto");
const QString kTraceRouteCommand = QStringLiteral("Elétrica — Traçar eletroduto");
const QString kRemoveRouteCommand = QStringLiteral("Elétrica — Excluir eletroduto");
const QString kCircuitCommand = QStringLiteral("Elétrica — Configurar circuitos");
const QString kAssignCircuitCommand = QStringLiteral("Elétrica — Atribuir circuito");
const QString kBoardCommand = QStringLiteral("Elétrica — Configurar quadro");
const QString kDiagramCommand = QStringLiteral("Elétrica — Gerar fiação na planta");
const QString kPanelCommand = QStringLiteral("Elétrica — Gerar quadro e diagrama unifilar");
const QString kLegendCommand = QStringLiteral("Elétrica — Gerar legenda");
const QString kExportCommand = QStringLiteral("Elétrica — Exportar relatório CSV");
const QString kMaterialsCommand = QStringLiteral("Elétrica — Exportar lista de materiais");
const QString kVoltageDropCommand = QStringLiteral("Elétrica — Analisar queda de tensão");
const QString kDemandCommand = QStringLiteral("Elétrica — Calcular demanda do quadro");
const QString kCircuitSizingCommand = QStringLiteral("Elétrica — Dimensionar circuitos");
const QString kConduitSizingCommand = QStringLiteral("Elétrica — Dimensionar eletrodutos");
const QString kFeederSizingCommand = QStringLiteral("Elétrica — Dimensionar alimentador");
const QString kServiceEntranceCommand =
    QStringLiteral("Elétrica — Dimensionar entrada de serviço");
const QString kSheetCommand =
    QStringLiteral("Elétrica — Inserir prancha e carimbo");
const QString kShortCircuitCommand =
    QStringLiteral("Elétrica — Analisar curto-circuito");
const QString kProtectionCommand =
    QStringLiteral("Elétrica — Verificar DR e DPS");
const QString kMemorialCommand =
    QStringLiteral("Elétrica — Gerar memorial descritivo");

bool validCircuitId(const QString &id)
{
    static const QRegularExpression expression(QStringLiteral("^[A-Z0-9_.-]+$"));
    return expression.match(id).hasMatch();
}

double savedSymbolSize()
{
    QSettings settings(QSettings::IniFormat,
                       QSettings::UserScope,
                       QStringLiteral("LibreCAD"),
                       QStringLiteral("electricad_plugin"));
    return settings.value(QStringLiteral("drawing/symbolSize"), 0.20).toDouble();
}

QStringList usedCircuitIds(const QList<ElectricalPoint> &points)
{
    QStringList result;
    for (const ElectricalPoint &point : points) {
        if (!result.contains(point.circuit, Qt::CaseInsensitive)) {
            result.append(point.circuit);
        }
    }
    return result;
}

QStringList usedRooms(const QList<ElectricalPoint> &points)
{
    QStringList result;
    for (const ElectricalPoint &point : points) {
        const QString room = point.room.trimmed();
        if (room.isEmpty()) continue;
        bool exists = false;
        for (const QString &current : result) {
            if (current.compare(room, Qt::CaseInsensitive) == 0) {
                exists = true;
                break;
            }
        }
        if (!exists) result.append(room);
    }
    result.sort(Qt::CaseInsensitive);
    return result;
}

bool hasCircuitConfiguration(const QList<CircuitConfig> &circuits,
                             const QString &id)
{
    for (const CircuitConfig &circuit : circuits) {
        if (circuit.id.compare(id, Qt::CaseInsensitive) == 0) return true;
    }
    return false;
}

QString projectIssueMessage(const ProjectIssue &issue)
{
    QString location = issue.circuit;
    if (!issue.group.isEmpty()) {
        location += location.isEmpty()
            ? issue.group : QStringLiteral("/%1").arg(issue.group);
    }
    return location.isEmpty()
        ? issue.message
        : QStringLiteral("%1: %2").arg(location, issue.message);
}

struct RouteEndpoint {
    bool found {false};
    bool board {false};
    // Quadro do símbolo clicado; vazio no marcador de um QD único.
    QString boardId;
    ElectricalPoint point;
    QPointF position;
};

RouteEndpoint nearestRouteEndpoint(const ElectricalProjectData &project,
                                   const QPointF &position)
{
    RouteEndpoint best;
    double bestDistance = std::numeric_limits<double>::max();

    for (const ElectricalPoint &point : project.points) {
        const double distance =
            std::hypot(position.x() - point.x, position.y() - point.y);
        const double tolerance =
            std::max(point.symbolSize * 1.8, savedSymbolSize() * 1.4);
        if (distance <= tolerance && distance < bestDistance) {
            best.found = true;
            best.board = false;
            best.point = point;
            best.position = QPointF(point.x, point.y);
            bestDistance = distance;
        }
    }

    // Cada símbolo de QD desenhado é uma extremidade: o de cada quadro
    // posicionado, ou o marcador da fiação quando nenhum foi.
    if (project.hasDiagram) {
        const double tolerance =
            std::max(project.diagram.unit * 2.0, savedSymbolSize() * 1.8);
        for (const BoardSymbol &symbol : WiringPlan::boardSymbols(
                 project.boards, QPointF(project.diagram.x, project.diagram.y))) {
            const double distance =
                std::hypot(position.x() - symbol.position.x(),
                           position.y() - symbol.position.y());
            if (distance <= tolerance && distance < bestDistance) {
                best.found = true;
                best.board = true;
                best.boardId = symbol.boardId;
                best.position = symbol.position;
                bestDistance = distance;
            }
        }
    }
    return best;
}

QString routeEndpointId(const RouteEndpoint &endpoint)
{
    return endpoint.board ? QString() : endpoint.point.id;
}

QString routeEndpointLabel(const RouteEndpoint &endpoint)
{
    if (endpoint.board) {
        return endpoint.boardId.isEmpty() ? QStringLiteral("QD")
                                          : endpoint.boardId;
    }
    const QString description = endpoint.point.description.trimmed().isEmpty()
        ? ElectricalModel::typeLabel(endpoint.point.type)
        : endpoint.point.description.trimmed();
    const QString group = endpoint.point.controlGroup.trimmed().isEmpty()
        ? QString() : QStringLiteral(" / %1").arg(endpoint.point.controlGroup);
    return QStringLiteral("%1 / %2%3")
        .arg(endpoint.point.circuit, description, group);
}

bool sameRouteEndpoint(const RouteEndpoint &left,
                       const RouteEndpoint &right)
{
    // Quadros diferentes são símbolos diferentes na planta.
    return left.board == right.board &&
           routeEndpointId(left) == routeEndpointId(right) &&
           (!left.board || left.position == right.position);
}

// Dimensionamento dos circuitos com os parâmetros de um diálogo de
// configuração, exibido ou não. O comando de dimensionamento e o memorial
// usam a mesma conta. Devolve false, com a explicação em error, quando uma
// das tabelas não pode ser lida.
bool computeCircuitSizing(const ElectricalProjectData &project,
                          const QList<CircuitSummary> &summaries,
                          const QList<WiringConnection> &connections,
                          const CircuitSizingSetupDialog &setup,
                          QList<CircuitSizingResult> *results,
                          QString *error)
{
    bool ampacityTableOk = false;
    bool breakerTableOk = false;
    const QList<AmpacityOption> ampacities =
        CircuitSizingAnalyzer::parseAmpacityTable(
            setup.ampacityTable(), &ampacityTableOk);
    const QList<double> breakers = CircuitSizingAnalyzer::parseBreakerTable(
        setup.breakerTable(), &breakerTableOk);
    if (!ampacityTableOk || !breakerTableOk) {
        if (error) {
            *error = QStringLiteral("Revise as tabelas. Use seção=capacidade nos cabos e "
                                    "valores de disjuntor separados por ponto e vírgula.\n\n"
                                    "Exemplos:\n1,5=17,5;2,5=24;4=32\n6;10;16;20;25;32");
        }
        return false;
    }

    // Fator de correção por circuito: temperatura ambiente combinada com o
    // agrupamento, este último contado pelos eletrodutos compartilhados da
    // planta quando a fiação existe.
    bool temperatureTableOk = false;
    bool groupingTableOk = false;
    const QList<TemperatureFactorOption> temperatureFactors =
        CorrectionFactors::parseTemperatureTable(
            setup.temperatureTable(), &temperatureTableOk);
    const QList<GroupingFactorOption> groupingFactors =
        CorrectionFactors::parseGroupingTable(
            setup.groupingTable(), &groupingTableOk);
    if (!temperatureTableOk || !groupingTableOk) {
        if (error) {
            *error = QStringLiteral("Revise as tabelas de correção. Use temperatura=fator "
                                    "e quantidade=fator, separadas por ponto e vírgula.\n\n"
                                    "Exemplos:\n30=1;35=0,94;40=0,87\n1=1;2=0,8;3=0,7");
        }
        return false;
    }

    QMap<QString, int> groupedByCircuit;
    if (setup.deriveGroupingFromDrawing() && project.hasDiagram) {
        groupedByCircuit = ConduitSizingAnalyzer::groupedCircuitCounts(
            connections, setup.drawingUnitToMeters(), 0.10);
    }
    QMap<QString, double> correctionByCircuit;
    for (const CircuitSummary &summary : summaries) {
        const QString key = summary.id.trimmed().toUpper();
        const CorrectionFactorResult factor = CorrectionFactors::combine(
            setup.ambientCelsius(),
            groupedByCircuit.value(key, 1),
            temperatureFactors,
            groupingFactors);
        correctionByCircuit.insert(key, factor.combinedFactor);
    }

    *results = CircuitSizingAnalyzer::analyze(
        project.points,
        summaries,
        connections,
        setup.drawingUnitToMeters(),
        setup.resistivity(),
        setup.voltageDropLimitPercent(),
        setup.capacityCorrectionFactor(),
        correctionByCircuit,
        groupedByCircuit,
        setup.designMarginPercent(),
        setup.minimumLightingSectionSquareMm(),
        setup.minimumOtherSectionSquareMm(),
        ampacities,
        breakers);
    return true;
}

// Dimensionamento dos eletrodutos com os parâmetros do diálogo, exibido ou
// não, para a lista de materiais e o memorial trazerem os mesmos diâmetros
// do comando. Vazio, com tablesOk falso, quando as tabelas de diâmetros não
// podem ser lidas.
QList<ConduitSizingResult> computeConduitSizing(
    const ElectricalProjectData &project,
    const QList<CircuitSummary> &summaries,
    const QList<WiringConnection> &connections,
    const ConduitSizingSetupDialog &setup,
    bool *tablesOk)
{
    bool cableTableOk = false;
    bool conduitTableOk = false;
    const QList<CableDiameterOption> cableDiameters =
        ConduitSizingAnalyzer::parseCableDiameters(
            setup.cableDiameterTable(), &cableTableOk);
    const QList<ConduitDiameterOption> conduitDiameters =
        ConduitSizingAnalyzer::parseConduitDiameters(
            setup.conduitDiameterTable(), &conduitTableOk);
    if (tablesOk) *tablesOk = cableTableOk && conduitTableOk;
    if (!cableTableOk || !conduitTableOk) return {};
    QList<ConduitSizingResult> results = ConduitSizingAnalyzer::analyze(
        project.points, summaries, connections,
        setup.drawingUnitToMeters(),
        setup.fillLimitPercent(),
        setup.cableDiameterAdjustmentPercent(),
        setup.sharedPathToleranceMeters(),
        cableDiameters, conduitDiameters);
    // O alimentador de cada quadro corre em duto próprio.
    results += ConduitSizingAnalyzer::analyzeFeeders(
        project.boards, setup.fillLimitPercent(),
        setup.cableDiameterAdjustmentPercent(), cableDiameters, conduitDiameters);
    return results;
}
} // namespace

QString ElectricadPlugin::name() const
{
    return QStringLiteral("ElectriCAD Libre");
}

PluginCapabilities ElectricadPlugin::getCapabilities() const
{
    PluginCapabilities capabilities;
    // A Central reúne todo o fluxo do plugin. Publicar cada ação também
    // no menu Plugins criava uma lista extensa e duplicada no LibreCAD.
    capabilities.menuEntryPoints
        << PluginMenuLocation(QStringLiteral("plugins_menu"),
                              kDashboardCommand);
    return capabilities;
}

void ElectricadPlugin::execComm(Document_Interface *document,
                                QWidget *parent,
                                QString command)
{
    if (!document) return;

    if (command == kDashboardCommand || command.contains(QStringLiteral("Central"))) {
        openDashboard(document, parent);
    } else if (command == kCheckCommand ||
               command.contains(QStringLiteral("Verificar projeto"))) {
        checkProject(document, parent);
    } else if (command == kInsertJunctionCommand) {
        insertPoint(document, parent, QStringLiteral("CX"));
    } else if (command == kCopyCommand ||
               command.contains(QStringLiteral("Copiar ponto"))) {
        copyPoint(document, parent);
    } else if (command == kEditCommand || command.contains(QStringLiteral("Editar"))) {
        editPoint(document, parent);
    } else if (command == kRoomContainmentCommand ||
               command.contains(QStringLiteral("ambientes por contorno"), Qt::CaseInsensitive)) {
        assignRoomsByContour(document, parent);
    } else if (command == kRoomCommand ||
               command.contains(QStringLiteral("Atribuir ambiente"))) {
        assignRoom(document, parent);
    } else if (command == kRoomDetectionCommand ||
               command.contains(QStringLiteral("Detectar ambientes"), Qt::CaseInsensitive)) {
        detectRooms(document, parent);
    } else if (command == kRoomContourCommand ||
               command.contains(QStringLiteral("Criar contorno"), Qt::CaseInsensitive)) {
        createRoomContour(document, parent);
    } else if (command == kRoomContourDeleteCommand ||
               command.contains(QStringLiteral("Excluir contorno"), Qt::CaseInsensitive)) {
        deleteRoomContour(document, parent);
    } else if (command == kRoomMeasurementCommand ||
               command.contains(QStringLiteral("Medir ambientes"), Qt::CaseInsensitive)) {
        measureRooms(document, parent);
    } else if (command == kRoomAnnotationsCommand ||
               command.contains(QStringLiteral("etiquetas de ambientes"), Qt::CaseInsensitive)) {
        generateRoomAnnotations(document, parent);
    } else if (command == kRoomCheckCommand ||
               command.contains(QStringLiteral("Verificar ambientes"), Qt::CaseInsensitive)) {
        checkRooms(document, parent);
    } else if (command == kCircuitPlanningCommand ||
               command.contains(QStringLiteral("Sugerir circuitos"), Qt::CaseInsensitive)) {
        planCircuits(document, parent);
    } else if (command == kMoveCommand ||
               command.contains(QStringLiteral("Mover ponto"))) {
        movePoint(document, parent);
    } else if (command == kRotateCommand ||
               command.contains(QStringLiteral("Girar ponto"))) {
        rotatePoint(document, parent);
    } else if (command == kTraceRouteCommand) {
        traceRoute(document, parent);
    } else if (command == kRemoveRouteCommand) {
        removeRoute(document, parent);
    } else if (command == kRemoveCommand ||
               command.contains(QStringLiteral("Excluir ponto"))) {
        removePoint(document, parent);
    } else if (command == kBoardCommand ||
               (command.contains(QStringLiteral("Configurar")) &&
                command.contains(QStringLiteral("quadro"), Qt::CaseInsensitive))) {
        configureBoard(document, parent);
    } else if (command == kPanelCommand ||
               command.contains(QStringLiteral("unifilar"), Qt::CaseInsensitive)) {
        generatePanel(document, parent);
    } else if (command == kLegendCommand ||
               command.contains(QStringLiteral("Gerar legenda"))) {
        generateLegend(document, parent);
    } else if (command == kExportCommand ||
               command.contains(QStringLiteral("Exportar relatório"))) {
        exportReport(document, parent);
    } else if (command == kMaterialsCommand ||
               command.contains(QStringLiteral("lista de materiais"), Qt::CaseInsensitive)) {
        exportMaterials(document, parent);
    } else if (command == kVoltageDropCommand ||
               command.contains(QStringLiteral("queda de tensão"), Qt::CaseInsensitive)) {
        analyzeVoltageDrop(document, parent);
    } else if (command == kDemandCommand ||
               command.contains(QStringLiteral("demanda do quadro"), Qt::CaseInsensitive)) {
        analyzeDemand(document, parent);
    } else if (command == kCircuitSizingCommand ||
               command.contains(QStringLiteral("Dimensionar circuitos"), Qt::CaseInsensitive)) {
        sizeCircuits(document, parent);
    } else if (command == kConduitSizingCommand ||
               command.contains(QStringLiteral("Dimensionar eletrodutos"), Qt::CaseInsensitive)) {
        sizeConduits(document, parent);
    } else if (command == kFeederSizingCommand ||
               command.contains(QStringLiteral("Dimensionar alimentador"), Qt::CaseInsensitive)) {
        sizeFeeder(document, parent);
    } else if (command == kServiceEntranceCommand ||
               command.contains(QStringLiteral("entrada de serviço"), Qt::CaseInsensitive)) {
        sizeServiceEntrance(document, parent);
    } else if (command == kProtectionCommand ||
               command.contains(QStringLiteral("DR e DPS"), Qt::CaseInsensitive)) {
        checkProtectionDevices(document, parent);
    } else if (command == kShortCircuitCommand ||
               command.contains(QStringLiteral("curto-circuito"), Qt::CaseInsensitive)) {
        analyzeShortCircuit(document, parent);
    } else if (command == kMemorialCommand ||
               command.contains(QStringLiteral("memorial"), Qt::CaseInsensitive)) {
        generateMemorial(document, parent);
    } else if (command == kSheetCommand ||
               command.contains(QStringLiteral("prancha"), Qt::CaseInsensitive)) {
        insertSheet(document, parent);
    } else if (command == kAssignCircuitCommand ||
               command.contains(QStringLiteral("Atribuir circuito"))) {
        assignCircuit(document, parent);
    } else if (command == kCircuitCommand ||
               command.contains(QStringLiteral("circuito"), Qt::CaseInsensitive)) {
        configureCircuit(document, parent);
    } else if (command == kDiagramCommand ||
               command.contains(QStringLiteral("fiação"), Qt::CaseInsensitive)) {
        generateDiagram(document, parent);
    } else {
        insertPoint(document, parent);
    }
}

void ElectricadPlugin::openDashboard(Document_Interface *document, QWidget *parent)
{
    while (true) {
        const ElectricalProjectData project = DrawingService::readProject(document);
        const QList<CircuitSummary> summaries =
            ElectricalModel::summarize(project.points, project.circuits);
        DashboardDialog dashboard(project.points, summaries, project.board, project.hasBoard, parent);
        if (dashboard.exec() != QDialog::Accepted) return;

        switch (dashboard.selectedAction()) {
        case DashboardAction::VerifyProject:
            checkProject(document, parent);
            break;
        case DashboardAction::VerifyRooms:
            checkRooms(document, parent);
            break;
        case DashboardAction::PlanCircuits:
            planCircuits(document, parent);
            break;
        case DashboardAction::InsertPoint:
            insertPoint(document, parent);
            break;
        case DashboardAction::InsertJunction:
            insertPoint(document, parent, QStringLiteral("CX"));
            break;
        case DashboardAction::CopyPoint:
            copyPoint(document, parent);
            break;
        case DashboardAction::EditPoint:
            editPoint(document, parent);
            break;
        case DashboardAction::AssignRoom:
            assignRoom(document, parent);
            break;
        case DashboardAction::DetectRooms:
            detectRooms(document, parent);
            break;
        case DashboardAction::AssignRoomsByContour:
            assignRoomsByContour(document, parent);
            break;
        case DashboardAction::CreateRoomContour:
            createRoomContour(document, parent);
            break;
        case DashboardAction::DeleteRoomContour:
            deleteRoomContour(document, parent);
            break;
        case DashboardAction::MeasureRooms:
            measureRooms(document, parent);
            break;
        case DashboardAction::GenerateRoomAnnotations:
            generateRoomAnnotations(document, parent);
            break;
        case DashboardAction::MovePoint:
            movePoint(document, parent);
            break;
        case DashboardAction::RotatePoint:
            rotatePoint(document, parent);
            break;
        case DashboardAction::RemovePoint:
            removePoint(document, parent);
            break;
        case DashboardAction::TraceRoute:
            traceRoute(document, parent);
            break;
        case DashboardAction::RemoveRoute:
            removeRoute(document, parent);
            break;
        case DashboardAction::ConfigureCircuit:
            configureCircuit(document, parent);
            break;
        case DashboardAction::AssignCircuit:
            assignCircuit(document, parent);
            break;
        case DashboardAction::ConfigureBoard:
            configureBoard(document, parent);
            break;
        case DashboardAction::GenerateLegend:
            generateLegend(document, parent);
            break;
        case DashboardAction::ExportReport:
            exportReport(document, parent);
            break;
        case DashboardAction::ExportMaterials:
            exportMaterials(document, parent);
            break;
        case DashboardAction::AnalyzeVoltageDrop:
            analyzeVoltageDrop(document, parent);
            break;
        case DashboardAction::AnalyzeDemand:
            analyzeDemand(document, parent);
            break;
        case DashboardAction::SizeCircuits:
            sizeCircuits(document, parent);
            break;
        case DashboardAction::SizeConduits:
            sizeConduits(document, parent);
            break;
        case DashboardAction::InsertSheet:
            insertSheet(document, parent);
            break;
        case DashboardAction::GenerateMemorial:
            generateMemorial(document, parent);
            break;
        case DashboardAction::AnalyzeShortCircuit:
            analyzeShortCircuit(document, parent);
            break;
        case DashboardAction::CheckProtectionDevices:
            checkProtectionDevices(document, parent);
            break;
        case DashboardAction::SizeFeeder:
            sizeFeeder(document, parent);
            break;
        case DashboardAction::SizeServiceEntrance:
            sizeServiceEntrance(document, parent);
            break;
        case DashboardAction::GeneratePanel:
            generatePanel(document, parent);
            break;
        case DashboardAction::GenerateDiagram:
            generateDiagram(document, parent);
            break;
        case DashboardAction::None:
            return;
        }
    }
}

void ElectricadPlugin::insertPoint(Document_Interface *document,
                                   QWidget *parent,
                                   const QString &initialType)
{
    ElectricalProjectData project = DrawingService::readProject(document);
    const QStringList circuitIds = usedCircuitIds(project.points);
    PointDialog dialog(project.circuits, circuitIds, parent);
    if (!initialType.isEmpty()) dialog.setPointType(initialType);
    if (dialog.exec() != QDialog::Accepted) return;

    if (!validCircuitId(dialog.circuitId())) {
        QMessageBox::warning(parent,
                             name(),
                             QStringLiteral("Use apenas letras, números, ponto, hífen ou sublinhado no nome do circuito."));
        return;
    }

    if (!hasCircuitConfiguration(project.circuits, dialog.circuitId())) {
        CircuitDialog circuitDialog(project.circuits,
                                    circuitIds,
                                    dialog.circuitId(),
                                    parent);
        if (circuitDialog.exec() == QDialog::Accepted) {
            CircuitConfig circuit = circuitDialog.circuit();
            circuit.revision = QDateTime::currentMSecsSinceEpoch();
            circuitDialog.saveDefaults();
            DrawingService::saveCircuitMarker(document, circuit,
                                              dialog.symbolSize());
            project.circuits.append(circuit);
        }
    }

    QPointF position;
    const QString positionPrompt = dialog.pointType() == QStringLiteral("CX")
        ? QStringLiteral("Indique a posição da caixa de passagem")
        : QStringLiteral("Indique a posição do ponto elétrico");
    if (!document->getPoint(&position, positionPrompt)) {
        return;
    }

    dialog.saveDefaults();

    ElectricalPoint point;
    point.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    point.type = dialog.pointType();
    point.symbolVariant = dialog.symbolVariant();
    point.circuit = dialog.circuitId();
    point.description = dialog.description();
    point.room = dialog.room();
    point.controlGroup = dialog.controlGroup();
    point.powerWatts = dialog.powerWatts();
    point.powerUnit = dialog.powerUnit();
    point.x = position.x();
    point.y = position.y();
    point.symbolSize = dialog.symbolSize();
    point.revision = QDateTime::currentMSecsSinceEpoch();

    DrawingService::drawPoint(document, point, point.symbolSize);
    DrawingService::savePointMarker(document, point, point.symbolSize);
    refreshDiagramIfPresent(document);
}

void ElectricadPlugin::copyPoint(Document_Interface *document,
                                  QWidget *parent)
{
    const ElectricalProjectData project = DrawingService::readProject(document);
    if (project.points.isEmpty()) {
        QMessageBox::information(
            parent, name(),
            QStringLiteral("Não há pontos elétricos para copiar."));
        return;
    }

    QPointF selectedPosition;
    if (!document->getPoint(
            &selectedPosition,
            QStringLiteral("Clique próximo ao ponto elétrico que deseja copiar"))) {
        return;
    }

    const RouteEndpoint selected =
        nearestRouteEndpoint(project, selectedPosition);
    if (!selected.found || selected.board) {
        QMessageBox::warning(
            parent, name(),
            selected.board
                ? QStringLiteral("O QD não pode ser copiado como ponto elétrico.")
                : QStringLiteral("Nenhum ponto elétrico foi encontrado próximo ao clique."));
        return;
    }

    const QString pointName = selected.point.description.trimmed().isEmpty()
        ? ElectricalModel::typeLabel(selected.point.type)
        : selected.point.description.trimmed();
    QPointF base = selected.position;
    QList<QPointF> createdPositions;
    int copies = 0;

    for (int copyIndex = 0; copyIndex < 100; ++copyIndex) {
        QPointF destination;
        if (!document->getPoint(
                &destination,
                QStringLiteral("%1 / %2: posicione a cópia %3 ou pressione Esc para concluir")
                    .arg(selected.point.circuit, pointName)
                    .arg(copies + 1),
                &base)) {
            break;
        }

        bool occupied =
            std::hypot(destination.x() - selected.position.x(),
                       destination.y() - selected.position.y()) <= 1.0e-9;
        for (const QPointF &created : createdPositions) {
            if (std::hypot(destination.x() - created.x(),
                           destination.y() - created.y()) <= 1.0e-9) {
                occupied = true;
                break;
            }
        }
        if (occupied) {
            QMessageBox::warning(
                parent, name(),
                QStringLiteral("Já existe uma cópia nesta posição. Indique outro local."));
            continue;
        }

        ElectricalPoint copy = selected.point;
        copy.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        copy.x = destination.x();
        copy.y = destination.y();
        copy.deleted = false;
        copy.revision = QDateTime::currentMSecsSinceEpoch() + copyIndex;

        DrawingService::drawPoint(document, copy, copy.symbolSize);
        DrawingService::savePointMarker(document, copy, copy.symbolSize);
        createdPositions.append(destination);
        base = destination;
        ++copies;
    }

    if (copies == 0) return;

    refreshDiagramIfPresent(document);
    QMessageBox::information(
        parent, name(),
        QStringLiteral("%1 cópia(s) de %2 foram criadas no circuito %3.")
            .arg(copies)
            .arg(pointName, selected.point.circuit));
}

void ElectricadPlugin::editPoint(Document_Interface *document, QWidget *parent)
{
    ElectricalProjectData project = DrawingService::readProject(document);
    if (project.points.isEmpty()) {
        QMessageBox::information(parent, name(),
                                 QStringLiteral("Não há pontos elétricos para editar."));
        return;
    }

    std::sort(project.points.begin(), project.points.end(),
              [](const ElectricalPoint &left, const ElectricalPoint &right) {
                  if (left.circuit != right.circuit) return left.circuit < right.circuit;
                  if (left.type != right.type) return left.type < right.type;
                  return left.id < right.id;
              });

    QStringList choices;
    for (const ElectricalPoint &point : project.points) {
        const QString detail = point.description.isEmpty()
                                   ? ElectricalModel::typeLabel(point.type)
                                   : point.description;
        choices << QStringLiteral("%1 | %2 | %3 | %4 | %5")
                       .arg(point.circuit,
                            point.room.isEmpty()
                                ? QStringLiteral("sem ambiente")
                                : point.room,
                            detail,
                            point.controlGroup.isEmpty()
                                ? QStringLiteral("sem grupo")
                                : point.controlGroup,
                            point.id.left(8));
    }

    bool accepted = false;
    const QString choice = QInputDialog::getItem(
        parent,
        QStringLiteral("Editar ponto elétrico"),
        QStringLiteral("Ponto:"),
        choices,
        0,
        false,
        &accepted);
    if (!accepted) return;

    const int index = choices.indexOf(choice);
    if (index < 0) return;

    const QStringList circuitIds = usedCircuitIds(project.points);
    PointDialog dialog(project.circuits, circuitIds, parent);
    dialog.setPoint(project.points.at(index));
    if (dialog.exec() != QDialog::Accepted) return;

    if (!validCircuitId(dialog.circuitId())) {
        QMessageBox::warning(
            parent, name(),
            QStringLiteral("Informe uma identificação de circuito válida."));
        return;
    }

    if (!hasCircuitConfiguration(project.circuits, dialog.circuitId())) {
        CircuitDialog circuitDialog(project.circuits,
                                    circuitIds,
                                    dialog.circuitId(),
                                    parent);
        if (circuitDialog.exec() == QDialog::Accepted) {
            CircuitConfig circuit = circuitDialog.circuit();
            circuit.revision = QDateTime::currentMSecsSinceEpoch();
            circuitDialog.saveDefaults();
            DrawingService::saveCircuitMarker(document, circuit,
                                               dialog.symbolSize());
        }
    }

    ElectricalPoint updated = project.points.at(index);
    updated.type = dialog.pointType();
    updated.symbolVariant = dialog.symbolVariant();
    updated.circuit = dialog.circuitId();
    updated.description = dialog.description();
    updated.room = dialog.room();
    updated.controlGroup = dialog.controlGroup();
    updated.powerWatts = dialog.powerWatts();
    updated.powerUnit = dialog.powerUnit();
    updated.symbolSize = dialog.symbolSize();
    updated.revision = QDateTime::currentMSecsSinceEpoch();
    dialog.saveDefaults();
    DrawingService::savePointMarker(document, updated, updated.symbolSize);

    DrawingService::clearPoints(document);
    const ElectricalProjectData refreshed = DrawingService::readProject(document);
    for (const ElectricalPoint &point : refreshed.points) {
        DrawingService::drawPoint(document, point, point.symbolSize);
    }
    refreshDiagramIfPresent(document);

    QMessageBox::information(parent, name(),
                             QStringLiteral("Ponto elétrico atualizado."));
}

void ElectricadPlugin::assignRoom(Document_Interface *document,
                                  QWidget *parent)
{
    const ElectricalProjectData project = DrawingService::readProject(document);
    if (project.points.isEmpty()) {
        QMessageBox::information(
            parent, name(),
            QStringLiteral("Não há pontos elétricos para atribuir a um ambiente."));
        return;
    }

    QStringList rooms = usedRooms(project.points);
    const QStringList suggestions = {
        QStringLiteral("Cozinha"), QStringLiteral("Banho 1"),
        QStringLiteral("Banho 2"), QStringLiteral("Sala"),
        QStringLiteral("Quarto 1"), QStringLiteral("Área de serviço")};
    for (const QString &suggestion : suggestions) {
        bool exists = false;
        for (const QString &room : rooms) {
            if (room.compare(suggestion, Qt::CaseInsensitive) == 0) {
                exists = true;
                break;
            }
        }
        if (!exists) rooms.append(suggestion);
    }

    QSettings saved(QSettings::IniFormat,
                    QSettings::UserScope,
                    QStringLiteral("LibreCAD"),
                    QStringLiteral("electricad_plugin"));
    const QString previous = saved.value(QStringLiteral("point/room")).toString();
    int current = rooms.indexOf(previous);
    if (current < 0) current = 0;
    bool accepted = false;
    const QString room = QInputDialog::getItem(
        parent,
        QStringLiteral("Atribuir ambiente"),
        QStringLiteral("Nome do ambiente:"),
        rooms,
        current,
        true,
        &accepted).trimmed();
    if (!accepted) return;
    if (room.isEmpty()) {
        QMessageBox::warning(parent, name(),
                             QStringLiteral("Informe o nome do ambiente."));
        return;
    }

    QSet<QString> selectedIds;
    for (int selection = 0; selection < 500; ++selection) {
        QPointF position;
        if (!document->getPoint(
                &position,
                QStringLiteral("%1: clique no ponto %2 ou pressione Esc para concluir")
                    .arg(room)
                    .arg(selectedIds.size() + 1))) {
            break;
        }
        const RouteEndpoint selected = nearestRouteEndpoint(project, position);
        if (!selected.found || selected.board) {
            QMessageBox::warning(
                parent, name(),
                selected.board
                    ? QStringLiteral("Selecione um ponto elétrico; o QD não pertence a um ambiente.")
                    : QStringLiteral("Nenhum ponto elétrico foi encontrado próximo ao clique."));
            continue;
        }
        selectedIds.insert(selected.point.id);
    }

    if (selectedIds.isEmpty()) {
        QMessageBox::information(parent, name(),
                                 QStringLiteral("Nenhum ponto foi alterado."));
        return;
    }

    qint64 revision = QDateTime::currentMSecsSinceEpoch();
    for (const ElectricalPoint &point : project.points) {
        if (!selectedIds.contains(point.id)) continue;
        ElectricalPoint updated = point;
        updated.room = room;
        updated.revision = revision++;
        DrawingService::savePointMarker(document, updated, updated.symbolSize);
    }
    saved.setValue(QStringLiteral("point/room"), room);

    DrawingService::clearPoints(document);
    const ElectricalProjectData refreshed = DrawingService::readProject(document);
    for (const ElectricalPoint &point : refreshed.points) {
        DrawingService::drawPoint(document, point, point.symbolSize);
    }
    refreshDiagramIfPresent(document);

    QMessageBox::information(
        parent, name(),
        QStringLiteral("%1 ponto(s) atribuído(s) ao ambiente %2.")
            .arg(selectedIds.size())
            .arg(room));
}

void ElectricadPlugin::detectRooms(Document_Interface *document,
                                   QWidget *parent)
{
    const ElectricalProjectData project = DrawingService::readProject(document);
    if (project.points.isEmpty()) {
        QMessageBox::information(
            parent, name(),
            QStringLiteral("Insira os pontos elétricos antes de detectar os ambientes."));
        return;
    }

    RoomDetectionSetupDialog setup(parent);
    if (setup.exec() != QDialog::Accepted) return;
    setup.saveDefaults();
    const RoomDetectionRules rules = setup.rules();
    const QList<DrawingTextLabel> labels = DrawingService::readDrawingTexts(document);
    const RoomDetectionResult detection = RoomDetector::analyze(
        project.points, labels, rules);
    if (detection.candidates.isEmpty()) {
        QMessageBox::information(
            parent, name(),
            QStringLiteral("Nenhum nome de ambiente foi reconhecido em TEXT ou MTEXT.\n\n"
                           "Exemplos reconhecidos: Cozinha, Sala, Quarto 1, Banho 1, "
                           "Lavanderia, Corredor, Varanda e Garagem."));
        return;
    }
    if (detection.eligiblePointCount == 0) {
        QMessageBox::information(
            parent, name(),
            QStringLiteral("Todos os pontos já possuem ambiente.\n\n"
                           "Desmarque 'Analisar somente pontos que ainda não têm ambiente' "
                           "para revisar as atribuições existentes."));
        return;
    }

    RoomDetectionResultsDialog results(detection, parent);
    results.exec();
    if (results.exportRequested()) {
        QString fileName = QFileDialog::getSaveFileName(
            parent,
            QStringLiteral("Exportar detecção de ambientes"),
            QDir::home().filePath(QStringLiteral("ambientes-detectados-electricad.csv")),
            QStringLiteral("Arquivo CSV (*.csv)"));
        if (fileName.isEmpty()) return;
        if (!fileName.endsWith(QStringLiteral(".csv"), Qt::CaseInsensitive)) {
            fileName += QStringLiteral(".csv");
        }
        QSaveFile file(fileName);
        if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
            QMessageBox::warning(
                parent, name(),
                QStringLiteral("Não foi possível criar o relatório:\n%1")
                    .arg(file.errorString()));
            return;
        }
        {
            QTextStream stream(&file);
            stream.setCodec("UTF-8");
            stream << QChar(0xFEFF);
            stream << RoomDetector::buildCsv(detection, rules);
        }
        if (!file.commit()) {
            QMessageBox::warning(
                parent, name(),
                QStringLiteral("Não foi possível concluir o relatório:\n%1")
                    .arg(file.errorString()));
            return;
        }
        QMessageBox::information(
            parent, name(),
            QStringLiteral("Detecção de ambientes exportada.\n\n%1")
                .arg(QDir::toNativeSeparators(fileName)));
        return;
    }
    if (!results.applyRequested()) return;

    const QSet<QString> selectedIds = results.selectedPointIds();
    if (selectedIds.isEmpty()) {
        QMessageBox::information(
            parent, name(),
            QStringLiteral("Nenhuma associação foi selecionada para aplicar."));
        return;
    }

    QMap<QString, RoomDetectionAssignment> suggestionByPoint;
    for (const RoomDetectionAssignment &assignment : detection.assignments) {
        if (assignment.hasSuggestion) {
            suggestionByPoint.insert(assignment.pointId, assignment);
        }
    }
    QSet<QString> knownRooms;
    for (const RoomConfig &room : project.rooms) {
        knownRooms.insert(room.name.trimmed().toUpper());
    }

    qint64 revision = QDateTime::currentMSecsSinceEpoch();
    int changedCount = 0;
    for (const ElectricalPoint &point : project.points) {
        if (!selectedIds.contains(point.id) || !suggestionByPoint.contains(point.id)) {
            continue;
        }
        const QString roomName = suggestionByPoint.value(point.id).suggestedRoom.trimmed();
        if (roomName.isEmpty()) continue;
        if (!knownRooms.contains(roomName.toUpper())) {
            RoomConfig room;
            room.name = roomName;
            room.category = RoomRequirementsAnalyzer::inferCategory(roomName);
            room.revision = revision++;
            DrawingService::saveRoomMarker(document, room, savedSymbolSize());
            knownRooms.insert(roomName.toUpper());
        }
        if (point.room.compare(roomName, Qt::CaseInsensitive) == 0) continue;
        ElectricalPoint updated = point;
        updated.room = roomName;
        updated.revision = revision++;
        DrawingService::savePointMarker(document, updated, updated.symbolSize);
        ++changedCount;
    }

    if (changedCount > 0) {
        DrawingService::clearPoints(document);
        const ElectricalProjectData refreshed = DrawingService::readProject(document);
        for (const ElectricalPoint &point : refreshed.points) {
            DrawingService::drawPoint(document, point, point.symbolSize);
        }
        refreshDiagramIfPresent(document);
    }
    QMessageBox::information(
        parent, name(),
        QStringLiteral("%1 ponto(s) receberam o ambiente detectado na planta.")
            .arg(changedCount));
}

void ElectricadPlugin::assignRoomsByContour(Document_Interface *document,
                                             QWidget *parent)
{
    const ElectricalProjectData project = DrawingService::readProject(document);
    if (project.points.isEmpty()) {
        QMessageBox::information(
            parent, name(),
            QStringLiteral("Insira os pontos elétricos antes de atribuir ambientes por contorno."));
        return;
    }

    const QList<DrawingPolyline> polylines =
        DrawingService::readClosedPolylines(document);
    if (polylines.isEmpty()) {
        QMessageBox::information(
            parent, name(),
            QStringLiteral("Nenhuma polilinha fechada foi encontrada.\n\n"
                           "Crie os limites com 'Criar contorno de ambiente' ou "
                           "selecione uma camada que contenha os contornos da planta."));
        return;
    }

    RoomContainmentSetupDialog setup(polylines, parent);
    if (setup.exec() != QDialog::Accepted) return;
    setup.saveDefaults();
    const RoomContainmentRules rules = setup.rules();
    const RoomContainmentResult analysis = RoomContainment::analyze(
        project.points,
        polylines,
        DrawingService::readDrawingTexts(document),
        rules);
    if (analysis.candidates.isEmpty()) {
        QMessageBox::information(
            parent, name(),
            QStringLiteral("Nenhum nome de ambiente foi reconhecido em TEXT ou MTEXT."));
        return;
    }
    if (analysis.validContourCount == 0) {
        QMessageBox::information(
            parent, name(),
            QStringLiteral("A camada escolhida não possui contornos fechados válidos."));
        return;
    }
    if (analysis.namedContourCount == 0) {
        QMessageBox::information(
            parent, name(),
            QStringLiteral("Nenhum texto de ambiente está dentro dos contornos da camada escolhida."));
        return;
    }
    if (analysis.eligiblePointCount == 0) {
        QMessageBox::information(
            parent, name(),
            QStringLiteral("Todos os pontos já possuem ambiente.\n\n"
                           "Desmarque 'Analisar somente pontos que ainda não têm ambiente' "
                           "para revisar as atribuições existentes."));
        return;
    }

    RoomContainmentResultsDialog results(analysis, parent);
    results.exec();
    if (results.exportRequested()) {
        QString fileName = QFileDialog::getSaveFileName(
            parent,
            QStringLiteral("Exportar ambientes por contorno"),
            QDir::home().filePath(QStringLiteral("ambientes-por-contorno-electricad.csv")),
            QStringLiteral("Arquivo CSV (*.csv)"));
        if (fileName.isEmpty()) return;
        if (!fileName.endsWith(QStringLiteral(".csv"), Qt::CaseInsensitive)) {
            fileName += QStringLiteral(".csv");
        }
        QSaveFile file(fileName);
        if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
            QMessageBox::warning(
                parent, name(),
                QStringLiteral("Não foi possível criar o relatório:\n%1")
                    .arg(file.errorString()));
            return;
        }
        {
            QTextStream stream(&file);
            stream.setCodec("UTF-8");
            stream << QChar(0xFEFF);
            stream << RoomContainment::buildCsv(analysis, rules);
        }
        if (!file.commit()) {
            QMessageBox::warning(
                parent, name(),
                QStringLiteral("Não foi possível concluir o relatório:\n%1")
                    .arg(file.errorString()));
            return;
        }
        QMessageBox::information(
            parent, name(),
            QStringLiteral("Análise por contorno exportada.\n\n%1")
                .arg(QDir::toNativeSeparators(fileName)));
        return;
    }
    if (!results.applyRequested()) return;

    const QSet<QString> selectedIds = results.selectedPointIds();
    if (selectedIds.isEmpty()) {
        QMessageBox::information(
            parent, name(),
            QStringLiteral("Nenhuma associação foi selecionada para aplicar."));
        return;
    }

    QMap<QString, RoomContainmentAssignment> suggestionByPoint;
    for (const RoomContainmentAssignment &assignment : analysis.assignments) {
        if (assignment.hasSuggestion) {
            suggestionByPoint.insert(assignment.pointId, assignment);
        }
    }
    QSet<QString> knownRooms;
    for (const RoomConfig &room : project.rooms) {
        knownRooms.insert(room.name.trimmed().toUpper());
    }

    qint64 revision = QDateTime::currentMSecsSinceEpoch();
    int changedCount = 0;
    int confirmedCount = 0;
    for (const ElectricalPoint &point : project.points) {
        if (!selectedIds.contains(point.id) ||
            !suggestionByPoint.contains(point.id)) {
            continue;
        }
        const QString roomName =
            suggestionByPoint.value(point.id).suggestedRoom.trimmed();
        if (roomName.isEmpty()) continue;
        if (!knownRooms.contains(roomName.toUpper())) {
            RoomConfig room;
            room.name = roomName;
            room.category = RoomRequirementsAnalyzer::inferCategory(roomName);
            room.revision = revision++;
            DrawingService::saveRoomMarker(document, room, savedSymbolSize());
            knownRooms.insert(roomName.toUpper());
        }
        if (point.room.compare(roomName, Qt::CaseInsensitive) == 0) {
            ++confirmedCount;
            continue;
        }
        ElectricalPoint updated = point;
        updated.room = roomName;
        updated.revision = revision++;
        DrawingService::savePointMarker(document, updated, updated.symbolSize);
        ++changedCount;
    }

    if (changedCount > 0) {
        DrawingService::clearPoints(document);
        const ElectricalProjectData refreshed = DrawingService::readProject(document);
        for (const ElectricalPoint &point : refreshed.points) {
            DrawingService::drawPoint(document, point, point.symbolSize);
        }
        refreshDiagramIfPresent(document);
    }
    QString message = QStringLiteral(
        "%1 ponto(s) receberam o ambiente definido pelo contorno.")
                          .arg(changedCount);
    if (confirmedCount > 0) {
        message += QStringLiteral("\n%1 ponto(s) já estavam no ambiente correto.")
                       .arg(confirmedCount);
    }
    QMessageBox::information(parent, name(), message);
}
void ElectricadPlugin::createRoomContour(Document_Interface *document,
                                         QWidget *parent)
{
    const QStringList unitOptions = {
        QStringLiteral("Metros (1 unidade = 1 m)"),
        QStringLiteral("Centímetros (100 unidades = 1 m)"),
        QStringLiteral("Milímetros (1000 unidades = 1 m)")};
    const QList<double> unitFactors = {1.0, 0.01, 0.001};
    QSettings saved(QSettings::IniFormat,
                    QSettings::UserScope,
                    QStringLiteral("LibreCAD"),
                    QStringLiteral("electricad_plugin"));
    const double savedFactor = saved.value(
        QStringLiteral("roomMeasurement/unitToMeters"), 1.0).toDouble();
    int currentUnit = 0;
    for (int index = 0; index < unitFactors.size(); ++index) {
        if (std::abs(unitFactors.at(index) - savedFactor) < 1.0e-10) {
            currentUnit = index;
            break;
        }
    }
    bool unitAccepted = false;
    const QString unitChoice = QInputDialog::getItem(
        parent,
        QStringLiteral("Criar contorno de ambiente"),
        QStringLiteral("Unidade usada na planta:"),
        unitOptions,
        currentUnit,
        false,
        &unitAccepted);
    if (!unitAccepted) return;
    const int selectedUnit = unitOptions.indexOf(unitChoice);
    const double unitToMeters = unitFactors.value(selectedUnit, 1.0);
    saved.setValue(QStringLiteral("roomMeasurement/unitToMeters"),
                   unitToMeters);

    QList<QPointF> vertices;
    QPointF first;
    if (!document->getPoint(
            &first,
            QStringLiteral("Indique o primeiro canto interno do ambiente"))) {
        return;
    }
    vertices.append(first);
    QPointF base = first;
    for (int step = 1; step < 200; ++step) {
        QPointF selected;
        const QString prompt = QStringLiteral(
            "Marque o próximo canto (%1 definido(s)); Esc fecha após o terceiro")
                                   .arg(vertices.size());
        if (!document->getPoint(&selected, prompt, &base)) {
            if (vertices.size() >= 3) break;
            return;
        }

        double openLength = 0.0;
        for (int index = 1; index < vertices.size(); ++index) {
            openLength += std::hypot(
                vertices.at(index).x() - vertices.at(index - 1).x(),
                vertices.at(index).y() - vertices.at(index - 1).y());
        }
        const double averageSegment = vertices.size() > 1
            ? openLength / (vertices.size() - 1) : 0.0;
        const double closingTolerance = std::max(
            savedSymbolSize() * 0.75, averageSegment * 0.02);
        if (vertices.size() >= 3 &&
            std::hypot(selected.x() - first.x(),
                       selected.y() - first.y()) <= closingTolerance) {
            break;
        }
        if (std::hypot(selected.x() - base.x(), selected.y() - base.y()) <=
            std::max(1.0e-9, closingTolerance * 0.01)) {
            continue;
        }
        vertices.append(selected);
        base = selected;
    }

    if (vertices.size() < 3) {
        QMessageBox::information(
            parent, name(),
            QStringLiteral("O contorno precisa ter pelo menos três cantos."));
        return;
    }

    DrawingPolyline contour;
    contour.id = QStringLiteral("novo-contorno");
    contour.layer = ElectricalModel::roomContoursLayer();
    contour.vertices = vertices;
    for (int index = 0; index < vertices.size(); ++index) {
        contour.bulges.append(0.0);
    }
    contour.closed = true;
    double areaSquareMeters = 0.0;
    double perimeterMeters = 0.0;
    if (!RoomGeometry::measurePolyline(
            contour, unitToMeters, &areaSquareMeters, &perimeterMeters)) {
        QMessageBox::warning(
            parent, name(),
            QStringLiteral("Não foi possível calcular esse contorno. "
                           "Confira se os cantos formam uma área fechada válida."));
        return;
    }

    RoomMeasurementRules identificationRules;
    identificationRules.drawingUnitToMeters = unitToMeters;
    identificationRules.layerFilter = ElectricalModel::roomContoursLayer();
    identificationRules.onlyRoomsWithoutDimensions = false;
    identificationRules.minimumAreaSquareMeters = 0.0;
    identificationRules.maximumAreaSquareMeters =
        std::numeric_limits<double>::max();
    identificationRules.additionalRoomNames = saved.value(
        QStringLiteral("roomDetection/additionalNames")).toString().split(
            QRegularExpression(QStringLiteral("[,;]+")), Qt::SkipEmptyParts);
    const RoomMeasurementResult identification = RoomGeometry::analyze(
        {contour}, DrawingService::readDrawingTexts(document), {},
        identificationRules);
    QStringList matchedRooms;
    for (const RoomContourMeasurement &measurement : identification.measurements) {
        if (measurement.hasContour &&
            !matchedRooms.contains(measurement.room, Qt::CaseInsensitive)) {
            matchedRooms.append(measurement.room);
        }
    }

    QString roomMessage;
    if (matchedRooms.isEmpty()) {
        roomMessage = QStringLiteral(
            "Nenhum texto de ambiente reconhecido ficou dentro do contorno.");
    } else if (matchedRooms.size() == 1) {
        roomMessage = QStringLiteral("Ambiente encontrado: %1")
                          .arg(matchedRooms.first());
    } else {
        roomMessage = QStringLiteral(
            "Revisar: o contorno contém estes ambientes: %1")
                          .arg(matchedRooms.join(QStringLiteral(", ")));
    }

    const QString preview = QStringLiteral(
        "Cantos: %1\nÁrea: %2 m²\nPerímetro: %3 m\n\n%4\n\n"
        "Deseja criar a polilinha fechada na camada %5?")
        .arg(vertices.size())
        .arg(areaSquareMeters, 0, 'f', 3)
        .arg(perimeterMeters, 0, 'f', 3)
        .arg(roomMessage, ElectricalModel::roomContoursLayer());
    if (QMessageBox::question(
            parent, name(), preview,
            QMessageBox::Save | QMessageBox::Cancel,
            QMessageBox::Save) != QMessageBox::Save) {
        return;
    }

    DrawingService::drawRoomContour(document, vertices);
    QMessageBox::information(
        parent, name(),
        QStringLiteral("Contorno criado com área de %1 m² e perímetro de %2 m.\n\n"
                       "Crie os outros contornos e depois execute 'Medir ambientes'.")
            .arg(areaSquareMeters, 0, 'f', 3)
            .arg(perimeterMeters, 0, 'f', 3));
}
void ElectricadPlugin::deleteRoomContour(Document_Interface *document,
                                         QWidget *parent)
{
    const QList<DrawingPolyline> allPolylines =
        DrawingService::readClosedPolylines(document);
    QList<DrawingPolyline> contours;
    for (const DrawingPolyline &polyline : allPolylines) {
        if (polyline.layer.compare(ElectricalModel::roomContoursLayer(),
                                   Qt::CaseInsensitive) == 0) {
            contours.append(polyline);
        }
    }
    if (contours.isEmpty()) {
        QMessageBox::information(
            parent, name(),
            QStringLiteral("Nenhum contorno criado pelo ElectriCAD foi encontrado.\n\n"
                           "Este comando remove somente polilinhas da camada %1.")
                .arg(ElectricalModel::roomContoursLayer()));
        return;
    }

    QPointF selectedPoint;
    if (!document->getPoint(
            &selectedPoint,
            QStringLiteral("Clique dentro do contorno de ambiente que deseja excluir"))) {
        return;
    }
    const int selectedIndex = RoomGeometry::findSmallestContainingPolyline(
        contours, selectedPoint, ElectricalModel::roomContoursLayer());
    if (selectedIndex < 0) {
        QMessageBox::information(
            parent, name(),
            QStringLiteral("Nenhum contorno da camada %1 contém o ponto indicado.")
                .arg(ElectricalModel::roomContoursLayer()));
        return;
    }

    const DrawingPolyline contour = contours.at(selectedIndex);
    QSettings saved(QSettings::IniFormat,
                    QSettings::UserScope,
                    QStringLiteral("LibreCAD"),
                    QStringLiteral("electricad_plugin"));
    const double unitToMeters = saved.value(
        QStringLiteral("roomMeasurement/unitToMeters"), 1.0).toDouble();
    double areaSquareMeters = 0.0;
    double perimeterMeters = 0.0;
    RoomGeometry::measurePolyline(
        contour, unitToMeters, &areaSquareMeters, &perimeterMeters);

    RoomMeasurementRules identificationRules;
    identificationRules.drawingUnitToMeters = unitToMeters;
    identificationRules.layerFilter = ElectricalModel::roomContoursLayer();
    identificationRules.onlyRoomsWithoutDimensions = false;
    identificationRules.minimumAreaSquareMeters = 0.0;
    identificationRules.maximumAreaSquareMeters =
        std::numeric_limits<double>::max();
    identificationRules.additionalRoomNames = saved.value(
        QStringLiteral("roomDetection/additionalNames")).toString().split(
            QRegularExpression(QStringLiteral("[,;]+")), Qt::SkipEmptyParts);
    const RoomMeasurementResult identification = RoomGeometry::analyze(
        {contour}, DrawingService::readDrawingTexts(document), {},
        identificationRules);
    QStringList matchedRooms;
    for (const RoomContourMeasurement &measurement : identification.measurements) {
        if (measurement.hasContour &&
            !matchedRooms.contains(measurement.room, Qt::CaseInsensitive)) {
            matchedRooms.append(measurement.room);
        }
    }
    const QString rooms = matchedRooms.isEmpty()
        ? QStringLiteral("Nenhum texto reconhecido")
        : matchedRooms.join(QStringLiteral(", "));
    const QString preview = QStringLiteral(
        "Ambiente(s): %1\nÁrea do contorno: %2 m²\nPerímetro: %3 m\n"
        "Vértices: %4\n\nExcluir esta polilinha da camada %5?\n\n"
        "As medidas já gravadas nos ambientes serão mantidas.")
        .arg(rooms)
        .arg(areaSquareMeters, 0, 'f', 3)
        .arg(perimeterMeters, 0, 'f', 3)
        .arg(contour.vertices.size())
        .arg(ElectricalModel::roomContoursLayer());
    if (QMessageBox::question(
            parent, name(), preview,
            QMessageBox::Yes | QMessageBox::Cancel,
            QMessageBox::Cancel) != QMessageBox::Yes) {
        return;
    }

    if (!DrawingService::deleteRoomContour(document, contour.id)) {
        QMessageBox::warning(
            parent, name(),
            QStringLiteral("O contorno não pôde ser removido. Ele pode ter sido alterado "
                           "desde a seleção."));
        return;
    }
    QMessageBox::information(
        parent, name(),
        QStringLiteral("Contorno excluído. As medidas armazenadas foram preservadas.\n\n"
                       "Ao criar outro contorno, desmarque a opção de medir somente "
                       "ambientes sem dimensões para atualizar os valores."));
}
void ElectricadPlugin::measureRooms(Document_Interface *document,
                                    QWidget *parent)
{
    const QList<DrawingPolyline> polylines =
        DrawingService::readClosedPolylines(document);
    RoomMeasurementSetupDialog setup(polylines, DrawingService::readWallLayers(document), parent);
    if (setup.exec() != QDialog::Accepted) return;
    setup.saveDefaults();
    const RoomMeasurementRules rules = setup.rules();
    const ElectricalProjectData project = DrawingService::readProject(document);
    const QList<DrawingTextLabel> labels =
        DrawingService::readDrawingTexts(document);
    const RoomMeasurementResult measurement = rules.automaticBoundaries
        ? RoomGeometry::analyzeWalls(DrawingService::readWallSegments(document, rules.layerFilter),
                                     labels, project.rooms, rules)
        : RoomGeometry::analyze(polylines, labels, project.rooms, rules);
    if (!measurement.geometryWarning.isEmpty()) {
        QMessageBox::information(parent, name(), measurement.geometryWarning);
        return;
    }

    if (measurement.candidates.isEmpty()) {
        QMessageBox::information(
            parent, name(),
            QStringLiteral("Nenhum nome de ambiente foi reconhecido em TEXT ou MTEXT.\n\n"
                           "Exemplos reconhecidos: Cozinha, Sala, Quarto 1, Banho 1, "
                           "Lavanderia, Corredor, Varanda e Garagem."));
        return;
    }
    if (measurement.measurements.isEmpty() &&
        measurement.ignoredMeasuredRoomCount > 0) {
        QMessageBox::information(
            parent, name(),
            QStringLiteral("Todos os ambientes reconhecidos já possuem área e perímetro.\n\n"
                           "Desmarque 'Medir somente ambientes ainda sem área e perímetro' "
                           "para refazer as medições."));
        return;
    }

    RoomMeasurementResultsDialog results(measurement, parent);
    results.exec();
    if (results.exportRequested()) {
        QString fileName = QFileDialog::getSaveFileName(
            parent,
            QStringLiteral("Exportar medição dos ambientes"),
            QDir::home().filePath(
                QStringLiteral("medicoes-ambientes-electricad.csv")),
            QStringLiteral("Arquivo CSV (*.csv)"));
        if (fileName.isEmpty()) return;
        if (!fileName.endsWith(QStringLiteral(".csv"), Qt::CaseInsensitive)) {
            fileName += QStringLiteral(".csv");
        }
        QSaveFile file(fileName);
        if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
            QMessageBox::warning(
                parent, name(),
                QStringLiteral("Não foi possível criar o relatório:\n%1")
                    .arg(file.errorString()));
            return;
        }
        {
            QTextStream stream(&file);
            stream.setCodec("UTF-8");
            stream << QChar(0xFEFF);
            stream << RoomGeometry::buildCsv(measurement, rules);
        }
        if (!file.commit()) {
            QMessageBox::warning(
                parent, name(),
                QStringLiteral("Não foi possível concluir o relatório:\n%1")
                    .arg(file.errorString()));
            return;
        }
        QMessageBox::information(
            parent, name(),
            QStringLiteral("Medição dos ambientes exportada.\n\n%1")
                .arg(QDir::toNativeSeparators(fileName)));
        return;
    }
    if (!results.applyRequested()) return;

    const QSet<int> selectedRows = results.selectedMeasurementRows();
    if (selectedRows.isEmpty()) {
        QMessageBox::information(
            parent, name(),
            QStringLiteral("Nenhuma medição foi selecionada para aplicar."));
        return;
    }

    QMap<QString, RoomConfig> newestRooms;
    for (const RoomConfig &room : project.rooms) {
        const QString key = room.name.trimmed().toUpper();
        const auto current = newestRooms.constFind(key);
        if (current == newestRooms.constEnd() ||
            current->revision <= room.revision) {
            newestRooms.insert(key, room);
        }
    }

    qint64 revision = QDateTime::currentMSecsSinceEpoch();
    int changedCount = 0;
    for (int row : selectedRows) {
        if (row < 0 || row >= measurement.measurements.size()) continue;
        const RoomContourMeasurement &measured =
            measurement.measurements.at(row);
        if (!measured.hasContour || measured.room.trimmed().isEmpty()) continue;
        const QString key = measured.room.trimmed().toUpper();
        RoomConfig updated;
        if (newestRooms.contains(key)) {
            updated = newestRooms.value(key);
        } else {
            updated.name = measured.room.trimmed();
            updated.category = RoomRequirementsAnalyzer::inferCategory(updated.name);
        }
        if (std::abs(updated.areaSquareMeters - measured.areaSquareMeters) < 0.0001 &&
            std::abs(updated.perimeterMeters - measured.perimeterMeters) < 0.0001) {
            continue;
        }
        updated.areaSquareMeters = measured.areaSquareMeters;
        updated.perimeterMeters = measured.perimeterMeters;
        updated.revision = revision++;
        DrawingService::saveRoomMarker(document, updated, savedSymbolSize());
        newestRooms.insert(key, updated);
        ++changedCount;
    }

    QMessageBox::information(
        parent, name(),
        changedCount > 0
            ? QStringLiteral("Área e perímetro gravados para %1 ambiente(s).\n\n"
                             "Use 'Verificar ambientes' para conferir os pontos mínimos.")
                  .arg(changedCount)
            : QStringLiteral("Os ambientes selecionados já possuem essas medidas."));
}
void ElectricadPlugin::generateRoomAnnotations(Document_Interface *document,
                                               QWidget *parent)
{
    const ElectricalProjectData project = DrawingService::readProject(document);
    bool hasMeasuredRoom = false;
    for (const RoomConfig &room : project.rooms) {
        if (room.areaSquareMeters > 0.0) {
            hasMeasuredRoom = true;
            break;
        }
    }
    if (!hasMeasuredRoom) {
        QMessageBox::information(
            parent, name(),
            QStringLiteral("Nenhum ambiente possui área medida.\n\n"
                           "Execute 'Medir ambientes' antes de gerar as etiquetas."));
        return;
    }

    QSettings saved(QSettings::IniFormat,
                    QSettings::UserScope,
                    QStringLiteral("LibreCAD"),
                    QStringLiteral("electricad_plugin"));
    const double unitToMeters = std::max(
        1.0e-9,
        saved.value(QStringLiteral("roomMeasurement/unitToMeters"), 1.0)
            .toDouble());
    RoomAnnotationSetupDialog setup(unitToMeters, parent);
    if (setup.exec() != QDialog::Accepted) return;
    setup.saveDefaults();

    QStringList additionalNames = saved.value(
        QStringLiteral("roomDetection/additionalNames")).toString().split(
            QRegularExpression(QStringLiteral("[,;]+")), Qt::SkipEmptyParts);
    for (QString &additional : additionalNames) additional = additional.trimmed();
    const RoomAnnotationResult annotations = RoomAnnotations::build(
        DrawingService::readDrawingTexts(document),
        project.rooms,
        additionalNames,
        setup.includePerimeter());
    if (annotations.annotations.isEmpty()) {
        QMessageBox::information(
            parent, name(),
            QStringLiteral("Existem ambientes medidos, mas nenhum TEXT ou MTEXT correspondente "
                           "foi encontrado na planta.\n\n"
                           "Confira os nomes dos ambientes ou adicione nomes personalizados em "
                           "'Detectar ambientes'."));
        return;
    }

    QString preview = QStringLiteral(
        "%1 etiqueta(s) serão geradas para %2 ambiente(s) medido(s).")
        .arg(annotations.annotations.size())
        .arg(annotations.matchedRoomCount);
    if (annotations.unmatchedRoomCount > 0) {
        preview += QStringLiteral(
            "\n%1 ambiente(s) com medida não possuem texto correspondente.")
            .arg(annotations.unmatchedRoomCount);
    }
    preview += QStringLiteral(
        "\n\nAltura do texto: %1 unidades\nCamada: %2\n\n"
        "As etiquetas anteriores dessa camada serão substituídas.")
        .arg(setup.textHeight(), 0, 'f', 3)
        .arg(ElectricalModel::roomAnnotationsLayer());
    if (QMessageBox::question(
            parent, name(), preview,
            QMessageBox::Yes | QMessageBox::Cancel,
            QMessageBox::Yes) != QMessageBox::Yes) {
        return;
    }

    const int generated = DrawingService::drawRoomAnnotations(
        document, annotations.annotations, setup.textHeight());
    if (generated < 0) {
        QMessageBox::warning(
            parent, name(),
            QStringLiteral("A camada de etiquetas anterior não pôde ser substituída. "
                           "Desbloqueie a camada e tente novamente."));
        return;
    }
    QMessageBox::information(
        parent, name(),
        QStringLiteral("%1 etiqueta(s) de ambiente gerada(s) na camada %2.")
            .arg(generated)
            .arg(ElectricalModel::roomAnnotationsLayer()));
}

void ElectricadPlugin::checkRooms(Document_Interface *document,
                                  QWidget *parent)
{
    const ElectricalProjectData project = DrawingService::readProject(document);
    if (usedRooms(project.points).isEmpty()) {
        QMessageBox::information(
            parent, name(),
            QStringLiteral("Atribua um ambiente aos pontos antes de fazer a verificação."));
        return;
    }

    RoomRequirementsSetupDialog setup(project.points, project.rooms, parent);
    if (setup.exec() != QDialog::Accepted) return;
    setup.saveDefaults();

    QList<RoomConfig> rooms = setup.roomConfigs();
    qint64 revision = QDateTime::currentMSecsSinceEpoch();
    for (RoomConfig &room : rooms) {
        room.revision = revision++;
        DrawingService::saveRoomMarker(document, room, savedSymbolSize());
    }

    const RoomRequirementRules rules = setup.rules();
    const RoomRequirementsAnalysis analysis =
        RoomRequirementsAnalyzer::analyze(project.points, rooms, rules);
    RoomRequirementsResultsDialog results(analysis, parent);
    results.exec();
    if (!results.exportRequested()) return;

    QString fileName = QFileDialog::getSaveFileName(
        parent,
        QStringLiteral("Exportar verificação dos ambientes"),
        QDir::home().filePath(QStringLiteral("ambientes-electricad.csv")),
        QStringLiteral("Arquivo CSV (*.csv)"));
    if (fileName.isEmpty()) return;
    if (!fileName.endsWith(QStringLiteral(".csv"), Qt::CaseInsensitive)) {
        fileName += QStringLiteral(".csv");
    }

    QSaveFile file(fileName);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        QMessageBox::warning(
            parent, name(),
            QStringLiteral("Não foi possível criar a verificação dos ambientes:\n%1")
                .arg(file.errorString()));
        return;
    }
    {
        QTextStream stream(&file);
        stream.setCodec("UTF-8");
        stream << QChar(0xFEFF);
        stream << RoomRequirementsAnalyzer::buildCsv(analysis, rules);
    }
    if (!file.commit()) {
        QMessageBox::warning(
            parent, name(),
            QStringLiteral("Não foi possível concluir a verificação dos ambientes:\n%1")
                .arg(file.errorString()));
        return;
    }

    QMessageBox::information(
        parent, name(),
        QStringLiteral("Verificação dos ambientes exportada.\n\n%1")
            .arg(QDir::toNativeSeparators(fileName)));
}

void ElectricadPlugin::planCircuits(Document_Interface *document,
                                    QWidget *parent)
{
    const ElectricalProjectData project = DrawingService::readProject(document);
    if (project.points.isEmpty()) {
        QMessageBox::information(
            parent, name(),
            QStringLiteral("Insira os pontos elétricos antes de sugerir os circuitos."));
        return;
    }

    CircuitPlanningSetupDialog setup(project.board, project.hasBoard, parent);
    if (setup.exec() != QDialog::Accepted) return;
    setup.saveDefaults();
    const CircuitPlanningRules rules = setup.rules();
    const CircuitPlanResult plan = CircuitPlanner::analyze(
        project.points, project.circuits, project.rooms, rules);
    if (plan.circuits.isEmpty()) {
        QMessageBox::information(
            parent, name(),
            QStringLiteral("Não foram encontrados pontos de iluminação, tomadas ou equipamentos para planejar."));
        return;
    }

    CircuitPlanningResultsDialog results(plan, parent);
    results.exec();
    if (results.exportRequested()) {
        QString fileName = QFileDialog::getSaveFileName(
            parent,
            QStringLiteral("Exportar planejamento de circuitos"),
            QDir::home().filePath(QStringLiteral("circuitos-sugeridos-electricad.csv")),
            QStringLiteral("Arquivo CSV (*.csv)"));
        if (fileName.isEmpty()) return;
        if (!fileName.endsWith(QStringLiteral(".csv"), Qt::CaseInsensitive)) {
            fileName += QStringLiteral(".csv");
        }

        QSaveFile file(fileName);
        if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
            QMessageBox::warning(
                parent, name(),
                QStringLiteral("Não foi possível criar o planejamento:\n%1")
                    .arg(file.errorString()));
            return;
        }
        {
            QTextStream stream(&file);
            stream.setCodec("UTF-8");
            stream << QChar(0xFEFF);
            stream << CircuitPlanner::buildCsv(plan, rules);
        }
        if (!file.commit()) {
            QMessageBox::warning(
                parent, name(),
                QStringLiteral("Não foi possível concluir o planejamento:\n%1")
                    .arg(file.errorString()));
            return;
        }
        QMessageBox::information(
            parent, name(),
            QStringLiteral("Planejamento de circuitos exportado.\n\n%1")
                .arg(QDir::toNativeSeparators(fileName)));
        return;
    }
    if (!results.applyRequested()) return;

    qint64 revision = QDateTime::currentMSecsSinceEpoch();
    for (const CircuitPlanCircuit &planned : plan.circuits) {
        CircuitConfig circuit = planned.config;
        circuit.revision = revision++;
        DrawingService::saveCircuitMarker(document, circuit, savedSymbolSize());
    }

    const CircuitAssignmentResult assignment = BatchOperations::applyCircuitPlan(
        project.points,
        project.routes,
        CircuitPlanner::assignmentMap(plan),
        revision);
    for (const ElectricalPoint &point : assignment.changedPoints) {
        DrawingService::savePointMarker(document, point, point.symbolSize);
    }
    for (const ManualRoute &route : assignment.changedRoutes) {
        DrawingService::saveRouteMarker(
            document,
            route,
            project.hasDiagram ? project.diagram.unit : savedSymbolSize());
    }

    if (!assignment.changedPoints.isEmpty()) {
        DrawingService::clearPoints(document);
        const ElectricalProjectData refreshed = DrawingService::readProject(document);
        for (const ElectricalPoint &point : refreshed.points) {
            DrawingService::drawPoint(document, point, point.symbolSize);
        }
    }
    refreshDiagramIfPresent(document);

    QString message = QStringLiteral(
        "%1 circuito(s) foram configurados e %2 ponto(s) foram atualizados.")
                          .arg(plan.circuits.size())
                          .arg(assignment.changedPoints.size());
    if (plan.pendingPointCount > 0) {
        message += QStringLiteral("\n%1 ponto(s) permaneceram marcados para revisão.")
                       .arg(plan.pendingPointCount);
    }
    if (assignment.updatedRouteCount > 0) {
        message += QStringLiteral("\n%1 eletroduto(s) manual(is) acompanharam os novos circuitos.")
                       .arg(assignment.updatedRouteCount);
    }
    if (assignment.removedRouteCount > 0) {
        message += QStringLiteral("\n%1 eletroduto(s) incompatível(is) foram removidos.")
                       .arg(assignment.removedRouteCount);
    }
    message += QStringLiteral("\n\nUse Dimensionar circuitos para calcular disjuntores e conferir as seções.");
    QMessageBox::information(parent, name(), message);
}

void ElectricadPlugin::movePoint(Document_Interface *document,
                                  QWidget *parent)
{
    const ElectricalProjectData project = DrawingService::readProject(document);
    if (project.points.isEmpty()) {
        QMessageBox::information(
            parent, name(),
            QStringLiteral("Não há pontos elétricos para mover."));
        return;
    }

    QPointF selectedPosition;
    if (!document->getPoint(
            &selectedPosition,
            QStringLiteral("Clique próximo ao ponto elétrico que deseja mover"))) {
        return;
    }

    const RouteEndpoint selected =
        nearestRouteEndpoint(project, selectedPosition);
    if (!selected.found || selected.board) {
        QMessageBox::warning(
            parent, name(),
            selected.board
                ? QStringLiteral("O QD não pode ser movido por este comando. Gere novamente a fiação para reposicioná-lo.")
                : QStringLiteral("Nenhum ponto elétrico foi encontrado próximo ao clique."));
        return;
    }

    QPointF destination;
    QPointF base = selected.position;
    const QString pointName = selected.point.description.trimmed().isEmpty()
        ? ElectricalModel::typeLabel(selected.point.type)
        : selected.point.description.trimmed();
    if (!document->getPoint(
            &destination,
            QStringLiteral("%1 / %2: indique a nova posição")
                .arg(selected.point.circuit, pointName),
            &base)) {
        return;
    }

    if (std::hypot(destination.x() - selected.position.x(),
                   destination.y() - selected.position.y()) <= 1.0e-9) {
        QMessageBox::information(
            parent, name(),
            QStringLiteral("O ponto permaneceu na posição original."));
        return;
    }

    ElectricalPoint moved = selected.point;
    moved.x = destination.x();
    moved.y = destination.y();
    moved.revision = QDateTime::currentMSecsSinceEpoch();
    DrawingService::savePointMarker(document, moved, moved.symbolSize);

    DrawingService::clearPoints(document);
    const ElectricalProjectData refreshed = DrawingService::readProject(document);
    for (const ElectricalPoint &point : refreshed.points) {
        DrawingService::drawPoint(document, point, point.symbolSize);
    }
    refreshDiagramIfPresent(document);

    QMessageBox::information(
        parent, name(),
        QStringLiteral("%1 do circuito %2 foi movido. A fiação e o quadro foram recalculados.")
            .arg(pointName, moved.circuit));
}

void ElectricadPlugin::rotatePoint(Document_Interface *document,
                                    QWidget *parent)
{
    const ElectricalProjectData project = DrawingService::readProject(document);
    if (project.points.isEmpty()) {
        QMessageBox::information(
            parent, name(),
            QStringLiteral("Não há pontos elétricos para girar."));
        return;
    }

    QPointF selectedPosition;
    if (!document->getPoint(
            &selectedPosition,
            QStringLiteral("Clique próximo ao ponto elétrico que deseja girar"))) {
        return;
    }

    const RouteEndpoint selected =
        nearestRouteEndpoint(project, selectedPosition);
    if (!selected.found || selected.board) {
        QMessageBox::warning(
            parent, name(),
            selected.board
                ? QStringLiteral("O QD não pode ser girado por este comando.")
                : QStringLiteral("Nenhum ponto elétrico foi encontrado próximo ao clique."));
        return;
    }

    QPointF direction;
    QPointF base = selected.position;
    const QString pointName = selected.point.description.trimmed().isEmpty()
        ? ElectricalModel::typeLabel(selected.point.type)
        : selected.point.description.trimmed();
    if (!document->getPoint(
            &direction,
            QStringLiteral("%1 / %2: indique a direção do símbolo")
                .arg(selected.point.circuit, pointName),
            &base)) {
        return;
    }

    const double dx = direction.x() - selected.position.x();
    const double dy = direction.y() - selected.position.y();
    if (std::hypot(dx, dy) <= 1.0e-9) {
        QMessageBox::warning(
            parent, name(),
            QStringLiteral("A direção precisa ser diferente do centro do ponto."));
        return;
    }

    constexpr double radiansToDegrees =
        180.0 / 3.14159265358979323846;
    double angle = std::atan2(dy, dx) * radiansToDegrees;
    if (angle < 0.0) angle += 360.0;
    if (std::abs(angle - 360.0) <= 1.0e-9) angle = 0.0;

    ElectricalPoint rotated = selected.point;
    rotated.rotationDegrees = angle;
    rotated.revision = QDateTime::currentMSecsSinceEpoch();
    DrawingService::savePointMarker(document, rotated, rotated.symbolSize);

    DrawingService::clearPoints(document);
    const ElectricalProjectData refreshed = DrawingService::readProject(document);
    for (const ElectricalPoint &point : refreshed.points) {
        DrawingService::drawPoint(document, point, point.symbolSize);
    }
    refreshDiagramIfPresent(document);

    QMessageBox::information(
        parent, name(),
        QStringLiteral("%1 do circuito %2 foi girado para %3°.")
            .arg(pointName, rotated.circuit)
            .arg(QString::number(angle, 'f', 1)));
}

void ElectricadPlugin::removePoint(Document_Interface *document, QWidget *parent)
{
    ElectricalProjectData project = DrawingService::readProject(document);
    if (project.points.isEmpty()) {
        const int removedGraphics = DrawingService::clearPoints(document);
        refreshDiagramIfPresent(document);
        QMessageBox::information(
            parent,
            name(),
            removedGraphics > 0
                ? QStringLiteral("Não havia pontos ativos. A camada gráfica foi reconstruída e %1 entidade(s) residual(is) foram removidas.")
                      .arg(removedGraphics)
                : QStringLiteral("Não há pontos elétricos para excluir."));
        return;
    }

    std::sort(project.points.begin(), project.points.end(),
              [](const ElectricalPoint &left, const ElectricalPoint &right) {
                  if (left.circuit != right.circuit) return left.circuit < right.circuit;
                  if (left.type != right.type) return left.type < right.type;
                  return left.id < right.id;
              });

    QStringList choices;
    for (const ElectricalPoint &point : project.points) {
        const QString detail = point.description.isEmpty()
                                   ? ElectricalModel::typeLabel(point.type)
                                   : point.description;
        choices << QStringLiteral("%1 | %2 | %3 | %4 %5 | %6")
                       .arg(point.circuit,
                            point.room.isEmpty()
                                ? QStringLiteral("sem ambiente")
                                : point.room,
                            detail,
                            QString::number(point.powerWatts, 'f', 1),
                            point.powerUnit,
                            point.id.left(8));
    }

    bool accepted = false;
    const QString choice = QInputDialog::getItem(parent,
                                                  QStringLiteral("Excluir ponto elétrico"),
                                                  QStringLiteral("Ponto:"),
                                                  choices,
                                                  0,
                                                  false,
                                                  &accepted);
    if (!accepted) return;

    const int index = choices.indexOf(choice);
    if (index < 0) return;

    ElectricalPoint deleted = project.points.at(index);
    deleted.deleted = true;
    deleted.revision = QDateTime::currentMSecsSinceEpoch();
    DrawingService::savePointMarker(document, deleted, deleted.symbolSize);

    for (const ManualRoute &route : project.routes) {
        if (route.fromPointId != deleted.id && route.toPointId != deleted.id) {
            continue;
        }
        ManualRoute deletedRoute = route;
        deletedRoute.deleted = true;
        deletedRoute.revision = QDateTime::currentMSecsSinceEpoch();
        DrawingService::saveRouteMarker(
            document, deletedRoute,
            project.hasDiagram ? project.diagram.unit : deleted.symbolSize);
    }

    DrawingService::clearPoints(document);
    const ElectricalProjectData updated = DrawingService::readProject(document);
    for (const ElectricalPoint &point : updated.points) {
        DrawingService::drawPoint(document, point, point.symbolSize);
    }
    refreshDiagramIfPresent(document);
}

void ElectricadPlugin::traceRoute(Document_Interface *document, QWidget *parent)
{
    ElectricalProjectData project = DrawingService::readProject(document);
    if (project.points.isEmpty()) {
        QMessageBox::information(
            parent, name(),
            QStringLiteral("Insira os pontos elétricos antes de traçar um eletroduto."));
        return;
    }
    if (!project.hasDiagram) {
        QMessageBox::information(
            parent, name(),
            QStringLiteral("Gere a fiação na planta uma vez para definir a posição do QD."));
        return;
    }

    QPointF selectedPosition;
    if (!document->getPoint(
            &selectedPosition,
            QStringLiteral("Clique próximo ao ponto de origem do eletroduto"))) {
        return;
    }

    const RouteEndpoint origin =
        nearestRouteEndpoint(project, selectedPosition);
    if (!origin.found) {
        QMessageBox::warning(
            parent, name(),
            QStringLiteral("Nenhum ponto elétrico ou QD foi encontrado próximo ao clique."));
        return;
    }

    QList<RouteVertex> waypoints;
    QPointF base = origin.position;
    for (int step = 0; step < 100; ++step) {
        QPointF selected;
        const QString prompt = QStringLiteral(
            "%1: marque um desvio ou clique próximo ao ponto de destino")
                                   .arg(routeEndpointLabel(origin));
        if (!document->getPoint(&selected, prompt, &base)) return;

        const RouteEndpoint destination =
            nearestRouteEndpoint(project, selected);
        if (!destination.found) {
            RouteVertex waypoint;
            waypoint.x = selected.x();
            waypoint.y = selected.y();
            waypoints.append(waypoint);
            base = selected;
            continue;
        }
        if (sameRouteEndpoint(origin, destination)) {
            QMessageBox::warning(
                parent, name(),
                QStringLiteral("O destino precisa ser diferente da origem."));
            continue;
        }

        // Entre dois símbolos de quadro, o trecho é o alimentador de um
        // deles, desde que ele seja medido na planta.
        if (origin.board && destination.board) {
            const QList<FeederPath> feeders =
                WiringPlan::feederPaths(project.boards, project.routes);
            bool feederReversed = false;
            const int feederIndex = WiringPlan::findFeeder(
                feeders, origin.position, destination.position, &feederReversed);
            if (feederIndex < 0) {
                QMessageBox::warning(
                    parent, name(),
                    QStringLiteral(
                        "Entre %1 e %2 não há alimentador medido na planta. Em "
                        "Configurar quadro, escolha medir na planta o "
                        "comprimento do alimentador do quadro alimentado.")
                        .arg(routeEndpointLabel(origin),
                             routeEndpointLabel(destination)));
                continue;
            }
            const FeederPath feeder = feeders.at(feederIndex);

            // Gravado sempre do quadro alimentador para o alimentado.
            ManualRoute route;
            route.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
            route.boardId = feeder.boardId;
            route.waypoints = waypoints;
            if (feederReversed) {
                std::reverse(route.waypoints.begin(), route.waypoints.end());
            }
            route.revision = QDateTime::currentMSecsSinceEpoch();
            int existingIndex = -1;
            for (int index = 0; index < project.routes.size(); ++index) {
                if (project.routes.at(index).boardId.compare(
                        route.boardId, Qt::CaseInsensitive) == 0) {
                    existingIndex = index;
                    route.id = project.routes.at(index).id;
                    break;
                }
            }
            DrawingService::saveRouteMarker(
                document, route, std::max(project.diagram.unit, savedSymbolSize()));
            if (existingIndex >= 0) {
                project.routes[existingIndex] = route;
            } else {
                project.routes.append(route);
            }

            double measured = 0.0;
            for (const FeederPath &path :
                 WiringPlan::feederPaths(project.boards, project.routes)) {
                if (path.boardId == feeder.boardId) measured = path.lengthMeters;
            }
            // Relê o projeto: o comprimento novo vale também para o unifilar.
            refreshDiagramIfPresent(document);

            QMessageBox::information(
                parent, name(),
                QStringLiteral(
                    "Alimentador do quadro %1 salvo com %2 desvio(s): %3 m, "
                    "com as subidas e descidas informadas no quadro, usados "
                    "nas análises.")
                    .arg(feeder.boardId)
                    .arg(waypoints.size())
                    .arg(measured, 0, 'f', 2));
            return;
        }

        const QList<WiringConnection> logicalConnections =
            DrawingService::wiringConnections(document, project);
        bool routeIsReversed = false;
        const int matchedIndex = WiringPlan::findConnection(
            logicalConnections,
            routeEndpointId(origin), origin.position,
            routeEndpointId(destination), destination.position,
            &routeIsReversed);

        if (matchedIndex < 0) {
            QMessageBox::warning(
                parent, name(),
                QStringLiteral(
                    "%1 e %2 não formam uma ligação elétrica calculada. "
                    "Confira o circuito, o quadro de onde ele sai e o grupo de "
                    "comando e clique em outro destino.")
                    .arg(routeEndpointLabel(origin),
                         routeEndpointLabel(destination)));
            continue;
        }
        const WiringConnection &matched = logicalConnections.at(matchedIndex);

        ManualRoute route;
        route.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        route.circuit = matched.circuit;
        route.fromPointId = matched.fromPointId;
        route.toPointId = matched.toPointId;
        route.waypoints = waypoints;
        if (routeIsReversed) {
            std::reverse(route.waypoints.begin(), route.waypoints.end());
        }
        route.revision = QDateTime::currentMSecsSinceEpoch();

        int existingIndex = -1;
        for (int index = 0; index < project.routes.size(); ++index) {
            const ManualRoute &existing = project.routes.at(index);
            const bool sameDirection =
                existing.fromPointId == route.fromPointId &&
                existing.toPointId == route.toPointId;
            const bool oppositeDirection =
                existing.fromPointId == route.toPointId &&
                existing.toPointId == route.fromPointId;
            if (existing.circuit.compare(route.circuit,
                                         Qt::CaseInsensitive) == 0 &&
                (sameDirection || oppositeDirection)) {
                existingIndex = index;
                route.id = existing.id;
                break;
            }
        }

        DrawingService::saveRouteMarker(
            document, route, std::max(project.diagram.unit, savedSymbolSize()));
        if (existingIndex >= 0) {
            project.routes[existingIndex] = route;
        } else {
            project.routes.append(route);
        }

        DrawingService::drawWiringPlan(document, project);

        QMessageBox::information(
            parent, name(),
            QStringLiteral(
                "Eletroduto salvo entre %1 e %2 com %3 desvio(s). "
                "Os condutores foram atualizados na legenda do trecho.")
                .arg(routeEndpointLabel(origin),
                     routeEndpointLabel(destination))
                .arg(waypoints.size()));
        return;
    }

    QMessageBox::warning(
        parent, name(),
        QStringLiteral("O limite de 100 desvios foi atingido sem selecionar um destino."));
}

void ElectricadPlugin::removeRoute(Document_Interface *document, QWidget *parent)
{
    ElectricalProjectData project = DrawingService::readProject(document);
    if (project.routes.isEmpty()) {
        QMessageBox::information(
            parent, name(),
            QStringLiteral("Não há eletrodutos com percurso manual para excluir."));
        return;
    }

    // Extremidade vazia é o quadro de onde o circuito sai.
    const QMap<QString, QString> boardByCircuit = WiringPlan::boardIdByCircuit(
        project.boards,
        ElectricalModel::summarize(project.points, project.circuits));
    const auto pointLabel = [&project, &boardByCircuit](const QString &circuit,
                                                        const QString &pointId) {
        if (pointId.isEmpty()) {
            const QString board =
                boardByCircuit.value(circuit.trimmed().toUpper());
            return board.isEmpty() ? QStringLiteral("QD") : board;
        }
        for (const ElectricalPoint &point : project.points) {
            if (point.id != pointId) continue;
            const QString description = point.description.trimmed().isEmpty()
                ? ElectricalModel::typeLabel(point.type)
                : point.description.trimmed();
            return QStringLiteral("%1/%2").arg(point.circuit, description);
        }
        return QStringLiteral("ponto removido");
    };

    std::sort(project.routes.begin(), project.routes.end(),
              [](const ManualRoute &left, const ManualRoute &right) {
                  if (left.circuit != right.circuit) {
                      return left.circuit < right.circuit;
                  }
                  return left.id < right.id;
              });

    // O percurso de alimentador sai do quadro que alimenta.
    const auto supplierOf = [&project](const QString &boardId) {
        for (const BoardConfig &board : project.boards) {
            if (board.id.compare(boardId, Qt::CaseInsensitive) == 0 &&
                !board.supplierId.trimmed().isEmpty()) {
                return board.supplierId.trimmed().toUpper();
            }
        }
        return QStringLiteral("quadro alimentador");
    };

    QStringList choices;
    for (const ManualRoute &route : project.routes) {
        if (!route.boardId.isEmpty()) {
            choices.append(QStringLiteral("Alimentador %1 | %2 → %1 | %3 desvio(s) | %4")
                               .arg(route.boardId, supplierOf(route.boardId))
                               .arg(route.waypoints.size())
                               .arg(route.id.left(8)));
            continue;
        }
        choices.append(QStringLiteral("%1 | %2 → %3 | %4 desvio(s) | %5")
                           .arg(route.circuit,
                                pointLabel(route.circuit, route.fromPointId),
                                pointLabel(route.circuit, route.toPointId))
                           .arg(route.waypoints.size())
                           .arg(route.id.left(8)));
    }

    bool accepted = false;
    const QString choice = QInputDialog::getItem(
        parent,
        QStringLiteral("Excluir eletroduto manual"),
        QStringLiteral("Percurso:"),
        choices, 0, false, &accepted);
    if (!accepted) return;

    const int index = choices.indexOf(choice);
    if (index < 0) return;

    ManualRoute deleted = project.routes.at(index);
    deleted.deleted = true;
    deleted.revision = QDateTime::currentMSecsSinceEpoch();
    DrawingService::saveRouteMarker(
        document, deleted,
        project.hasDiagram ? project.diagram.unit : savedSymbolSize());
    project.routes.removeAt(index);

    if (!deleted.boardId.isEmpty()) {
        // O comprimento do alimentador muda: unifilar e análises releem.
        refreshDiagramIfPresent(document);
        QMessageBox::information(
            parent, name(),
            QStringLiteral("Percurso do alimentador do quadro %1 excluído. Ele "
                           "volta a ser medido em linha reta entre os quadros.")
                .arg(deleted.boardId));
        return;
    }

    if (project.hasDiagram) DrawingService::drawWiringPlan(document, project);

    QMessageBox::information(
        parent, name(),
        QStringLiteral(
            "Percurso manual excluído. A ligação voltou ao traçado automático."));
}

void ElectricadPlugin::configureCircuit(Document_Interface *document, QWidget *parent)
{
    const ElectricalProjectData project = DrawingService::readProject(document);
    CircuitDialog dialog(project.circuits,
                         usedCircuitIds(project.points),
                         QString(),
                         parent);
    if (dialog.exec() != QDialog::Accepted) return;

    CircuitConfig circuit = dialog.circuit();
    if (!validCircuitId(circuit.id) || circuit.voltage <= 0) {
        QMessageBox::warning(parent,
                             name(),
                             QStringLiteral("Informe um circuito válido e uma tensão maior que zero."));
        return;
    }

    circuit.revision = QDateTime::currentMSecsSinceEpoch();
    dialog.saveDefaults();
    DrawingService::saveCircuitMarker(document, circuit, savedSymbolSize());
    refreshDiagramIfPresent(document);

    QMessageBox::information(parent,
                             name(),
                             QStringLiteral("O circuito %1 foi salvo no desenho.").arg(circuit.id));
}

void ElectricadPlugin::assignCircuit(Document_Interface *document,
                                     QWidget *parent)
{
    const ElectricalProjectData project = DrawingService::readProject(document);
    if (project.points.isEmpty()) {
        QMessageBox::information(
            parent, name(),
            QStringLiteral("Não há pontos elétricos para atribuir a um circuito."));
        return;
    }

    QStringList choices = usedCircuitIds(project.points);
    for (const CircuitConfig &circuit : project.circuits) {
        bool exists = false;
        for (const QString &choice : choices) {
            if (choice.compare(circuit.id, Qt::CaseInsensitive) == 0) {
                exists = true;
                break;
            }
        }
        if (!exists && !circuit.id.isEmpty()) choices.append(circuit.id);
    }
    choices.sort(Qt::CaseInsensitive);
    if (choices.isEmpty()) choices.append(QStringLiteral("C1"));

    QSettings saved(QSettings::IniFormat,
                    QSettings::UserScope,
                    QStringLiteral("LibreCAD"),
                    QStringLiteral("electricad_plugin"));
    const QString previous = saved.value(
        QStringLiteral("point/circuit"), choices.first()).toString().toUpper();
    int current = choices.indexOf(previous);
    if (current < 0) current = 0;
    bool accepted = false;
    // Basta o número: 7 vira C7, salvo circuito que já se chame 7.
    QString targetCircuit = ElectricalModel::normalizedCircuitId(
        QInputDialog::getItem(
            parent,
            QStringLiteral("Atribuir circuito"),
            QStringLiteral("Circuito de destino:"),
            choices,
            current,
            true,
            &accepted),
        choices);
    if (!accepted) return;
    if (!validCircuitId(targetCircuit)) {
        QMessageBox::warning(
            parent, name(),
            QStringLiteral("Use apenas letras, números, ponto, hífen ou sublinhado no circuito."));
        return;
    }

    CircuitConfig pendingCircuit;
    bool saveCircuit = false;
    if (!hasCircuitConfiguration(project.circuits, targetCircuit)) {
        CircuitDialog circuitDialog(project.circuits, choices, targetCircuit, parent);
        if (circuitDialog.exec() != QDialog::Accepted) return;
        pendingCircuit = circuitDialog.circuit();
        if (!validCircuitId(pendingCircuit.id) || pendingCircuit.voltage <= 0) {
            QMessageBox::warning(
                parent, name(),
                QStringLiteral("Informe uma configuração válida para o circuito de destino."));
            return;
        }
        targetCircuit = pendingCircuit.id;
        pendingCircuit.revision = QDateTime::currentMSecsSinceEpoch();
        circuitDialog.saveDefaults();
        saveCircuit = true;
    }

    QSet<QString> selectedIds;
    for (int selection = 0; selection < 500; ++selection) {
        QPointF position;
        if (!document->getPoint(
                &position,
                QStringLiteral("%1: clique no ponto %2 ou pressione Esc para concluir")
                    .arg(targetCircuit)
                    .arg(selectedIds.size() + 1))) {
            break;
        }
        const RouteEndpoint selected = nearestRouteEndpoint(project, position);
        if (!selected.found || selected.board) {
            QMessageBox::warning(
                parent, name(),
                selected.board
                    ? QStringLiteral("Selecione um ponto elétrico; o QD não pertence a um circuito final.")
                    : QStringLiteral("Nenhum ponto elétrico foi encontrado próximo ao clique."));
            continue;
        }
        selectedIds.insert(selected.point.id);
    }
    if (selectedIds.isEmpty()) {
        QMessageBox::information(parent, name(),
                                 QStringLiteral("Nenhum ponto foi alterado."));
        return;
    }

    const CircuitAssignmentResult assignment = BatchOperations::assignCircuit(
        project.points,
        project.routes,
        selectedIds,
        targetCircuit,
        QDateTime::currentMSecsSinceEpoch() + 1);
    if (saveCircuit) {
        DrawingService::saveCircuitMarker(
            document, pendingCircuit, savedSymbolSize());
    }
    for (const ElectricalPoint &point : assignment.changedPoints) {
        DrawingService::savePointMarker(document, point, point.symbolSize);
    }
    for (const ManualRoute &route : assignment.changedRoutes) {
        DrawingService::saveRouteMarker(
            document,
            route,
            project.hasDiagram ? project.diagram.unit : savedSymbolSize());
    }
    saved.setValue(QStringLiteral("point/circuit"), targetCircuit);

    if (!assignment.changedPoints.isEmpty()) {
        DrawingService::clearPoints(document);
        const ElectricalProjectData refreshed = DrawingService::readProject(document);
        for (const ElectricalPoint &point : refreshed.points) {
            DrawingService::drawPoint(document, point, point.symbolSize);
        }
    }
    refreshDiagramIfPresent(document);

    QString message = QStringLiteral("%1 ponto(s) agora pertencem ao circuito %2.")
                          .arg(selectedIds.size())
                          .arg(targetCircuit);
    if (assignment.updatedRouteCount > 0) {
        message += QStringLiteral("\n%1 eletroduto(s) manual(is) acompanharam a alteração.")
                       .arg(assignment.updatedRouteCount);
    }
    if (assignment.removedRouteCount > 0) {
        message += QStringLiteral("\n%1 eletroduto(s) manual(is) incompatível(is) foram removidos.")
                       .arg(assignment.removedRouteCount);
    }
    QMessageBox::information(parent, name(), message);
}

void ElectricadPlugin::generateLegend(Document_Interface *document,
                                      QWidget *parent)
{
    const ElectricalProjectData project = DrawingService::readProject(document);
    if (project.points.isEmpty()) {
        QMessageBox::information(
            parent, name(),
            QStringLiteral("Insira ao menos um ponto elétrico antes de gerar a legenda."));
        return;
    }

    QPointF origin;
    if (!document->getPoint(
            &origin,
            QStringLiteral("Indique o canto superior esquerdo da legenda elétrica"))) {
        return;
    }

    LegendConfig legend;
    legend.x = origin.x();
    legend.y = origin.y();
    legend.unit = savedSymbolSize();
    legend.revision = QDateTime::currentMSecsSinceEpoch();
    DrawingService::saveLegendMarker(document, legend);

    const int symbols = DrawingService::drawLegend(
        document, project.points, origin, legend.unit);
    QMessageBox::information(
        parent, name(),
        QStringLiteral("Legenda criada com %1 símbolo(s) usado(s) na planta.")
            .arg(symbols));
}


void ElectricadPlugin::exportReport(Document_Interface *document,
                                    QWidget *parent)
{
    const ElectricalProjectData project = DrawingService::readProject(document);
    const QList<CircuitSummary> summaries =
        ElectricalModel::summarize(project.points, project.circuits);
    const ProjectValidationResult validation = ProjectValidator::validate(
        project.points,
        project.circuits,
        project.routes,
        project.board,
        project.diagram,
        project.hasBoard,
        project.hasDiagram,
        project.boards);

    QString fileName = QFileDialog::getSaveFileName(
        parent,
        QStringLiteral("Exportar relatório do projeto"),
        QDir::home().filePath(QStringLiteral("relatorio-electricad.csv")),
        QStringLiteral("Arquivo CSV (*.csv)"));
    if (fileName.isEmpty()) return;
    if (!fileName.endsWith(QStringLiteral(".csv"), Qt::CaseInsensitive)) {
        fileName += QStringLiteral(".csv");
    }

    QSaveFile file(fileName);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        QMessageBox::warning(
            parent,
            name(),
            QStringLiteral("Não foi possível criar o relatório:\n%1")
                .arg(file.errorString()));
        return;
    }

    {
        QTextStream stream(&file);
        stream.setCodec("UTF-8");
        stream << QChar(0xFEFF);
        stream << ReportExporter::buildCsv(
            project.points,
            summaries,
            project.routes,
            project.boards,
            validation);
    }

    if (!file.commit()) {
        QMessageBox::warning(
            parent,
            name(),
            QStringLiteral("Não foi possível concluir o relatório:\n%1")
                .arg(file.errorString()));
        return;
    }

    QMessageBox::information(
        parent,
        name(),
        QStringLiteral("Relatório CSV criado com %1 circuito(s), %2 ponto(s) e %3 pendência(s).\n\n%4")
            .arg(summaries.size())
            .arg(project.points.size())
            .arg(validation.issues.size())
            .arg(QDir::toNativeSeparators(fileName)));
}

void ElectricadPlugin::exportMaterials(Document_Interface *document,
                                       QWidget *parent)
{
    const ElectricalProjectData project = DrawingService::readProject(document);
    if (project.points.isEmpty() && project.circuits.isEmpty() && !project.hasBoard) {
        QMessageBox::information(
            parent, name(),
            QStringLiteral("Configure o quadro, os circuitos ou insira pontos antes de gerar a lista de materiais."));
        return;
    }

    MaterialEstimateDialog dialog(project.hasDiagram, parent);
    if (dialog.exec() != QDialog::Accepted) return;
    dialog.saveDefaults();

    const QList<CircuitSummary> summaries =
        ElectricalModel::summarize(project.points, project.circuits);
    const QList<WiringConnection> connections = project.hasDiagram
        ? DrawingService::wiringConnections(document, project)
        : QList<WiringConnection>();
    // Diâmetros pelo dimensionamento de eletrodutos, com os últimos
    // parâmetros gravados nele.
    // O alimentador de cada quadro é dimensionado mesmo sem a fiação.
    ConduitSizingSetupDialog conduitSetup(parent);
    bool conduitTablesOk = true;
    const QList<ConduitSizingResult> conduits = computeConduitSizing(
        project, summaries, connections, conduitSetup, &conduitTablesOk);
    const MaterialEstimate estimate = MaterialEstimator::estimate(
        project.points,
        summaries,
        connections,
        project.boards,
        project.hasDiagram,
        dialog.drawingUnitToMeters(),
        dialog.reservePercent(),
        MaterialEstimator::parseVerticalRuns(dialog.verticalRunTable()),
        conduits,
        conduitSetup.sharedPathToleranceMeters());

    QString fileName = QFileDialog::getSaveFileName(
        parent,
        QStringLiteral("Exportar lista de materiais"),
        QDir::home().filePath(QStringLiteral("lista-de-materiais-electricad.csv")),
        QStringLiteral("Arquivo CSV (*.csv)"));
    if (fileName.isEmpty()) return;
    if (!fileName.endsWith(QStringLiteral(".csv"), Qt::CaseInsensitive)) {
        fileName += QStringLiteral(".csv");
    }

    QSaveFile file(fileName);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        QMessageBox::warning(
            parent,
            name(),
            QStringLiteral("Não foi possível criar a lista de materiais:\n%1")
                .arg(file.errorString()));
        return;
    }
    {
        QTextStream stream(&file);
        stream.setCodec("UTF-8");
        stream << QChar(0xFEFF);
        stream << MaterialEstimator::buildCsv(
            estimate, dialog.drawingUnitLabel(), dialog.reservePercent(),
            dialog.verticalRunTable());
    }
    if (!file.commit()) {
        QMessageBox::warning(
            parent,
            name(),
            QStringLiteral("Não foi possível concluir a lista de materiais:\n%1")
                .arg(file.errorString()));
        return;
    }

    QString message = QStringLiteral(
        "Lista criada com %1 item(ns) e %2 trecho(s) elétrico(s).")
                          .arg(estimate.items.size())
                          .arg(estimate.connectionCount);
    if (!project.hasDiagram) {
        message += QStringLiteral(
            "\nGere a fiação na planta e exporte novamente para incluir os comprimentos.");
    } else if (!conduitTablesOk) {
        message += QStringLiteral(
            "\nOs diâmetros dos eletrodutos ficaram a definir: revise as tabelas "
            "em Dimensionar eletrodutos.");
    }
    message += QStringLiteral("\n\n%1").arg(QDir::toNativeSeparators(fileName));
    QMessageBox::information(parent, name(), message);
}

void ElectricadPlugin::analyzeVoltageDrop(Document_Interface *document,
                                            QWidget *parent)
{
    const ElectricalProjectData project = DrawingService::readProject(document);
    if (project.points.isEmpty()) {
        QMessageBox::information(
            parent, name(),
            QStringLiteral("Insira os pontos elétricos antes de analisar a queda de tensão."));
        return;
    }
    if (!project.hasDiagram) {
        QMessageBox::information(
            parent, name(),
            QStringLiteral("Gere a fiação na planta para calcular os percursos até as cargas."));
        return;
    }

    VoltageDropSetupDialog setup(parent);
    if (setup.exec() != QDialog::Accepted) return;
    setup.saveDefaults();

    const QList<CircuitSummary> summaries =
        ElectricalModel::summarize(project.points, project.circuits);
    const QList<WiringConnection> connections =
        DrawingService::wiringConnections(document, project);
    const QList<VoltageDropResult> results = VoltageDropAnalyzer::analyze(
        project.points,
        summaries,
        connections,
        setup.drawingUnitToMeters(),
        setup.resistivity(),
        setup.reactanceOhmPerMeter(),
        setup.limitPercent(),
        project.board,
        project.boards);

    VoltageDropResultsDialog resultDialog(results, setup.limitPercent(), parent);
    resultDialog.exec();
    if (!resultDialog.exportRequested()) return;

    QString fileName = QFileDialog::getSaveFileName(
        parent,
        QStringLiteral("Exportar análise de queda de tensão"),
        QDir::home().filePath(QStringLiteral("queda-de-tensao-electricad.csv")),
        QStringLiteral("Arquivo CSV (*.csv)"));
    if (fileName.isEmpty()) return;
    if (!fileName.endsWith(QStringLiteral(".csv"), Qt::CaseInsensitive)) {
        fileName += QStringLiteral(".csv");
    }

    QSaveFile file(fileName);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        QMessageBox::warning(
            parent,
            name(),
            QStringLiteral("Não foi possível criar a análise:\n%1")
                .arg(file.errorString()));
        return;
    }
    {
        QTextStream stream(&file);
        stream.setCodec("UTF-8");
        stream << QChar(0xFEFF);
        stream << VoltageDropAnalyzer::buildCsv(
            results,
            setup.drawingUnitLabel(),
            setup.resistivity(),
            setup.reactanceOhmPerMeter(),
            setup.limitPercent(),
            project.board,
            project.boards);
    }
    if (!file.commit()) {
        QMessageBox::warning(
            parent,
            name(),
            QStringLiteral("Não foi possível concluir a análise:\n%1")
                .arg(file.errorString()));
        return;
    }

    QMessageBox::information(
        parent,
        name(),
        QStringLiteral("Análise de queda de tensão exportada.\n\n%1")
            .arg(QDir::toNativeSeparators(fileName)));
}

void ElectricadPlugin::analyzeDemand(Document_Interface *document,
                                      QWidget *parent)
{
    ElectricalProjectData project = DrawingService::readProject(document);
    if (project.points.isEmpty()) {
        QMessageBox::information(
            parent, name(),
            QStringLiteral("Insira os pontos e suas cargas antes de calcular a demanda do quadro."));
        return;
    }

    if (!project.hasBoard) {
        configureBoard(document, parent);
        project = DrawingService::readProject(document);
        if (!project.hasBoard) return;
    }

    DemandSetupDialog setup(parent);
    if (setup.exec() != QDialog::Accepted) return;

    bool breakerTableOk = false;
    const QList<double> breakers = CircuitSizingAnalyzer::parseBreakerTable(
        setup.breakerTable(), &breakerTableOk);
    if (!breakerTableOk) {
        QMessageBox::warning(
            parent,
            name(),
            QStringLiteral("Revise os disjuntores disponíveis. "
                           "Use valores separados por ponto e vírgula.\n\n"
                           "Exemplo: 6;10;16;20;25;32;40;50;63"));
        return;
    }
    setup.saveDefaults();

    const QList<CircuitSummary> summaries =
        ElectricalModel::summarize(project.points, project.circuits);
    const DemandAnalysisResult result = DemandAnalyzer::analyze(
        project.points,
        summaries,
        project.board,
        setup.factors(),
        setup.mainMarginPercent(),
        breakers);

    DemandResultsDialog resultDialog(result, parent);
    resultDialog.exec();

    if (resultDialog.applyRequested()) {
        if (!result.suggestionAvailable) return;
        if (std::abs(project.board.mainBreakerAmps -
                     result.suggestedMainBreakerAmps) < 0.0001) {
            QMessageBox::information(
                parent, name(),
                QStringLiteral("O quadro já usa o disjuntor geral sugerido de %1 A.")
                    .arg(result.suggestedMainBreakerAmps, 0, 'f', 1));
            return;
        }

        BoardConfig updated = project.board;
        updated.mainBreakerAmps = result.suggestedMainBreakerAmps;
        updated.revision = QDateTime::currentMSecsSinceEpoch();
        DrawingService::saveBoardMarker(document, updated);
        refreshDiagramIfPresent(document);
        QMessageBox::information(
            parent,
            name(),
            QStringLiteral("Disjuntor geral de %1 A aplicado ao quadro %2. "
                           "O diagrama existente foi atualizado.")
                .arg(result.suggestedMainBreakerAmps, 0, 'f', 1)
                .arg(updated.id));
        return;
    }

    if (!resultDialog.exportRequested()) return;

    QString fileName = QFileDialog::getSaveFileName(
        parent,
        QStringLiteral("Exportar demanda do quadro"),
        QDir::home().filePath(QStringLiteral("demanda-quadro-electricad.csv")),
        QStringLiteral("Arquivo CSV (*.csv)"));
    if (fileName.isEmpty()) return;
    if (!fileName.endsWith(QStringLiteral(".csv"), Qt::CaseInsensitive)) {
        fileName += QStringLiteral(".csv");
    }

    QSaveFile file(fileName);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        QMessageBox::warning(
            parent,
            name(),
            QStringLiteral("Não foi possível criar a memória de demanda:\n%1")
                .arg(file.errorString()));
        return;
    }
    {
        QTextStream stream(&file);
        stream.setCodec("UTF-8");
        stream << QChar(0xFEFF);
        stream << DemandAnalyzer::buildCsv(
            result,
            setup.factors(),
            setup.mainMarginPercent(),
            setup.breakerTable());
    }
    if (!file.commit()) {
        QMessageBox::warning(
            parent,
            name(),
            QStringLiteral("Não foi possível concluir a memória de demanda:\n%1")
                .arg(file.errorString()));
        return;
    }

    QMessageBox::information(
        parent,
        name(),
        QStringLiteral("Memória de demanda exportada.\n\n%1")
            .arg(QDir::toNativeSeparators(fileName)));
}

void ElectricadPlugin::sizeCircuits(Document_Interface *document,
                                      QWidget *parent)
{
    const ElectricalProjectData project = DrawingService::readProject(document);
    if (project.points.isEmpty()) {
        QMessageBox::information(
            parent, name(),
            QStringLiteral("Insira os pontos e suas cargas antes de dimensionar os circuitos."));
        return;
    }

    CircuitSizingSetupDialog setup(project.hasDiagram, parent);
    if (setup.exec() != QDialog::Accepted) return;

    const QList<CircuitSummary> summaries =
        ElectricalModel::summarize(project.points, project.circuits);
    const QList<WiringConnection> connections = project.hasDiagram
        ? DrawingService::wiringConnections(document, project)
        : QList<WiringConnection>();
    QList<CircuitSizingResult> results;
    QString tableError;
    if (!computeCircuitSizing(project, summaries, connections, setup,
                              &results, &tableError)) {
        QMessageBox::warning(parent, name(), tableError);
        return;
    }
    // Só grava depois de todas as tabelas lidas: o memorial reutiliza estes
    // parâmetros e não pode herdar uma tabela inválida.
    setup.saveDefaults();

    CircuitSizingResultsDialog resultDialog(results, parent);
    resultDialog.exec();

    if (resultDialog.applyRequested()) {
        QMap<QString, CircuitConfig> newestConfigs;
        for (const CircuitConfig &config : project.circuits) {
            const QString key = config.id.trimmed().toUpper();
            const auto current = newestConfigs.constFind(key);
            if (current == newestConfigs.constEnd() ||
                current->revision <= config.revision) {
                newestConfigs.insert(key, config);
            }
        }

        int changed = 0;
        qint64 revision = QDateTime::currentMSecsSinceEpoch();
        for (const CircuitSizingResult &result : results) {
            if (!result.suggestionAvailable) continue;
            const QString key = result.circuit.trimmed().toUpper();
            const auto current = newestConfigs.constFind(key);
            if (current == newestConfigs.constEnd()) continue;
            if (std::abs(current->cableSquareMm -
                         result.suggestedCableSquareMm) < 0.0001 &&
                std::abs(current->breakerAmps -
                         result.suggestedBreakerAmps) < 0.0001) continue;

            CircuitConfig updated = *current;
            updated.cableSquareMm = result.suggestedCableSquareMm;
            updated.breakerAmps = result.suggestedBreakerAmps;
            updated.revision = revision + changed;
            DrawingService::saveCircuitMarker(
                document, updated, savedSymbolSize());
            ++changed;
        }
        if (changed > 0) refreshDiagramIfPresent(document);
        QMessageBox::information(
            parent,
            name(),
            changed > 0
                ? QStringLiteral("Sugestões aplicadas a %1 circuito(s). A fiação e o quadro foram atualizados.")
                      .arg(changed)
                : QStringLiteral("Os circuitos já usam os valores sugeridos."));
        return;
    }

    if (!resultDialog.exportRequested()) return;

    QString fileName = QFileDialog::getSaveFileName(
        parent,
        QStringLiteral("Exportar dimensionamento dos circuitos"),
        QDir::home().filePath(
            QStringLiteral("dimensionamento-circuitos-electricad.csv")),
        QStringLiteral("Arquivo CSV (*.csv)"));
    if (fileName.isEmpty()) return;
    if (!fileName.endsWith(QStringLiteral(".csv"), Qt::CaseInsensitive)) {
        fileName += QStringLiteral(".csv");
    }

    QSaveFile file(fileName);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        QMessageBox::warning(
            parent,
            name(),
            QStringLiteral("Não foi possível criar o dimensionamento:\n%1")
                .arg(file.errorString()));
        return;
    }
    {
        QTextStream stream(&file);
        stream.setCodec("UTF-8");
        stream << QChar(0xFEFF);
        stream << CircuitSizingAnalyzer::buildCsv(
            results,
            setup.drawingUnitLabel(),
            setup.resistivity(),
            setup.voltageDropLimitPercent(),
            setup.capacityCorrectionFactor(),
            setup.designMarginPercent(),
            setup.minimumLightingSectionSquareMm(),
            setup.minimumOtherSectionSquareMm(),
            setup.ampacityTable(),
            setup.breakerTable());
    }
    if (!file.commit()) {
        QMessageBox::warning(
            parent,
            name(),
            QStringLiteral("Não foi possível concluir o dimensionamento:\n%1")
                .arg(file.errorString()));
        return;
    }

    QMessageBox::information(
        parent,
        name(),
        QStringLiteral("Dimensionamento dos circuitos exportado.\n\n%1")
            .arg(QDir::toNativeSeparators(fileName)));
}

void ElectricadPlugin::sizeConduits(Document_Interface *document,
                                      QWidget *parent)
{
    const ElectricalProjectData project = DrawingService::readProject(document);
    if (project.points.isEmpty()) {
        QMessageBox::information(
            parent, name(),
            QStringLiteral("Insira os pontos elétricos antes de dimensionar os eletrodutos."));
        return;
    }
    if (!project.hasDiagram) {
        QMessageBox::information(
            parent, name(),
            QStringLiteral("Gere a fiação na planta antes de dimensionar os eletrodutos."));
        return;
    }

    ConduitSizingSetupDialog setup(parent);
    if (setup.exec() != QDialog::Accepted) return;

    bool cableTableOk = false;
    bool conduitTableOk = false;
    const QList<CableDiameterOption> cableDiameters =
        ConduitSizingAnalyzer::parseCableDiameters(
            setup.cableDiameterTable(), &cableTableOk);
    const QList<ConduitDiameterOption> conduitDiameters =
        ConduitSizingAnalyzer::parseConduitDiameters(
            setup.conduitDiameterTable(), &conduitTableOk);
    if (!cableTableOk || !conduitTableOk) {
        QMessageBox::warning(
            parent,
            name(),
            QStringLiteral("Revise as tabelas de diâmetros. Use pares separados por ponto e vírgula, "
                           "no formato seção=diâmetro externo para os cabos e "
                           "DN=diâmetro interno para os eletrodutos.\n\n"
                           "Exemplos:\n2,5=4;4=4;6=5\n20=15,8;25=19,4;32=25,6"));
        return;
    }
    setup.saveDefaults();

    const QList<CircuitSummary> summaries =
        ElectricalModel::summarize(project.points, project.circuits);
    const QList<WiringConnection> connections =
        DrawingService::wiringConnections(document, project);
    if (connections.isEmpty()) {
        QMessageBox::information(
            parent, name(),
            QStringLiteral("A fiação não contém trechos que possam ser dimensionados."));
        return;
    }

    QList<ConduitSizingResult> results =
        ConduitSizingAnalyzer::analyze(
            project.points,
            summaries,
            connections,
            setup.drawingUnitToMeters(),
            setup.fillLimitPercent(),
            setup.cableDiameterAdjustmentPercent(),
            setup.sharedPathToleranceMeters(),
            cableDiameters,
            conduitDiameters);
    // O alimentador de cada quadro entra na mesma tabela, em duto próprio.
    results += ConduitSizingAnalyzer::analyzeFeeders(
        project.boards, setup.fillLimitPercent(),
        setup.cableDiameterAdjustmentPercent(), cableDiameters, conduitDiameters);

    ConduitSizingResultsDialog resultDialog(
        results, setup.fillLimitPercent(), parent);
    resultDialog.exec();
    if (!resultDialog.exportRequested()) return;

    QString fileName = QFileDialog::getSaveFileName(
        parent,
        QStringLiteral("Exportar dimensionamento de eletrodutos"),
        QDir::home().filePath(
            QStringLiteral("dimensionamento-eletrodutos-electricad.csv")),
        QStringLiteral("Arquivo CSV (*.csv)"));
    if (fileName.isEmpty()) return;
    if (!fileName.endsWith(QStringLiteral(".csv"), Qt::CaseInsensitive)) {
        fileName += QStringLiteral(".csv");
    }

    QSaveFile file(fileName);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        QMessageBox::warning(
            parent,
            name(),
            QStringLiteral("Não foi possível criar o dimensionamento:\n%1")
                .arg(file.errorString()));
        return;
    }
    {
        QTextStream stream(&file);
        stream.setCodec("UTF-8");
        stream << QChar(0xFEFF);
        stream << ConduitSizingAnalyzer::buildCsv(
            results,
            setup.drawingUnitLabel(),
            setup.fillLimitPercent(),
            setup.cableDiameterAdjustmentPercent(),
            setup.sharedPathToleranceMeters(),
            setup.cableDiameterTable(),
            setup.conduitDiameterTable());
    }
    if (!file.commit()) {
        QMessageBox::warning(
            parent,
            name(),
            QStringLiteral("Não foi possível concluir o dimensionamento:\n%1")
                .arg(file.errorString()));
        return;
    }

    QMessageBox::information(
        parent,
        name(),
        QStringLiteral("Dimensionamento de eletrodutos exportado.\n\n%1")
            .arg(QDir::toNativeSeparators(fileName)));
}

void ElectricadPlugin::sizeFeeder(Document_Interface *document,
                                  QWidget *parent)
{
    ElectricalProjectData project = DrawingService::readProject(document);
    if (project.points.isEmpty()) {
        QMessageBox::information(
            parent, name(),
            QStringLiteral("Insira os pontos e suas cargas antes de dimensionar o alimentador."));
        return;
    }

    if (!project.hasBoard) {
        configureBoard(document, parent);
        project = DrawingService::readProject(document);
        if (!project.hasBoard) return;
    }

    DemandSetupDialog demandSetup(parent);
    if (demandSetup.exec() != QDialog::Accepted) return;

    bool breakerTableOk = false;
    const QList<double> breakers = CircuitSizingAnalyzer::parseBreakerTable(
        demandSetup.breakerTable(), &breakerTableOk);
    if (!breakerTableOk) {
        QMessageBox::warning(
            parent,
            name(),
            QStringLiteral("Revise os disjuntores disponíveis. "
                           "Use valores separados por ponto e vírgula.\n\n"
                           "Exemplo: 6;10;16;20;25;32;40;50;63"));
        return;
    }
    demandSetup.saveDefaults();

    FeederSizingSetupDialog setup(project.board.feederLengthMeters, parent);
    if (setup.exec() != QDialog::Accepted) return;

    bool ampacityTableOk = false;
    const QList<AmpacityOption> ampacities =
        CircuitSizingAnalyzer::parseAmpacityTable(
            setup.ampacityTable(), &ampacityTableOk);
    if (!ampacityTableOk) {
        QMessageBox::warning(
            parent,
            name(),
            QStringLiteral("Revise a tabela de capacidade do alimentador. "
                           "Use seção=capacidade separadas por ponto e vírgula.\n\n"
                           "Exemplo: 6=41;10=57;16=76;25=101;35=125"));
        return;
    }
    setup.saveDefaults();

    const QList<CircuitSummary> summaries =
        ElectricalModel::summarize(project.points, project.circuits);
    const DemandAnalysisResult demand = DemandAnalyzer::analyze(
        project.points,
        summaries,
        project.board,
        demandSetup.factors(),
        demandSetup.mainMarginPercent(),
        breakers);

    const FeederSizingResult result = FeederSizingAnalyzer::analyze(
        demand,
        project.board,
        setup.lengthMeters(),
        setup.resistivity(),
        setup.voltageDropLimitPercent(),
        setup.capacityCorrectionFactor(),
        setup.minimumPhaseSectionSquareMm(),
        ampacities,
        breakers);

    FeederSizingResultsDialog resultDialog(result, project.board, parent);
    resultDialog.exec();

    if (resultDialog.applyRequested()) {
        if (!result.suggestionAvailable) return;

        BoardConfig updated = project.board;
        updated.mainBreakerAmps = result.suggestedBreakerAmps;
        updated.feederPhaseSquareMm = result.suggestedPhaseSectionSquareMm;
        updated.feederNeutralSquareMm = result.suggestedNeutralSectionSquareMm;
        updated.feederProtectiveEarthSquareMm =
            result.suggestedProtectiveEarthSectionSquareMm;
        updated.feederLengthMeters = setup.lengthMeters();
        updated.revision = QDateTime::currentMSecsSinceEpoch();
        DrawingService::saveBoardMarker(document, updated);
        refreshDiagramIfPresent(document);
        QMessageBox::information(
            parent,
            name(),
            QStringLiteral("Alimentador do quadro %1 atualizado: disjuntor geral de %2 A, "
                           "fase %3 mm², neutro %4 mm² e PE %5 mm². "
                           "O diagrama existente foi atualizado.")
                .arg(updated.id)
                .arg(result.suggestedBreakerAmps, 0, 'f', 1)
                .arg(result.suggestedPhaseSectionSquareMm, 0, 'f', 2)
                .arg(result.suggestedNeutralSectionSquareMm, 0, 'f', 2)
                .arg(result.suggestedProtectiveEarthSectionSquareMm, 0, 'f', 2));
        return;
    }

    if (!resultDialog.exportRequested()) return;

    QString fileName = QFileDialog::getSaveFileName(
        parent,
        QStringLiteral("Exportar dimensionamento do alimentador"),
        QDir::home().filePath(QStringLiteral("alimentador-electricad.csv")),
        QStringLiteral("Arquivo CSV (*.csv)"));
    if (fileName.isEmpty()) return;
    if (!fileName.endsWith(QStringLiteral(".csv"), Qt::CaseInsensitive)) {
        fileName += QStringLiteral(".csv");
    }

    QSaveFile file(fileName);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        QMessageBox::warning(
            parent,
            name(),
            QStringLiteral("Não foi possível criar a memória do alimentador:\n%1")
                .arg(file.errorString()));
        return;
    }
    {
        QTextStream stream(&file);
        stream.setCodec("UTF-8");
        stream << QChar(0xFEFF);
        stream << FeederSizingAnalyzer::buildCsv(
            result,
            project.board,
            demandSetup.factors(),
            demandSetup.mainMarginPercent(),
            setup.resistivity(),
            setup.voltageDropLimitPercent(),
            setup.capacityCorrectionFactor(),
            setup.minimumPhaseSectionSquareMm(),
            setup.ampacityTable(),
            demandSetup.breakerTable());
    }
    if (!file.commit()) {
        QMessageBox::warning(
            parent,
            name(),
            QStringLiteral("Não foi possível concluir a memória do alimentador:\n%1")
                .arg(file.errorString()));
        return;
    }

    QMessageBox::information(
        parent,
        name(),
        QStringLiteral("Memória do alimentador exportada.\n\n%1")
            .arg(QDir::toNativeSeparators(fileName)));
}

void ElectricadPlugin::checkProtectionDevices(Document_Interface *document,
                                              QWidget *parent)
{
    ElectricalProjectData project = DrawingService::readProject(document);
    if (project.points.isEmpty()) {
        QMessageBox::information(
            parent, name(),
            QStringLiteral("Insira os pontos elétricos antes de verificar o DR e o DPS."));
        return;
    }
    if (!project.hasBoard) {
        configureBoard(document, parent);
        project = DrawingService::readProject(document);
        if (!project.hasBoard) return;
    }

    ProtectionDevicesSetupDialog setup(parent);
    if (setup.exec() != QDialog::Accepted) return;
    setup.saveDefaults();
    const ProtectionRules rules = setup.rules();

    const QList<CircuitSummary> summaries =
        ElectricalModel::summarize(project.points, project.circuits);
    const ProtectionAnalysis analysis = ProtectionDevices::analyze(
        project.points, summaries, project.rooms, project.board, project.boards,
        project.hasBoard, rules);

    ProtectionDevicesResultsDialog results(analysis, parent);
    results.exec();
    if (!results.exportRequested()) return;

    QString fileName = QFileDialog::getSaveFileName(
        parent,
        QStringLiteral("Exportar verificação de DR e DPS"),
        QDir::home().filePath(QStringLiteral("dr-dps-electricad.csv")),
        QStringLiteral("Arquivo CSV (*.csv)"));
    if (fileName.isEmpty()) return;
    if (!fileName.endsWith(QStringLiteral(".csv"), Qt::CaseInsensitive)) {
        fileName += QStringLiteral(".csv");
    }

    QSaveFile file(fileName);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        QMessageBox::warning(
            parent, name(),
            QStringLiteral("Não foi possível criar o relatório:\n%1")
                .arg(file.errorString()));
        return;
    }
    {
        QTextStream stream(&file);
        stream.setCodec("UTF-8");
        stream << QChar(0xFEFF);
        stream << ProtectionDevices::buildCsv(analysis, rules);
    }
    if (!file.commit()) {
        QMessageBox::warning(
            parent, name(),
            QStringLiteral("Não foi possível concluir o relatório:\n%1")
                .arg(file.errorString()));
        return;
    }
    QMessageBox::information(
        parent, name(),
        QStringLiteral("Verificação de DR e DPS exportada.\n\n%1")
            .arg(QDir::toNativeSeparators(fileName)));
}

void ElectricadPlugin::analyzeShortCircuit(Document_Interface *document,
                                           QWidget *parent)
{
    ElectricalProjectData project = DrawingService::readProject(document);
    if (project.points.isEmpty()) {
        QMessageBox::information(
            parent, name(),
            QStringLiteral("Insira os pontos e configure os circuitos antes de "
                           "analisar o curto-circuito."));
        return;
    }
    if (!project.hasBoard) {
        configureBoard(document, parent);
        project = DrawingService::readProject(document);
        if (!project.hasBoard) return;
    }

    ShortCircuitSetupDialog setup(parent);
    if (setup.exec() != QDialog::Accepted) return;
    setup.saveDefaults();

    const QList<CircuitSummary> summaries =
        ElectricalModel::summarize(project.points, project.circuits);
    const QList<WiringConnection> connections = project.hasDiagram
        ? DrawingService::wiringConnections(document, project)
        : QList<WiringConnection>();
    const ShortCircuitAnalysis analysis = ShortCircuit::analyze(
        project.points, summaries, connections, project.board, project.boards,
        project.hasBoard, setup.drawingUnitToMeters(), setup.rules());

    ShortCircuitResultsDialog results(analysis, parent);
    results.exec();
    if (!results.exportRequested()) return;

    QString fileName = QFileDialog::getSaveFileName(
        parent,
        QStringLiteral("Exportar análise de curto-circuito"),
        QDir::home().filePath(QStringLiteral("curto-circuito-electricad.csv")),
        QStringLiteral("Arquivo CSV (*.csv)"));
    if (fileName.isEmpty()) return;
    if (!fileName.endsWith(QStringLiteral(".csv"), Qt::CaseInsensitive)) {
        fileName += QStringLiteral(".csv");
    }

    QSaveFile file(fileName);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        QMessageBox::warning(
            parent, name(),
            QStringLiteral("Não foi possível criar o relatório:\n%1")
                .arg(file.errorString()));
        return;
    }
    {
        QTextStream stream(&file);
        stream.setCodec("UTF-8");
        stream << QChar(0xFEFF);
        stream << ShortCircuit::buildCsv(analysis, setup.rules());
    }
    if (!file.commit()) {
        QMessageBox::warning(
            parent, name(),
            QStringLiteral("Não foi possível concluir o relatório:\n%1")
                .arg(file.errorString()));
        return;
    }
    QMessageBox::information(
        parent, name(),
        QStringLiteral("Análise de curto-circuito exportada.\n\n%1")
            .arg(QDir::toNativeSeparators(fileName)));
}

void ElectricadPlugin::insertSheet(Document_Interface *document,
                                   QWidget *parent)
{
    const ElectricalProjectData project = DrawingService::readProject(document);
    SheetDialog dialog(project.sheet, parent);
    if (dialog.exec() != QDialog::Accepted) return;

    SheetConfig sheet = dialog.sheet();
    QPointF origin;
    if (!document->getPoint(
            &origin,
            QStringLiteral("Indique o canto inferior esquerdo da prancha"))) {
        return;
    }
    sheet.x = origin.x();
    sheet.y = origin.y();
    sheet.placed = true;
    sheet.revision = QDateTime::currentMSecsSinceEpoch();

    const SheetGeometry geometry = SheetLayout::geometry(sheet);
    if (!geometry.valid) {
        QMessageBox::warning(
            parent, name(),
            QStringLiteral("Não foi possível montar a prancha com esses "
                           "parâmetros. Revise o formato, a escala e a unidade "
                           "da planta."));
        return;
    }

    DrawingService::saveSheetMarker(document, sheet);
    DrawingService::drawSheet(document, sheet);

    const SheetFormat format = SheetLayout::formatByName(sheet.formatName);
    QMessageBox::information(
        parent, name(),
        QStringLiteral("Prancha %1 %2 inserida na escala 1:%3.\n"
                       "A folha ocupa %4 x %5 unidades do desenho.\n\n"
                       "Confira se a planta cabe dentro do quadro; o plugin "
                       "não move nem redimensiona o que já está desenhado.")
            .arg(format.name)
            .arg(sheet.landscape ? QStringLiteral("em paisagem")
                                 : QStringLiteral("em retrato"))
            .arg(sheet.scaleDenominator, 0, 'f', 0)
            .arg(geometry.border.width(), 0, 'f', 2)
            .arg(geometry.border.height(), 0, 'f', 2));
}

void ElectricadPlugin::sizeServiceEntrance(Document_Interface *document,
                                           QWidget *parent)
{
    ElectricalProjectData project = DrawingService::readProject(document);
    if (project.points.isEmpty()) {
        QMessageBox::information(
            parent, name(),
            QStringLiteral("Insira os pontos e suas cargas antes de dimensionar a "
                           "entrada de serviço."));
        return;
    }

    if (!project.hasBoard) {
        configureBoard(document, parent);
        project = DrawingService::readProject(document);
        if (!project.hasBoard) return;
    }

    DemandSetupDialog demandSetup(parent);
    if (demandSetup.exec() != QDialog::Accepted) return;

    bool breakerTableOk = false;
    const QList<double> breakers = CircuitSizingAnalyzer::parseBreakerTable(
        demandSetup.breakerTable(), &breakerTableOk);
    if (!breakerTableOk) {
        QMessageBox::warning(
            parent,
            name(),
            QStringLiteral("Revise os disjuntores disponíveis. "
                           "Use valores separados por ponto e vírgula.\n\n"
                           "Exemplo: 6;10;16;20;25;32;40;50;63"));
        return;
    }
    demandSetup.saveDefaults();

    // O diálogo só aceita uma tabela que pode ser lida inteira.
    ServiceEntranceSetupDialog setup(parent);
    if (setup.exec() != QDialog::Accepted) return;
    setup.saveDefaults();
    const QList<ServiceCategory> categories =
        ServiceEntrance::parseCategories(setup.categoryTable());
    const bool exampleTable = ServiceEntrance::isExampleTable(setup.categoryTable());

    const QList<BoardConfig> boards = project.boards.isEmpty()
        ? QList<BoardConfig>{project.board}
        : project.boards;
    const QList<CircuitSummary> summaries =
        ElectricalModel::summarize(project.points, project.circuits);
    const QList<BoardDemandResult> demand = DemandAnalyzer::analyzeHierarchy(
        project.points, summaries, boards, demandSetup.factors(),
        demandSetup.mainMarginPercent(), breakers);

    // A capacidade do alimentador vem do que ficou gravado em Dimensionar
    // alimentador; sem tabela legível, ele fica sem verificar.
    const FeederSizingSetupDialog feederSetup(project.board.feederLengthMeters, parent);
    bool ampacityTableOk = false;
    const QList<AmpacityOption> ampacities =
        CircuitSizingAnalyzer::parseAmpacityTable(
            feederSetup.ampacityTable(), &ampacityTableOk);

    const ServiceEntranceAnalysis analysis = ServiceEntrance::analyze(
        summaries, boards, demand, categories,
        ampacityTableOk ? ampacities : QList<AmpacityOption>(),
        feederSetup.capacityCorrectionFactor());

    ServiceEntranceResultsDialog resultDialog(
        analysis, setup.utility(), exampleTable, parent);
    resultDialog.exec();
    if (!resultDialog.exportRequested()) return;

    QString fileName = QFileDialog::getSaveFileName(
        parent,
        QStringLiteral("Exportar entrada de serviço"),
        QDir::home().filePath(QStringLiteral("entrada-de-servico-electricad.csv")),
        QStringLiteral("Arquivo CSV (*.csv)"));
    if (fileName.isEmpty()) return;
    if (!fileName.endsWith(QStringLiteral(".csv"), Qt::CaseInsensitive)) {
        fileName += QStringLiteral(".csv");
    }

    QSaveFile file(fileName);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        QMessageBox::warning(
            parent,
            name(),
            QStringLiteral("Não foi possível criar a memória da entrada de serviço:\n%1")
                .arg(file.errorString()));
        return;
    }
    {
        QTextStream stream(&file);
        stream.setCodec("UTF-8");
        stream << QChar(0xFEFF);
        stream << ServiceEntrance::buildCsv(
            analysis, categories, setup.utility(), exampleTable);
    }
    if (!file.commit()) {
        QMessageBox::warning(
            parent,
            name(),
            QStringLiteral("Não foi possível concluir a memória da entrada de serviço:\n%1")
                .arg(file.errorString()));
        return;
    }
    QMessageBox::information(
        parent,
        name(),
        QStringLiteral("Memória da entrada de serviço exportada.\n\n%1")
            .arg(QDir::toNativeSeparators(fileName)));
}

void ElectricadPlugin::generateMemorial(Document_Interface *document,
                                        QWidget *parent)
{
    const ElectricalProjectData project = DrawingService::readProject(document);
    if (project.points.isEmpty()) {
        QMessageBox::information(
            parent, name(),
            QStringLiteral("Insira os pontos elétricos antes de gerar o memorial."));
        return;
    }

    MemorialDialog dialog(project.sheet.titleBlock, parent);
    if (dialog.exec() != QDialog::Accepted) return;
    dialog.saveDefaults();

    // Cada análise roda com os últimos parâmetros gravados nela. Os
    // diálogos de configuração são construídos sem serem exibidos só para
    // ler esses valores, exatamente como apareceriam ao abrir.
    MemorialInputs inputs;
    inputs.points = project.points;
    inputs.circuits = ElectricalModel::summarize(project.points, project.circuits);
    inputs.boards = project.boards.isEmpty() && project.hasBoard
        ? QList<BoardConfig>{project.board}
        : project.boards;
    inputs.hasWiringPlan = project.hasDiagram;
    const QList<WiringConnection> connections = project.hasDiagram
        ? DrawingService::wiringConnections(document, project)
        : QList<WiringConnection>();

    RoomRequirementsSetupDialog roomSetup(project.points, project.rooms, parent);
    inputs.roomRules = roomSetup.rules();
    inputs.rooms = RoomRequirementsAnalyzer::analyze(
        project.points, roomSetup.roomConfigs(), inputs.roomRules);

    DemandSetupDialog demandSetup(parent);
    bool demandBreakersOk = false;
    const QList<double> demandBreakers = CircuitSizingAnalyzer::parseBreakerTable(
        demandSetup.breakerTable(), &demandBreakersOk);
    inputs.demandFactors = demandSetup.factors();
    inputs.demandMarginPercent = demandSetup.mainMarginPercent();
    if (!demandBreakersOk) {
        inputs.skippedAnalyses << QStringLiteral(
            "Demanda e alimentadores não incluídos: revise a tabela de "
            "disjuntores em Calcular demanda do quadro.");
    } else if (!inputs.boards.isEmpty()) {
        inputs.demand = DemandAnalyzer::analyzeHierarchy(
            project.points, inputs.circuits, inputs.boards,
            inputs.demandFactors, inputs.demandMarginPercent, demandBreakers);
        inputs.demandAvailable = true;
    }

    FeederSizingSetupDialog feederSetup(project.board.feederLengthMeters, parent);
    bool feederTableOk = false;
    const QList<AmpacityOption> feederAmpacities =
        CircuitSizingAnalyzer::parseAmpacityTable(
            feederSetup.ampacityTable(), &feederTableOk);
    if (!feederTableOk) {
        inputs.skippedAnalyses << QStringLiteral(
            "Alimentadores não verificados: revise a tabela de capacidade em "
            "Dimensionar alimentador.");
    } else if (inputs.demandAvailable) {
        inputs.feeders = FeederSizingAnalyzer::analyzeHierarchy(
            inputs.demand, inputs.boards,
            feederSetup.resistivity(),
            feederSetup.voltageDropLimitPercent(),
            feederSetup.capacityCorrectionFactor(),
            feederSetup.minimumPhaseSectionSquareMm(),
            feederAmpacities, demandBreakers);
        inputs.feedersAvailable = true;
    }

    // A entrada de serviço sai da mesma demanda; a capacidade do
    // alimentador do quadro de origem, da tabela acima.
    ServiceEntranceSetupDialog entranceSetup(parent);
    bool categoriesOk = false;
    const QList<ServiceCategory> categories = ServiceEntrance::parseCategories(
        entranceSetup.categoryTable(), &categoriesOk);
    inputs.entranceExampleTable =
        ServiceEntrance::isExampleTable(entranceSetup.categoryTable());
    if (!categoriesOk) {
        inputs.skippedAnalyses << QStringLiteral(
            "Entrada de serviço não verificada: revise a tabela de categorias em "
            "Dimensionar entrada de serviço.");
    } else if (inputs.demandAvailable) {
        inputs.entrance = ServiceEntrance::analyze(
            inputs.circuits, inputs.boards, inputs.demand, categories,
            feederTableOk ? feederAmpacities : QList<AmpacityOption>(),
            feederSetup.capacityCorrectionFactor());
        inputs.entranceAvailable = true;
    }

    CircuitSizingSetupDialog sizingSetup(project.hasDiagram, parent);
    QString sizingError;
    inputs.sizingAvailable = computeCircuitSizing(
        project, inputs.circuits, connections, sizingSetup,
        &inputs.sizing, &sizingError);
    if (!inputs.sizingAvailable) {
        inputs.skippedAnalyses << QStringLiteral(
            "Dimensionamento não incluído: revise as tabelas em Dimensionar circuitos.");
    }
    inputs.ambientCelsius = sizingSetup.ambientCelsius();
    inputs.minimumLightingSectionSquareMm =
        sizingSetup.minimumLightingSectionSquareMm();
    inputs.minimumOtherSectionSquareMm = sizingSetup.minimumOtherSectionSquareMm();

    VoltageDropSetupDialog voltageSetup(parent);
    inputs.resistivityOhmSquareMmPerMeter = voltageSetup.resistivity();
    inputs.reactanceOhmPerMeter = voltageSetup.reactanceOhmPerMeter();
    inputs.voltageDropLimitPercent = voltageSetup.limitPercent();
    if (project.hasDiagram) {
        inputs.voltageDrop = VoltageDropAnalyzer::analyze(
            project.points, inputs.circuits, connections,
            voltageSetup.drawingUnitToMeters(),
            inputs.resistivityOhmSquareMmPerMeter,
            inputs.reactanceOhmPerMeter,
            inputs.voltageDropLimitPercent,
            project.board, project.boards);
    }

    ProtectionDevicesSetupDialog protectionSetup(parent);
    inputs.protectionRules = protectionSetup.rules();
    ShortCircuitSetupDialog shortCircuitSetup(parent);
    inputs.shortCircuitRules = shortCircuitSetup.rules();
    if (project.hasBoard) {
        inputs.protection = ProtectionDevices::analyze(
            project.points, inputs.circuits, project.rooms, project.board,
            project.boards, project.hasBoard, inputs.protectionRules);
        inputs.shortCircuit = ShortCircuit::analyze(
            project.points, inputs.circuits, connections, project.board,
            project.boards, project.hasBoard,
            shortCircuitSetup.drawingUnitToMeters(), inputs.shortCircuitRules);
    }

    ConduitSizingSetupDialog conduitSetup(parent);
    inputs.conduitFillLimitPercent = conduitSetup.fillLimitPercent();
    if (!connections.isEmpty()) {
        bool conduitTablesOk = false;
        inputs.conduits = computeConduitSizing(
            project, inputs.circuits, connections, conduitSetup,
            &conduitTablesOk);
        inputs.conduitsAvailable = conduitTablesOk;
        if (!conduitTablesOk) {
            inputs.skippedAnalyses << QStringLiteral(
                "Eletrodutos não verificados: revise as tabelas em Dimensionar eletrodutos.");
        }
    }

    // A relação de materiais leva os diâmetros do dimensionamento acima.
    MaterialEstimateDialog materialSetup(project.hasDiagram, parent);
    inputs.materialReservePercent = materialSetup.reservePercent();
    inputs.materials = MaterialEstimator::estimate(
        project.points, inputs.circuits, connections, inputs.boards,
        project.hasDiagram,
        materialSetup.drawingUnitToMeters(),
        materialSetup.reservePercent(),
        MaterialEstimator::parseVerticalRuns(materialSetup.verticalRunTable()),
        inputs.conduits,
        conduitSetup.sharedPathToleranceMeters());

    inputs.validation = ProjectValidator::validate(
        project.points, project.circuits, project.routes, project.board,
        project.diagram, project.hasBoard, project.hasDiagram, project.boards);

    const MemorialInfo info = dialog.info();
    const MemorialDocument memorial = Memorial::build(info, inputs);

    QString selectedFilter;
    QString fileName = QFileDialog::getSaveFileName(
        parent,
        QStringLiteral("Salvar memorial descritivo"),
        QDir::home().filePath(QStringLiteral("memorial-descritivo.odt")),
        QStringLiteral("Documento ODT (*.odt);;Página HTML (*.html)"),
        &selectedFilter);
    if (fileName.isEmpty()) return;
    bool html = fileName.endsWith(QStringLiteral(".html"), Qt::CaseInsensitive) ||
                fileName.endsWith(QStringLiteral(".htm"), Qt::CaseInsensitive);
    if (!html && !fileName.endsWith(QStringLiteral(".odt"), Qt::CaseInsensitive)) {
        html = selectedFilter.contains(QStringLiteral("html"), Qt::CaseInsensitive);
        fileName += html ? QStringLiteral(".html") : QStringLiteral(".odt");
    }

    // Rodapé do ODT, ao lado da numeração das páginas.
    const QString footer = info.project.isEmpty()
        ? QStringLiteral("Memorial descritivo")
        : QStringLiteral("Memorial descritivo — %1").arg(info.project);
    const QByteArray content = html ? Memorial::toHtml(memorial).toUtf8()
                                    : OdtWriter::write(memorial, footer);
    QSaveFile file(fileName);
    const bool written = file.open(QIODevice::WriteOnly) &&
                         file.write(content) == content.size() &&
                         file.commit();
    if (!written) {
        QMessageBox::warning(
            parent, name(),
            QStringLiteral("Não foi possível salvar o memorial:\n%1\n\n"
                           "Se o arquivo estiver aberto em outro programa, "
                           "feche-o e tente de novo.")
                .arg(file.errorString()));
        return;
    }

    QMessageBox::information(
        parent, name(),
        QStringLiteral("Memorial criado com %1 seções e %2 pendência(s) listada(s) "
                       "para resolver antes da entrega.\n\n%3")
            .arg(memorial.sections.size())
            .arg(memorial.pendingCount)
            .arg(QDir::toNativeSeparators(fileName)));
}

void ElectricadPlugin::checkProject(Document_Interface *document,
                                     QWidget *parent)
{
    const ElectricalProjectData project = DrawingService::readProject(document);
    const ProjectValidationResult validation = ProjectValidator::validate(
        project.points,
        project.circuits,
        project.routes,
        project.board,
        project.diagram,
        project.hasBoard,
        project.hasDiagram,
        project.boards);
    ProjectCheckDialog dialog(validation, parent);
    dialog.exec();
}

void ElectricadPlugin::generateDiagram(Document_Interface *document, QWidget *parent)
{
    const ElectricalProjectData project = DrawingService::readProject(document);
    if (project.points.isEmpty()) {
        QMessageBox::information(parent,
                                 name(),
                                 QStringLiteral("Insira ao menos um ponto elétrico antes de gerar a fiação."));
        return;
    }

    WallRoutingDialog routingDialog(DrawingService::readWallLayers(document),
                                    project.diagram.walls, parent);
    if (routingDialog.exec() != QDialog::Accepted) return;
    const WallRoutingRules wallRules = routingDialog.rules();
    int wallCount = 0;
    if (!wallRules.layer.isEmpty()) {
        const QList<WallSegment> faces = DrawingService::readWallSegments(document, wallRules.layer);
        const WallRoutingRules effective = WallRouting::resolvedRules(faces, wallRules);
        wallCount = WallRouting::centerlines(faces,
            effective.maximumThicknessMeters / effective.drawingUnitToMeters,
            effective.minimumThicknessMeters / effective.drawingUnitToMeters).size();
        if (faces.size() > 1200 || wallCount > 600) {
            QMessageBox::warning(parent, name(), QStringLiteral(
                "A camada excede o limite desta versão (1200 segmentos ou 600 eixos). "
                "Separe as paredes da área de trabalho em uma camada menor."));
            return;
        }
        if (wallCount == 0 && !wallRules.allowCeiling) {
            QMessageBox::warning(parent, name(), QStringLiteral(
                "Nenhuma parede reconhecida na camada %1. Confira a unidade, as espessuras "
                "e se as duas faces são linhas ou polilinhas retas fora de blocos. "
                "A fiação existente foi preservada.").arg(wallRules.layer));
            return;
        }
    }
    const QList<CircuitSummary> summaries = ElectricalModel::summarize(project.points,
                                                                       project.circuits);
    // Com mais de um quadro, cada um recebe a sua posição na planta. O
    // primeiro serve também de origem do marcador de diagrama, para os
    // projetos e comandos que ainda esperam um par de coordenadas.
    QPointF origin;
    QList<BoardConfig> placedBoards;
    if (!project.boards.isEmpty()) {
        const qint64 baseRevision = QDateTime::currentMSecsSinceEpoch();
        for (const BoardConfig &candidate : project.boards) {
            QPointF where;
            const QString prompt = project.boards.size() > 1
                ? QStringLiteral("Indique a posição do quadro %1")
                      .arg(candidate.id)
                : QStringLiteral(
                      "Indique a posição do quadro de distribuição (QD)");
            if (!document->getPoint(&where, prompt)) {
                // Nenhuma posição é persistida enquanto todos os quadros
                // não tiverem sido indicados. Esc cancela a operação inteira.
                return;
            }
            BoardConfig updated = candidate;
            updated.planPlaced = true;
            updated.planX = where.x();
            updated.planY = where.y();
            updated.revision = baseRevision + placedBoards.size();
            placedBoards.append(updated);
            if (placedBoards.size() == 1) origin = where;
        }
        for (const BoardConfig &updated : placedBoards) {
            DrawingService::saveBoardMarker(document, updated);
        }
    } else if (!document->getPoint(
                   &origin,
                   QStringLiteral("Indique a posição do quadro de distribuição (QD)"))) {
        return;
    }

    DiagramConfig diagram = project.diagram;
    diagram.walls = wallRules;
    diagram.x = origin.x();
    diagram.y = origin.y();
    diagram.unit = savedSymbolSize();
    diagram.revision = QDateTime::currentMSecsSinceEpoch();
    DrawingService::saveDiagramMarker(document, diagram);
    // Relê o projeto com as posições recém-gravadas: a fiação e o unifilar,
    // que mostra o alimentador medido na planta, saem do mesmo projeto que
    // as análises vão ler depois.
    refreshDiagramIfPresent(document);

    int missing = 0;
    for (const CircuitSummary &summary : summaries) {
        if (!summary.configured) ++missing;
    }

    QString message = QStringLiteral("Fiação gerada na planta com %1 circuito(s) e %2 ponto(s).")
                          .arg(summaries.size())
                          .arg(project.points.size());
    if (!wallRules.layer.isEmpty() || wallRules.allowCeiling) {
        int routed = 0;
        int ceiling = 0;
        int mixed = 0;
        int pending = 0;
        QStringList pendingCircuits;
        const auto connections = DrawingService::wiringConnections(
            document, DrawingService::readProject(document));
        for (const WiringConnection &edge : connections) {
            if (edge.ceilingSegments.contains(true)) {
                if (edge.ceilingSegments.contains(false)) ++mixed;
                else ++ceiling;
            } else if (edge.wallRouted) ++routed;
            if (!edge.wallWarning.isEmpty()) {
                ++pending;
                if (!pendingCircuits.contains(edge.circuit)) pendingCircuits.append(edge.circuit);
            }
        }
        message += QStringLiteral("\n\nParedes: %1 eixos reconhecidos em %2; %3 ligações seguindo paredes.")
            .arg(wallCount).arg(wallRules.layer.isEmpty() ? QStringLiteral("sem camada") : wallRules.layer).arg(routed);
        if (wallRules.allowCeiling) message += QStringLiteral(
            "\n%1 ligações pelo teto; %2 combinando parede e teto.\n"
            "Teto: linha tracejada. SOBE/DESCE: mudança de plano. Confira a estrutura e os desníveis; "
            "o cálculo escolhe o percurso em planta e não verifica vigas nem a laje.").arg(ceiling).arg(mixed);
        if (pending > 0) message += QStringLiteral(
            "\n%1 ligações com REVISAR PAREDES (%2): sem caminho contínuo ou pontos afastados. "
            "Esses trechos mantêm o traçado esquemático; corrija com Traçar eletroduto antes "
            "de usar seus comprimentos como definitivos.").arg(pending).arg(pendingCircuits.join(QStringLiteral(", ")));
        message += QStringLiteral("\nPontos de piso e percursos manuais mantêm seus critérios próprios.");
    }
    if (missing > 0) {
        message += QStringLiteral("\n%1 circuito(s) ainda precisam ser configurados.").arg(missing);
    }
    const QList<ProjectIssue> commandIssues =
        ProjectValidator::validateCommandGroups(project.points);
    if (!commandIssues.isEmpty()) {
        QStringList warnings;
        for (const ProjectIssue &issue : commandIssues) {
            warnings.append(projectIssueMessage(issue));
        }
        message += QStringLiteral(
            "\n\nTraçado pendente nos comandos abaixo:\n• ") +
            warnings.join(QStringLiteral("\n• "));
    }
    QMessageBox::information(parent, name(), message);
}

void ElectricadPlugin::refreshDiagramIfPresent(Document_Interface *document)
{
    const ElectricalProjectData project = DrawingService::readProject(document);
    const QList<CircuitSummary> summaries =
        ElectricalModel::summarize(project.points, project.circuits);

    if (project.hasDiagram) {
        if (project.points.isEmpty()) {
            DrawingService::clearDiagram(document);
        } else {
            DrawingService::drawWiringPlan(document, project);
        }
    }

    if (project.hasLegend) {
        if (project.points.isEmpty()) {
            DrawingService::clearLegend(document);
        } else {
            DrawingService::drawLegend(
                document,
                project.points,
                QPointF(project.legend.x, project.legend.y),
                project.legend.unit);
        }
    }

    if (project.hasBoard) {
        DrawingService::drawAllPanels(document, project.boards, summaries);
    }
    document->updateView();
}


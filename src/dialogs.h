#ifndef ELECTRICAD_DIALOGS_H
#define ELECTRICAD_DIALOGS_H

#include "circuit_planner.h"
#include "circuit_sizing.h"
#include "conduit_sizing.h"
#include "correction_factors.h"
#include "demand_analyzer.h"
#include "electrical_model.h"
#include "feeder_sizing.h"
#include "material_estimator.h"
#include "memorial.h"
#include "protection_devices.h"
#include "short_circuit.h"
#include "project_validator.h"
#include "room_containment.h"
#include "room_detector.h"
#include "room_geometry.h"
#include "room_requirements.h"
#include "room_annotations.h"
#include "service_entrance.h"
#include "voltage_drop.h"

#include <QDialog>
#include <QSet>
#include <QStringList>

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QSpinBox;
class QTableWidget;

class PointDialog final : public QDialog
{
public:
    PointDialog(const QList<CircuitConfig> &circuits,
                const QStringList &circuitIds,
                QWidget *parent = nullptr);

    QString pointType() const;
    QString symbolVariant() const;
    QString circuitId() const;
    QString description() const;
    QString room() const;
    QString controlGroup() const;
    double powerWatts() const;
    QString powerUnit() const;
    double symbolSize() const;

    void saveDefaults() const;
    void setPointType(const QString &type);
    void setPoint(const ElectricalPoint &point);

private:
    void updateTypeFields();
    void updateControlGroupHint();
    void updateCircuitSummary();

    QList<CircuitConfig> m_circuits;
    QStringList m_existingCircuitIds;
    QComboBox *m_type {nullptr};
    QComboBox *m_variant {nullptr};
    QComboBox *m_circuit {nullptr};
    QLabel *m_circuitSummary {nullptr};
    QLineEdit *m_description {nullptr};
    QLineEdit *m_room {nullptr};
    QLineEdit *m_controlGroup {nullptr};
    QDoubleSpinBox *m_power {nullptr};
    QDoubleSpinBox *m_symbolSize {nullptr};
    double m_previousPower {100.0};
};

class CircuitDialog final : public QDialog
{
public:
    CircuitDialog(const QList<CircuitConfig> &circuits,
                  const QStringList &circuitIds,
                  const QString &initialCircuit = QString(),
                  QWidget *parent = nullptr);

    CircuitConfig circuit() const;
    void saveDefaults() const;

private:
    void loadCircuit(const QString &id);
    void updateConductorPreview();
    void updateNeutralAvailability();

    QList<CircuitConfig> m_circuits;
    QStringList m_existingCircuitIds;
    QComboBox *m_id {nullptr};
    QLineEdit *m_description {nullptr};
    QComboBox *m_voltage {nullptr};
    QComboBox *m_phases {nullptr};
    QDoubleSpinBox *m_powerFactor {nullptr};
    QDoubleSpinBox *m_efficiency {nullptr};
    QCheckBox *m_automaticConductors {nullptr};
    QCheckBox *m_neutralRequired {nullptr};
    QCheckBox *m_protectiveEarth {nullptr};
    QDoubleSpinBox *m_breaker {nullptr};
    QDoubleSpinBox *m_cable {nullptr};
    QLineEdit *m_conductors {nullptr};
    QLabel *m_conductorPreview {nullptr};
    bool m_loading {false};
};

class BoardDialog final : public QDialog
{
public:
    BoardDialog(const BoardConfig &board,
                const QList<BoardConfig> &boards,
                bool hasExistingBoard,
                QWidget *parent = nullptr);

    BoardConfig board() const;

private:
    void loadBoard(const QString &id);
    void updateNeutralAvailability();
    void updateRcdFields();
    void selectFeederLengthSource(double planUnitToMeters);
    void updateFeederLengthSource();

    BoardConfig m_original;
    QList<BoardConfig> m_boards;
    bool m_loading {false};
    QComboBox *m_id {nullptr};
    QComboBox *m_supplier {nullptr};
    QLineEdit *m_description {nullptr};
    QComboBox *m_voltage {nullptr};
    QComboBox *m_phases {nullptr};
    QCheckBox *m_neutralRequired {nullptr};
    QCheckBox *m_protectiveEarth {nullptr};
    QDoubleSpinBox *m_feederPhase {nullptr};
    QDoubleSpinBox *m_feederNeutral {nullptr};
    QDoubleSpinBox *m_feederProtectiveEarth {nullptr};
    QComboBox *m_feederLengthSource {nullptr};
    QDoubleSpinBox *m_feederVertical {nullptr};
    QDoubleSpinBox *m_feederLength {nullptr};
    QDoubleSpinBox *m_mainBreaker {nullptr};
    QCheckBox *m_hasRcd {nullptr};
    QDoubleSpinBox *m_rcdAmps {nullptr};
    QDoubleSpinBox *m_rcdSensitivity {nullptr};
    QCheckBox *m_hasSpd {nullptr};
    QLabel *m_conductorPreview {nullptr};
};

class ProjectCheckDialog final : public QDialog
{
public:
    explicit ProjectCheckDialog(const ProjectValidationResult &validation,
                                QWidget *parent = nullptr);
};

class VoltageDropSetupDialog final : public QDialog
{
public:
    explicit VoltageDropSetupDialog(QWidget *parent = nullptr);

    double drawingUnitToMeters() const;
    QString drawingUnitLabel() const;
    double resistivity() const;
    double reactanceOhmPerMeter() const;
    double limitPercent() const;
    void saveDefaults() const;

private:
    QComboBox *m_drawingUnit {nullptr};
    QDoubleSpinBox *m_resistivity {nullptr};
    QDoubleSpinBox *m_reactance {nullptr};
    QDoubleSpinBox *m_limitPercent {nullptr};
};

class VoltageDropResultsDialog final : public QDialog
{
public:
    VoltageDropResultsDialog(const QList<VoltageDropResult> &results,
                             double limitPercent,
                             QWidget *parent = nullptr);

    bool exportRequested() const;

private:
    bool m_exportRequested {false};
};

class DemandSetupDialog final : public QDialog
{
public:
    explicit DemandSetupDialog(QWidget *parent = nullptr);

    DemandFactors factors() const;
    double mainMarginPercent() const;
    QString breakerTable() const;
    void saveDefaults() const;

private:
    QDoubleSpinBox *m_lighting {nullptr};
    QDoubleSpinBox *m_generalOutlets {nullptr};
    QDoubleSpinBox *m_showers {nullptr};
    QDoubleSpinBox *m_airConditioning {nullptr};
    QDoubleSpinBox *m_motors {nullptr};
    QDoubleSpinBox *m_otherEquipment {nullptr};
    QDoubleSpinBox *m_mainMargin {nullptr};
    QLineEdit *m_breakers {nullptr};
};

class DemandResultsDialog final : public QDialog
{
public:
    explicit DemandResultsDialog(const DemandAnalysisResult &result,
                                 QWidget *parent = nullptr);

    bool exportRequested() const;
    bool applyRequested() const;

private:
    bool m_exportRequested {false};
    bool m_applyRequested {false};
};

class FeederSizingSetupDialog final : public QDialog
{
public:
    explicit FeederSizingSetupDialog(double storedLengthMeters,
                                     QWidget *parent = nullptr);

    double lengthMeters() const;
    double resistivity() const;
    double voltageDropLimitPercent() const;
    double capacityCorrectionFactor() const;
    double minimumPhaseSectionSquareMm() const;
    QString ampacityTable() const;
    void saveDefaults() const;

private:
    QDoubleSpinBox *m_length {nullptr};
    QDoubleSpinBox *m_resistivity {nullptr};
    QDoubleSpinBox *m_voltageDropLimit {nullptr};
    QDoubleSpinBox *m_capacityCorrection {nullptr};
    QDoubleSpinBox *m_minimumPhaseSection {nullptr};
    QLineEdit *m_ampacities {nullptr};
};

class FeederSizingResultsDialog final : public QDialog
{
public:
    FeederSizingResultsDialog(const FeederSizingResult &result,
                              const BoardConfig &board,
                              QWidget *parent = nullptr);

    bool exportRequested() const;
    bool applyRequested() const;

private:
    bool m_exportRequested {false};
    bool m_applyRequested {false};
};

// Concessionária e tabela de categorias da entrada de serviço. A tabela
// só é aceita quando pode ser lida inteira.
class ServiceEntranceSetupDialog final : public QDialog
{
public:
    explicit ServiceEntranceSetupDialog(QWidget *parent = nullptr);

    QString utility() const;
    QString categoryTable() const;
    void saveDefaults() const;

protected:
    void accept() override;

private:
    void updateExampleWarning();

    QLineEdit *m_utility {nullptr};
    QPlainTextEdit *m_categories {nullptr};
    QLabel *m_exampleWarning {nullptr};
};

class ServiceEntranceResultsDialog final : public QDialog
{
public:
    ServiceEntranceResultsDialog(const ServiceEntranceAnalysis &analysis,
                                 const QString &utility,
                                 bool exampleTable,
                                 QWidget *parent = nullptr);

    bool exportRequested() const;

private:
    bool m_exportRequested {false};
};




class SheetDialog final : public QDialog
{
public:
    explicit SheetDialog(const SheetConfig &sheet, QWidget *parent = nullptr);

    SheetConfig sheet() const;

private:
    SheetConfig m_original;
    QComboBox *m_format {nullptr};
    QComboBox *m_orientation {nullptr};
    QComboBox *m_scale {nullptr};
    QComboBox *m_drawingUnit {nullptr};
    QLineEdit *m_project {nullptr};
    QLineEdit *m_client {nullptr};
    QLineEdit *m_title {nullptr};
    QLineEdit *m_author {nullptr};
    QLineEdit *m_responsible {nullptr};
    QLineEdit *m_registration {nullptr};
    QLineEdit *m_number {nullptr};
    QLineEdit *m_revision {nullptr};
    QLineEdit *m_date {nullptr};
    QLineEdit *m_notes {nullptr};
};

// Dados da obra e especificações que o desenho não guarda. O carimbo da
// prancha, quando preenchido, tem precedência sobre os últimos valores
// usados.
class MemorialDialog final : public QDialog
{
public:
    explicit MemorialDialog(const SheetTitleBlock &titleBlock,
                            QWidget *parent = nullptr);

    MemorialInfo info() const;
    void saveDefaults() const;

private:
    QLineEdit *m_project {nullptr};
    QLineEdit *m_client {nullptr};
    QLineEdit *m_address {nullptr};
    QLineEdit *m_responsible {nullptr};
    QLineEdit *m_registration {nullptr};
    QLineEdit *m_date {nullptr};
    QLineEdit *m_utility {nullptr};
    QComboBox *m_earthing {nullptr};
    QLineEdit *m_conductors {nullptr};
    QLineEdit *m_conduits {nullptr};
    QPlainTextEdit *m_notes {nullptr};
};

class ShortCircuitSetupDialog final : public QDialog
{
public:
    explicit ShortCircuitSetupDialog(QWidget *parent = nullptr);

    double drawingUnitToMeters() const;
    QString drawingUnitLabel() const;
    ShortCircuitRules rules() const;
    void saveDefaults() const;

private:
    QComboBox *m_drawingUnit {nullptr};
    QDoubleSpinBox *m_presumed {nullptr};
    QDoubleSpinBox *m_breakingCapacity {nullptr};
    QDoubleSpinBox *m_magneticMultiple {nullptr};
    QDoubleSpinBox *m_mainMultiple {nullptr};
    QDoubleSpinBox *m_minimumRatio {nullptr};
    QDoubleSpinBox *m_clearingTime {nullptr};
    QDoubleSpinBox *m_thermalK {nullptr};
    QDoubleSpinBox *m_maximumFactor {nullptr};
    QDoubleSpinBox *m_minimumFactor {nullptr};
    QDoubleSpinBox *m_hotFactor {nullptr};
    QDoubleSpinBox *m_resistivity {nullptr};
    QDoubleSpinBox *m_reactance {nullptr};
};

class ShortCircuitResultsDialog final : public QDialog
{
public:
    explicit ShortCircuitResultsDialog(const ShortCircuitAnalysis &analysis,
                                       QWidget *parent = nullptr);

    bool exportRequested() const;

private:
    bool m_exportRequested {false};
};
class ProtectionDevicesSetupDialog final : public QDialog
{
public:
    explicit ProtectionDevicesSetupDialog(QWidget *parent = nullptr);

    ProtectionRules rules() const;
    void saveDefaults() const;

private:
    QLineEdit *m_categories {nullptr};
    QLineEdit *m_variants {nullptr};
    QDoubleSpinBox *m_sensitivity {nullptr};
    QCheckBox *m_overhead {nullptr};
    QCheckBox *m_lightningProtection {nullptr};
};

class ProtectionDevicesResultsDialog final : public QDialog
{
public:
    explicit ProtectionDevicesResultsDialog(const ProtectionAnalysis &analysis,
                                            QWidget *parent = nullptr);

    bool exportRequested() const;

private:
    bool m_exportRequested {false};
};
class CircuitSizingSetupDialog final : public QDialog
{
public:
    explicit CircuitSizingSetupDialog(bool hasWiringPlan,
                                      QWidget *parent = nullptr);

    double drawingUnitToMeters() const;
    QString drawingUnitLabel() const;
    double resistivity() const;
    double voltageDropLimitPercent() const;
    double capacityCorrectionFactor() const;
    double ambientCelsius() const;
    QString temperatureTable() const;
    QString groupingTable() const;
    bool deriveGroupingFromDrawing() const;
    double designMarginPercent() const;
    double minimumLightingSectionSquareMm() const;
    double minimumOtherSectionSquareMm() const;
    QString ampacityTable() const;
    QString breakerTable() const;
    void saveDefaults() const;

private:
    QComboBox *m_drawingUnit {nullptr};
    QDoubleSpinBox *m_resistivity {nullptr};
    QDoubleSpinBox *m_voltageDropLimit {nullptr};
    QDoubleSpinBox *m_capacityCorrection {nullptr};
    QDoubleSpinBox *m_ambient {nullptr};
    QLineEdit *m_temperatureFactors {nullptr};
    QLineEdit *m_groupingFactors {nullptr};
    QCheckBox *m_deriveGrouping {nullptr};
    QDoubleSpinBox *m_designMargin {nullptr};
    QDoubleSpinBox *m_minimumLighting {nullptr};
    QDoubleSpinBox *m_minimumOther {nullptr};
    QLineEdit *m_ampacities {nullptr};
    QLineEdit *m_breakers {nullptr};
};

class CircuitSizingResultsDialog final : public QDialog
{
public:
    CircuitSizingResultsDialog(const QList<CircuitSizingResult> &results,
                               QWidget *parent = nullptr);

    bool exportRequested() const;
    bool applyRequested() const;

private:
    bool m_exportRequested {false};
    bool m_applyRequested {false};
};

class ConduitSizingSetupDialog final : public QDialog
{
public:
    explicit ConduitSizingSetupDialog(QWidget *parent = nullptr);

    double drawingUnitToMeters() const;
    QString drawingUnitLabel() const;
    double fillLimitPercent() const;
    double cableDiameterAdjustmentPercent() const;
    double sharedPathToleranceMeters() const;
    QString cableDiameterTable() const;
    QString conduitDiameterTable() const;
    void saveDefaults() const;

private:
    QComboBox *m_drawingUnit {nullptr};
    QDoubleSpinBox *m_fillLimit {nullptr};
    QDoubleSpinBox *m_cableAdjustment {nullptr};
    QDoubleSpinBox *m_sharedTolerance {nullptr};
    QLineEdit *m_cableDiameters {nullptr};
    QLineEdit *m_conduitDiameters {nullptr};
};

class ConduitSizingResultsDialog final : public QDialog
{
public:
    ConduitSizingResultsDialog(const QList<ConduitSizingResult> &results,
                               double fillLimitPercent,
                               QWidget *parent = nullptr);

    bool exportRequested() const;

private:
    bool m_exportRequested {false};
};

class RoomRequirementsSetupDialog final : public QDialog
{
public:
    RoomRequirementsSetupDialog(const QList<ElectricalPoint> &points,
                                const QList<RoomConfig> &rooms,
                                QWidget *parent = nullptr);

    QList<RoomConfig> roomConfigs() const;
    RoomRequirementRules rules() const;
    void saveDefaults() const;

private:
    QTableWidget *m_rooms {nullptr};
    QDoubleSpinBox *m_smallRoomArea {nullptr};
    QDoubleSpinBox *m_generalOutletSpacing {nullptr};
    QDoubleSpinBox *m_serviceOutletSpacing {nullptr};
    QDoubleSpinBox *m_lightingBaseArea {nullptr};
    QDoubleSpinBox *m_lightingAdditionalArea {nullptr};
};

class RoomRequirementsResultsDialog final : public QDialog
{
public:
    explicit RoomRequirementsResultsDialog(
        const RoomRequirementsAnalysis &analysis,
        QWidget *parent = nullptr);

    bool exportRequested() const;

private:
    bool m_exportRequested {false};
};
class RoomAnnotationSetupDialog final : public QDialog
{
public:
    explicit RoomAnnotationSetupDialog(double drawingUnitToMeters,
                                       QWidget *parent = nullptr);

    double textHeight() const;
    bool includePerimeter() const;
    void saveDefaults() const;

private:
    double m_drawingUnitToMeters {1.0};
    QDoubleSpinBox *m_textHeight {nullptr};
    QCheckBox *m_includePerimeter {nullptr};
};
class RoomMeasurementSetupDialog final : public QDialog
{
public:
    explicit RoomMeasurementSetupDialog(
        const QList<DrawingPolyline> &polylines,
        const QStringList &wallLayers,
        QWidget *parent = nullptr);

    RoomMeasurementRules rules() const;
    void saveDefaults() const;

private:
    QComboBox *m_boundaryMode {nullptr};
    QCheckBox *m_closeOpenings {nullptr};
    QComboBox *m_drawingUnit {nullptr};
    QComboBox *m_layerFilter {nullptr};
    QCheckBox *m_onlyWithoutDimensions {nullptr};
    QDoubleSpinBox *m_minimumArea {nullptr};
    QDoubleSpinBox *m_maximumArea {nullptr};
    QLineEdit *m_additionalRoomNames {nullptr};
};

class RoomMeasurementResultsDialog final : public QDialog
{
public:
    explicit RoomMeasurementResultsDialog(
        const RoomMeasurementResult &result,
        QWidget *parent = nullptr);

    QSet<int> selectedMeasurementRows() const;
    bool applyRequested() const;
    bool exportRequested() const;

private:
    QTableWidget *m_measurements {nullptr};
    bool m_applyRequested {false};
    bool m_exportRequested {false};
};
class RoomDetectionSetupDialog final : public QDialog
{
public:
    explicit RoomDetectionSetupDialog(QWidget *parent = nullptr);

    RoomDetectionRules rules() const;
    void saveDefaults() const;

private:
    QDoubleSpinBox *m_maximumDistance {nullptr};
    QCheckBox *m_onlyUnassigned {nullptr};
    QLineEdit *m_additionalRoomNames {nullptr};
};

class RoomDetectionResultsDialog final : public QDialog
{
public:
    explicit RoomDetectionResultsDialog(const RoomDetectionResult &result,
                                        QWidget *parent = nullptr);

    QSet<QString> selectedPointIds() const;
    bool applyRequested() const;
    bool exportRequested() const;

private:
    QTableWidget *m_assignments {nullptr};
    bool m_applyRequested {false};
    bool m_exportRequested {false};
};
class RoomContainmentSetupDialog final : public QDialog
{
public:
    explicit RoomContainmentSetupDialog(
        const QList<DrawingPolyline> &polylines,
        QWidget *parent = nullptr);

    RoomContainmentRules rules() const;
    void saveDefaults() const;

private:
    QComboBox *m_layerFilter {nullptr};
    QCheckBox *m_onlyUnassigned {nullptr};
    QLineEdit *m_additionalRoomNames {nullptr};
};

class RoomContainmentResultsDialog final : public QDialog
{
public:
    explicit RoomContainmentResultsDialog(
        const RoomContainmentResult &result,
        QWidget *parent = nullptr);

    QSet<QString> selectedPointIds() const;
    bool applyRequested() const;
    bool exportRequested() const;

private:
    QTableWidget *m_assignments {nullptr};
    bool m_applyRequested {false};
    bool m_exportRequested {false};
};
class CircuitPlanningSetupDialog final : public QDialog
{
public:
    CircuitPlanningSetupDialog(const BoardConfig &board,
                               bool hasBoard,
                               QWidget *parent = nullptr);

    CircuitPlanningRules rules() const;
    void saveDefaults() const;

private:
    QDoubleSpinBox *m_lightingMaxVA {nullptr};
    QDoubleSpinBox *m_generalOutletMaxVA {nullptr};
    QDoubleSpinBox *m_serviceOutletMaxVA {nullptr};
    QSpinBox *m_firstCircuitNumber {nullptr};
    QComboBox *m_branchVoltage {nullptr};
    QCheckBox *m_dedicatedEquipment {nullptr};
};

class CircuitPlanningResultsDialog final : public QDialog
{
public:
    explicit CircuitPlanningResultsDialog(const CircuitPlanResult &plan,
                                           QWidget *parent = nullptr);

    bool applyRequested() const;
    bool exportRequested() const;

private:
    bool m_applyRequested {false};
    bool m_exportRequested {false};
};
class MaterialEstimateDialog final : public QDialog
{
public:
    explicit MaterialEstimateDialog(bool hasWiringPlan,
                                    QWidget *parent = nullptr);

    double drawingUnitToMeters() const;
    QString drawingUnitLabel() const;
    double reservePercent() const;
    QString verticalRunTable() const;
    void saveDefaults() const;

private:
    QComboBox *m_drawingUnit {nullptr};
    QDoubleSpinBox *m_reserve {nullptr};
    QLineEdit *m_verticalRuns {nullptr};
};

class WallRoutingDialog final : public QDialog
{
public:
    WallRoutingDialog(const QStringList &layers, const WallRoutingRules &rules,
                      QWidget *parent = nullptr);
    WallRoutingRules rules() const;

private:
    QCheckBox *m_enabled {nullptr};
    QComboBox *m_strategy {nullptr};
    QComboBox *m_preference {nullptr};
    QCheckBox *m_automaticLimits {nullptr};
    QComboBox *m_layer {nullptr};
    QComboBox *m_unit {nullptr};
    QDoubleSpinBox *m_minimum {nullptr};
    QDoubleSpinBox *m_maximum {nullptr};
    QDoubleSpinBox *m_distance {nullptr};
};

enum class DashboardAction {
    None,
    VerifyProject,
    VerifyRooms,
    DetectRooms,
    AssignRoomsByContour,
    CreateRoomContour,
    DeleteRoomContour,
    GenerateRoomAnnotations,
    MeasureRooms,
    PlanCircuits,
    InsertPoint,
    InsertJunction,
    CopyPoint,
    EditPoint,
    AssignRoom,
    MovePoint,
    RotatePoint,
    RemovePoint,
    TraceRoute,
    RemoveRoute,
    ConfigureCircuit,
    AssignCircuit,
    ConfigureBoard,
    GenerateLegend,
    ExportReport,
    ExportMaterials,
    AnalyzeVoltageDrop,
    AnalyzeDemand,
    SizeCircuits,
    SizeConduits,
    SizeFeeder,
    SizeServiceEntrance,
    CheckProtectionDevices,
    AnalyzeShortCircuit,
    InsertSheet,
    GenerateMemorial,
    GeneratePanel,
    GenerateDiagram
};

class DashboardDialog final : public QDialog
{
public:
    DashboardDialog(const QList<ElectricalPoint> &points,
                    const QList<CircuitSummary> &circuits,
                    const BoardConfig &board,
                    bool hasBoard,
                    QWidget *parent = nullptr);

    DashboardAction selectedAction() const;

private:
    void selectAction(DashboardAction action);

    DashboardAction m_action {DashboardAction::None};
};
#endif // ELECTRICAD_DIALOGS_H





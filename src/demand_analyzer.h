#ifndef DEMAND_ANALYZER_H
#define DEMAND_ANALYZER_H

#include "electrical_model.h"

#include <QList>
#include <QMap>
#include <QString>

struct DemandFactors {
    double lightingPercent {100.0};
    double generalOutletPercent {100.0};
    double showerPercent {100.0};
    double airConditioningPercent {100.0};
    double motorPercent {100.0};
    double otherEquipmentPercent {100.0};
};

struct CircuitDemandResult {
    QString circuit;
    QString description;
    int phases {0};
    int voltage {0};
    QString phaseAssignment;
    double installedApparentPowerVA {0.0};
    double demandedApparentPowerVA {0.0};
    double effectiveDemandPercent {0.0};
    double demandCurrentAmps {0.0};
    QString status;
};

struct DemandAnalysisResult {
    QList<CircuitDemandResult> circuits;
    QMap<QString, double> phaseLoadsVA;
    QMap<QString, double> phaseCurrentsAmps;
    double installedApparentPowerVA {0.0};
    double demandedApparentPowerVA {0.0};
    double overallDemandPercent {0.0};
    double maximumPhaseCurrentAmps {0.0};
    double requiredMainCurrentAmps {0.0};
    double configuredMainBreakerAmps {0.0};
    double suggestedMainBreakerAmps {0.0};
    bool calculationComplete {true};
    bool suggestionAvailable {false};
    bool configuredMainBreakerOk {false};
    QString status;
};

struct BoardDemandResult {
    QString boardId;
    QString supplierId;
    DemandAnalysisResult own;
    double downstreamDemandedVA {0.0};
    double totalDemandedVA {0.0};
    double requiredCurrentAmps {0.0};
    double configuredMainBreakerAmps {0.0};
    double suggestedMainBreakerAmps {0.0};
    bool mainBreakerOk {false};
    bool suggestionAvailable {false};
    QString status;
};

namespace DemandAnalyzer {

// Demanda por quadro, com a dos subquadros somada ao alimentador do pai.
// A corrente do quadro vem da potência total demandada: S / V para uma ou
// duas fases e S / (raiz(3) x V) para trifásico. O acúmulo não redistribui
// as fases entre quadros, porque a divisão de um quadro não determina a do
// outro.
QList<BoardDemandResult> analyzeHierarchy(
    const QList<ElectricalPoint> &points,
    const QList<CircuitSummary> &circuits,
    const QList<BoardConfig> &boards,
    const DemandFactors &factors,
    double mainMarginPercent,
    const QList<double> &breakerRatings);

DemandAnalysisResult analyze(const QList<ElectricalPoint> &points,
                             const QList<CircuitSummary> &circuits,
                             const BoardConfig &board,
                             const DemandFactors &factors,
                             double mainMarginPercent,
                             const QList<double> &breakerRatings);

QString buildCsv(const DemandAnalysisResult &result,
                 const DemandFactors &factors,
                 double mainMarginPercent,
                 const QString &breakerTable);

} // namespace DemandAnalyzer

#endif // DEMAND_ANALYZER_H

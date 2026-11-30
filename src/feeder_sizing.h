#ifndef FEEDER_SIZING_H
#define FEEDER_SIZING_H

#include "circuit_sizing.h"
#include "demand_analyzer.h"
#include "electrical_model.h"

#include <QList>
#include <QString>

struct FeederSizingResult {
    double installedApparentPowerVA {0.0};
    double demandedApparentPowerVA {0.0};
    double maximumPhaseCurrentAmps {0.0};
    double requiredCurrentAmps {0.0};
    double lengthMeters {0.0};
    double configuredBreakerAmps {0.0};
    double configuredPhaseSectionSquareMm {0.0};
    double configuredNeutralSectionSquareMm {0.0};
    double configuredProtectiveEarthSectionSquareMm {0.0};
    double configuredCorrectedAmpacityAmps {0.0};
    double configuredVoltageDropPercent {0.0};
    double minimumUseSectionSquareMm {0.0};
    double minimumVoltageDropSectionSquareMm {0.0};
    double suggestedBreakerAmps {0.0};
    double suggestedPhaseSectionSquareMm {0.0};
    double suggestedNeutralSectionSquareMm {0.0};
    double suggestedProtectiveEarthSectionSquareMm {0.0};
    double suggestedCorrectedAmpacityAmps {0.0};
    double suggestedVoltageDropPercent {0.0};
    bool calculationComplete {false};
    bool suggestionAvailable {false};
    bool currentConfigurationOk {false};
    QString status;
};

struct BoardFeederResult {
    QString boardId;
    QString supplierId;
    FeederSizingResult sizing;
};

namespace FeederSizingAnalyzer {

// Um alimentador por quadro, cada um dimensionado para a demanda do seu
// quadro já somada com a dos subquadros que ele atende.
QList<BoardFeederResult> analyzeHierarchy(
    const QList<BoardDemandResult> &demands,
    const QList<BoardConfig> &boards,
    double resistivityOhmSquareMmPerMeter,
    double voltageDropLimitPercent,
    double capacityCorrectionFactor,
    double minimumPhaseSectionSquareMm,
    const QList<AmpacityOption> &ampacityTable,
    const QList<double> &breakerRatings);

FeederSizingResult analyze(
    const DemandAnalysisResult &demand,
    const BoardConfig &board,
    double lengthMeters,
    double resistivityOhmSquareMmPerMeter,
    double voltageDropLimitPercent,
    double capacityCorrectionFactor,
    double minimumPhaseSectionSquareMm,
    const QList<AmpacityOption> &ampacityTable,
    const QList<double> &breakerRatings);

QString buildCsv(
    const FeederSizingResult &result,
    const BoardConfig &board,
    const DemandFactors &factors,
    double demandMarginPercent,
    double resistivityOhmSquareMmPerMeter,
    double voltageDropLimitPercent,
    double capacityCorrectionFactor,
    double minimumPhaseSectionSquareMm,
    const QString &ampacityTable,
    const QString &breakerTable);

} // namespace FeederSizingAnalyzer

#endif // FEEDER_SIZING_H

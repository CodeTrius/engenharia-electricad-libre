#ifndef CIRCUIT_SIZING_H
#define CIRCUIT_SIZING_H

#include "electrical_model.h"
#include "wiring_routes.h"

#include <QList>
#include <QMap>
#include <QString>

struct AmpacityOption {
    double sectionSquareMm {0.0};
    double baseAmpacityAmps {0.0};
};

struct CircuitSizingResult {
    QString circuit;
    QString description;
    int voltage {0};
    int phases {0};
    double apparentPowerVA {0.0};
    double designCurrentAmps {0.0};
    double requiredCurrentAmps {0.0};
    double pathLengthMeters {0.0};
    double configuredCableSquareMm {0.0};
    double configuredBreakerAmps {0.0};
    double configuredCorrectedAmpacityAmps {0.0};
    double appliedCorrectionFactor {1.0};
    int groupedCircuitCount {1};
    double minimumUseSectionSquareMm {0.0};
    double minimumVoltageDropSectionSquareMm {0.0};
    double suggestedCableSquareMm {0.0};
    double suggestedBreakerAmps {0.0};
    double suggestedCorrectedAmpacityAmps {0.0};
    double suggestedVoltageDropPercent {0.0};
    bool voltageDropCalculated {false};
    bool calculated {false};
    bool suggestionAvailable {false};
    bool currentConfigurationOk {false};
    QString status;
};

namespace CircuitSizingAnalyzer {

QString defaultAmpacityTable();

// Maior percurso do quadro até uma carga do circuito, em metros. Exposto
// para que a análise de curto-circuito use a mesma medida do
// dimensionamento, e não uma segunda implementação divergente.
double longestCircuitPathMeters(const QString &circuit,
                                const QList<ElectricalPoint> &points,
                                const QList<WiringConnection> &connections,
                                double drawingUnitToMeters);
QString defaultBreakerTable();

QList<AmpacityOption> parseAmpacityTable(const QString &text,
                                         bool *ok = nullptr);
QList<double> parseBreakerTable(const QString &text,
                                bool *ok = nullptr);

QList<CircuitSizingResult> analyze(
    const QList<ElectricalPoint> &points,
    const QList<CircuitSummary> &circuits,
    const QList<WiringConnection> &connections,
    double drawingUnitToMeters,
    double resistivityOhmSquareMmPerMeter,
    double voltageDropLimitPercent,
    double capacityCorrectionFactor,
    const QMap<QString, double> &correctionByCircuit,
    const QMap<QString, int> &groupedByCircuit,
    double designMarginPercent,
    double minimumLightingSectionSquareMm,
    double minimumOtherSectionSquareMm,
    const QList<AmpacityOption> &ampacityTable,
    const QList<double> &breakerRatings);

QString buildCsv(const QList<CircuitSizingResult> &results,
                 const QString &drawingUnitLabel,
                 double resistivityOhmSquareMmPerMeter,
                 double voltageDropLimitPercent,
                 double capacityCorrectionFactor,
                 double designMarginPercent,
                 double minimumLightingSectionSquareMm,
                 double minimumOtherSectionSquareMm,
                 const QString &ampacityTable,
                 const QString &breakerTable);

} // namespace CircuitSizingAnalyzer

#endif // CIRCUIT_SIZING_H

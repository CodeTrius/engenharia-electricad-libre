#ifndef CONDUIT_SIZING_H
#define CONDUIT_SIZING_H

#include "electrical_model.h"
#include "wiring_routes.h"

#include <QList>
#include <QMap>
#include <QString>
#include <QStringList>

struct CableDiameterOption {
    double sectionSquareMm {0.0};
    double outerDiameterMm {0.0};
};

struct ConduitDiameterOption {
    double nominalDiameterMm {0.0};
    double innerDiameterMm {0.0};
};

struct ConduitSizingResult {
    int connectionIndex {-1};
    // Quadro cujo alimentador este eletroduto leva; vazio nos trechos de
    // circuito.
    QString feederBoardId;
    QString circuit;
    QString fromPointId;
    QString toPointId;
    QString fromLabel;
    QString toLabel;
    QString conductors;
    int conductorCount {0};
    double cableSectionSquareMm {0.0};
    double cableOuterDiameterMm {0.0};
    double occupiedAreaSquareMm {0.0};
    QStringList sharedCircuits;
    int bundleConductorCount {0};
    double bundleOccupiedAreaSquareMm {0.0};
    double requiredInnerDiameterMm {0.0};
    double nominalConduitDiameterMm {0.0};
    double innerConduitDiameterMm {0.0};
    double fillPercent {0.0};
    double lengthMeters {0.0};
    // Parte do percurso que não repete eletroduto já contado em outra
    // ligação: somada, dá os metros de eletroduto do projeto.
    double exclusiveLengthMeters {0.0};
    bool calculated {false};
    bool withinLimit {false};
    QString status;
};

namespace ConduitSizingAnalyzer {

QString defaultCableDiameterTable();
QString defaultConduitDiameterTable();

QList<CableDiameterOption> parseCableDiameters(const QString &text,
                                                bool *ok = nullptr);
QList<ConduitDiameterOption> parseConduitDiameters(const QString &text,
                                                    bool *ok = nullptr);

QMap<QString, int> groupedCircuitCounts(
    const QList<WiringConnection> &connections,
    double drawingUnitToMeters,
    double sharedPathToleranceMeters);

// Parte do percurso de cada ligação, em unidades do desenho, que não
// repete um eletroduto já contado. As ligações são percorridas do maior
// diâmetro nominal para o menor, então o trecho dividido fica com o maior
// dos que passam por ele; diâmetro zero, ainda não definido, vem por
// último. Tolerância zero desliga o agrupamento, como no dimensionamento.
QList<double> exclusiveLengths(const QList<WiringConnection> &connections,
                               const QList<double> &nominalDiameters,
                               double drawingUnitToMeters,
                               double sharedPathToleranceMeters);

QList<ConduitSizingResult> analyze(
    const QList<ElectricalPoint> &points,
    const QList<CircuitSummary> &circuits,
    const QList<WiringConnection> &connections,
    double drawingUnitToMeters,
    double fillLimitPercent,
    double cableDiameterAdjustmentPercent,
    double sharedPathToleranceMeters,
    const QList<CableDiameterOption> &cableDiameters,
    const QList<ConduitDiameterOption> &conduitDiameters);

// Eletroduto do alimentador de cada quadro: fases, neutro quando exigido e
// proteção, cada condutor com a sua seção. O alimentador corre em duto
// próprio, sem dividir trecho com os circuitos.
QList<ConduitSizingResult> analyzeFeeders(
    const QList<BoardConfig> &boards,
    double fillLimitPercent,
    double cableDiameterAdjustmentPercent,
    const QList<CableDiameterOption> &cableDiameters,
    const QList<ConduitDiameterOption> &conduitDiameters);

QString buildCsv(const QList<ConduitSizingResult> &results,
                 const QString &drawingUnitLabel,
                 double fillLimitPercent,
                 double cableDiameterAdjustmentPercent,
                 double sharedPathToleranceMeters,
                 const QString &cableDiameterTable,
                 const QString &conduitDiameterTable);

} // namespace ConduitSizingAnalyzer

#endif // CONDUIT_SIZING_H

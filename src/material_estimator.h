#ifndef MATERIAL_ESTIMATOR_H
#define MATERIAL_ESTIMATOR_H

#include "conduit_sizing.h"
#include "electrical_model.h"
#include "wiring_routes.h"

#include <QList>
#include <QMap>
#include <QString>

struct MaterialItem {
    QString category;
    QString circuit;
    QString room;
    QString description;
    QString specification;
    QString unit;
    double quantity {0.0};
    QString notes;
};

struct MaterialEstimate {
    QList<MaterialItem> items;
    // Percurso somado das ligações, base dos condutores de cada circuito.
    double routeLengthMeters {0.0};
    // Eletroduto no plano, com o trecho dividido entre circuitos uma vez.
    double conduitLengthMeters {0.0};
    double verticalLengthMeters {0.0};
    int connectionCount {0};
    bool hasWiringPlan {false};
    // Diâmetros vindos do dimensionamento de eletrodutos.
    bool conduitsSized {false};
};

namespace MaterialEstimator {

QString defaultVerticalRunTable();
QMap<QString, double> parseVerticalRuns(const QString &text, bool *ok = nullptr);

MaterialEstimate estimate(const QList<ElectricalPoint> &points,
                          const QList<CircuitSummary> &circuits,
                          const QList<WiringConnection> &connections,
                          // Todos os quadros: as proteções gerais e o
                          // alimentador de cada um.
                          const QList<BoardConfig> &boards,
                          bool hasWiringPlan,
                          double drawingUnitToMeters,
                          double reservePercent,
                          const QMap<QString, double> &verticalRuns = {},
                          // Resultado do dimensionamento das mesmas ligações
                          // e a tolerância de percurso compartilhado dele.
                          const QList<ConduitSizingResult> &conduitSizing = {},
                          double sharedPathToleranceMeters = 0.0);

QString buildCsv(const MaterialEstimate &estimate,
                 const QString &drawingUnitLabel,
                 double reservePercent,
                 const QString &verticalRunTable = QString());

} // namespace MaterialEstimator

#endif // MATERIAL_ESTIMATOR_H

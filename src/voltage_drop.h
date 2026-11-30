#ifndef VOLTAGE_DROP_H
#define VOLTAGE_DROP_H

#include "electrical_model.h"
#include "wiring_routes.h"

#include <QList>
#include <QString>

struct VoltageDropResult {
    QString circuit;
    QString boardId;
    QString description;
    int voltage {0};
    int phases {0};
    double lengthMeters {0.0};
    double currentAmps {0.0};
    double cableSquareMm {0.0};
    double powerFactor {1.0};
    double voltageDropVolts {0.0};
    double reactiveDropVolts {0.0};
    double currentMomentAmpMeters {0.0};
    double voltageDropPercent {0.0};
    double feederDropVolts {0.0};
    double feederDropPercent {0.0};
    double totalDropPercent {0.0};
    double voltageAtLoad {0.0};
    double minimumSectionSquareMm {0.0};
    bool calculated {false};
    bool withinLimit {false};
    QString status;
};

namespace VoltageDropAnalyzer {

QList<VoltageDropResult> analyze(const QList<ElectricalPoint> &points,
                                 const QList<CircuitSummary> &circuits,
                                 const QList<WiringConnection> &connections,
                                 double drawingUnitToMeters,
                                 double resistivityOhmSquareMmPerMeter,
                                 double reactanceOhmPerMeter,
                                 double limitPercent,
                                 const BoardConfig &board = {},
                                 const QList<BoardConfig> &boards = {});

QString buildCsv(const QList<VoltageDropResult> &results,
                 const QString &drawingUnitLabel,
                 double resistivityOhmSquareMmPerMeter,
                 double reactanceOhmPerMeter,
                 double limitPercent,
                 const BoardConfig &board = {},
                 const QList<BoardConfig> &boards = {});

} // namespace VoltageDropAnalyzer

#endif // VOLTAGE_DROP_H

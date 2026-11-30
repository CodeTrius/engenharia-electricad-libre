#ifndef SHORT_CIRCUIT_H
#define SHORT_CIRCUIT_H

#include "electrical_model.h"
#include "wiring_routes.h"

#include <QList>
#include <QString>

// Análise de curto-circuito pelo método das impedâncias, na forma
// simplificada usada em instalações prediais.
//
// Todos os dados de entrada são informados pelo projetista: nada aqui é
// deduzido do desenho além dos comprimentos e das seções já cadastradas.
// O ponto de partida é a corrente de curto-circuito presumida na origem
// do quadro, que é o dado que a concessionária publica.
//
// A impedância por condutor de um trecho é z = L x raiz((rho/S)^2 + X^2),
// e a corrente num ponto é Icc = c x U / (k x z_acumulado), com k = 2 para
// uma ou duas fases e k = raiz(3) para trifásico — a mesma convenção que
// o cálculo de queda de tensão usa, para que as duas análises contem a
// mesma história sobre o mesmo circuito.
struct ShortCircuitRules {
    double presumedOriginKiloamps {5.0};
    double maximumVoltageFactor {1.05};
    double minimumVoltageFactor {0.95};
    // A resistividade sobe com o aquecimento do condutor durante a falta;
    // o mínimo é calculado com o condutor quente, que é a condição menos
    // favorável para a proteção atuar.
    double hotResistivityFactor {1.5};
    double resistivityOhmSquareMmPerMeter {0.0237};
    double reactanceOhmPerMeter {0.0001};
    // Capacidade de interrupção dos disjuntores empregados.
    double breakingCapacityKiloamps {3.0};
    // Múltiplo da corrente nominal em que o disjuntor atua por curto:
    // 5 para curva B, 10 para curva C, 20 para curva D.
    double magneticTripMultiple {10.0};
    // Múltiplo da atuação magnética do disjuntor geral e relação mínima
    // entre correntes nominais para a seletividade amperimétrica.
    double mainMagneticTripMultiple {10.0};
    double minimumBreakerRatio {1.6};
    // Solicitação térmica: S >= Icc x raiz(t) / k.
    // Tempo de eliminação da falta pela proteção, em segundos, e a
    // constante k do condutor: 115 para cobre com PVC, 143 para cobre com
    // EPR ou XLPE, 76 e 94 para os equivalentes em alumínio.
    double clearingTimeSeconds {0.1};
    double thermalConstantK {115.0};
};

struct CircuitShortCircuitResult {
    QString circuit;
    QString description;
    QString boardId;
    int voltage {0};
    int phases {0};
    double cableSquareMm {0.0};
    double breakerAmps {0.0};
    double pathLengthMeters {0.0};
    double maximumKiloamps {0.0};
    double minimumKiloamps {0.0};
    double requiredTripKiloamps {0.0};
    bool calculated {false};
    bool breakingCapacityOk {false};
    bool tripsOnFault {false};
    double upstreamBreakerAmps {0.0};
    double selectivityLimitKiloamps {0.0};
    bool breakerRatioOk {false};
    bool selective {false};
    QString selectivityStatus;
    double thermalMinimumSectionSquareMm {0.0};
    double withstandTimeSeconds {0.0};
    bool thermalOk {false};
    QString thermalStatus;
    QString status;
};

struct BoardShortCircuitResult {
    QString boardId;
    QString supplierId;
    double kiloamps {0.0};
    double upstreamLengthMeters {0.0};
    double thermalMinimumSquareMm {0.0};
    double feederSectionSquareMm {0.0};
    bool calculated {false};
    bool breakingCapacityOk {false};
    bool thermalOk {false};
    QString status;
};

struct ShortCircuitAnalysis {
    QList<BoardShortCircuitResult> boards;
    QList<CircuitShortCircuitResult> circuits;
    double originKiloamps {0.0};
    double boardKiloamps {0.0};
    double feederLengthMeters {0.0};
    double feederSectionSquareMm {0.0};
    bool boardCalculated {false};
    bool mainBreakingCapacityOk {false};
    int circuitsOverCapacity {0};
    int circuitsNotTripping {0};
    int circuitsNotSelective {0};
    int circuitsThermallyUndersized {0};
    double feederThermalMinimumSquareMm {0.0};
    bool feederThermalOk {false};
    QStringList findings;
};

namespace ShortCircuit {

ShortCircuitAnalysis analyze(const QList<ElectricalPoint> &points,
                             const QList<CircuitSummary> &circuits,
                             const QList<WiringConnection> &connections,
                             const BoardConfig &board,
                             const QList<BoardConfig> &boards,
                             bool hasBoard,
                             double drawingUnitToMeters,
                             const ShortCircuitRules &rules);
QString buildCsv(const ShortCircuitAnalysis &analysis,
                 const ShortCircuitRules &rules);

} // namespace ShortCircuit

#endif // SHORT_CIRCUIT_H

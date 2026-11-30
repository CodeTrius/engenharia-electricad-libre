#include "short_circuit.h"

#include "board_hierarchy.h"
#include "circuit_sizing.h"

#include <QMap>
#include <QStringList>

#include <algorithm>
#include <cmath>

namespace {

QString number(double value, int decimals = 2)
{
    QString result = QString::number(value, 'f', decimals);
    while (result.contains(QLatin1Char('.')) &&
           result.endsWith(QLatin1Char('0'))) result.chop(1);
    if (result.endsWith(QLatin1Char('.'))) result.chop(1);
    return result.replace(QLatin1Char('.'), QLatin1Char(','));
}

QString csvField(QString value)
{
    const bool quote = value.contains(QLatin1Char(';')) ||
                       value.contains(QLatin1Char('"')) ||
                       value.contains(QLatin1Char('\n')) ||
                       value.contains(QLatin1Char('\r'));
    value.replace(QStringLiteral("\""), QStringLiteral("\"\""));
    return quote ? QStringLiteral("\"%1\"").arg(value) : value;
}

QString csvRow(const QStringList &fields)
{
    QStringList escaped;
    for (const QString &field : fields) escaped << csvField(field);
    return escaped.join(QLatin1Char(';'));
}

double phaseFactor(int phases)
{
    return phases == 3 ? std::sqrt(3.0) : 2.0;
}

// Impedância por condutor de um trecho, em ohms.
double conductorImpedance(double lengthMeters,
                          double sectionSquareMm,
                          double resistivity,
                          double reactance)
{
    if (lengthMeters <= 0.0 || sectionSquareMm <= 0.0) return 0.0;
    const double resistance = resistivity / sectionSquareMm;
    return lengthMeters * std::sqrt(resistance * resistance +
                                    reactance * reactance);
}

} // namespace

ShortCircuitAnalysis ShortCircuit::analyze(
    const QList<ElectricalPoint> &points,
    const QList<CircuitSummary> &circuits,
    const QList<WiringConnection> &connections,
    const BoardConfig &board,
    const QList<BoardConfig> &boards,
    bool hasBoard,
    double drawingUnitToMeters,
    const ShortCircuitRules &rules)
{
    ShortCircuitAnalysis analysis;
    analysis.originKiloamps = std::max(0.0, rules.presumedOriginKiloamps);
    analysis.feederLengthMeters = hasBoard ? board.feederLengthMeters : 0.0;
    analysis.feederSectionSquareMm = hasBoard ? board.feederPhaseSquareMm : 0.0;

    const double boardVoltage = hasBoard ? board.voltage : 0;
    const double boardFactor = phaseFactor(hasBoard ? board.phases : 2);

    // Impedância equivalente da origem, deduzida da corrente presumida.
    double originImpedance = 0.0;
    if (analysis.originKiloamps > 0.0 && boardVoltage > 0.0) {
        originImpedance = rules.maximumVoltageFactor * boardVoltage /
                          (boardFactor * analysis.originKiloamps * 1000.0);
    }

    const double feederImpedanceMax = conductorImpedance(
        analysis.feederLengthMeters, analysis.feederSectionSquareMm,
        rules.resistivityOhmSquareMmPerMeter, rules.reactanceOhmPerMeter);
    const double feederImpedanceMin = conductorImpedance(
        analysis.feederLengthMeters, analysis.feederSectionSquareMm,
        rules.resistivityOhmSquareMmPerMeter *
            std::max(1.0, rules.hotResistivityFactor),
        rules.reactanceOhmPerMeter);

    if (originImpedance > 0.0) {
        analysis.boardCalculated = true;
        analysis.boardKiloamps = rules.maximumVoltageFactor * boardVoltage /
            (boardFactor * (originImpedance + feederImpedanceMax) * 1000.0);
        analysis.mainBreakingCapacityOk =
            rules.breakingCapacityKiloamps + 1.0e-9 >= analysis.boardKiloamps;
    }

    // Impedância acumulada até cada quadro. O Icc cai a cada trecho de
    // alimentador percorrido, então um quadro no terceiro nível vê menos
    // corrente de curto que a entrada — e o seu ramal, menos ainda.
    const QList<BoardConfig> hierarchy = boards.isEmpty()
        ? QList<BoardConfig>{board} : boards;
    QMap<QString, double> upstreamImpedanceMax;
    QMap<QString, double> upstreamImpedanceMin;
    QMap<QString, BoardConfig> boardById;
    for (const BoardConfig &entry : hierarchy) {
        boardById.insert(entry.id.trimmed().toUpper(), entry);
    }

    for (const BoardConfig &entry : hierarchy) {
        const QString key = entry.id.trimmed().toUpper();
        double accumulatedMax = originImpedance;
        double accumulatedMin = originImpedance;
        double upstreamLength = 0.0;
        bool reachable = originImpedance > 0.0;

        const QList<BoardConfig> chain = boards.isEmpty()
            ? QList<BoardConfig>{entry}
            : BoardHierarchy::supplyChain(boards, entry.id);
        if (chain.isEmpty()) reachable = false;
        for (const BoardConfig &step : chain) {
            accumulatedMax += conductorImpedance(
                step.feederLengthMeters, step.feederPhaseSquareMm,
                rules.resistivityOhmSquareMmPerMeter,
                rules.reactanceOhmPerMeter);
            accumulatedMin += conductorImpedance(
                step.feederLengthMeters, step.feederPhaseSquareMm,
                rules.resistivityOhmSquareMmPerMeter *
                    std::max(1.0, rules.hotResistivityFactor),
                rules.reactanceOhmPerMeter);
            upstreamLength += step.feederLengthMeters;
        }
        upstreamImpedanceMax.insert(key, accumulatedMax);
        upstreamImpedanceMin.insert(key, accumulatedMin);

        BoardShortCircuitResult boardResult;
        boardResult.boardId = entry.id;
        boardResult.supplierId = entry.supplierId;
        boardResult.upstreamLengthMeters = upstreamLength;
        boardResult.feederSectionSquareMm = entry.feederPhaseSquareMm;
        if (reachable && accumulatedMax > 0.0 && entry.voltage > 0) {
            const double factor = phaseFactor(entry.phases);
            boardResult.calculated = true;
            boardResult.kiloamps = rules.maximumVoltageFactor * entry.voltage /
                (factor * accumulatedMax * 1000.0);
            boardResult.breakingCapacityOk =
                rules.breakingCapacityKiloamps + 1.0e-9 >= boardResult.kiloamps;
            if (rules.clearingTimeSeconds > 0.0) {
                boardResult.thermalMinimumSquareMm =
                    boardResult.kiloamps * 1000.0 *
                    std::sqrt(std::max(0.0, rules.clearingTimeSeconds)) /
                    std::max(1.0, rules.thermalConstantK);
                boardResult.thermalOk = entry.feederPhaseSquareMm > 0.0 &&
                    entry.feederPhaseSquareMm + 1.0e-9 >=
                        boardResult.thermalMinimumSquareMm;
            }
            if (!boardResult.breakingCapacityOk) {
                boardResult.status = QStringLiteral(
                    "Icc de %1 kA acima da capacidade de interrupção")
                    .arg(number(boardResult.kiloamps));
            } else if (entry.feederPhaseSquareMm > 0.0 && !boardResult.thermalOk) {
                boardResult.status = QStringLiteral(
                    "Alimentador de %1 mm² abaixo dos %2 mm² da solicitação térmica")
                    .arg(number(entry.feederPhaseSquareMm),
                         number(boardResult.thermalMinimumSquareMm));
            } else {
                boardResult.status = QStringLiteral("Dentro dos limites informados");
            }
        } else if (!reachable) {
            boardResult.status = QStringLiteral(
                "Alimentação não chega à origem; revise a hierarquia");
        } else {
            boardResult.status = QStringLiteral("Tensão do quadro pendente");
        }
        analysis.boards.append(boardResult);
    }

    std::sort(analysis.boards.begin(), analysis.boards.end(),
              [](const BoardShortCircuitResult &left,
                 const BoardShortCircuitResult &right) {
                  return left.boardId < right.boardId;
              });

    for (const CircuitSummary &summary : circuits) {
        CircuitShortCircuitResult result;
        result.circuit = summary.id;
        result.description = summary.description;
        result.voltage = summary.voltage;
        result.phases = summary.phases;
        result.cableSquareMm = summary.cableSquareMm;
        result.breakerAmps = summary.breakerAmps;
        // Quadro do circuito: declarado ou, na falta, o principal.
        CircuitConfig reference;
        reference.boardId = summary.boardId;
        const QString ownerKey = boards.isEmpty()
            ? board.id.trimmed().toUpper()
            : BoardHierarchy::boardIdForCircuit(boards, reference);
        const BoardConfig owner = boardById.value(ownerKey, board);
        result.boardId = owner.id;
        result.pathLengthMeters = CircuitSizingAnalyzer::longestCircuitPathMeters(
            summary.id, points, connections, drawingUnitToMeters);
        result.requiredTripKiloamps =
            summary.breakerAmps * std::max(1.0, rules.magneticTripMultiple) / 1000.0;

        if (!summary.configured || summary.voltage <= 0) {
            result.status = QStringLiteral("Circuito não configurado");
            analysis.circuits.append(result);
            continue;
        }
        if (!analysis.boardCalculated) {
            result.status = QStringLiteral("Informe a corrente presumida na origem");
            analysis.circuits.append(result);
            continue;
        }
        if (summary.cableSquareMm <= 0.0) {
            result.status = QStringLiteral("Seção do condutor pendente");
            analysis.circuits.append(result);
            continue;
        }

        const double circuitFactor = phaseFactor(summary.phases);
        // Máximo: falta junto ao disjuntor, ainda sem o cabo do ramal.
        // É o valor que a capacidade de interrupção precisa suportar.
        const double upstream = upstreamImpedanceMax.value(
            ownerKey, originImpedance + feederImpedanceMax);
        result.maximumKiloamps = rules.maximumVoltageFactor * summary.voltage /
            (circuitFactor * upstream * 1000.0);

        // Mínimo: falta na carga mais distante, com o condutor quente.
        // É o valor que precisa ser suficiente para o disjuntor atuar.
        if (result.pathLengthMeters > 0.0) {
            const double circuitImpedance = conductorImpedance(
                result.pathLengthMeters, summary.cableSquareMm,
                rules.resistivityOhmSquareMmPerMeter *
                    std::max(1.0, rules.hotResistivityFactor),
                rules.reactanceOhmPerMeter);
            const double total = upstreamImpedanceMin.value(
                                     ownerKey, originImpedance + feederImpedanceMin) +
                                 circuitImpedance;
            result.minimumKiloamps = rules.minimumVoltageFactor * summary.voltage /
                (circuitFactor * total * 1000.0);
        }

        result.calculated = true;
        result.breakingCapacityOk =
            rules.breakingCapacityKiloamps + 1.0e-9 >= result.maximumKiloamps;
        result.tripsOnFault = result.requiredTripKiloamps > 0.0 &&
            result.pathLengthMeters > 0.0 &&
            result.minimumKiloamps + 1.0e-9 >= result.requiredTripKiloamps;

        if (!result.breakingCapacityOk) {
            result.status = QStringLiteral(
                "Icc de %1 kA acima da capacidade de interrupção informada")
                .arg(number(result.maximumKiloamps));
        } else if (result.pathLengthMeters <= 0.0) {
            result.status = QStringLiteral("Percurso até a carga pendente");
        } else if (summary.breakerAmps <= 0.0) {
            result.status = QStringLiteral("Disjuntor do circuito pendente");
        } else if (!result.tripsOnFault) {
            result.status = QStringLiteral(
                "Icc mínimo de %1 kA abaixo dos %2 kA de atuação magnética")
                .arg(number(result.minimumKiloamps),
                     number(result.requiredTripKiloamps));
        } else {
            result.status = QStringLiteral("Interrompe e atua na falta remota");
        }


        // Seletividade amperimétrica com o disjuntor geral. A proteção é
        // seletiva enquanto a falta no ramal não fizer o geral atuar por
        // curto: acima desse limite os dois desarmam e a instalação toda
        // cai por um defeito local.
        result.upstreamBreakerAmps = hasBoard ? owner.mainBreakerAmps : 0.0;
        if (result.upstreamBreakerAmps > 0.0) {
            result.selectivityLimitKiloamps = result.upstreamBreakerAmps *
                std::max(1.0, rules.mainMagneticTripMultiple) / 1000.0;
            result.breakerRatioOk = summary.breakerAmps > 0.0 &&
                result.upstreamBreakerAmps >=
                    summary.breakerAmps *
                        std::max(1.0, rules.minimumBreakerRatio) - 1.0e-9;
            const bool belowLimit = result.maximumKiloamps <
                result.selectivityLimitKiloamps - 1.0e-9;
            result.selective = result.breakerRatioOk && belowLimit;

            if (summary.breakerAmps <= 0.0) {
                result.selectivityStatus =
                    QStringLiteral("Disjuntor do circuito pendente");
            } else if (!result.breakerRatioOk) {
                result.selectivityStatus = QStringLiteral(
                    "Geral de %1 A não guarda a relação de %2 vezes o ramal de %3 A")
                    .arg(number(result.upstreamBreakerAmps),
                         number(rules.minimumBreakerRatio),
                         number(summary.breakerAmps));
            } else if (!belowLimit) {
                result.selectivityStatus = QStringLiteral(
                    "Icc de %1 kA acima do limite de %2 kA: o geral também atua")
                    .arg(number(result.maximumKiloamps),
                         number(result.selectivityLimitKiloamps));
            } else {
                result.selectivityStatus =
                    QStringLiteral("Seletivo com o disjuntor geral");
            }
        } else {
            result.selectivityStatus =
                QStringLiteral("Disjuntor geral do quadro pendente");
        }
        if (result.calculated && summary.breakerAmps > 0.0 &&
            result.upstreamBreakerAmps > 0.0 && !result.selective) {
            ++analysis.circuitsNotSelective;
        }

        // Solicitação térmica: a seção precisa suportar a energia passante
        // durante a falta, S >= Icc x raiz(t) / k. Usa-se o Icc máximo, que
        // é o de maior energia. O tempo suportado pela seção instalada é
        // mostrado junto, para comparação com a curva da proteção.
        const double clearingTime = std::max(0.0, rules.clearingTimeSeconds);
        const double thermalK = std::max(1.0, rules.thermalConstantK);
        const double faultAmps = result.maximumKiloamps * 1000.0;
        if (faultAmps > 0.0 && clearingTime > 0.0) {
            result.thermalMinimumSectionSquareMm =
                faultAmps * std::sqrt(clearingTime) / thermalK;
            const double ratio = thermalK * summary.cableSquareMm / faultAmps;
            result.withstandTimeSeconds = ratio * ratio;
            result.thermalOk = summary.cableSquareMm + 1.0e-9 >=
                result.thermalMinimumSectionSquareMm;
            if (result.thermalOk) {
                result.thermalStatus = QStringLiteral(
                    "Suporta a falta por %1 s")
                    .arg(number(result.withstandTimeSeconds, 3));
            } else {
                result.thermalStatus = QStringLiteral(
                    "Seção de %1 mm² abaixo dos %2 mm² exigidos pela solicitação térmica")
                    .arg(number(summary.cableSquareMm),
                         number(result.thermalMinimumSectionSquareMm));
                ++analysis.circuitsThermallyUndersized;
            }
        } else {
            result.thermalStatus =
                QStringLiteral("Informe o tempo de eliminação da falta");
        }
        if (!result.breakingCapacityOk) ++analysis.circuitsOverCapacity;
        if (result.calculated && result.pathLengthMeters > 0.0 &&
            summary.breakerAmps > 0.0 && !result.tripsOnFault) {
            ++analysis.circuitsNotTripping;
        }
        analysis.circuits.append(result);
    }

    // O alimentador passa pela mesma verificação, com o Icc do quadro.
    if (analysis.boardCalculated && rules.clearingTimeSeconds > 0.0) {
        analysis.feederThermalMinimumSquareMm =
            analysis.boardKiloamps * 1000.0 *
            std::sqrt(std::max(0.0, rules.clearingTimeSeconds)) /
            std::max(1.0, rules.thermalConstantK);
        analysis.feederThermalOk = analysis.feederSectionSquareMm > 0.0 &&
            analysis.feederSectionSquareMm + 1.0e-9 >=
                analysis.feederThermalMinimumSquareMm;
    }

    std::sort(analysis.circuits.begin(), analysis.circuits.end(),
              [](const CircuitShortCircuitResult &left,
                 const CircuitShortCircuitResult &right) {
                  return left.circuit < right.circuit;
              });

    if (!analysis.boardCalculated) {
        analysis.findings.append(QStringLiteral(
            "Informe a corrente de curto-circuito presumida na origem e "
            "configure a tensão do quadro para que a análise seja possível."));
    }
    if (analysis.boardCalculated && !analysis.mainBreakingCapacityOk) {
        analysis.findings.append(QStringLiteral(
            "O Icc de %1 kA no quadro supera a capacidade de interrupção de "
            "%2 kA informada para os disjuntores.")
                .arg(number(analysis.boardKiloamps),
                     number(rules.breakingCapacityKiloamps)));
    }
    if (analysis.circuitsOverCapacity > 0) {
        analysis.findings.append(QStringLiteral(
            "%1 circuito(s) veem corrente de curto acima da capacidade de "
            "interrupção informada.").arg(analysis.circuitsOverCapacity));
    }
    if (analysis.circuitsThermallyUndersized > 0) {
        analysis.findings.append(QStringLiteral(
            "%1 circuito(s) com seção abaixo da exigida pela solicitação "
            "térmica: o condutor pode não suportar a energia da falta até a "
            "proteção abrir.").arg(analysis.circuitsThermallyUndersized));
    }
    if (analysis.boardCalculated && analysis.feederSectionSquareMm > 0.0 &&
        !analysis.feederThermalOk) {
        analysis.findings.append(QStringLiteral(
            "O alimentador de %1 mm² está abaixo dos %2 mm² exigidos pela "
            "solicitação térmica.")
                .arg(number(analysis.feederSectionSquareMm),
                     number(analysis.feederThermalMinimumSquareMm)));
    }
    if (analysis.circuitsNotSelective > 0) {
        analysis.findings.append(QStringLiteral(
            "%1 circuito(s) sem seletividade com o disjuntor geral: uma falta "
            "no ramal derruba o quadro inteiro.").arg(analysis.circuitsNotSelective));
    }
    if (analysis.circuitsNotTripping > 0) {
        analysis.findings.append(QStringLiteral(
            "%1 circuito(s) têm Icc mínimo insuficiente para a atuação "
            "magnética na falta mais distante. Reveja a seção, o comprimento "
            "ou a curva do disjuntor.").arg(analysis.circuitsNotTripping));
    }
    analysis.findings.append(QStringLiteral(
        "Método simplificado das impedâncias, com a corrente da origem "
        "informada pelo projetista. Não inclui contribuição de motores, "
        "assimetria inicial nem impedância de arco. "
        "A seletividade verificada é apenas amperimétrica: não "
        "considera sobreposição das curvas tempo-corrente nem as tabelas de "
        "seletividade do fabricante. "
        "condutor. Confirme os resultados antes de especificar as proteções."));

    return analysis;
}

QString ShortCircuit::buildCsv(const ShortCircuitAnalysis &analysis,
                               const ShortCircuitRules &rules)
{
    QStringList rows;
    rows << csvRow({QStringLiteral("ANÁLISE DE CURTO-CIRCUITO ELECTRICAD")});
    rows << csvRow({QStringLiteral("Método"),
                    QStringLiteral("Impedâncias acumuladas a partir da corrente presumida na origem")});
    rows << csvRow({QStringLiteral("Icc presumido na origem (kA)"),
                    number(rules.presumedOriginKiloamps)});
    rows << csvRow({QStringLiteral("Fator de tensão máximo"),
                    number(rules.maximumVoltageFactor)});
    rows << csvRow({QStringLiteral("Fator de tensão mínimo"),
                    number(rules.minimumVoltageFactor)});
    rows << csvRow({QStringLiteral("Fator de resistividade a quente"),
                    number(rules.hotResistivityFactor)});
    rows << csvRow({QStringLiteral("Resistividade (ohm.mm²/m)"),
                    number(rules.resistivityOhmSquareMmPerMeter, 5)});
    rows << csvRow({QStringLiteral("Reatância (ohm/m)"),
                    number(rules.reactanceOhmPerMeter, 5)});
    rows << csvRow({QStringLiteral("Capacidade de interrupção (kA)"),
                    number(rules.breakingCapacityKiloamps)});
    rows << csvRow({QStringLiteral("Múltiplo de atuação magnética"),
                    number(rules.magneticTripMultiple)});
    rows << csvRow({QStringLiteral("Múltiplo do disjuntor geral"),
                    number(rules.mainMagneticTripMultiple)});
    rows << csvRow({QStringLiteral("Relação mínima entre nominais"),
                    number(rules.minimumBreakerRatio)});
    rows << csvRow({QStringLiteral("Tempo de eliminação da falta (s)"),
                    number(rules.clearingTimeSeconds, 3)});
    rows << csvRow({QStringLiteral("Constante k do condutor"),
                    number(rules.thermalConstantK, 0)});
    rows << csvRow({QStringLiteral("Alimentador: comprimento (m)"),
                    number(analysis.feederLengthMeters)});
    rows << csvRow({QStringLiteral("Alimentador: seção (mm²)"),
                    number(analysis.feederSectionSquareMm)});
    rows << csvRow({QStringLiteral("Alimentador: seção térmica mínima (mm²)"),
                    analysis.boardCalculated
                        ? number(analysis.feederThermalMinimumSquareMm) : QString()});
    rows << csvRow({QStringLiteral("Icc no quadro (kA)"),
                    analysis.boardCalculated
                        ? number(analysis.boardKiloamps) : QString()});
    rows << QString();
    rows << csvRow({QStringLiteral("Circuito"),
                    QStringLiteral("Descrição"),
                    QStringLiteral("Tensão (V)"),
                    QStringLiteral("Seção (mm²)"),
                    QStringLiteral("Disjuntor (A)"),
                    QStringLiteral("Percurso (m)"),
                    QStringLiteral("Icc máximo (kA)"),
                    QStringLiteral("Icc mínimo (kA)"),
                    QStringLiteral("Atuação magnética (kA)"),
                    QStringLiteral("Geral (A)"),
                    QStringLiteral("Limite de seletividade (kA)"),
                    QStringLiteral("Seletividade"),
                    QStringLiteral("Seção térmica mínima (mm²)"),
                    QStringLiteral("Tempo suportado (s)"),
                    QStringLiteral("Solicitação térmica"),
                    QStringLiteral("Situação")});
    for (const CircuitShortCircuitResult &result : analysis.circuits) {
        rows << csvRow({result.circuit,
                        result.description,
                        result.voltage > 0 ? QString::number(result.voltage) : QString(),
                        result.cableSquareMm > 0.0
                            ? number(result.cableSquareMm) : QString(),
                        result.breakerAmps > 0.0
                            ? number(result.breakerAmps) : QString(),
                        result.pathLengthMeters > 0.0
                            ? number(result.pathLengthMeters) : QString(),
                        result.calculated
                            ? number(result.maximumKiloamps) : QString(),
                        result.calculated && result.minimumKiloamps > 0.0
                            ? number(result.minimumKiloamps) : QString(),
                        result.requiredTripKiloamps > 0.0
                            ? number(result.requiredTripKiloamps) : QString(),
                        result.upstreamBreakerAmps > 0.0
                            ? number(result.upstreamBreakerAmps) : QString(),
                        result.selectivityLimitKiloamps > 0.0
                            ? number(result.selectivityLimitKiloamps) : QString(),
                        result.selectivityStatus,
                        result.thermalMinimumSectionSquareMm > 0.0
                            ? number(result.thermalMinimumSectionSquareMm) : QString(),
                        result.withstandTimeSeconds > 0.0
                            ? number(result.withstandTimeSeconds, 3) : QString(),
                        result.thermalStatus,
                        result.status});
    }
    rows << QString();
    rows << csvRow({QStringLiteral("OBSERVAÇÕES")});
    for (const QString &finding : analysis.findings) {
        rows << csvRow({finding});
    }
    return rows.join(QStringLiteral("\r\n")) + QStringLiteral("\r\n");
}

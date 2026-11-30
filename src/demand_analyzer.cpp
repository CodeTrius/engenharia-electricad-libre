#include "demand_analyzer.h"

#include "board_hierarchy.h"

#include <QStringList>

#include <algorithm>
#include <cmath>

namespace {

QString normalizedId(const QString &value)
{
    return value.trimmed().toUpper();
}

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
    for (const QString &field : fields) escaped.append(csvField(field));
    return escaped.join(QLatin1Char(';'));
}

double limitedFactor(double percent)
{
    return std::max(0.0, std::min(100.0, percent)) / 100.0;
}

double factorForPoint(const ElectricalPoint &point,
                      const DemandFactors &factors)
{
    if (point.type == QStringLiteral("LUZ")) {
        return limitedFactor(factors.lightingPercent);
    }
    if (point.type == QStringLiteral("TUG")) {
        return limitedFactor(factors.generalOutletPercent);
    }
    const QString variant = point.symbolVariant.trimmed().toUpper();
    if (variant == QStringLiteral("EQUIP_CHUVEIRO")) {
        return limitedFactor(factors.showerPercent);
    }
    if (variant == QStringLiteral("EQUIP_AR")) {
        return limitedFactor(factors.airConditioningPercent);
    }
    if (variant == QStringLiteral("EQUIP_MOTOR")) {
        return limitedFactor(factors.motorPercent);
    }
    if (point.type == QStringLiteral("EQUIP")) {
        return limitedFactor(factors.otherEquipmentPercent);
    }
    return 0.0;
}

double apparentPowerForPoint(const ElectricalPoint &point,
                             const CircuitSummary *circuit)
{
    if (point.type == QStringLiteral("INT") ||
        point.type == QStringLiteral("CX") ||
        point.powerWatts <= 0.0) return 0.0;
    if (point.powerUnit.trimmed().toUpper() == QStringLiteral("VA")) {
        return point.powerWatts;
    }
    if (!circuit || circuit->powerFactor <= 0.0 || circuit->efficiency <= 0.0) {
        return 0.0;
    }
    return point.powerWatts / (circuit->powerFactor * circuit->efficiency);
}

double circuitCurrent(double apparentPowerVA,
                      int voltage,
                      int phases)
{
    if (apparentPowerVA <= 0.0 || voltage <= 0) return 0.0;
    const double divisor = phases == 3
        ? std::sqrt(3.0) * voltage : voltage;
    return apparentPowerVA / divisor;
}

QString phaseValues(const QMap<QString, double> &values,
                    const QString &unit)
{
    QStringList parts;
    for (auto item = values.constBegin(); item != values.constEnd(); ++item) {
        parts << QStringLiteral("%1: %2 %3")
                     .arg(item.key(), number(item.value()), unit);
    }
    return parts.join(QStringLiteral(" | "));
}

} // namespace

DemandAnalysisResult DemandAnalyzer::analyze(
    const QList<ElectricalPoint> &points,
    const QList<CircuitSummary> &circuits,
    const BoardConfig &board,
    const DemandFactors &factors,
    double mainMarginPercent,
    const QList<double> &breakerRatings)
{
    DemandAnalysisResult result;
    result.configuredMainBreakerAmps = board.mainBreakerAmps;

    QMap<QString, CircuitSummary> circuitById;
    for (const CircuitSummary &circuit : circuits) {
        circuitById.insert(normalizedId(circuit.id), circuit);
    }

    QMap<QString, double> installedByCircuit;
    QMap<QString, double> demandedByCircuit;
    for (const ElectricalPoint &point : points) {
        const QString key = normalizedId(point.circuit);
        const auto circuit = circuitById.constFind(key);
        const CircuitSummary *summary = circuit == circuitById.constEnd()
            ? nullptr : &(*circuit);
        const double apparent = apparentPowerForPoint(point, summary);
        installedByCircuit[key] += apparent;
        demandedByCircuit[key] += apparent * factorForPoint(point, factors);
    }

    QList<CircuitSummary> demandedSummaries;
    for (const CircuitSummary &circuit : circuits) {
        CircuitSummary demanded = circuit;
        demanded.totalPowerWatts = 0.0;
        demanded.totalApparentPowerVA = demandedByCircuit.value(
            normalizedId(circuit.id));
        demandedSummaries.append(demanded);
    }
    const PhaseBalanceResult balance = ElectricalModel::balancePhases(
        demandedSummaries, board.phases);
    result.phaseLoadsVA = balance.phaseLoadsVA;
    for (auto phase = balance.phaseLoadsVA.constBegin();
         phase != balance.phaseLoadsVA.constEnd(); ++phase) {
        result.phaseCurrentsAmps.insert(phase.key(), 0.0);
    }

    for (const CircuitSummary &circuit : circuits) {
        CircuitDemandResult circuitResult;
        circuitResult.circuit = circuit.id;
        circuitResult.description = circuit.description;
        circuitResult.phases = circuit.phases;
        circuitResult.voltage = circuit.voltage;
        circuitResult.phaseAssignment = balance.circuitPhases.value(circuit.id);
        const QString key = normalizedId(circuit.id);
        circuitResult.installedApparentPowerVA = installedByCircuit.value(key);
        circuitResult.demandedApparentPowerVA = demandedByCircuit.value(key);
        circuitResult.effectiveDemandPercent =
            circuitResult.installedApparentPowerVA > 0.0
            ? circuitResult.demandedApparentPowerVA /
                  circuitResult.installedApparentPowerVA * 100.0
            : 0.0;
        circuitResult.demandCurrentAmps = circuitCurrent(
            circuitResult.demandedApparentPowerVA,
            circuit.voltage,
            circuit.phases);

        if (!circuit.configured || circuit.voltage <= 0 || circuit.phases <= 0) {
            circuitResult.status = QStringLiteral("Circuito não configurado");
            if (circuitResult.installedApparentPowerVA > 0.0) {
                result.calculationComplete = false;
            }
        } else if (circuitResult.installedApparentPowerVA <= 0.0) {
            circuitResult.status = QStringLiteral("Circuito sem carga calculável");
        } else {
            circuitResult.status = QStringLiteral("Demanda calculada");
        }
        result.circuits.append(circuitResult);
        result.installedApparentPowerVA +=
            circuitResult.installedApparentPowerVA;
        result.demandedApparentPowerVA +=
            circuitResult.demandedApparentPowerVA;

        for (const QChar phase : circuitResult.phaseAssignment) {
            const QString phaseName(phase);
            result.phaseCurrentsAmps[phaseName] +=
                circuitResult.demandCurrentAmps;
        }
    }

    std::sort(result.circuits.begin(), result.circuits.end(),
              [](const CircuitDemandResult &left,
                 const CircuitDemandResult &right) {
                  return left.circuit < right.circuit;
              });
    result.overallDemandPercent = result.installedApparentPowerVA > 0.0
        ? result.demandedApparentPowerVA /
              result.installedApparentPowerVA * 100.0
        : 0.0;
    for (auto phase = result.phaseCurrentsAmps.constBegin();
         phase != result.phaseCurrentsAmps.constEnd(); ++phase) {
        result.maximumPhaseCurrentAmps = std::max(
            result.maximumPhaseCurrentAmps, phase.value());
    }
    result.requiredMainCurrentAmps = result.maximumPhaseCurrentAmps *
        (1.0 + std::max(0.0, mainMarginPercent) / 100.0);
    if (result.calculationComplete &&
        result.requiredMainCurrentAmps > 0.0) {
        for (double breaker : breakerRatings) {
            if (breaker + 1.0e-9 >= result.requiredMainCurrentAmps) {
                result.suggestedMainBreakerAmps = breaker;
                result.suggestionAvailable = true;
                break;
            }
        }
    }
    result.configuredMainBreakerOk = result.calculationComplete &&
        board.mainBreakerAmps > 0.0 &&
        board.mainBreakerAmps + 1.0e-9 >= result.requiredMainCurrentAmps;

    if (result.installedApparentPowerVA <= 0.0) {
        result.status = QStringLiteral("Sem carga calculável");
    } else if (!result.calculationComplete) {
        result.status = QStringLiteral(
            "Configure tensão e fases de todos os circuitos com carga");
    } else if (result.demandedApparentPowerVA <= 0.0) {
        result.status = QStringLiteral("Demanda resultante igual a zero");
    } else if (!result.suggestionAvailable) {
        result.status = QStringLiteral("Corrente acima dos disjuntores cadastrados");
    } else if (result.configuredMainBreakerOk) {
        result.status = QStringLiteral("Disjuntor geral atual não é inferior à demanda informada");
    } else if (board.mainBreakerAmps <= 0.0) {
        result.status = QStringLiteral("Disjuntor geral pendente; sugestão disponível");
    } else {
        result.status = QStringLiteral("Disjuntor geral atual abaixo da demanda informada");
    }
    return result;
}

QString DemandAnalyzer::buildCsv(const DemandAnalysisResult &result,
                                 const DemandFactors &factors,
                                 double mainMarginPercent,
                                 const QString &breakerTable)
{
    QStringList rows;
    rows << csvRow({QStringLiteral("DEMANDA E SIMULTANEIDADE DO QUADRO ELECTRICAD")});
    rows << csvRow({QStringLiteral("Fator iluminação (%)"), number(factors.lightingPercent)});
    rows << csvRow({QStringLiteral("Fator TUG (%)"), number(factors.generalOutletPercent)});
    rows << csvRow({QStringLiteral("Fator chuveiros (%)"), number(factors.showerPercent)});
    rows << csvRow({QStringLiteral("Fator climatização (%)"), number(factors.airConditioningPercent)});
    rows << csvRow({QStringLiteral("Fator motores (%)"), number(factors.motorPercent)});
    rows << csvRow({QStringLiteral("Fator outros equipamentos (%)"), number(factors.otherEquipmentPercent)});
    rows << csvRow({QStringLiteral("Margem no disjuntor geral (%)"), number(mainMarginPercent)});
    rows << csvRow({QStringLiteral("Disjuntores disponíveis (A)"), breakerTable});
    rows << QString();
    rows << csvRow({QStringLiteral("Carga instalada (VA)"),
                    number(result.installedApparentPowerVA)});
    rows << csvRow({QStringLiteral("Demanda calculada (VA)"),
                    number(result.demandedApparentPowerVA)});
    rows << csvRow({QStringLiteral("Fator de demanda resultante (%)"),
                    number(result.overallDemandPercent)});
    rows << csvRow({QStringLiteral("Corrente máxima de fase (A)"),
                    number(result.maximumPhaseCurrentAmps)});
    rows << csvRow({QStringLiteral("Corrente requerida com margem (A)"),
                    number(result.requiredMainCurrentAmps)});
    rows << csvRow({QStringLiteral("Disjuntor geral atual (A)"),
                    number(result.configuredMainBreakerAmps)});
    rows << csvRow({QStringLiteral("Disjuntor geral sugerido (A)"),
                    result.suggestionAvailable
                        ? number(result.suggestedMainBreakerAmps) : QString()});
    rows << csvRow({QStringLiteral("Cargas por fase"),
                    phaseValues(result.phaseLoadsVA, QStringLiteral("VA"))});
    rows << csvRow({QStringLiteral("Correntes por fase"),
                    phaseValues(result.phaseCurrentsAmps, QStringLiteral("A"))});
    rows << csvRow({QStringLiteral("Cálculo completo"),
                    result.calculationComplete
                        ? QStringLiteral("Sim") : QStringLiteral("Não")});
    rows << csvRow({QStringLiteral("Situação"), result.status});
    rows << QString();
    rows << csvRow({QStringLiteral("Circuito"),
                    QStringLiteral("Descrição"),
                    QStringLiteral("Fases"),
                    QStringLiteral("Tensão (V)"),
                    QStringLiteral("Fase atribuída"),
                    QStringLiteral("Carga instalada (VA)"),
                    QStringLiteral("Demanda (VA)"),
                    QStringLiteral("Fator resultante (%)"),
                    QStringLiteral("Corrente de demanda (A)"),
                    QStringLiteral("Situação")});
    for (const CircuitDemandResult &circuit : result.circuits) {
        rows << csvRow({circuit.circuit,
                        circuit.description,
                        circuit.phases > 0 ? QString::number(circuit.phases) : QString(),
                        circuit.voltage > 0 ? QString::number(circuit.voltage) : QString(),
                        circuit.phaseAssignment,
                        number(circuit.installedApparentPowerVA),
                        number(circuit.demandedApparentPowerVA),
                        number(circuit.effectiveDemandPercent),
                        number(circuit.demandCurrentAmps),
                        circuit.status});
    }
    rows << QString();
    rows << csvRow({QStringLiteral("OBSERVAÇÃO"),
                    QStringLiteral("Os fatores são parâmetros informados pelo usuário. Confirme os critérios da concessionária, as normas aplicáveis e a coordenação com os condutores e proteções do alimentador.")});
    return rows.join(QStringLiteral("\r\n")) + QStringLiteral("\r\n");
}

QList<BoardDemandResult> DemandAnalyzer::analyzeHierarchy(
    const QList<ElectricalPoint> &points,
    const QList<CircuitSummary> &circuits,
    const QList<BoardConfig> &boards,
    const DemandFactors &factors,
    double mainMarginPercent,
    const QList<double> &breakerRatings)
{
    QList<BoardDemandResult> results;
    if (boards.isEmpty()) return results;

    // Cada quadro recebe os circuitos que declaram pertencer a ele; os que
    // não declaram nada caem no principal.
    QMap<QString, QList<CircuitSummary>> circuitsByBoard;
    QMap<QString, QList<ElectricalPoint>> pointsByBoard;
    QMap<QString, QString> boardOfCircuit;
    for (const CircuitSummary &summary : circuits) {
        CircuitConfig reference;
        reference.boardId = summary.boardId;
        const QString owner = BoardHierarchy::boardIdForCircuit(boards, reference);
        circuitsByBoard[owner].append(summary);
        boardOfCircuit.insert(summary.id.trimmed().toUpper(), owner);
    }
    for (const ElectricalPoint &point : points) {
        const QString owner =
            boardOfCircuit.value(point.circuit.trimmed().toUpper());
        if (owner.isEmpty()) continue;
        pointsByBoard[owner].append(point);
    }

    QMap<QString, BoardDemandResult> byId;
    for (const BoardConfig &board : boards) {
        const QString key = board.id.trimmed().toUpper();
        BoardDemandResult entry;
        entry.boardId = board.id;
        entry.supplierId = board.supplierId;
        entry.configuredMainBreakerAmps = board.mainBreakerAmps;
        entry.own = analyze(pointsByBoard.value(key),
                            circuitsByBoard.value(key),
                            board, factors, mainMarginPercent, breakerRatings);
        byId.insert(key, entry);
    }

    // Acumula de baixo para cima: quanto mais longe da origem, antes o
    // quadro é somado ao seu alimentador.
    QList<QString> order = byId.keys();
    std::sort(order.begin(), order.end(),
              [&boards](const QString &left, const QString &right) {
                  return BoardHierarchy::supplyChain(boards, left).size() >
                         BoardHierarchy::supplyChain(boards, right).size();
              });
    for (const QString &key : order) {
        BoardDemandResult &entry = byId[key];
        entry.totalDemandedVA =
            entry.own.demandedApparentPowerVA + entry.downstreamDemandedVA;
        const QString supplier = entry.supplierId.trimmed().toUpper();
        if (!supplier.isEmpty() && byId.contains(supplier)) {
            byId[supplier].downstreamDemandedVA += entry.totalDemandedVA;
        }
    }

    QMap<QString, BoardConfig> configById;
    for (const BoardConfig &board : boards) {
        configById.insert(board.id.trimmed().toUpper(), board);
    }
    for (const QString &key : byId.keys()) {
        BoardDemandResult &entry = byId[key];
        const BoardConfig board = configById.value(key);
        const double divisor = board.phases == 3
            ? std::sqrt(3.0) * board.voltage
            : board.voltage;
        if (divisor > 0.0 && entry.totalDemandedVA > 0.0) {
            entry.requiredCurrentAmps = entry.totalDemandedVA / divisor *
                (1.0 + std::max(0.0, mainMarginPercent) / 100.0);
            for (double breaker : breakerRatings) {
                if (breaker + 1.0e-9 >= entry.requiredCurrentAmps) {
                    entry.suggestedMainBreakerAmps = breaker;
                    entry.suggestionAvailable = true;
                    break;
                }
            }
            entry.mainBreakerOk = board.mainBreakerAmps > 0.0 &&
                board.mainBreakerAmps + 1.0e-9 >= entry.requiredCurrentAmps;
        }

        if (entry.totalDemandedVA <= 0.0) {
            entry.status = QStringLiteral("Sem carga demandada");
        } else if (board.voltage <= 0) {
            entry.status = QStringLiteral("Tensão do quadro pendente");
        } else if (board.mainBreakerAmps <= 0.0) {
            entry.status = QStringLiteral("Disjuntor geral não informado");
        } else if (!entry.mainBreakerOk) {
            entry.status = QStringLiteral(
                "Geral de %1 A abaixo dos %2 A demandados")
                .arg(number(board.mainBreakerAmps), number(entry.requiredCurrentAmps));
        } else if (entry.downstreamDemandedVA > 0.0) {
            entry.status = QStringLiteral(
                "Inclui %1 VA dos quadros a jusante")
                .arg(number(entry.downstreamDemandedVA));
        } else {
            entry.status = QStringLiteral("Dentro do disjuntor informado");
        }
        results.append(entry);
    }

    std::sort(results.begin(), results.end(),
              [](const BoardDemandResult &left, const BoardDemandResult &right) {
                  return left.boardId < right.boardId;
              });
    return results;
}

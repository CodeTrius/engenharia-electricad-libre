#include "voltage_drop.h"

#include "board_hierarchy.h"

#include <QMap>
#include <QPointF>
#include <QSet>
#include <QStringList>
#include <QVector>

#include <algorithm>
#include <cmath>
#include <limits>

namespace {

const QString kBoardNode = QStringLiteral("__ELECTRICAD_BOARD__");

struct GraphEdge {
    QString target;
    double lengthMeters {0.0};
};

QString nodeId(const QString &pointId)
{
    return pointId.isEmpty() ? kBoardNode : pointId;
}

double connectionLength(const WiringConnection &connection,
                        double unitToMeters)
{
    QList<QPointF> path;
    path.append(QPointF(connection.x1, connection.y1));
    for (const QPointF &waypoint : connection.waypoints) {
        if (waypoint != path.last()) path.append(waypoint);
    }
    const QPointF end(connection.x2, connection.y2);
    if (end != path.last()) path.append(end);

    double length = 0.0;
    for (int index = 1; index < path.size(); ++index) {
        length += std::hypot(path.at(index).x() - path.at(index - 1).x(),
                             path.at(index).y() - path.at(index - 1).y());
    }
    return length * std::max(0.0, unitToMeters);
}

// Momento de corrente até a carga mais desfavorável.
//
// A corrente não percorre o circuito inteiro: cada derivação deixa para
// trás a parcela já entregue. O momento soma, trecho a trecho do caminho,
// a corrente que realmente passa por ele vezes o comprimento do trecho —
// isto é, Σ(I_trecho × L_trecho), em A·m. Como a queda é proporcional a
// esse momento, a carga mais desfavorável é a de maior momento, que nem
// sempre é a mais distante.
struct LoadPathResult {
    double currentMomentAmpMeters {0.0};
    double distanceMeters {0.0};
    bool allLoadsReachable {true};
};

LoadPathResult worstLoadPath(const QString &circuit,
                             const QSet<QString> &loadIds,
                             const QMap<QString, double> &currentByPoint,
                             const QList<WiringConnection> &connections,
                             double unitToMeters)
{
    LoadPathResult worst;

    QMap<QString, QList<GraphEdge>> graph;
    for (const WiringConnection &connection : connections) {
        if (connection.circuit.compare(circuit, Qt::CaseInsensitive) != 0) continue;
        if (connection.conductorRole != WiringConductorRole::Circuit) continue;
        const double length = connectionLength(connection, unitToMeters);
        if (length <= 0.0) continue;
        const QString from = nodeId(connection.fromPointId);
        const QString to = nodeId(connection.toPointId);
        graph[from].append({to, length});
        graph[to].append({from, length});
    }
    if (!graph.contains(kBoardNode)) {
        worst.allLoadsReachable = loadIds.isEmpty();
        return worst;
    }

    QMap<QString, double> distances;
    QMap<QString, QString> parent;
    QMap<QString, double> lengthToParent;
    QSet<QString> pending;
    for (auto node = graph.constBegin(); node != graph.constEnd(); ++node) {
        distances.insert(node.key(), std::numeric_limits<double>::infinity());
        pending.insert(node.key());
    }
    distances[kBoardNode] = 0.0;

    while (!pending.isEmpty()) {
        QString current;
        double currentDistance = std::numeric_limits<double>::infinity();
        for (const QString &candidate : pending) {
            const double candidateDistance = distances.value(
                candidate, std::numeric_limits<double>::infinity());
            if (candidateDistance < currentDistance) {
                current = candidate;
                currentDistance = candidateDistance;
            }
        }
        if (current.isEmpty() || !std::isfinite(currentDistance)) break;
        pending.remove(current);
        for (const GraphEdge &edge : graph.value(current)) {
            const double candidate = currentDistance + edge.lengthMeters;
            if (candidate < distances.value(
                                edge.target,
                                std::numeric_limits<double>::infinity())) {
                distances[edge.target] = candidate;
                parent[edge.target] = current;
                lengthToParent[edge.target] = edge.lengthMeters;
            }
        }
    }

    // Corrente acumulada em cada trecho: soma das cargas a jusante dele.
    // Percorrer os nós do mais distante para o mais próximo garante que
    // um filho já esteja somado quando o pai for processado.
    QList<QString> byDistance;
    for (auto node = distances.constBegin(); node != distances.constEnd(); ++node) {
        if (std::isfinite(node.value())) byDistance.append(node.key());
    }
    std::sort(byDistance.begin(), byDistance.end(),
              [&distances](const QString &left, const QString &right) {
                  return distances.value(left) > distances.value(right);
              });

    QMap<QString, double> downstreamCurrent;
    for (const QString &node : byDistance) {
        downstreamCurrent[node] += currentByPoint.value(node, 0.0);
        const auto ancestor = parent.constFind(node);
        if (ancestor != parent.constEnd()) {
            downstreamCurrent[ancestor.value()] += downstreamCurrent.value(node);
        }
    }

    for (const QString &loadId : loadIds) {
        if (!std::isfinite(distances.value(
                loadId, std::numeric_limits<double>::infinity()))) {
            worst.allLoadsReachable = false;
            continue;
        }
        double moment = 0.0;
        for (QString node = loadId; parent.contains(node);
             node = parent.value(node)) {
            moment += downstreamCurrent.value(node) *
                      lengthToParent.value(node, 0.0);
        }
        if (moment > worst.currentMomentAmpMeters) {
            worst.currentMomentAmpMeters = moment;
            worst.distanceMeters = distances.value(loadId);
        }
    }
    return worst;
}

QString number(double value, int decimals = 3)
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

QString normalizedId(const QString &value)
{
    return value.trimmed().toUpper();
}

struct FeederDrop {
    double volts {0.0};
    double percent {0.0};
    bool validChain {true};
};

bool circuitPassesThroughBoard(const CircuitSummary &circuit,
                               const QString &boardId,
                               const QList<BoardConfig> &boards)
{
    CircuitConfig reference;
    reference.boardId = circuit.boardId;
    const QString owner =
        BoardHierarchy::boardIdForCircuit(boards, reference);
    const QList<BoardConfig> chain =
        BoardHierarchy::supplyChain(boards, owner);
    for (const BoardConfig &step : chain) {
        if (normalizedId(step.id) == normalizedId(boardId)) return true;
    }
    return false;
}

FeederDrop feederDropForCircuit(
    const CircuitSummary &target,
    const QList<CircuitSummary> &circuits,
    const BoardConfig &fallbackBoard,
    const QList<BoardConfig> &boards,
    double resistivityOhmSquareMmPerMeter,
    double reactanceOhmPerMeter)
{
    FeederDrop result;

    QList<BoardConfig> chain;
    if (boards.isEmpty()) {
        chain.append(fallbackBoard);
    } else {
        CircuitConfig reference;
        reference.boardId = target.boardId;
        const QString owner =
            BoardHierarchy::boardIdForCircuit(boards, reference);
        chain = BoardHierarchy::supplyChain(boards, owner);
        if (chain.isEmpty()) {
            result.validChain = false;
            return result;
        }
    }

    // Cada trecho do alimentador recebe a soma conservadora das correntes
    // dos circuitos que estão nele ou em qualquer quadro a jusante.
    for (const BoardConfig &segment : chain) {
        double totalCurrent = 0.0;
        double weightedPowerFactor = 0.0;
        double apparentTotal = 0.0;
        for (const CircuitSummary &candidate : circuits) {
            if (!candidate.configured) continue;
            if (!boards.isEmpty() &&
                !circuitPassesThroughBoard(candidate, segment.id, boards)) {
                continue;
            }
            totalCurrent += ElectricalModel::designCurrentAmps(candidate);
            const double apparent = ElectricalModel::apparentPowerVA(candidate);
            apparentTotal += apparent;
            weightedPowerFactor += apparent *
                std::max(0.0, std::min(1.0, candidate.powerFactor));
        }

        const double powerFactor = apparentTotal > 0.0
            ? weightedPowerFactor / apparentTotal : 1.0;
        const double sine = std::sqrt(
            std::max(0.0, 1.0 - powerFactor * powerFactor));
        const double phaseFactor = segment.phases == 3
            ? std::sqrt(3.0) : 2.0;

        if (totalCurrent <= 0.0 || segment.voltage <= 0 ||
            segment.feederLengthMeters <= 0.0 ||
            segment.feederPhaseSquareMm <= 0.0 ||
            resistivityOhmSquareMmPerMeter <= 0.0) {
            continue;
        }

        const double moment =
            totalCurrent * segment.feederLengthMeters;
        const double volts = phaseFactor * moment *
            (resistivityOhmSquareMmPerMeter * powerFactor /
                 segment.feederPhaseSquareMm +
             std::max(0.0, reactanceOhmPerMeter) * sine);
        result.volts += volts;
        result.percent += volts / segment.voltage * 100.0;
    }
    return result;
}

} // namespace

QList<VoltageDropResult> VoltageDropAnalyzer::analyze(
    const QList<ElectricalPoint> &points,
    const QList<CircuitSummary> &circuits,
    const QList<WiringConnection> &connections,
    double drawingUnitToMeters,
    double resistivityOhmSquareMmPerMeter,
    double reactanceOhmPerMeter,
    double limitPercent,
    const BoardConfig &board,
    const QList<BoardConfig> &boards)
{
    QMap<QString, QSet<QString>> loadsByCircuit;
    QMap<QString, QList<ElectricalPoint>> loadPointsByCircuit;
    for (const ElectricalPoint &point : points) {
        if (point.type == QStringLiteral("INT") ||
            point.type == QStringLiteral("CX")) continue;
        loadsByCircuit[point.circuit].insert(point.id);
        loadPointsByCircuit[point.circuit].append(point);
    }

    QList<VoltageDropResult> results;
    for (const CircuitSummary &summary : circuits) {
        VoltageDropResult result;
        result.circuit = summary.id;
        CircuitConfig boardReference;
        boardReference.boardId = summary.boardId;
        result.boardId = boards.isEmpty()
            ? QString()
            : BoardHierarchy::boardIdForCircuit(boards, boardReference);
        result.description = summary.description;
        result.voltage = summary.voltage;
        result.phases = summary.phases;
        result.currentAmps = ElectricalModel::designCurrentAmps(summary);
        result.cableSquareMm = summary.cableSquareMm;
        result.powerFactor = summary.powerFactor;

        // A corrente do circuito é repartida entre os pontos na proporção
        // da potência aparente de cada um, de modo que a soma continue
        // igual à corrente de projeto já usada no restante do plugin.
        const double effectivePowerFactor =
            std::max(0.0, std::min(1.0, summary.powerFactor));
        const double efficiency = summary.efficiency > 0.0
            ? summary.efficiency : 1.0;
        QMap<QString, double> weightByPoint;
        double totalWeight = 0.0;
        for (const ElectricalPoint &point : loadPointsByCircuit.value(summary.id)) {
            double apparent = point.powerWatts;
            if (point.powerUnit.compare(QStringLiteral("VA"),
                                        Qt::CaseInsensitive) != 0) {
                const double denominator = effectivePowerFactor * efficiency;
                apparent = denominator > 0.0 ? point.powerWatts / denominator : 0.0;
            }
            if (apparent <= 0.0) continue;
            weightByPoint[point.id] += apparent;
            totalWeight += apparent;
        }
        QMap<QString, double> currentByPoint;
        if (totalWeight <= 0.0) {
            // Sem potência declarada por ponto, a corrente do circuito é
            // rateada igualmente entre as cargas: é a hipótese neutra.
            const QList<ElectricalPoint> loadPoints =
                loadPointsByCircuit.value(summary.id);
            if (!loadPoints.isEmpty()) {
                for (const ElectricalPoint &point : loadPoints) {
                    weightByPoint[point.id] += 1.0;
                    totalWeight += 1.0;
                }
            }
        }
        if (totalWeight > 0.0 && result.currentAmps > 0.0) {
            for (auto item = weightByPoint.constBegin();
                 item != weightByPoint.constEnd(); ++item) {
                currentByPoint.insert(
                    item.key(),
                    result.currentAmps * item.value() / totalWeight);
            }
        }

        const LoadPathResult worst = worstLoadPath(
            summary.id,
            loadsByCircuit.value(summary.id),
            currentByPoint,
            connections,
            drawingUnitToMeters);
        result.lengthMeters = worst.distanceMeters;
        result.currentMomentAmpMeters = worst.currentMomentAmpMeters;

        const double phaseFactor = summary.phases == 3
            ? std::sqrt(3.0) : 2.0;
        const double sinPhi = std::sqrt(
            std::max(0.0, 1.0 - effectivePowerFactor * effectivePowerFactor));
        const double reactance = std::max(0.0, reactanceOhmPerMeter);
        const FeederDrop feeder = feederDropForCircuit(
            summary, circuits, board, boards,
            resistivityOhmSquareMmPerMeter, reactanceOhmPerMeter);

        if (!summary.configured || summary.voltage <= 0) {
            result.status = QStringLiteral("Circuito não configurado");
        } else if (!feeder.validChain) {
            result.status = QStringLiteral(
                "Quadro do circuito não existe ou não chega à origem");
        } else if (summary.cableSquareMm <= 0.0) {
            result.status = QStringLiteral("Seção do condutor pendente");
        } else if (result.currentAmps <= 0.0) {
            result.status = QStringLiteral("Circuito sem carga calculável");
        } else if (!worst.allLoadsReachable) {
            result.status = QStringLiteral("Existem cargas sem percurso até o quadro");
        } else if (result.currentMomentAmpMeters <= 0.0) {
            result.status = QStringLiteral("Percurso até a carga pendente");
        } else if (resistivityOhmSquareMmPerMeter <= 0.0 || limitPercent <= 0.0) {
            result.status = QStringLiteral("Parâmetros de cálculo inválidos");
        } else {
            const double resistiveTerm =
                resistivityOhmSquareMmPerMeter * effectivePowerFactor /
                summary.cableSquareMm;
            const double reactiveTerm = reactance * sinPhi;
            result.voltageDropVolts = phaseFactor *
                result.currentMomentAmpMeters * (resistiveTerm + reactiveTerm);
            result.reactiveDropVolts = phaseFactor *
                result.currentMomentAmpMeters * reactiveTerm;
            result.voltageDropPercent =
                result.voltageDropVolts / summary.voltage * 100.0;
            result.feederDropVolts = feeder.volts;
            result.feederDropPercent = feeder.percent;
            // Os trechos estão em tensões diferentes — o alimentador na
            // tensão do quadro e o circuito na sua própria — então a queda
            // acumulada é somada em percentual, cada parcela referida à
            // tensão nominal do seu trecho.
            result.totalDropPercent =
                result.voltageDropPercent + result.feederDropPercent;
            result.voltageAtLoad = std::max(
                0.0,
                summary.voltage *
                    (1.0 - result.totalDropPercent / 100.0));

            // O limite vale para a queda acumulada desde a origem, então o
            // que sobra para o circuito é o limite menos o alimentador.
            const double circuitLimitPercent =
                limitPercent - result.feederDropPercent;
            const double allowedVolts =
                summary.voltage * std::max(0.0, circuitLimitPercent) / 100.0;
            // A parcela reativa não depende da seção. Se ela sozinha já
            // estoura o que restou, aumentar o cabo não resolve.
            const double reactiveVolts = phaseFactor *
                result.currentMomentAmpMeters * reactiveTerm;
            const double resistiveBudget = allowedVolts - reactiveVolts;
            if (resistiveBudget > 0.0) {
                result.minimumSectionSquareMm =
                    phaseFactor * resistivityOhmSquareMmPerMeter *
                    effectivePowerFactor * result.currentMomentAmpMeters /
                    resistiveBudget;
            } else {
                result.minimumSectionSquareMm = 0.0;
            }

            result.calculated = true;
            result.withinLimit = result.totalDropPercent <= limitPercent;
            if (result.withinLimit) {
                result.status = QStringLiteral("Dentro do limite informado");
            } else if (circuitLimitPercent <= 0.0) {
                result.status = QStringLiteral(
                    "O alimentador sozinho já excede o limite acumulado");
            } else if (resistiveBudget <= 0.0) {
                result.status = QStringLiteral(
                    "A reatância sozinha excede o limite; aumentar a seção não resolve");
            } else {
                result.status = QStringLiteral("Acima do limite informado");
            }
        }
        results.append(result);
    }

    std::sort(results.begin(), results.end(),
              [](const VoltageDropResult &left,
                 const VoltageDropResult &right) {
                  return left.circuit < right.circuit;
              });
    return results;
}

QString VoltageDropAnalyzer::buildCsv(
    const QList<VoltageDropResult> &results,
    const QString &drawingUnitLabel,
    double resistivityOhmSquareMmPerMeter,
    double reactanceOhmPerMeter,
    double limitPercent,
    const BoardConfig &board,
    const QList<BoardConfig> &boards)
{
    QStringList rows;
    rows << csvRow({QStringLiteral("ANÁLISE DE QUEDA DE TENSÃO ELECTRICAD")});
    rows << csvRow({QStringLiteral("Método"),
                    QStringLiteral("Momento de corrente por trecho, com resistência e reatância, até a carga mais desfavorável")});
    rows << csvRow({QStringLiteral("Unidade do desenho"), drawingUnitLabel});
    rows << csvRow({QStringLiteral("Reatância do condutor (ohm/m)"),
                    number(reactanceOhmPerMeter, 5)});
    rows << csvRow({QStringLiteral("Resistividade (ohm.mm²/m)"),
                    number(resistivityOhmSquareMmPerMeter, 5)});
    if (boards.isEmpty()) {
        rows << csvRow({QStringLiteral("Alimentador: seção de fase (mm²)"),
                        number(board.feederPhaseSquareMm, 2)});
        rows << csvRow({QStringLiteral("Alimentador: comprimento (m)"),
                        number(board.feederLengthMeters, 2)});
        rows << csvRow({
            QStringLiteral("Alimentação acumulada até a origem (m)"),
            number(board.feederLengthMeters, 2)});
    } else {
        rows << QString();
        rows << csvRow({QStringLiteral("ALIMENTADORES DOS QUADROS")});
        rows << csvRow({QStringLiteral("Quadro"),
                        QStringLiteral("Alimentado por"),
                        QStringLiteral("Tensão (V)"),
                        QStringLiteral("Fases"),
                        QStringLiteral("Seção de fase (mm²)"),
                        QStringLiteral("Comprimento do trecho (m)"),
                        QStringLiteral("Comprimento até a origem (m)")});
        QList<BoardConfig> orderedBoards = boards;
        std::sort(orderedBoards.begin(), orderedBoards.end(),
                  [](const BoardConfig &left, const BoardConfig &right) {
                      return left.id < right.id;
                  });
        for (const BoardConfig &configured : orderedBoards) {
            rows << csvRow({
                configured.id,
                configured.supplierId.isEmpty()
                    ? QStringLiteral("Origem") : configured.supplierId,
                QString::number(configured.voltage),
                QString::number(configured.phases),
                number(configured.feederPhaseSquareMm, 2),
                number(configured.feederLengthMeters, 2),
                number(BoardHierarchy::totalFeederLengthMeters(
                           boards, configured.id), 2)});
        }
        rows << QString();
    }
    rows << csvRow({QStringLiteral("Limite de comparação (%)"),
                    number(limitPercent, 2)});
    rows << QString();
    rows << csvRow({QStringLiteral("Circuito"),
                    QStringLiteral("Quadro"),
                    QStringLiteral("Descrição"),
                    QStringLiteral("Tensão (V)"),
                    QStringLiteral("Fases"),
                    QStringLiteral("Maior percurso (m)"),
                    QStringLiteral("Corrente (A)"),
                    QStringLiteral("Fator de potência"),
                    QStringLiteral("Seção (mm²)"),
                    QStringLiteral("Momento de corrente (A.m)"),
                    QStringLiteral("Queda (V)"),
                    QStringLiteral("Parcela reativa (V)"),
                    QStringLiteral("Queda no circuito (%)"),
                    QStringLiteral("Queda no alimentador (%)"),
                    QStringLiteral("Queda acumulada (%)"),
                    QStringLiteral("Tensão estimada na carga (V)"),
                    QStringLiteral("Seção mínima calculada (mm²)"),
                    QStringLiteral("Situação")});
    for (const VoltageDropResult &result : results) {
        rows << csvRow({result.circuit,
                        result.boardId,
                        result.description,
                        result.voltage > 0 ? QString::number(result.voltage) : QString(),
                        result.phases > 0 ? QString::number(result.phases) : QString(),
                        number(result.lengthMeters),
                        number(result.currentAmps),
                        number(result.powerFactor),
                        number(result.cableSquareMm),
                        result.calculated ? number(result.currentMomentAmpMeters, 2) : QString(),
                        result.calculated ? number(result.voltageDropVolts) : QString(),
                        result.calculated ? number(result.reactiveDropVolts) : QString(),
                        result.calculated ? number(result.voltageDropPercent) : QString(),
                        result.calculated ? number(result.feederDropPercent) : QString(),
                        result.calculated ? number(result.totalDropPercent) : QString(),
                        result.calculated ? number(result.voltageAtLoad) : QString(),
                        result.calculated ? number(result.minimumSectionSquareMm) : QString(),
                        result.status});
    }
    rows << QString();
    rows << csvRow({QStringLiteral("OBSERVAÇÃO"),
                    QStringLiteral("Estimativa simplificada. Confirme método, parâmetros, percurso e critérios aplicáveis ao projeto.")});
    return rows.join(QStringLiteral("\r\n")) + QStringLiteral("\r\n");
}


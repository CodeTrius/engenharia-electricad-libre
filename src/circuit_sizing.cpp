#include "circuit_sizing.h"

#include <QMap>
#include <QPointF>
#include <QRegularExpression>
#include <QSet>
#include <QStringList>

#include <algorithm>
#include <cmath>
#include <limits>

namespace {

const QString kBoardNode = QStringLiteral("__ELECTRICAD_BOARD__");

struct GraphEdge {
    QString target;
    double lengthMeters {0.0};
};

QString normalizedId(const QString &value)
{
    return value.trimmed().toUpper();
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

double localizedDouble(QString value, bool *ok)
{
    return value.trimmed().replace(QLatin1Char(','), QLatin1Char('.')).toDouble(ok);
}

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

double longestLoadPath(const QString &circuit,
                       const QSet<QString> &loadIds,
                       const QList<WiringConnection> &connections,
                       double unitToMeters)
{
    QMap<QString, QList<GraphEdge>> graph;
    for (const WiringConnection &connection : connections) {
        if (normalizedId(connection.circuit) != normalizedId(circuit)) continue;
        if (connection.conductorRole != WiringConductorRole::Circuit) continue;
        const double length = connectionLength(connection, unitToMeters);
        if (length <= 0.0) continue;
        const QString from = nodeId(connection.fromPointId);
        const QString to = nodeId(connection.toPointId);
        graph[from].append({to, length});
        graph[to].append({from, length});
    }
    if (!graph.contains(kBoardNode)) return 0.0;

    QMap<QString, double> distances;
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
            }
        }
    }

    double longest = 0.0;
    for (const QString &loadId : loadIds) {
        const double distance = distances.value(
            loadId, std::numeric_limits<double>::infinity());
        if (std::isfinite(distance)) longest = std::max(longest, distance);
    }
    return longest;
}

double ampacityFor(double section,
                   const QList<AmpacityOption> &table)
{
    for (const AmpacityOption &option : table) {
        if (std::abs(option.sectionSquareMm - section) < 0.0001) {
            return option.baseAmpacityAmps;
        }
    }
    return 0.0;
}

double nextBreaker(double current,
                   double correctedAmpacity,
                   const QList<double> &breakers)
{
    for (double breaker : breakers) {
        if (breaker + 1.0e-9 >= current &&
            breaker <= correctedAmpacity + 1.0e-9) return breaker;
    }
    return 0.0;
}

bool lightingOnly(const CircuitSummary &circuit)
{
    int utilizationPoints = 0;
    int lightingPoints = 0;
    for (auto type = circuit.pointTypes.constBegin();
         type != circuit.pointTypes.constEnd(); ++type) {
        if (type.key() == QStringLiteral("INT") ||
            type.key() == QStringLiteral("CX")) continue;
        utilizationPoints += type.value();
        if (type.key() == QStringLiteral("LUZ")) lightingPoints += type.value();
    }
    return utilizationPoints > 0 && utilizationPoints == lightingPoints;
}

} // namespace

QString CircuitSizingAnalyzer::defaultAmpacityTable()
{
    return QStringLiteral(
        "1,5=17,5;2,5=24;4=32;6=41;10=57;16=76;25=101;35=125;50=151");
}

QString CircuitSizingAnalyzer::defaultBreakerTable()
{
    return QStringLiteral("6;10;16;20;25;32;40;50;63;70;80;100;125");
}

QList<AmpacityOption> CircuitSizingAnalyzer::parseAmpacityTable(
    const QString &text, bool *ok)
{
    bool valid = true;
    QList<AmpacityOption> result;
    const QStringList entries = text.split(
        QRegularExpression(QStringLiteral("[;\\n]+")), Qt::SkipEmptyParts);
    for (const QString &entry : entries) {
        const QStringList pair = entry.split(QLatin1Char('='));
        bool sectionOk = false;
        bool ampacityOk = false;
        const double section = pair.size() == 2
            ? localizedDouble(pair.at(0), &sectionOk) : 0.0;
        const double ampacity = pair.size() == 2
            ? localizedDouble(pair.at(1), &ampacityOk) : 0.0;
        if (!sectionOk || !ampacityOk || section <= 0.0 || ampacity <= 0.0) {
            valid = false;
            continue;
        }
        result.append({section, ampacity});
    }
    std::sort(result.begin(), result.end(),
              [](const AmpacityOption &left, const AmpacityOption &right) {
                  return left.sectionSquareMm < right.sectionSquareMm;
              });
    if (result.isEmpty()) valid = false;
    if (ok) *ok = valid;
    return result;
}

QList<double> CircuitSizingAnalyzer::parseBreakerTable(
    const QString &text, bool *ok)
{
    bool valid = true;
    QList<double> result;
    const QStringList entries = text.split(
        QRegularExpression(QStringLiteral("[;\\n]+")), Qt::SkipEmptyParts);
    for (const QString &entry : entries) {
        bool valueOk = false;
        const double value = localizedDouble(entry, &valueOk);
        if (!valueOk || value <= 0.0) {
            valid = false;
            continue;
        }
        result.append(value);
    }
    std::sort(result.begin(), result.end());
    result.erase(std::unique(result.begin(), result.end()), result.end());
    if (result.isEmpty()) valid = false;
    if (ok) *ok = valid;
    return result;
}

QList<CircuitSizingResult> CircuitSizingAnalyzer::analyze(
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
    const QList<double> &breakerRatings)
{
    QMap<QString, QSet<QString>> loadsByCircuit;
    for (const ElectricalPoint &point : points) {
        if (point.type == QStringLiteral("INT") ||
            point.type == QStringLiteral("CX")) continue;
        loadsByCircuit[normalizedId(point.circuit)].insert(point.id);
    }
    QList<CircuitSizingResult> results;

    const double defaultCorrection = std::max(0.0, capacityCorrectionFactor);
    const double marginFactor = 1.0 + std::max(0.0, designMarginPercent) / 100.0;
    for (const CircuitSummary &circuit : circuits) {
        CircuitSizingResult result;
        result.circuit = circuit.id;
        result.description = circuit.description;
        result.voltage = circuit.voltage;
        result.phases = circuit.phases;
        result.apparentPowerVA = ElectricalModel::apparentPowerVA(circuit);
        result.designCurrentAmps = ElectricalModel::designCurrentAmps(circuit);
        result.requiredCurrentAmps = result.designCurrentAmps * marginFactor;

        // Fator por circuito quando informado; senão o geral do diálogo.
        const QString key = normalizedId(circuit.id);
        const double correction = correctionByCircuit.contains(key)
            ? std::max(0.0, correctionByCircuit.value(key))
            : defaultCorrection;
        result.appliedCorrectionFactor = correction;
        result.groupedCircuitCount = groupedByCircuit.value(key, 1);
        result.configuredCableSquareMm = circuit.cableSquareMm;
        result.configuredBreakerAmps = circuit.breakerAmps;
        result.minimumUseSectionSquareMm = lightingOnly(circuit)
            ? minimumLightingSectionSquareMm : minimumOtherSectionSquareMm;
        result.pathLengthMeters = longestLoadPath(
            circuit.id,
            loadsByCircuit.value(normalizedId(circuit.id)),
            connections,
            drawingUnitToMeters);

        if (!circuit.configured || circuit.voltage <= 0 || circuit.phases <= 0) {
            result.status = QStringLiteral("Circuito não configurado");
            results.append(result);
            continue;
        }
        if (result.requiredCurrentAmps <= 0.0) {
            result.status = QStringLiteral("Circuito sem carga calculável");
            results.append(result);
            continue;
        }
        if (correction <= 0.0 || ampacityTable.isEmpty() || breakerRatings.isEmpty()) {
            result.status = QStringLiteral("Parâmetros de capacidade inválidos");
            results.append(result);
            continue;
        }
        result.calculated = true;

        if (result.pathLengthMeters > 0.0 &&
            resistivityOhmSquareMmPerMeter > 0.0 &&
            voltageDropLimitPercent > 0.0) {
            const double phaseFactor = circuit.phases == 3
                ? std::sqrt(3.0) : 2.0;
            const double powerFactor =
                std::max(0.0, std::min(1.0, circuit.powerFactor));
            result.minimumVoltageDropSectionSquareMm =
                phaseFactor * resistivityOhmSquareMmPerMeter *
                result.pathLengthMeters * result.requiredCurrentAmps * powerFactor /
                (circuit.voltage * voltageDropLimitPercent / 100.0);
            result.voltageDropCalculated = true;
        }

        const double minimumSection = std::max(
            result.minimumUseSectionSquareMm,
            result.minimumVoltageDropSectionSquareMm);
        for (const AmpacityOption &option : ampacityTable) {
            if (option.sectionSquareMm + 1.0e-9 < minimumSection) continue;
            const double correctedAmpacity = option.baseAmpacityAmps * correction;
            if (correctedAmpacity + 1.0e-9 < result.requiredCurrentAmps) continue;
            const double breaker = nextBreaker(
                result.requiredCurrentAmps, correctedAmpacity, breakerRatings);
            if (breaker <= 0.0) continue;
            result.suggestedCableSquareMm = option.sectionSquareMm;
            result.suggestedCorrectedAmpacityAmps = correctedAmpacity;
            result.suggestedBreakerAmps = breaker;
            result.suggestionAvailable = true;
            if (result.voltageDropCalculated) {
                const double phaseFactor = circuit.phases == 3
                    ? std::sqrt(3.0) : 2.0;
                const double powerFactor =
                    std::max(0.0, std::min(1.0, circuit.powerFactor));
                const double dropVolts =
                    phaseFactor * resistivityOhmSquareMmPerMeter *
                    result.pathLengthMeters * result.requiredCurrentAmps * powerFactor /
                    result.suggestedCableSquareMm;
                result.suggestedVoltageDropPercent =
                    dropVolts / circuit.voltage * 100.0;
            }
            break;
        }

        const double configuredBaseAmpacity = ampacityFor(
            result.configuredCableSquareMm, ampacityTable);
        result.configuredCorrectedAmpacityAmps =
            configuredBaseAmpacity * correction;
        const bool sectionConfigured = result.configuredCableSquareMm > 0.0;
        const bool breakerConfigured = result.configuredBreakerAmps > 0.0;
        const bool sectionInTable = configuredBaseAmpacity > 0.0;
        const bool useSectionOk = result.configuredCableSquareMm + 1.0e-9 >=
                                  result.minimumUseSectionSquareMm;
        const bool currentOk = result.configuredCorrectedAmpacityAmps + 1.0e-9 >=
                               result.requiredCurrentAmps;
        const bool breakerLowerOk = result.configuredBreakerAmps + 1.0e-9 >=
                                    result.requiredCurrentAmps;
        const bool breakerUpperOk = result.configuredBreakerAmps <=
                                    result.configuredCorrectedAmpacityAmps + 1.0e-9;
        const bool voltageDropOk = !result.voltageDropCalculated ||
            result.configuredCableSquareMm + 1.0e-9 >=
                result.minimumVoltageDropSectionSquareMm;
        result.currentConfigurationOk =
            sectionConfigured && breakerConfigured && sectionInTable &&
            useSectionOk && currentOk && breakerLowerOk && breakerUpperOk &&
            voltageDropOk;

        if (!result.suggestionAvailable) {
            result.status = QStringLiteral("Sem combinação disponível nas tabelas");
        } else if (result.currentConfigurationOk) {
            result.status = result.voltageDropCalculated
                ? QStringLiteral("Cadastro atual atende aos critérios informados")
                : QStringLiteral("Cadastro atual atende; queda sem percurso");
        } else if (!sectionConfigured || !breakerConfigured) {
            result.status = QStringLiteral("Cadastro incompleto; sugestão disponível");
        } else if (!sectionInTable) {
            result.status = QStringLiteral("Seção atual ausente da tabela; sugestão disponível");
        } else if (!useSectionOk) {
            result.status = QStringLiteral("Seção atual abaixo do mínimo informado");
        } else if (!currentOk) {
            result.status = QStringLiteral("Cabo atual não atende à corrente corrigida");
        } else if (!breakerLowerOk) {
            result.status = QStringLiteral("Disjuntor atual abaixo da corrente de projeto");
        } else if (!breakerUpperOk) {
            result.status = QStringLiteral("Disjuntor atual acima da capacidade do cabo");
        } else if (!voltageDropOk) {
            result.status = QStringLiteral("Seção atual não atende à queda informada");
        } else {
            result.status = QStringLiteral("Revisar cadastro atual");
        }
        results.append(result);
    }

    std::sort(results.begin(), results.end(),
              [](const CircuitSizingResult &left,
                 const CircuitSizingResult &right) {
                  return left.circuit < right.circuit;
              });
    return results;
}

QString CircuitSizingAnalyzer::buildCsv(
    const QList<CircuitSizingResult> &results,
    const QString &drawingUnitLabel,
    double resistivityOhmSquareMmPerMeter,
    double voltageDropLimitPercent,
    double capacityCorrectionFactor,
    double designMarginPercent,
    double minimumLightingSectionSquareMm,
    double minimumOtherSectionSquareMm,
    const QString &ampacityTable,
    const QString &breakerTable)
{
    QStringList rows;
    rows << csvRow({QStringLiteral("DIMENSIONAMENTO ASSISTIDO DE CIRCUITOS ELECTRICAD")});
    rows << csvRow({QStringLiteral("Tabela base"),
                    QStringLiteral("B1, cobre, isolação 70 °C, ambiente 30 °C, dois condutores carregados")});
    rows << csvRow({QStringLiteral("Unidade do desenho"), drawingUnitLabel});
    rows << csvRow({QStringLiteral("Resistividade (ohm.mm²/m)"),
                    number(resistivityOhmSquareMmPerMeter, 5)});
    rows << csvRow({QStringLiteral("Limite de queda (%)"),
                    number(voltageDropLimitPercent)});
    rows << csvRow({QStringLiteral("Fator de correção da capacidade"),
                    number(capacityCorrectionFactor)});
    rows << csvRow({QStringLiteral("Margem sobre a corrente (%)"),
                    number(designMarginPercent)});
    rows << csvRow({QStringLiteral("Seção mínima iluminação (mm²)"),
                    number(minimumLightingSectionSquareMm)});
    rows << csvRow({QStringLiteral("Seção mínima demais circuitos (mm²)"),
                    number(minimumOtherSectionSquareMm)});
    rows << csvRow({QStringLiteral("Tabela seção=capacidade (A)"), ampacityTable});
    rows << csvRow({QStringLiteral("Disjuntores disponíveis (A)"), breakerTable});
    rows << QString();
    rows << csvRow({QStringLiteral("Circuito"),
                    QStringLiteral("Descrição"),
                    QStringLiteral("Tensão (V)"),
                    QStringLiteral("Fases"),
                    QStringLiteral("Carga aparente (VA)"),
                    QStringLiteral("Corrente calculada (A)"),
                    QStringLiteral("Corrente com margem (A)"),
                    QStringLiteral("Maior percurso (m)"),
                    QStringLiteral("Cabo atual (mm²)"),
                    QStringLiteral("Disjuntor atual (A)"),
                    QStringLiteral("Iz atual corrigida (A)"),
                    QStringLiteral("Mínimo por uso (mm²)"),
                    QStringLiteral("Mínimo por queda (mm²)"),
                    QStringLiteral("Cabo sugerido (mm²)"),
                    QStringLiteral("Iz sugerida corrigida (A)"),
                    QStringLiteral("Disjuntor sugerido (A)"),
                    QStringLiteral("Queda com cabo sugerido (%)"),
                    QStringLiteral("Cadastro atual"),
                    QStringLiteral("Situação")});
    for (const CircuitSizingResult &result : results) {
        rows << csvRow({result.circuit,
                        result.description,
                        result.voltage > 0 ? QString::number(result.voltage) : QString(),
                        result.phases > 0 ? QString::number(result.phases) : QString(),
                        number(result.apparentPowerVA),
                        number(result.designCurrentAmps),
                        number(result.requiredCurrentAmps),
                        result.pathLengthMeters > 0.0
                            ? number(result.pathLengthMeters) : QString(),
                        result.configuredCableSquareMm > 0.0
                            ? number(result.configuredCableSquareMm) : QString(),
                        result.configuredBreakerAmps > 0.0
                            ? number(result.configuredBreakerAmps) : QString(),
                        result.configuredCorrectedAmpacityAmps > 0.0
                            ? number(result.configuredCorrectedAmpacityAmps) : QString(),
                        number(result.minimumUseSectionSquareMm),
                        result.voltageDropCalculated
                            ? number(result.minimumVoltageDropSectionSquareMm) : QString(),
                        result.suggestionAvailable
                            ? number(result.suggestedCableSquareMm) : QString(),
                        result.suggestionAvailable
                            ? number(result.suggestedCorrectedAmpacityAmps) : QString(),
                        result.suggestionAvailable
                            ? number(result.suggestedBreakerAmps) : QString(),
                        result.suggestionAvailable && result.voltageDropCalculated
                            ? number(result.suggestedVoltageDropPercent) : QString(),
                        result.currentConfigurationOk
                            ? QStringLiteral("Atende") : QStringLiteral("Revisar"),
                        result.status});
    }
    rows << QString();
    rows << csvRow({QStringLiteral("OBSERVAÇÃO"),
                    QStringLiteral("Cálculo assistido baseado nos parâmetros informados. Confirme método de instalação, fatores de correção, proteção, curto-circuito e critérios aplicáveis antes de executar o projeto.")});
    return rows.join(QStringLiteral("\r\n")) + QStringLiteral("\r\n");
}

double CircuitSizingAnalyzer::longestCircuitPathMeters(
    const QString &circuit,
    const QList<ElectricalPoint> &points,
    const QList<WiringConnection> &connections,
    double drawingUnitToMeters)
{
    QSet<QString> loadIds;
    for (const ElectricalPoint &point : points) {
        if (point.type == QStringLiteral("INT") ||
            point.type == QStringLiteral("CX")) continue;
        if (normalizedId(point.circuit) != normalizedId(circuit)) continue;
        loadIds.insert(point.id);
    }
    return longestLoadPath(circuit, loadIds, connections, drawingUnitToMeters);
}

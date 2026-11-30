#include "conduit_sizing.h"

#include <QMap>
#include <QPair>
#include <QPointF>
#include <QRegularExpression>
#include <QSet>
#include <QStringList>

#include <algorithm>
#include <cmath>

namespace {

constexpr double kPi = 3.14159265358979323846;
// sen(5 graus): tolerância angular para considerar dois trechos paralelos.
constexpr double kParallelSine = 0.0871557;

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

double localizedDouble(QString value, bool *ok)
{
    return value.trimmed().replace(QLatin1Char(','), QLatin1Char('.')).toDouble(ok);
}

QString conductorsFor(const CircuitSummary &circuit,
                      const WiringConnection &connection)
{
    switch (connection.conductorRole) {
    case WiringConductorRole::ParallelPhase: {
        QStringList parts {QStringLiteral("F")};
        if (circuit.protectiveEarth) parts << QStringLiteral("T");
        return parts.join(QLatin1Char('+'));
    }
    case WiringConductorRole::ParallelTravelers: {
        QStringList parts {QStringLiteral("V1"), QStringLiteral("V2")};
        if (circuit.protectiveEarth) parts << QStringLiteral("T");
        return parts.join(QLatin1Char('+'));
    }
    case WiringConductorRole::ParallelReturn: {
        QStringList parts {QStringLiteral("R")};
        if (circuit.protectiveEarth) parts << QStringLiteral("T");
        return parts.join(QLatin1Char('+'));
    }
    case WiringConductorRole::SimpleSwitch:
        return ElectricalModel::conductorSet(
            circuit, true, std::max(0, connection.returnGroups.size() - 1));
    case WiringConductorRole::Circuit:
        return ElectricalModel::conductorSet(
            circuit, false, connection.returnGroups.size());
    }
    return QString();
}

int conductorCount(const QString &conductors)
{
    const QString normalized = conductors.trimmed().toUpper();
    if (normalized.isEmpty()) return 0;

    const QStringList tokens = normalized.split(QLatin1Char('+'), Qt::SkipEmptyParts);
    if (tokens.size() == 1 && !normalized.contains(QLatin1Char('+')) &&
        !normalized.at(0).isDigit() && normalized != QStringLiteral("PE")) {
        QString compact = normalized;
        compact.replace(QStringLiteral("PE"), QStringLiteral("T"));
        compact.remove(QRegularExpression(QStringLiteral("[^FNTRV]")));
        return compact.size();
    }

    static const QRegularExpression multiplier(
        QStringLiteral("^(\\d+)[A-Z].*$"));
    int count = 0;
    for (const QString &rawToken : tokens) {
        const QString token = rawToken.trimmed();
        if (token.isEmpty()) continue;
        const auto match = multiplier.match(token);
        count += match.hasMatch() ? std::max(1, match.captured(1).toInt()) : 1;
    }
    return count;
}

double connectionLength(const WiringConnection &connection,
                        double drawingUnitToMeters)
{
    QList<QPointF> path;
    path.append(QPointF(connection.x1, connection.y1));
    for (const QPointF &waypoint : connection.waypoints) {
        if (waypoint != path.last()) path.append(waypoint);
    }
    const QPointF end(connection.x2, connection.y2);
    if (end != path.last()) path.append(end);

    double result = 0.0;
    for (int index = 1; index < path.size(); ++index) {
        result += std::hypot(path.at(index).x() - path.at(index - 1).x(),
                             path.at(index).y() - path.at(index - 1).y());
    }
    return result * std::max(0.0, drawingUnitToMeters);
}

QString endpointLabel(const QString &id,
                      const QMap<QString, ElectricalPoint> &points)
{
    if (id.isEmpty()) return QStringLiteral("QD");
    const auto point = points.constFind(id);
    if (point == points.constEnd()) return id.left(8);

    QString label = point->description.trimmed();
    if (label.isEmpty()) label = ElectricalModel::typeLabel(point->type);
    if (!point->room.trimmed().isEmpty()) {
        label += QStringLiteral(" (%1)").arg(point->room.trimmed());
    }
    return label;
}

double cableOuterDiameter(double section,
                          const QList<CableDiameterOption> &options)
{
    for (const CableDiameterOption &option : options) {
        if (std::abs(option.sectionSquareMm - section) < 0.0001) {
            return option.outerDiameterMm;
        }
    }
    return 0.0;
}


int segmentLevel(const WiringConnection &connection, int index)
{
    if (connection.ceilingSegments.size() != connection.waypoints.size() + 1 ||
        index < 0 || index >= connection.ceilingSegments.size()) return -1;
    return connection.ceilingSegments.at(index) ? 1 : 0;
}

bool levelsMayShare(const WiringConnection &a, int segmentA,
                    const WiringConnection &b, int segmentB)
{
    const int first = segmentLevel(a, segmentA);
    const int second = segmentLevel(b, segmentB);
    // Legado/manual sem plano declarado: conserva a hipótese de agrupamento.
    return first < 0 || second < 0 || first == second;
}

QList<QPointF> connectionPath(const WiringConnection &connection)
{
    QList<QPointF> path;
    path.append(QPointF(connection.x1, connection.y1));
    for (const QPointF &waypoint : connection.waypoints) {
        if (waypoint != path.last()) path.append(waypoint);
    }
    const QPointF end(connection.x2, connection.y2);
    if (end != path.last()) path.append(end);
    return path;
}

// Dois trechos ocupam o mesmo eletroduto quando são praticamente paralelos,
// estão a menos de uma tolerância um do outro e se sobrepõem ao longo do
// percurso. Encostar apenas em um vértice comum — como vários circuitos
// partindo do QD — não caracteriza duto compartilhado.
bool segmentsShareConduit(const QPointF &a1, const QPointF &b1,
                          const QPointF &a2, const QPointF &b2,
                          double tolerance)
{
    const double dx1 = b1.x() - a1.x();
    const double dy1 = b1.y() - a1.y();
    const double dx2 = b2.x() - a2.x();
    const double dy2 = b2.y() - a2.y();
    const double len1 = std::hypot(dx1, dy1);
    const double len2 = std::hypot(dx2, dy2);
    if (len1 <= tolerance || len2 <= tolerance) return false;

    const double ux = dx1 / len1;
    const double uy = dy1 / len1;

    if (std::abs(ux * dy2 - uy * dx2) / len2 > kParallelSine) return false;

    const auto perpendicular = [&](const QPointF &point) {
        return std::abs(ux * (point.y() - a1.y()) - uy * (point.x() - a1.x()));
    };
    if (perpendicular(a2) > tolerance || perpendicular(b2) > tolerance) {
        return false;
    }

    const auto projection = [&](const QPointF &point) {
        return ux * (point.x() - a1.x()) + uy * (point.y() - a1.y());
    };
    const double first = projection(a2);
    const double second = projection(b2);
    const double low = std::max(0.0, std::min(first, second));
    const double high = std::min(len1, std::max(first, second));
    return high - low > tolerance;
}

// Quanto de a1→b1, medido a partir de a1, a projeção de a2→b2 cobre. Só
// faz sentido para trechos que segmentsShareConduit já aceitou.
QPair<double, double> coveredInterval(const QPointF &a1, const QPointF &b1,
                                      const QPointF &a2, const QPointF &b2)
{
    const double length = std::hypot(b1.x() - a1.x(), b1.y() - a1.y());
    const double ux = (b1.x() - a1.x()) / length;
    const double uy = (b1.y() - a1.y()) / length;
    const auto projection = [&](const QPointF &point) {
        return ux * (point.x() - a1.x()) + uy * (point.y() - a1.y());
    };
    const double first = projection(a2);
    const double second = projection(b2);
    return qMakePair(std::max(0.0, std::min(first, second)),
                     std::min(length, std::max(first, second)));
}

// Menor DN cadastrado em que o feixe cabe dentro do limite de ocupação.
// Sem nenhum, fica o maior, marcado como acima do limite.
void chooseConduit(ConduitSizingResult *result,
                   double fillLimitPercent,
                   const QList<ConduitDiameterOption> &conduitDiameters)
{
    const double fillFraction = fillLimitPercent / 100.0;
    result->requiredInnerDiameterMm = std::sqrt(
        4.0 * result->bundleOccupiedAreaSquareMm / (kPi * fillFraction));

    const ConduitDiameterOption *selected = nullptr;
    for (const ConduitDiameterOption &option : conduitDiameters) {
        const double conduitArea = kPi * option.innerDiameterMm *
                                   option.innerDiameterMm / 4.0;
        if (result->bundleOccupiedAreaSquareMm <= conduitArea * fillFraction) {
            selected = &option;
            break;
        }
    }
    if (!selected) selected = &conduitDiameters.last();

    result->nominalConduitDiameterMm = selected->nominalDiameterMm;
    result->innerConduitDiameterMm = selected->innerDiameterMm;
    const double selectedArea = kPi * selected->innerDiameterMm *
                                selected->innerDiameterMm / 4.0;
    result->fillPercent = selectedArea > 0.0
        ? result->bundleOccupiedAreaSquareMm / selectedArea * 100.0 : 0.0;
    result->withinLimit = result->fillPercent <= fillLimitPercent + 1.0e-9;
    if (!result->withinLimit) {
        result->status = QStringLiteral("Acima dos DN cadastrados");
    } else if (!result->sharedCircuits.isEmpty()) {
        result->status = QStringLiteral("DN dimensionado com %1")
                             .arg(result->sharedCircuits.join(QStringLiteral(", ")));
    } else {
        result->status = QStringLiteral("DN sugerido dentro do limite");
    }
}

// Comprimento da união dos intervalos, sem contar duas vezes a sobreposição.
double unionLength(QList<QPair<double, double>> intervals)
{
    std::sort(intervals.begin(), intervals.end());
    double total = 0.0;
    bool open = false;
    double start = 0.0;
    double end = 0.0;
    for (const QPair<double, double> &interval : intervals) {
        if (interval.second <= interval.first) continue;
        if (open && interval.first <= end) {
            end = std::max(end, interval.second);
            continue;
        }
        if (open) total += end - start;
        start = interval.first;
        end = interval.second;
        open = true;
    }
    if (open) total += end - start;
    return total;
}
} // namespace

QString ConduitSizingAnalyzer::defaultCableDiameterTable()
{
    return QStringLiteral(
        "1=2,7;1,5=3;2,5=4;4=4;6=5;10=6;16=7;25=9;35=10");
}

QString ConduitSizingAnalyzer::defaultConduitDiameterTable()
{
    return QStringLiteral("20=15,8;25=19,4;32=25,6");
}

QList<CableDiameterOption> ConduitSizingAnalyzer::parseCableDiameters(
    const QString &text, bool *ok)
{
    bool valid = true;
    QList<CableDiameterOption> result;
    const QStringList entries = text.split(
        QRegularExpression(QStringLiteral("[;\\n]+")), Qt::SkipEmptyParts);
    for (const QString &entry : entries) {
        const QStringList pair = entry.split(QLatin1Char('='));
        bool sectionOk = false;
        bool diameterOk = false;
        const double section = pair.size() == 2
            ? localizedDouble(pair.at(0), &sectionOk) : 0.0;
        const double diameter = pair.size() == 2
            ? localizedDouble(pair.at(1), &diameterOk) : 0.0;
        if (!sectionOk || !diameterOk || section <= 0.0 || diameter <= 0.0) {
            valid = false;
            continue;
        }
        result.append({section, diameter});
    }
    std::sort(result.begin(), result.end(),
              [](const CableDiameterOption &left,
                 const CableDiameterOption &right) {
                  return left.sectionSquareMm < right.sectionSquareMm;
              });
    if (result.isEmpty()) valid = false;
    if (ok) *ok = valid;
    return result;
}

QList<ConduitDiameterOption> ConduitSizingAnalyzer::parseConduitDiameters(
    const QString &text, bool *ok)
{
    bool valid = true;
    QList<ConduitDiameterOption> result;
    const QStringList entries = text.split(
        QRegularExpression(QStringLiteral("[;\\n]+")), Qt::SkipEmptyParts);
    for (const QString &entry : entries) {
        const QStringList pair = entry.split(QLatin1Char('='));
        bool nominalOk = false;
        bool innerOk = false;
        const double nominal = pair.size() == 2
            ? localizedDouble(pair.at(0), &nominalOk) : 0.0;
        const double inner = pair.size() == 2
            ? localizedDouble(pair.at(1), &innerOk) : 0.0;
        if (!nominalOk || !innerOk || nominal <= 0.0 || inner <= 0.0) {
            valid = false;
            continue;
        }
        result.append({nominal, inner});
    }
    std::sort(result.begin(), result.end(),
              [](const ConduitDiameterOption &left,
                 const ConduitDiameterOption &right) {
                  return left.innerDiameterMm < right.innerDiameterMm;
              });
    if (result.isEmpty()) valid = false;
    if (ok) *ok = valid;
    return result;
}


QMap<QString, int> ConduitSizingAnalyzer::groupedCircuitCounts(
    const QList<WiringConnection> &connections,
    double drawingUnitToMeters,
    double sharedPathToleranceMeters)
{
    QMap<QString, int> result;
    const double tolerance = drawingUnitToMeters > 0.0
        ? std::max(0.0, sharedPathToleranceMeters) / drawingUnitToMeters
        : 0.0;

    QList<QList<QPointF>> paths;
    for (const WiringConnection &connection : connections) {
        paths.append(connectionPath(connection));
        const QString circuit = normalizedId(connection.circuit);
        if (!circuit.isEmpty() && !result.contains(circuit)) {
            result.insert(circuit, 1);
        }
    }
    if (tolerance <= 0.0) return result;

    // Para cada circuito, a maior quantidade de circuitos distintos que
    // dividem um mesmo trecho do seu percurso. É o agrupamento que vale
    // para a correção de capacidade: manda o trecho mais concorrido.
    for (int index = 0; index < connections.size(); ++index) {
        const QString circuit = normalizedId(connections.at(index).circuit);
        if (circuit.isEmpty()) continue;
        const QList<QPointF> &own = paths.at(index);
        for (int segment = 1; segment < own.size(); ++segment) {
            QSet<QString> sharing;
            sharing.insert(circuit);
            for (int other = 0; other < connections.size(); ++other) {
                if (other == index) continue;
                const QString partner = normalizedId(connections.at(other).circuit);
                if (partner.isEmpty() || sharing.contains(partner)) continue;
                const QList<QPointF> &path = paths.at(other);
                for (int step = 1; step < path.size(); ++step) {
                    if (!levelsMayShare(connections.at(index), segment - 1, connections.at(other), step - 1)) continue;
                    if (segmentsShareConduit(own.at(segment - 1),
                                             own.at(segment),
                                             path.at(step - 1),
                                             path.at(step),
                                             tolerance)) {
                        sharing.insert(partner);
                        break;
                    }
                }
            }
            if (sharing.size() > result.value(circuit, 1)) {
                result.insert(circuit, sharing.size());
            }
        }
    }
    return result;
}

QList<double> ConduitSizingAnalyzer::exclusiveLengths(
    const QList<WiringConnection> &connections,
    const QList<double> &nominalDiameters,
    double drawingUnitToMeters,
    double sharedPathToleranceMeters)
{
    const double tolerance = drawingUnitToMeters > 0.0
        ? std::max(0.0, sharedPathToleranceMeters) / drawingUnitToMeters
        : 0.0;
    const auto diameter = [&nominalDiameters](int index) {
        return index < nominalDiameters.size() ? nominalDiameters.at(index) : 0.0;
    };

    QList<int> order;
    for (int index = 0; index < connections.size(); ++index) order.append(index);
    std::stable_sort(order.begin(), order.end(), [&](int left, int right) {
        return diameter(left) > diameter(right);
    });

    QList<double> result;
    for (int index = 0; index < connections.size(); ++index) result.append(0.0);
    struct CountedSegment { QPointF start; QPointF end; int level; };
    QList<CountedSegment> counted;
    for (int index : order) {
        const QList<QPointF> path = connectionPath(connections.at(index));
        double exclusive = 0.0;
        for (int step = 1; step < path.size(); ++step) {
            const QPointF &start = path.at(step - 1);
            const QPointF &end = path.at(step);
            const double length =
                std::hypot(end.x() - start.x(), end.y() - start.y());
            QList<QPair<double, double>> covered;
            if (tolerance > 0.0) {
                for (const CountedSegment &segment : counted) {
                    // Não desconta metragem entre planos diferentes ou entre
                    // um plano conhecido e outro ainda não declarado.
                    if (segment.level != segmentLevel(connections.at(index), step - 1)) continue;
                    if (segmentsShareConduit(start, end, segment.start,
                                             segment.end, tolerance)) {
                        covered.append(coveredInterval(
                            start, end, segment.start, segment.end));
                    }
                }
            }
            exclusive += std::max(0.0, length - unionLength(covered));
        }
        for (int step = 1; step < path.size(); ++step) {
            counted.append({path.at(step - 1), path.at(step), segmentLevel(connections.at(index), step - 1)});
        }
        result[index] = exclusive;
    }
    return result;
}
QList<ConduitSizingResult> ConduitSizingAnalyzer::analyze(
    const QList<ElectricalPoint> &points,
    const QList<CircuitSummary> &circuits,
    const QList<WiringConnection> &connections,
    double drawingUnitToMeters,
    double fillLimitPercent,
    double cableDiameterAdjustmentPercent,
    double sharedPathToleranceMeters,
    const QList<CableDiameterOption> &cableDiameters,
    const QList<ConduitDiameterOption> &conduitDiameters)
{
    QMap<QString, CircuitSummary> circuitById;
    for (const CircuitSummary &circuit : circuits) {
        circuitById.insert(normalizedId(circuit.id), circuit);
    }
    QMap<QString, ElectricalPoint> pointById;
    for (const ElectricalPoint &point : points) pointById.insert(point.id, point);

    QList<ConduitSizingResult> results;
    const double fillFraction = fillLimitPercent / 100.0;
    const double diameterFactor =
        1.0 + std::max(0.0, cableDiameterAdjustmentPercent) / 100.0;

    // Primeira passagem: dados e validação de cada ligação isoladamente.
    for (int index = 0; index < connections.size(); ++index) {
        const WiringConnection &connection = connections.at(index);
        ConduitSizingResult result;
        result.connectionIndex = index;
        result.circuit = connection.circuit;
        result.fromPointId = connection.fromPointId;
        result.toPointId = connection.toPointId;
        result.fromLabel = endpointLabel(connection.fromPointId, pointById);
        result.toLabel = endpointLabel(connection.toPointId, pointById);
        result.lengthMeters = connectionLength(connection, drawingUnitToMeters);

        const auto circuit = circuitById.constFind(normalizedId(connection.circuit));
        if (circuit == circuitById.constEnd() || !circuit->configured) {
            result.status = QStringLiteral("Circuito não configurado");
            results.append(result);
            continue;
        }
        result.cableSectionSquareMm = circuit->cableSquareMm;
        result.conductors = conductorsFor(*circuit, connection);
        result.conductorCount = conductorCount(result.conductors);

        if (result.cableSectionSquareMm <= 0.0) {
            result.status = QStringLiteral("Seção do cabo pendente");
            results.append(result);
            continue;
        }
        if (result.conductorCount <= 0) {
            result.status = QStringLiteral("Composição de condutores pendente");
            results.append(result);
            continue;
        }
        if (fillFraction <= 0.0 || fillFraction >= 1.0) {
            result.status = QStringLiteral("Limite de ocupação inválido");
            results.append(result);
            continue;
        }
        if (conduitDiameters.isEmpty()) {
            result.status = QStringLiteral("Tabela de eletrodutos vazia");
            results.append(result);
            continue;
        }

        result.cableOuterDiameterMm =
            cableOuterDiameter(result.cableSectionSquareMm, cableDiameters) *
            diameterFactor;
        if (result.cableOuterDiameterMm <= 0.0) {
            result.status = QStringLiteral("Diâmetro externo não cadastrado para a seção");
            results.append(result);
            continue;
        }

        const double cableArea = kPi * result.cableOuterDiameterMm *
                                 result.cableOuterDiameterMm / 4.0;
        result.occupiedAreaSquareMm = result.conductorCount * cableArea;
        result.calculated = true;
        results.append(result);
    }

    // Segunda passagem: agrupa as ligações que dividem o mesmo eletroduto.
    // O trecho que manda no dimensionamento é o mais carregado do percurso.
    const double tolerance = drawingUnitToMeters > 0.0
        ? std::max(0.0, sharedPathToleranceMeters) / drawingUnitToMeters
        : 0.0;
    QList<QList<QPointF>> paths;
    for (const WiringConnection &connection : connections) {
        paths.append(connectionPath(connection));
    }

    for (int index = 0; index < results.size(); ++index) {
        ConduitSizingResult &result = results[index];
        result.bundleOccupiedAreaSquareMm = result.occupiedAreaSquareMm;
        result.bundleConductorCount = result.conductorCount;
        if (!result.calculated || tolerance <= 0.0) continue;

        const QList<QPointF> &own = paths.at(index);
        for (int segment = 1; segment < own.size(); ++segment) {
            double area = result.occupiedAreaSquareMm;
            int count = result.conductorCount;
            QStringList shared;
            for (int other = 0; other < results.size(); ++other) {
                if (other == index) continue;
                const ConduitSizingResult &partner = results.at(other);
                if (!partner.calculated) continue;
                const QList<QPointF> &path = paths.at(other);
                bool coincides = false;
                for (int step = 1; step < path.size() && !coincides; ++step) {
                    if (!levelsMayShare(connections.at(index), segment - 1, connections.at(other), step - 1)) continue;
                    coincides = segmentsShareConduit(own.at(segment - 1),
                                                     own.at(segment),
                                                     path.at(step - 1),
                                                     path.at(step),
                                                     tolerance);
                }
                if (!coincides) continue;
                area += partner.occupiedAreaSquareMm;
                count += partner.conductorCount;
                if (!partner.circuit.isEmpty() &&
                    normalizedId(partner.circuit) != normalizedId(result.circuit) &&
                    !shared.contains(partner.circuit)) {
                    shared.append(partner.circuit);
                }
            }
            if (area > result.bundleOccupiedAreaSquareMm) {
                result.bundleOccupiedAreaSquareMm = area;
                result.bundleConductorCount = count;
                shared.sort();
                result.sharedCircuits = shared;
            }
        }
    }

    // Terceira passagem: escolhe o DN pela área do feixe, não pela ligação.
    for (ConduitSizingResult &result : results) {
        if (result.calculated) {
            chooseConduit(&result, fillLimitPercent, conduitDiameters);
        }
    }

    // Quarta passagem: o trecho que vários circuitos dividem entra uma vez
    // só nos metros de eletroduto, com o maior diâmetro entre eles.
    QList<double> diameters;
    for (const ConduitSizingResult &result : results) {
        diameters.append(result.calculated ? result.nominalConduitDiameterMm : 0.0);
    }
    const QList<double> exclusive = exclusiveLengths(
        connections, diameters, drawingUnitToMeters, sharedPathToleranceMeters);
    for (int index = 0; index < results.size(); ++index) {
        results[index].exclusiveLengthMeters =
            exclusive.at(index) * std::max(0.0, drawingUnitToMeters);
    }
    return results;
}

QList<ConduitSizingResult> ConduitSizingAnalyzer::analyzeFeeders(
    const QList<BoardConfig> &boards,
    double fillLimitPercent,
    double cableDiameterAdjustmentPercent,
    const QList<CableDiameterOption> &cableDiameters,
    const QList<ConduitDiameterOption> &conduitDiameters)
{
    const double fillFraction = fillLimitPercent / 100.0;
    const double diameterFactor =
        1.0 + std::max(0.0, cableDiameterAdjustmentPercent) / 100.0;

    QList<ConduitSizingResult> results;
    for (const BoardConfig &board : boards) {
        ConduitSizingResult result;
        result.feederBoardId = normalizedId(board.id);
        result.circuit = QStringLiteral("ALIM. %1").arg(result.feederBoardId);
        result.fromLabel = board.supplierId.trimmed().isEmpty()
            ? QStringLiteral("Entrada") : normalizedId(board.supplierId);
        result.toLabel = result.feederBoardId;
        result.conductors = ElectricalModel::boardConductorSet(board);
        result.cableSectionSquareMm = board.feederPhaseSquareMm;
        result.lengthMeters = std::max(0.0, board.feederLengthMeters);
        result.exclusiveLengthMeters = result.lengthMeters;

        // Cada condutor com a seção cadastrada para a sua função.
        QList<double> sections;
        for (int phase = 0; phase < std::max(1, std::min(3, board.phases)); ++phase) {
            sections << board.feederPhaseSquareMm;
        }
        if (board.neutralRequired) sections << board.feederNeutralSquareMm;
        if (board.protectiveEarth) sections << board.feederProtectiveEarthSquareMm;
        result.conductorCount = sections.size();

        if (std::any_of(sections.cbegin(), sections.cend(),
                        [](double section) { return section <= 0.0; })) {
            result.status = QStringLiteral("Seções do alimentador pendentes");
            results.append(result);
            continue;
        }
        if (fillFraction <= 0.0 || fillFraction >= 1.0) {
            result.status = QStringLiteral("Limite de ocupação inválido");
            results.append(result);
            continue;
        }
        if (conduitDiameters.isEmpty()) {
            result.status = QStringLiteral("Tabela de eletrodutos vazia");
            results.append(result);
            continue;
        }

        result.cableOuterDiameterMm =
            cableOuterDiameter(board.feederPhaseSquareMm, cableDiameters) *
            diameterFactor;
        double area = 0.0;
        bool diametersKnown = true;
        for (const double section : sections) {
            const double diameter =
                cableOuterDiameter(section, cableDiameters) * diameterFactor;
            if (diameter <= 0.0) {
                diametersKnown = false;
                break;
            }
            area += kPi * diameter * diameter / 4.0;
        }
        if (!diametersKnown) {
            result.status = QStringLiteral("Diâmetro externo não cadastrado para a seção");
            results.append(result);
            continue;
        }

        result.occupiedAreaSquareMm = area;
        result.bundleOccupiedAreaSquareMm = area;
        result.bundleConductorCount = result.conductorCount;
        result.calculated = true;
        chooseConduit(&result, fillLimitPercent, conduitDiameters);
        results.append(result);
    }
    return results;
}

QString ConduitSizingAnalyzer::buildCsv(
    const QList<ConduitSizingResult> &results,
    const QString &drawingUnitLabel,
    double fillLimitPercent,
    double cableDiameterAdjustmentPercent,
    double sharedPathToleranceMeters,
    const QString &cableDiameterTable,
    const QString &conduitDiameterTable)
{
    QStringList rows;
    rows << csvRow({QStringLiteral("DIMENSIONAMENTO DE ELETRODUTOS ELECTRICAD")});
    rows << csvRow({QStringLiteral("Método"),
                    QStringLiteral("Soma das áreas externas dos condutores no trecho mais carregado, incluindo circuitos que dividem o mesmo eletroduto")});
    rows << csvRow({QStringLiteral("Unidade do desenho"), drawingUnitLabel});
    rows << csvRow({QStringLiteral("Limite de ocupação (%)"),
                    number(fillLimitPercent)});
    rows << csvRow({QStringLiteral("Acréscimo no diâmetro dos cabos (%)"),
                    number(cableDiameterAdjustmentPercent)});
    rows << csvRow({QStringLiteral("Tolerância de percurso compartilhado (m)"),
                    number(sharedPathToleranceMeters)});
    rows << csvRow({QStringLiteral("Tabela seção=diâmetro externo (mm)"),
                    cableDiameterTable});
    rows << csvRow({QStringLiteral("Tabela DN=diâmetro interno (mm)"),
                    conduitDiameterTable});
    rows << QString();
    rows << csvRow({QStringLiteral("Circuito"),
                    QStringLiteral("Origem"),
                    QStringLiteral("Destino"),
                    QStringLiteral("Condutores"),
                    QStringLiteral("Quantidade"),
                    QStringLiteral("Seção (mm²)"),
                    QStringLiteral("Diâmetro externo do cabo (mm)"),
                    QStringLiteral("Área ocupada (mm²)"),
                    QStringLiteral("Compartilha com"),
                    QStringLiteral("Área do feixe (mm²)"),
                    QStringLiteral("Condutores no feixe"),
                    QStringLiteral("DI mínimo (mm)"),
                    QStringLiteral("DN verificado (mm)"),
                    QStringLiteral("DI verificado (mm)"),
                    QStringLiteral("Ocupação (%)"),
                    QStringLiteral("Comprimento (m)"),
                    QStringLiteral("Situação")});

    QMap<double, double> lengthByNominal;
    for (const ConduitSizingResult &result : results) {
        const QString dash;
        QString nominal;
        if (result.calculated && result.nominalConduitDiameterMm > 0.0) {
            nominal = result.withinLimit
                ? QStringLiteral("DN%1").arg(number(result.nominalConduitDiameterMm))
                : QStringLiteral("> DN%1").arg(number(result.nominalConduitDiameterMm));
        }
        rows << csvRow({result.circuit,
                        result.fromLabel,
                        result.toLabel,
                        result.conductors,
                        result.conductorCount > 0
                            ? QString::number(result.conductorCount) : dash,
                        result.cableSectionSquareMm > 0.0
                            ? number(result.cableSectionSquareMm) : dash,
                        result.cableOuterDiameterMm > 0.0
                            ? number(result.cableOuterDiameterMm) : dash,
                        result.calculated ? number(result.occupiedAreaSquareMm) : dash,
                        result.sharedCircuits.join(QStringLiteral(", ")),
                        result.calculated ? number(result.bundleOccupiedAreaSquareMm) : dash,
                        result.calculated
                            ? QString::number(result.bundleConductorCount) : dash,
                        result.calculated ? number(result.requiredInnerDiameterMm) : dash,
                        nominal,
                        result.calculated ? number(result.innerConduitDiameterMm) : dash,
                        result.calculated ? number(result.fillPercent) : dash,
                        result.lengthMeters > 0.0 ? number(result.lengthMeters) : dash,
                        result.status});
        if (result.calculated && result.withinLimit &&
            result.nominalConduitDiameterMm > 0.0) {
            lengthByNominal[result.nominalConduitDiameterMm] +=
                result.exclusiveLengthMeters;
        }
    }

    rows << QString();
    rows << csvRow({QStringLiteral("RESUMO DE ELETRODUTOS DIMENSIONADOS")});
    rows << csvRow({QStringLiteral("Diâmetro nominal"),
                    QStringLiteral("Comprimento calculado, trecho dividido uma vez (m)")});
    for (auto item = lengthByNominal.constBegin();
         item != lengthByNominal.constEnd(); ++item) {
        rows << csvRow({QStringLiteral("DN%1").arg(number(item.key())),
                        number(item.value())});
    }
    rows << QString();
    rows << csvRow({QStringLiteral("OBSERVAÇÃO"),
                    QStringLiteral("Ligações cujos percursos coincidem dentro da tolerância são dimensionadas como um único eletroduto, e no resumo esse trecho entra uma vez só, com o maior diâmetro. Confirme os diâmetros reais dos produtos e os critérios aplicáveis ao projeto.")});
    return rows.join(QStringLiteral("\r\n")) + QStringLiteral("\r\n");
}

#include "wall_routing.h"

#include <QPair>
#include <QVector>

#include <algorithm>
#include <cmath>
#include <limits>

namespace {

constexpr double kEpsilon = 1.0e-9;

double dot(const QPointF &a, const QPointF &b)
{
    return a.x() * b.x() + a.y() * b.y();
}

double cross(const QPointF &a, const QPointF &b)
{
    return a.x() * b.y() - a.y() * b.x();
}

double length(const QPointF &a)
{
    return std::hypot(a.x(), a.y());
}

QPointF at(const WallSegment &segment, double t)
{
    return segment.start + (segment.end - segment.start) * t;
}

double projection(const WallSegment &segment, const QPointF &point)
{
    const QPointF axis = segment.end - segment.start;
    const double squared = dot(axis, axis);
    return squared > kEpsilon ? std::max(0.0, std::min(1.0,
        dot(point - segment.start, axis) / squared)) : 0.0;
}

bool near(const QPointF &a, const QPointF &b, double tolerance)
{
    return length(a - b) <= tolerance;
}

bool visibleBranch(const QList<WallSegment> &axes, const QPointF &point,
                   const QPointF &anchor, double tolerance)
{
    const QPointF branch = anchor - point;
    const double branchLength = length(branch);
    if (branchLength <= tolerance) return true;
    const double margin = tolerance / branchLength;
    for (const auto &axis : axes) {
        const QPointF direction = axis.end - axis.start;
        const double axisLength = length(direction);
        if (axisLength <= kEpsilon) continue;
        const QPointF between = axis.start - point;
        const double denominator = cross(branch, direction);
        if (std::abs(denominator) < branchLength * axisLength * 1.0e-9) {
            if (std::abs(cross(branch / branchLength, between)) > tolerance) continue;
            const double a = dot(between, branch) / dot(branch, branch);
            const double b = dot(axis.end - point, branch) / dot(branch, branch);
            if (std::max(a, b) > margin && std::min(a, b) < 1.0 - margin) return false;
        } else {
            const double t = cross(between, direction) / denominator;
            const double u = cross(between, branch) / denominator;
            if (t > margin && t < 1.0 - margin &&
                u >= -kEpsilon && u <= 1.0 + kEpsilon) return false;
        }
    }
    return true;
}

struct Attachment {
    int segment;
    double t;
    double distance;
};

QList<Attachment> attachments(const QList<WallSegment> &axes, const QPointF &point,
                              bool onCeiling, double maximumDistance, double tolerance)
{
    QList<Attachment> result;
    for (int index = 0; index < axes.size(); ++index) {
        const auto &axis = axes.at(index);
        const QPointF direction = axis.end - axis.start;
        const double squared = dot(direction, direction);
        if (squared <= kEpsilon) continue;
        const double rawT = dot(point - axis.start, direction) / squared;
        // Não aponta o ramal do teto diagonalmente para a ponta de uma
        // parede: a projeção perpendicular precisa estar no trecho real.
        if (onCeiling && (rawT < 0.0 || rawT > 1.0)) continue;
        const double t = projection(axis, point);
        const QPointF anchor = at(axis, t);
        const double distance = length(point - anchor);
        if (onCeiling) {
            if (visibleBranch(axes, point, anchor, tolerance))
                result.append({index, t, distance});
        } else if (result.isEmpty() || distance < result.first().distance) {
            result = {{index, t, distance}};
        }
    }
    if (!onCeiling && !result.isEmpty() && maximumDistance > 0.0 &&
        result.first().distance > maximumDistance) result.clear();
    return result;
}

} // namespace

WallRoutingRules WallRouting::resolvedRules(const QList<WallSegment> &faces,
                                            const WallRoutingRules &rules)
{
    if (!rules.automaticLimits) return rules;
    WallRoutingRules result = rules;
    result.automaticLimits = false;
    result.minimumThicknessMeters = 0.08;
    result.maximumThicknessMeters = 0.30;
    result.maximumPointDistanceMeters = 0.45;
    const double unit = rules.drawingUnitToMeters;
    if (!std::isfinite(unit) || unit <= 0.0 || faces.size() > 1200 || rules.layer.isEmpty())
        return result;

    // Pares estreitos e compridos dão evidência de espessura. A faixa de
    // busca é uma heurística geométrica, não uma exigência normativa: ela
    // evita usar a largura de um cômodo como se fosse uma parede.
    struct Sample { double width; double weight; };
    QList<Sample> samples;
    double totalWeight = 0.0;
    for (int first = 0; first < faces.size(); ++first) {
        const auto &a = faces.at(first);
        const QPointF da = (a.end - a.start) * unit;
        const double la = length(da);
        if (!std::isfinite(la) || la < 0.4) continue;
        const QPointF direction = da / la;
        for (int second = first + 1; second < faces.size(); ++second) {
            const auto &b = faces.at(second);
            const QPointF db = (b.end - b.start) * unit;
            const double lb = length(db);
            if (!std::isfinite(lb) || lb < 0.4 || std::abs(cross(direction, db / lb)) > 0.015)
                continue;
            const QPointF offset = (b.start - a.start) * unit;
            const double b0 = dot(offset, direction);
            const double b1 = b0 + dot(db, direction);
            if (!std::isfinite(b0) || !std::isfinite(b1)) continue;
            const double low = std::max(0.0, std::min(b0, b1));
            const double high = std::min(la, std::max(b0, b1));
            const double overlap = high - low;
            if (overlap < 0.4) continue;
            const double lowWidth = std::abs(cross(direction, offset + db * ((low - b0) / (b1 - b0))));
            const double highWidth = std::abs(cross(direction, offset + db * ((high - b0) / (b1 - b0))));
            const double width = (lowWidth + highWidth) * 0.5;
            if (!std::isfinite(width) || std::min(lowWidth, highWidth) < 0.02 - kEpsilon ||
                std::max(lowWidth, highWidth) > 0.60 + kEpsilon || overlap < 3.0 * width)
                continue;
            samples.append({width, overlap});
            totalWeight += overlap;
        }
    }
    if (samples.isEmpty()) return result;
    std::sort(samples.begin(), samples.end(), [](const Sample &a, const Sample &b) {
        return a.width < b.width;
    });
    // A mediana ponderada pelo trecho comum reduz a influência de detalhes
    // curtos e de um par isolado muito largo na mesma camada.
    double accumulated = 0.0;
    for (const auto &sample : samples) {
        accumulated += sample.weight;
        if (accumulated + kEpsilon < totalWeight * 0.5) continue;
        result.minimumThicknessMeters = std::clamp(sample.width * 0.1, 0.005, 0.04);
        result.maximumThicknessMeters = std::clamp(sample.width * 2.0, 0.15, 0.60);
        result.maximumPointDistanceMeters = std::clamp(sample.width * 3.0, 0.30, 0.60);
        break;
    }
    return result;
}

QList<WallSegment> WallRouting::centerlines(const QList<WallSegment> &faces,
                                             double maximumThickness,
                                             double minimumThickness)
{
    QList<WallSegment> result;
    if (!std::isfinite(maximumThickness) || maximumThickness <= 0.0 ||
        faces.size() > 1200) return result;
    if (minimumThickness <= 0.0) minimumThickness = maximumThickness * 0.3;
    if (!std::isfinite(minimumThickness) || minimumThickness > maximumThickness) return result;
    for (int first = 0; first < faces.size(); ++first) {
        const WallSegment &a = faces.at(first);
        const QPointF aAxis = a.end - a.start;
        const double aLength = length(aAxis);
        if (aLength < maximumThickness * 2.0) continue;
        const QPointF unit = aAxis / aLength;
        for (int second = first + 1; second < faces.size(); ++second) {
            const WallSegment &b = faces.at(second);
            const QPointF bAxis = b.end - b.start;
            const double bLength = length(bAxis);
            if (bLength < maximumThickness * 2.0) continue;
            const QPointF bUnit = bAxis / bLength;
            if (std::abs(cross(unit, bUnit)) > 0.015) continue;

            const double separation = std::abs(cross(unit, b.start - a.start));
            if (separation < minimumThickness ||
                separation > maximumThickness) continue;
            const double b0 = dot(b.start - a.start, unit);
            const double b1 = dot(b.end - a.start, unit);
            const double low = std::max(0.0, std::min(b0, b1));
            const double high = std::min(aLength, std::max(b0, b1));
            if (high - low < maximumThickness * 2.0) continue;

            // O eixo fica no meio das faces, somente no comprimento que
            // ambas compartilham. Não presume portas nem atravessa vãos.
            const QPointF bLow = at(b, (low - b0) / (b1 - b0));
            const QPointF bHigh = at(b, (high - b0) / (b1 - b0));
            const double lowWidth = std::abs(cross(unit, bLow - a.start));
            const double highWidth = std::abs(cross(unit, bHigh - a.start));
            if (std::min(lowWidth, highWidth) < minimumThickness - kEpsilon ||
                std::max(lowWidth, highWidth) > maximumThickness + kEpsilon) continue;
            WallSegment axis {(a.start + unit * low + bLow) * 0.5,
                              (a.start + unit * high + bHigh) * 0.5};
            // Em cantos recortados uma face termina antes da outra. O eixo
            // conserva o trecho comum, mas a interseção com outra parede
            // pode aproveitar metade desse desnível, limitada à meia largura.
            // Uma face muito mais comprida não comprova continuidade no canto.
            const auto cornerReach = [maximumThickness](double overhang, double width) {
                return overhang <= maximumThickness + kEpsilon
                    ? std::min(overhang, width) * 0.5 : 0.0;
            };
            axis.startCornerReach = cornerReach(low - std::min(0.0, std::min(b0, b1)), lowWidth);
            axis.endCornerReach = cornerReach(std::max(aLength, std::max(b0, b1)) - high, highWidth);
            bool duplicate = false;
            for (WallSegment &existing : result) {
                const bool direct = near(axis.start, existing.start, minimumThickness * 0.3) &&
                                    near(axis.end, existing.end, minimumThickness * 0.3);
                const bool reverse = near(axis.start, existing.end, minimumThickness * 0.3) &&
                                     near(axis.end, existing.start, minimumThickness * 0.3);
                if (direct || reverse) {
                    existing.startCornerReach = std::max(existing.startCornerReach,
                        direct ? axis.startCornerReach : axis.endCornerReach);
                    existing.endCornerReach = std::max(existing.endCornerReach,
                        direct ? axis.endCornerReach : axis.startCornerReach);
                    duplicate = true;
                    break;
                }
            }
            if (!duplicate) result.append(axis);
        }
    }
    return result;
}

bool WallRouting::route(const QList<WallSegment> &axes,
                        const QPointF &start,
                        const QPointF &end,
                        double maximumThickness,
                        QList<QPointF> *waypoints,
                        double maximumPointDistance,
                        bool startOnCeiling,
                        bool endOnCeiling,
                        const MixedRoutingOptions &mixed,
                        QList<bool> *ceilingSegments)
{
    if (!waypoints) return false;
    waypoints->clear();
    if (ceilingSegments) ceilingSegments->clear();
    if ((!mixed.enabled && axes.isEmpty()) || axes.size() > 600 || !std::isfinite(maximumThickness) ||
        maximumThickness <= 0.0) return false;
    if (!std::isfinite(start.x()) || !std::isfinite(start.y()) ||
        !std::isfinite(end.x()) || !std::isfinite(end.y())) return false;
    if (mixed.enabled && (!std::isfinite(mixed.ceilingWeight) || mixed.ceilingWeight < 1.0 ||
        !std::isfinite(mixed.transitionCost) || mixed.transitionCost < 0.0)) return false;

    const double nodeTolerance = std::max(kEpsilon, maximumThickness * 0.03);
    const auto startAttachments = attachments(axes, start, startOnCeiling,
                                               maximumPointDistance, nodeTolerance);
    const auto endAttachments = attachments(axes, end, endOnCeiling,
                                             maximumPointDistance, nodeTolerance);
    if (!mixed.enabled && (startAttachments.isEmpty() || endAttachments.isEmpty())) return false;

    QList<QList<double>> cuts;
    for (int index = 0; index < axes.size(); ++index) cuts.append({0.0, 1.0});
    for (const auto &attachment : startAttachments) cuts[attachment.segment].append(attachment.t);
    for (const auto &attachment : endAttachments) cuts[attachment.segment].append(attachment.t);
    if (mixed.enabled) {
        for (int segment = 0; segment < axes.size(); ++segment) {
            cuts[segment].append(projection(axes.at(segment), start));
            cuts[segment].append(projection(axes.at(segment), end));
        }
    }
    const double joinTolerance = maximumThickness * 0.5;
    for (int a = 0; a < axes.size(); ++a) {
        const QPointF da = axes.at(a).end - axes.at(a).start;
        const double la = length(da);
        for (int b = a + 1; b < axes.size(); ++b) {
            const QPointF db = axes.at(b).end - axes.at(b).start;
            const double lb = length(db);
            const double denominator = cross(da, db);
            if (la < kEpsilon || lb < kEpsilon) continue;
            if (std::abs(denominator) < la * lb * 1.0e-5) {
                // Faces fragmentadas podem gerar eixos sobrepostos. Divide
                // também esses trechos para que compartilhem nós do grafo.
                if (std::abs(cross(da / la, axes.at(b).start - axes.at(a).start)) <
                    maximumThickness * 0.01) {
                    for (const QPointF &point : {axes.at(b).start, axes.at(b).end}) {
                        const double t = projection(axes.at(a), point);
                        if (near(point, at(axes.at(a), t), maximumThickness * 0.01)) cuts[a].append(t);
                    }
                    for (const QPointF &point : {axes.at(a).start, axes.at(a).end}) {
                        const double t = projection(axes.at(b), point);
                        if (near(point, at(axes.at(b), t), maximumThickness * 0.01)) cuts[b].append(t);
                    }
                }
                continue;
            }
            const QPointF between = axes.at(b).start - axes.at(a).start;
            const double ta = cross(between, db) / denominator;
            const double tb = cross(between, da) / denominator;
            if (ta < -(joinTolerance + axes.at(a).startCornerReach) / la ||
                ta > 1.0 + (joinTolerance + axes.at(a).endCornerReach) / la ||
                tb < -(joinTolerance + axes.at(b).startCornerReach) / lb ||
                tb > 1.0 + (joinTolerance + axes.at(b).endCornerReach) / lb) continue;
            cuts[a].append(ta);
            cuts[b].append(tb);
        }
    }

    QList<QPointF> nodes;
    QList<QPair<int, int>> edges;
    const auto nodeFor = [&](const QPointF &point) {
        for (int index = 0; index < nodes.size(); ++index) {
            if (near(nodes.at(index), point, nodeTolerance)) return index;
        }
        nodes.append(point);
        return nodes.size() - 1;
    };
    for (int segment = 0; segment < axes.size(); ++segment) {
        QList<double> values = cuts.at(segment);
        std::sort(values.begin(), values.end());
        int previous = -1;
        for (double t : values) {
            const int current = nodeFor(at(axes.at(segment), t));
            if (previous >= 0 && previous != current) edges.append(qMakePair(previous, current));
            previous = current;
        }
    }

    // Une apenas pontas muito próximas. Lacunas maiores (portas ou desenho
    // incompleto) ficam desconectadas e exigem rota manual.
    for (int a = 0; a < axes.size(); ++a) {
        for (int b = a + 1; b < axes.size(); ++b) {
            for (const QPointF &pa : {axes.at(a).start, axes.at(a).end}) {
                for (const QPointF &pb : {axes.at(b).start, axes.at(b).end}) {
                    if (near(pa, pb, nodeTolerance)) {
                        const int first = nodeFor(pa);
                        const int second = nodeFor(pb);
                        if (first != second) edges.append(qMakePair(first, second));
                    }
                }
            }
        }
    }

    // Origens virtuais permitem escolher a parede alcançável que minimiza
    // o percurso completo, incluindo os ramais de teto nas duas pontas.
    QList<int> startAnchors;
    QList<int> endAnchors;
    for (const auto &attachment : startAttachments)
        startAnchors.append(nodeFor(at(axes.at(attachment.segment), attachment.t)));
    for (const auto &attachment : endAttachments)
        endAnchors.append(nodeFor(at(axes.at(attachment.segment), attachment.t)));
    const int startNode = nodes.size();
    nodes.append(start);
    const int endNode = nodes.size();
    nodes.append(end);
    if (!mixed.enabled || !startOnCeiling)
        for (int anchor : startAnchors) edges.append(qMakePair(startNode, anchor));
    if (!mixed.enabled || !endOnCeiling)
        for (int anchor : endAnchors) edges.append(qMakePair(endNode, anchor));

    QVector<QList<QPair<int, double>>> graph(nodes.size());
    for (const auto &edge : edges) {
        const double cost = length(nodes.at(edge.first) - nodes.at(edge.second));
        graph[edge.first].append(qMakePair(edge.second, cost));
        graph[edge.second].append(qMakePair(edge.first, cost));
    }
    // No modo misto cada nó tem dois estados: parede e teto. Somente
    // os estados de teto atravessam vãos. Trocar de plano tem um custo
    // de preferência separado do comprimento físico usado nas análises.
    const int count = nodes.size();
    const int stateCount = mixed.enabled ? count * 2 : count;
    const int source = startNode + (mixed.enabled && startOnCeiling ? count : 0);
    const int target = endNode + (mixed.enabled && endOnCeiling ? count : 0);
    QVector<double> distance(stateCount, std::numeric_limits<double>::max());
    QVector<int> previous(stateCount, -1);
    QVector<bool> settled(stateCount, false);
    distance[source] = 0.0;
    for (int step = 0; step < stateCount; ++step) {
        int current = -1;
        for (int index = 0; index < stateCount; ++index) {
            if (!settled.at(index) &&
                (current < 0 || distance.at(index) < distance.at(current))) current = index;
        }
        if (current < 0 || distance.at(current) == std::numeric_limits<double>::max() ||
            current == target) break;
        settled[current] = true;
        const auto relax = [&](int neighbour, double cost) {
            if (!settled.at(neighbour) && distance.at(current) + cost < distance.at(neighbour)) {
                distance[neighbour] = distance.at(current) + cost;
                previous[neighbour] = current;
            }
        };
        if (current < count) {
            for (const auto &neighbour : graph.at(current)) relax(neighbour.first, neighbour.second);
        } else {
            // Avalia conexões de teto sob demanda, sem uma matriz de arestas.
            for (int next = 0; next < count; ++next)
                relax(next + count, length(nodes.at(current - count) - nodes.at(next)) * mixed.ceilingWeight);
        }
        if (mixed.enabled) relax(current < count ? current + count : current - count, mixed.transitionCost);
    }
    if (previous.at(target) < 0) return false;

    QList<int> states;
    for (int state = target; state >= 0; state = previous.at(state)) {
        states.prepend(state);
        if (state == source) break;
    }
    if (states.isEmpty() || states.first() != source) return false;
    QList<QPointF> path {start};
    QList<bool> levels;
    for (int index = 1; index < states.size(); ++index) {
        const int before = states.at(index - 1);
        const int state = states.at(index);
        const QPointF point = nodes.at(state % count);
        if (near(path.last(), point, nodeTolerance)) continue;
        path.append(point);
        levels.append(mixed.enabled ? before >= count && state >= count
            : (before == startNode && startOnCeiling) || (state == endNode && endOnCeiling));
    }
    if (path.size() < 2) {
        path.append(end);
        levels.append(mixed.enabled && (startOnCeiling || endOnCeiling));
    } else path.last() = end;
    for (int index = 1; index + 1 < path.size(); ++index) waypoints->append(path.at(index));
    if (ceilingSegments) *ceilingSegments = levels;
    return true;
}

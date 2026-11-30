#include "room_geometry.h"

#include <QMap>
#include <QSet>
#include <QVector>

#include <algorithm>
#include <cmath>

namespace {

constexpr double snap = 0.005; // 5 mm: precisão geométrica, em metros.
constexpr double epsilon = 1e-9;
constexpr int maxSegments = 1200;
constexpr int maxNodes = 6000;
constexpr int maxEdges = 12000;

double dot(QPointF a, QPointF b) { return a.x() * b.x() + a.y() * b.y(); }
double cross(QPointF a, QPointF b) { return a.x() * b.y() - a.y() * b.x(); }
double norm(QPointF a) { return std::hypot(a.x(), a.y()); }
bool finite(QPointF p) { return std::isfinite(p.x()) && std::isfinite(p.y()); }

struct Segment { QPointF a, b; bool inferred {false}; };
struct Boundaries {
    QList<DrawingPolyline> contours;
    QSet<int> inferredContours;
    QList<WallSegment> gaps;
    QString error;
};

Boundaries trace(const QList<WallSegment> &source, const RoomMeasurementRules &rules)
{
    Boundaries result;
    const double unit = rules.drawingUnitToMeters;
    if (!std::isfinite(unit) || unit <= 0.0) {
        result.error = QStringLiteral("Unidade da planta inválida.");
        return result;
    }
    if (source.size() > maxSegments) {
        result.error = QStringLiteral("A camada excede 1200 segmentos. Separe as paredes em uma camada menor.");
        return result;
    }
    QPointF origin;
    if (!source.isEmpty() && finite(source.first().start)) origin = source.first().start;
    QList<Segment> segments;
    for (const auto &face : source) {
        QPointF a = (face.start - origin) * unit, b = (face.end - origin) * unit;
        if (!finite(a) || !finite(b) || norm(b - a) <= snap) continue;
        if (norm(a) > 1e6 || norm(b) > 1e6) {
            result.error = QStringLiteral("Extensão da camada incompatível com a unidade. Confira a unidade da planta.");
            return result;
        }
        if (a.x() > b.x() || (a.x() == b.x() && a.y() > b.y())) std::swap(a, b);
        segments.append({a, b, false});
    }
    std::sort(segments.begin(), segments.end(), [](const Segment &a, const Segment &b) {
        if (a.a.x() != b.a.x()) return a.a.x() < b.a.x();
        if (a.a.y() != b.a.y()) return a.a.y() < b.a.y();
        if (a.b.x() != b.b.x()) return a.b.x() < b.b.x();
        return a.b.y() < b.b.y();
    });

    if (rules.closeAlignedOpenings) {
        QList<Segment> gaps;
        int obstructionChecks = 0;
        // Só prolonga dois trechos colineares que apontam um para o outro.
        // Não fecha cantos arbitrários nem aberturas largas de ambientes integrados.
        for (int i = 0; i < segments.size(); ++i) {
            for (int j = i + 1; j < segments.size(); ++j) {
                const auto &a = segments.at(i); const auto &b = segments.at(j);
                for (int ai = 0; ai < 2; ++ai) for (int bi = 0; bi < 2; ++bi) {
                    const QPointF p = ai ? a.b : a.a, q = bi ? b.b : b.a;
                    const QPointF tail = p - (ai ? a.a : a.b);
                    const QPointF head = (bi ? b.a : b.b) - q;
                    const QPointF direction = q - p;
                    const double gap = norm(direction);
                    if (gap <= snap || gap > 1.20 + epsilon) continue;
                    const QPointF u = direction / gap;
                    if (dot(u, tail / norm(tail)) < 0.9999 || dot(u, head / norm(head)) < 0.9999)
                        continue;
                    if (std::abs(cross(tail / norm(tail), direction)) > snap ||
                        std::abs(cross(head / norm(head), direction)) > snap) continue;
                    bool blocked = false;
                    for (const auto &s : segments) {
                        if (++obstructionChecks > 2000000) {
                            result.error = QStringLiteral("Muitos detalhes para sugerir vãos. Desmarque o fechamento de vãos ou use uma camada só de paredes.");
                            return result;
                        }
                        const QPointF d = s.b - s.a, offset = s.a - p;
                        const double denominator = cross(direction, d);
                        if (std::abs(denominator) <= epsilon) {
                            if (std::abs(cross(u, offset)) > snap) continue;
                            const double t0 = dot(offset, u), t1 = dot(s.b - p, u);
                            if (std::min(gap, std::max(t0, t1)) - std::max(0.0, std::min(t0, t1)) > snap)
                                blocked = true;
                        } else {
                            const double t = cross(offset, d) / denominator;
                            const double v = cross(offset, direction) / denominator;
                            if (t * gap > snap && (1.0 - t) * gap > snap && v >= 0.0 && v <= 1.0)
                                blocked = true;
                        }
                        if (blocked) break;
                    }
                    if (!blocked) gaps.append({p, q, true});
                }
            }
        }
        std::sort(gaps.begin(), gaps.end(), [](const Segment &a, const Segment &b) {
            return norm(a.b - a.a) < norm(b.b - b.a);
        });
        QList<Segment> accepted;
        for (const auto &gap : gaps) {
            bool duplicate = false;
            for (const auto &other : accepted) {
                if (norm(gap.a - other.a) <= snap || norm(gap.a - other.b) <= snap ||
                    norm(gap.b - other.a) <= snap || norm(gap.b - other.b) <= snap) {
                    duplicate = true; break;
                }
            }
            if (duplicate) continue;
            accepted.append(gap);
            result.gaps.append({origin + gap.a / unit, origin + gap.b / unit});
            if (accepted.size() >= maxSegments) break;
        }
        segments.append(accepted);
    }

    QList<QList<double>> cuts;
    for (int i = 0; i < segments.size(); ++i) cuts.append({0.0, 1.0});
    for (int i = 0; i < segments.size(); ++i) {
        const auto &a = segments.at(i); const QPointF da = a.b - a.a;
        for (int j = i + 1; j < segments.size(); ++j) {
            const auto &b = segments.at(j); const QPointF db = b.b - b.a;
            const double denominator = cross(da, db);
            if (std::abs(denominator) > norm(da) * norm(db) * 1e-9) {
                const double t = cross(b.a - a.a, db) / denominator;
                const double u = cross(b.a - a.a, da) / denominator;
                if (t >= -snap / norm(da) && t <= 1.0 + snap / norm(da) &&
                    u >= -snap / norm(db) && u <= 1.0 + snap / norm(db)) {
                    cuts[i].append(std::clamp(t, 0.0, 1.0));
                    cuts[j].append(std::clamp(u, 0.0, 1.0));
                }
            }
            // Também divide sobreposições e junções em T com pequena folga.
            const auto splitAt = [&cuts](int index, const Segment &s, QPointF p) {
                const QPointF d = s.b - s.a;
                const double t = std::clamp(dot(p - s.a, d) / dot(d, d), 0.0, 1.0);
                if (norm(p - s.a - d * t) <= snap) cuts[index].append(t);
            };
            splitAt(i, a, b.a); splitAt(i, a, b.b);
            splitAt(j, b, a.a); splitAt(j, b, a.b);
        }
    }

    QList<QPointF> nodes;
    QMap<QPair<qint64, qint64>, QList<int>> buckets;
    const auto nodeAt = [&nodes, &buckets](QPointF p) {
        const qint64 x = static_cast<qint64>(std::floor(p.x() / snap));
        const qint64 y = static_cast<qint64>(std::floor(p.y() / snap));
        for (int dx = -1; dx <= 1; ++dx) for (int dy = -1; dy <= 1; ++dy) {
            for (int id : buckets.value(qMakePair(x + dx, y + dy)))
                if (norm(nodes.at(id) - p) <= snap) return id;
        }
        const int id = nodes.size(); nodes.append(p);
        buckets[qMakePair(x, y)].append(id);
        return id;
    };
    QMap<QPair<int, int>, bool> edges;
    for (int i = 0; i < segments.size(); ++i) {
        auto &values = cuts[i]; std::sort(values.begin(), values.end());
        const auto &s = segments.at(i);
        for (int k = 1; k < values.size(); ++k) {
            const QPointF a = s.a + (s.b - s.a) * values.at(k - 1);
            const QPointF b = s.a + (s.b - s.a) * values.at(k);
            if (norm(b - a) <= snap) continue;
            int from = nodeAt(a), to = nodeAt(b);
            if (from == to) continue;
            if (from > to) std::swap(from, to);
            const auto key = qMakePair(from, to);
            edges[key] = edges.contains(key) ? edges.value(key) && s.inferred : s.inferred;
            if (nodes.size() > maxNodes || edges.size() > maxEdges) {
                result.error = QStringLiteral("Geometria muito fragmentada. Use uma camada apenas com as paredes.");
                return result;
            }
        }
    }
    QVector<QList<int>> neighbors(nodes.size());
    for (auto it = edges.constBegin(); it != edges.constEnd(); ++it) {
        neighbors[it.key().first].append(it.key().second);
        neighbors[it.key().second].append(it.key().first);
    }
    // Ramos sem ciclo (cotas, folhas de portas) não definem área fechada.
    QList<int> leaves;
    for (int i = 0; i < neighbors.size(); ++i) if (neighbors[i].size() == 1) leaves.append(i);
    while (!leaves.isEmpty()) {
        const int leaf = leaves.takeLast();
        if (neighbors[leaf].size() != 1) continue;
        const int other = neighbors[leaf].first(); neighbors[leaf].clear();
        neighbors[other].removeAll(leaf);
        if (neighbors[other].size() == 1) leaves.append(other);
    }
    for (int i = 0; i < neighbors.size(); ++i) {
        std::sort(neighbors[i].begin(), neighbors[i].end(), [&nodes, i](int a, int b) {
            const auto pa = nodes.at(a) - nodes.at(i), pb = nodes.at(b) - nodes.at(i);
            return std::atan2(pa.y(), pa.x()) < std::atan2(pb.y(), pb.x());
        });
    }
    QSet<QPair<int, int>> visited;
    for (int from = 0; from < neighbors.size(); ++from) for (int to : neighbors.at(from)) {
        if (visited.contains(qMakePair(from, to))) continue;
        int a = from, b = to; QList<int> cycle; QSet<int> cycleNodes;
        bool closed = false, simple = true, inferred = false;
        for (int step = 0; step <= edges.size() * 2; ++step) {
            if (visited.contains(qMakePair(a, b))) { closed = a == from && b == to; break; }
            visited.insert(qMakePair(a, b)); cycle.append(a);
            if (cycleNodes.contains(a)) simple = false;
            cycleNodes.insert(a);
            inferred = inferred || edges.value(qMakePair(std::min(a, b), std::max(a, b)));
            const auto &choices = neighbors.at(b);
            if (choices.isEmpty()) break;
            const int back = choices.indexOf(a);
            if (back < 0) break;
            const int next = choices.at((back + choices.size() - 1) % choices.size());
            a = b; b = next;
        }
        if (!closed || !simple || cycle.size() < 3) continue;
        double area = 0.0;
        const QPointF base = nodes.at(cycle.first());
        for (int i = 0; i < cycle.size(); ++i)
            area += cross(nodes.at(cycle.at(i)) - base, nodes.at(cycle.at((i + 1) % cycle.size())) - base) * 0.5;
        // O ciclo exterior tem orientação negativa e nunca é um cômodo.
        // Conserva também ciclos pequenos para identificar pilares/ilhas.
        // analyze() aplica os filtros de área ao escolher o cômodo.
        if (area <= epsilon) continue;
        DrawingPolyline polyline;
        polyline.id = QStringLiteral("AUTO_ROOM_%1").arg(result.contours.size() + 1);
        polyline.layer = rules.layerFilter; polyline.closed = true;
        for (int node : cycle) polyline.vertices.append(origin + nodes.at(node) / unit);
        if (inferred) result.inferredContours.insert(result.contours.size());
        result.contours.append(polyline);
    }
    return result;
}

} // namespace

RoomMeasurementResult RoomGeometry::analyzeWalls(const QList<WallSegment> &segments,
                                                const QList<DrawingTextLabel> &labels,
                                                const QList<RoomConfig> &rooms,
                                                const RoomMeasurementRules &rules)
{
    const auto boundaries = trace(segments, rules);
    auto result = analyze(boundaries.error.isEmpty() ? boundaries.contours : QList<DrawingPolyline>(),
                           labels, rooms, rules);
    result.automaticBoundaries = true;
    result.detectedContours = boundaries.contours;
    if (segments.size() <= maxSegments) result.boundarySegments = segments;
    result.inferredSegments = boundaries.gaps;
    result.geometryWarning = boundaries.error;
    result.recommendedRoomCount = 0; result.ambiguousRoomCount = 0;
    for (auto &measurement : result.measurements) {
        if (!measurement.hasContour) {
            measurement.status = QStringLiteral("Limite aberto ou não reconhecido; confira paredes e vãos");
            continue;
        }
        const auto &contour = result.detectedContours.at(measurement.contourIndex);
        int names = 0;
        for (const auto &label : result.candidates)
            if (polygonContainsPoint(contour.vertices, QPointF(label.x, label.y))) ++names;
        bool nested = false;
        for (int i = 0; i < result.detectedContours.size(); ++i) {
            if (i == measurement.contourIndex) continue;
            const auto &other = result.detectedContours.at(i);
            // Todos os vértices internos: ressalta pilares/ilhas e anéis
            // fechados, cuja área não deve ser silenciosamente ignorada.
            bool inside = true;
            for (const auto &p : other.vertices) if (!polygonContainsPoint(contour.vertices, p)) { inside = false; break; }
            if (inside) { nested = true; break; }
        }
        const bool inferred = boundaries.inferredContours.contains(measurement.contourIndex);
        measurement.recommended = names == 1 && !inferred && !nested;
        QStringList issues;
        if (names > 1) issues.append(QStringLiteral("contorno com %1 nomes").arg(names));
        if (inferred) issues.append(QStringLiteral("fechamento sugerido de vão (tracejado)"));
        if (nested) issues.append(QStringLiteral("área bruta: há contornos internos sem desconto"));
        measurement.status = issues.isEmpty() ? QStringLiteral("Reconhecido automaticamente pelas linhas")
            : QStringLiteral("Revisar: %1").arg(issues.join(QStringLiteral("; ")));
        if (measurement.recommended) ++result.recommendedRoomCount;
        else ++result.ambiguousRoomCount;
    }
    return result;
}

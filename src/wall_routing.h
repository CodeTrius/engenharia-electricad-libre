#ifndef WALL_ROUTING_H
#define WALL_ROUTING_H

#include <QList>
#include <QPointF>
#include <QString>

enum class RoutingPreference { Balanced, PreferWalls, Shortest };

struct WallRoutingRules {
    // Camada vazia permite só teto quando allowCeiling está ativo.
    // Medidas em metros, independentes da unidade da planta.
    QString layer;
    double drawingUnitToMeters {1.0};
    double minimumThicknessMeters {0.08};
    double maximumThicknessMeters {0.30};
    double maximumPointDistanceMeters {0.30};
    bool automaticLimits {true};
    bool allowCeiling {false};
    RoutingPreference preference {RoutingPreference::Balanced};
};

struct MixedRoutingOptions {
    bool enabled {false};
    double ceilingWeight {1.6};
    // Penalidade de escolha em unidades do desenho, não metragem física.
    double transitionCost {2.0};
};

struct WallSegment {
    QPointF start;
    QPointF end;
    // Alcance adicional no canto, sustentado por uma face que continua
    // além da outra. Não serve para fechar lacunas entre paredes paralelas.
    double startCornerReach {0.0};
    double endCornerReach {0.0};
};

namespace WallRouting {

// Estima limites finitos pela geometria, sem alterar os valores manuais salvos.
// Sem evidência suficiente, usa os padrões conservadores do reconhecimento.
WallRoutingRules resolvedRules(const QList<WallSegment> &faces,
                               const WallRoutingRules &rules);

// Reconhece duas faces paralelas da mesma parede e devolve seus eixos.
QList<WallSegment> centerlines(const QList<WallSegment> &faces,
                               double maximumThickness,
                               double minimumThickness = 0.0);

// Retorna somente os desvios entre origem e destino. false indica que não
// há uma rede contínua de paredes ligando as duas projeções.
// Pontos de teto admitem ramais perpendiculares até uma parede visível;
// o limite de distância continua valendo para quadros e pontos de parede.
bool route(const QList<WallSegment> &centerlines,
           const QPointF &start,
           const QPointF &end,
           double maximumThickness,
           QList<QPointF> *waypoints,
           double maximumPointDistance = 0.0,
           bool startOnCeiling = false,
           bool endOnCeiling = false,
           const MixedRoutingOptions &mixed = {},
           QList<bool> *ceilingSegments = nullptr);

} // namespace WallRouting

#endif // WALL_ROUTING_H

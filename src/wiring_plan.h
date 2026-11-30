#ifndef WIRING_PLAN_H
#define WIRING_PLAN_H

#include "electrical_model.h"
#include "wiring_routes.h"

#include <QList>
#include <QMap>
#include <QPointF>
#include <QString>

// Símbolo de QD desenhado na planta.
struct BoardSymbol {
    QPointF position;
    // Vazio quando nenhum quadro foi posicionado e o marcador da fiação faz
    // as vezes do QD.
    QString boardId;
};

// Alimentador de um quadro traçado na planta, do símbolo do quadro que o
// alimenta até o dele.
struct FeederPath {
    QString boardId;
    QString supplierId;
    QPointF from;
    QPointF to;
    QList<QPointF> waypoints;
    QString manualRouteId;
    // Percurso no desenho mais as subidas e descidas informadas no quadro.
    double lengthMeters {0.0};
};

// Fiação da planta a partir dos dados do projeto. O desenho e as análises
// montam as ligações por aqui, para que os comprimentos calculados sejam
// os mesmos do traçado.
namespace WiringPlan {

// Quadro de onde sai cada circuito, pelo identificador do circuito em
// maiúsculas. Circuito sem quadro declarado fica no principal.
QMap<QString, QString> boardIdByCircuit(const QList<BoardConfig> &boards,
                                        const QList<CircuitSummary> &circuits);

// Posição na planta do quadro de cada circuito, pelo identificador do
// circuito em maiúsculas. Quadro ainda sem posição usa fallback, a
// posição do marcador da fiação. Sem quadros o mapa fica vazio e todos os
// circuitos partem de fallback.
QMap<QString, QPointF> boardPositionByCircuit(const QList<BoardConfig> &boards,
                                              const QList<CircuitSummary> &circuits,
                                              const QPointF &fallback);

// Um símbolo por quadro posicionado. Sem nenhum, um só, em fallback.
QList<BoardSymbol> boardSymbols(const QList<BoardConfig> &boards,
                                const QPointF &fallback);

// Cada circuito parte do quadro a que pertence, os percursos manuais têm
// precedência e o traçado automático contorna os ambientes por dentro.
QList<WiringConnection> connections(const QList<ElectricalPoint> &points,
                                    const QList<CircuitSummary> &circuits,
                                    const QList<BoardConfig> &boards,
                                    const QPointF &fallback,
                                    const QList<ManualRoute> &routes = {},
                                    const QList<QList<QPointF>> &roomContours = {},
                                    const QList<WallSegment> &wallFaces = {},
                                    const WallRoutingRules &wallRules = {});

// Índice da ligação entre duas extremidades, em qualquer sentido, ou -1.
// Como nas ligações, identificador vazio é quadro, reconhecido pela
// posição do símbolo: o trecho de um circuito só casa com o quadro de onde
// ele parte. reversed indica que a ligação vai da segunda para a primeira.
int findConnection(const QList<WiringConnection> &connections,
                   const QString &firstId,
                   const QPointF &firstPosition,
                   const QString &secondId,
                   const QPointF &secondPosition,
                   bool *reversed = nullptr);

// Alimentadores medidos na planta: o de cada quadro que pede a medida, com
// ele e o seu alimentador posicionados. O percurso manual do alimentador,
// quando existe, dá os desvios.
QList<FeederPath> feederPaths(const QList<BoardConfig> &boards,
                              const QList<ManualRoute> &routes);

// Os quadros com o comprimento medido na planta no lugar do informado.
// Quem não pede a medida, ou ainda não pode ser medido, fica como está.
QList<BoardConfig> withPlanFeederLengths(const QList<BoardConfig> &boards,
                                         const QList<ManualRoute> &routes);

// Índice do alimentador entre dois símbolos de quadro, em qualquer
// sentido, ou -1. reversed indica que o primeiro é o do quadro alimentado.
int findFeeder(const QList<FeederPath> &feeders,
               const QPointF &first,
               const QPointF &second,
               bool *reversed = nullptr);

} // namespace WiringPlan

#endif // WIRING_PLAN_H

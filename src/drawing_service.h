#ifndef DRAWING_SERVICE_H
#define DRAWING_SERVICE_H

#include "electrical_model.h"
#include "room_detector.h"
#include "room_geometry.h"
#include "sheet_layout.h"
#include "room_annotations.h"
#include "wall_routing.h"
#include "wiring_routes.h"

class Document_Interface;
class QPointF;

struct ElectricalProjectData {
    QList<ElectricalPoint> points;
    QList<RoomConfig> rooms;
    QList<CircuitConfig> circuits;
    QList<ManualRoute> routes;
    DiagramConfig diagram;
    LegendConfig legend;
    SheetConfig sheet;
    QList<BoardConfig> boards;
    // Quadro principal: o alimentado pela origem. Mantido à parte para as
    // análises que ainda tratam um quadro só.
    BoardConfig board;
    bool hasDiagram {false};
    bool hasLegend {false};
    bool hasSheet {false};
    bool hasBoard {false};
};

namespace DrawingService {

ElectricalProjectData readProject(Document_Interface *document);
QList<DrawingTextLabel> readDrawingTexts(Document_Interface *document);
QList<DrawingPolyline> readClosedPolylines(Document_Interface *document);
QStringList readWallLayers(Document_Interface *document);
QList<WallSegment> readWallSegments(Document_Interface *document,
                                   const QString &layer);
void drawRoomContour(Document_Interface *document,
                     const QList<QPointF> &vertices);
bool deleteRoomContour(Document_Interface *document,
                       const QString &entityId);
void drawPoint(Document_Interface *document,
               const ElectricalPoint &point,
               double symbolSize);
void savePointMarker(Document_Interface *document,
                     const ElectricalPoint &point,
                     double symbolSize);
void saveRoomMarker(Document_Interface *document,
                    const RoomConfig &room,
                    double symbolSize);
void saveRouteMarker(Document_Interface *document,
                     const ManualRoute &route,
                     double symbolSize);
void saveCircuitMarker(Document_Interface *document,
                       const CircuitConfig &circuit,
                       double symbolSize);
void saveBoardMarker(Document_Interface *document,
                     const BoardConfig &board);
void saveDiagramMarker(Document_Interface *document,
                       const DiagramConfig &diagram);
void saveSheetMarker(Document_Interface *document, const SheetConfig &sheet);
void saveLegendMarker(Document_Interface *document,
                      const LegendConfig &legend);
int clearPoints(Document_Interface *document);
int clearDiagram(Document_Interface *document);
int clearLegend(Document_Interface *document);
int clearRoomAnnotations(Document_Interface *document);
int clearPanel(Document_Interface *document);
int drawRoomAnnotations(Document_Interface *document,
                        const QList<RoomAnnotation> &annotations,
                        double textHeight);
int drawLegend(Document_Interface *document,
               const QList<ElectricalPoint> &points,
               const QPointF &position,
               double unit);
void drawPanelAt(Document_Interface *document,
                 const BoardConfig &board,
                 const QList<CircuitSummary> &circuits,
                 const QPointF &position,
                 double unit);
void drawAllPanels(Document_Interface *document,
                   const QList<BoardConfig> &boards,
                   const QList<CircuitSummary> &circuits);
void drawPanelDiagram(Document_Interface *document,
                      const BoardConfig &board,
                      const QList<CircuitSummary> &circuits,
                      const QPointF &position,
                      double unit);
void drawSheet(Document_Interface *document, const SheetConfig &config);
int clearSheet(Document_Interface *document);
// Ligações da fiação exatamente como drawWiringPlan as desenha: cada
// circuito parte do seu quadro, os percursos manuais têm precedência e o
// traçado automático contorna por dentro os ambientes da planta. Toda
// medida de percurso passa por aqui.
QList<WiringConnection> wiringConnections(Document_Interface *document,
                                          const ElectricalProjectData &project);
void drawWiringPlan(Document_Interface *document,
                    const ElectricalProjectData &project);

} // namespace DrawingService

#endif // DRAWING_SERVICE_H


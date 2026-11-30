#ifndef ROOM_GEOMETRY_H
#define ROOM_GEOMETRY_H

#include "electrical_model.h"
#include "room_detector.h"

#include <QList>
#include <QPointF>
#include <QString>

struct DrawingPolyline {
    QString id;
    QString layer;
    QList<QPointF> vertices;
    QList<double> bulges;
    bool closed {false};
};

struct RoomMeasurementRules {
    bool automaticBoundaries {false};
    bool closeAlignedOpenings {true};
    double drawingUnitToMeters {1.0};
    QString drawingUnitLabel {QStringLiteral("metros")};
    QString layerFilter;
    bool onlyRoomsWithoutDimensions {true};
    double minimumAreaSquareMeters {0.5};
    double maximumAreaSquareMeters {10000.0};
    QStringList additionalRoomNames;
};

struct RoomContourMeasurement {
    int labelIndex {-1};
    int contourIndex {-1};
    QString room;
    QString sourceText;
    QString textLayer;
    QString contourId;
    QString contourLayer;
    int vertexCount {0};
    double areaSquareMeters {0.0};
    double perimeterMeters {0.0};
    double currentAreaSquareMeters {0.0};
    double currentPerimeterMeters {0.0};
    bool hasContour {false};
    bool recommended {false};
    QString status;
};

struct RoomMeasurementResult {
    bool automaticBoundaries {false};
    QList<DrawingPolyline> detectedContours;
    QList<WallSegment> boundarySegments;
    QList<WallSegment> inferredSegments;
    QString geometryWarning;
    QList<RoomLabelCandidate> candidates;
    QList<RoomContourMeasurement> measurements;
    int closedContourCount {0};
    int recommendedRoomCount {0};
    int ambiguousRoomCount {0};
    int unmatchedRoomCount {0};
    int ignoredMeasuredRoomCount {0};
};

namespace RoomGeometry {

bool measurePolyline(const DrawingPolyline &polyline,
                     double drawingUnitToMeters,
                     double *areaSquareMeters,
                     double *perimeterMeters);
QList<QPointF> contourPoints(const DrawingPolyline &polyline);
bool polygonContainsPoint(const QList<QPointF> &polygon, const QPointF &point);
int findSmallestContainingPolyline(const QList<DrawingPolyline> &polylines,
                                   const QPointF &point,
                                   const QString &layerFilter = QString());

RoomMeasurementResult analyze(const QList<DrawingPolyline> &polylines,
                              const QList<DrawingTextLabel> &labels,
                              const QList<RoomConfig> &rooms,
                              const RoomMeasurementRules &rules);
// Reconstrói faces fechadas das linhas da arquitetura. Fechamentos de vãos
// são virtuais e exigem revisão; as entidades originais não são alteradas.
RoomMeasurementResult analyzeWalls(const QList<WallSegment> &segments,
                                   const QList<DrawingTextLabel> &labels,
                                   const QList<RoomConfig> &rooms,
                                   const RoomMeasurementRules &rules);
QString buildCsv(const RoomMeasurementResult &result,
                 const RoomMeasurementRules &rules);

} // namespace RoomGeometry

#endif // ROOM_GEOMETRY_H

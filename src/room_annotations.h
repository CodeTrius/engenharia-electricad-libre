#ifndef ROOM_ANNOTATIONS_H
#define ROOM_ANNOTATIONS_H

#include "electrical_model.h"
#include "room_detector.h"

#include <QList>
#include <QString>
#include <QStringList>

struct RoomAnnotation {
    QString room;
    QString sourceLayer;
    QString label;
    double x {0.0};
    double y {0.0};
    double areaSquareMeters {0.0};
    double perimeterMeters {0.0};
};

struct RoomAnnotationResult {
    QList<RoomAnnotation> annotations;
    int measuredRoomCount {0};
    int matchedRoomCount {0};
    int unmatchedRoomCount {0};
};

namespace RoomAnnotations {

RoomAnnotationResult build(const QList<DrawingTextLabel> &labels,
                           const QList<RoomConfig> &rooms,
                           const QStringList &additionalRoomNames,
                           bool includePerimeter);

} // namespace RoomAnnotations

#endif // ROOM_ANNOTATIONS_H
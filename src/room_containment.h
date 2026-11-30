#ifndef ROOM_CONTAINMENT_H
#define ROOM_CONTAINMENT_H

#include "room_geometry.h"

#include <QList>
#include <QString>
#include <QStringList>

struct RoomContainmentRules {
    QString layerFilter;
    bool onlyUnassignedPoints {true};
    QStringList additionalRoomNames;
};

struct NamedRoomContour {
    int contourIndex {-1};
    QString contourId;
    QString contourLayer;
    QString room;
    QString sourceText;
    QString textLayer;
    double areaDrawingUnits {0.0};
    int labelCount {0};
    int assignedPointCount {0};
    bool usable {false};
    QString status;
};

struct RoomContainmentAssignment {
    QString pointId;
    QString pointDescription;
    QString pointType;
    QString currentRoom;
    QString suggestedRoom;
    QString contourId;
    QString contourLayer;
    bool hasSuggestion {false};
    bool recommended {false};
    QString status;
};

struct RoomContainmentResult {
    QList<RoomLabelCandidate> candidates;
    QList<NamedRoomContour> contours;
    QList<RoomContainmentAssignment> assignments;
    int validContourCount {0};
    int namedContourCount {0};
    int ambiguousContourCount {0};
    int unmatchedLabelCount {0};
    int eligiblePointCount {0};
    int recommendedPointCount {0};
    int ambiguousPointCount {0};
    int unmatchedPointCount {0};
    int ignoredAssignedPointCount {0};
};

namespace RoomContainment {

RoomContainmentResult analyze(const QList<ElectricalPoint> &points,
                              const QList<DrawingPolyline> &polylines,
                              const QList<DrawingTextLabel> &labels,
                              const RoomContainmentRules &rules);
QString buildCsv(const RoomContainmentResult &result,
                 const RoomContainmentRules &rules);

} // namespace RoomContainment

#endif // ROOM_CONTAINMENT_H

#ifndef ROOM_DETECTOR_H
#define ROOM_DETECTOR_H

#include "electrical_model.h"

#include <QList>
#include <QSet>
#include <QString>
#include <QStringList>

struct DrawingTextLabel {
    QString text;
    QString layer;
    double x {0.0};
    double y {0.0};
};

struct RoomDetectionRules {
    double maximumDistance {15.0};
    bool onlyUnassignedPoints {true};
    QStringList additionalRoomNames;
};

struct RoomLabelCandidate {
    QString room;
    QString sourceText;
    QString layer;
    double x {0.0};
    double y {0.0};
    int suggestedPointCount {0};
};

struct RoomDetectionAssignment {
    QString pointId;
    QString pointDescription;
    QString pointType;
    QString currentRoom;
    QString suggestedRoom;
    QString sourceLayer;
    double distance {0.0};
    bool hasSuggestion {false};
    bool recommended {false};
    QString status;
};

struct RoomDetectionResult {
    QList<RoomLabelCandidate> candidates;
    QList<RoomDetectionAssignment> assignments;
    int eligiblePointCount {0};
    int recommendedPointCount {0};
    int ambiguousPointCount {0};
    int unmatchedPointCount {0};
    int ignoredAssignedPointCount {0};
};

namespace RoomDetector {

QString cleanRoomLabel(const QString &text);
bool isLikelyRoomLabel(const QString &text);
QList<RoomLabelCandidate> findCandidates(const QList<DrawingTextLabel> &labels,
                                             const QStringList &additionalRoomNames = {});
RoomDetectionResult analyze(const QList<ElectricalPoint> &points,
                            const QList<DrawingTextLabel> &labels,
                            const RoomDetectionRules &rules);
QString buildCsv(const RoomDetectionResult &result,
                 const RoomDetectionRules &rules);

} // namespace RoomDetector

#endif // ROOM_DETECTOR_H

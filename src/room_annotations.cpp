#include "room_annotations.h"

#include <QMap>
#include <QSet>

namespace {

QString keyFor(QString value)
{
    return RoomDetector::cleanRoomLabel(value).trimmed().toUpper();
}

QString decimal(double value)
{
    QString result = QString::number(value, 'f', 2);
    while (result.contains(QLatin1Char('.')) &&
           result.endsWith(QLatin1Char('0'))) {
        result.chop(1);
    }
    if (result.endsWith(QLatin1Char('.'))) result.chop(1);
    return result.replace(QLatin1Char('.'), QLatin1Char(','));
}

} // namespace

RoomAnnotationResult RoomAnnotations::build(
    const QList<DrawingTextLabel> &labels,
    const QList<RoomConfig> &rooms,
    const QStringList &additionalRoomNames,
    bool includePerimeter)
{
    RoomAnnotationResult result;
    QMap<QString, RoomConfig> measuredRooms;
    for (const RoomConfig &room : rooms) {
        if (room.areaSquareMeters <= 0.0) continue;
        const QString key = keyFor(room.name);
        if (key.isEmpty()) continue;
        const auto current = measuredRooms.constFind(key);
        if (current == measuredRooms.constEnd() ||
            current->revision <= room.revision) {
            measuredRooms.insert(key, room);
        }
    }
    result.measuredRoomCount = measuredRooms.size();

    const QList<RoomLabelCandidate> candidates =
        RoomDetector::findCandidates(labels, additionalRoomNames);
    QSet<QString> matchedKeys;
    for (const RoomLabelCandidate &candidate : candidates) {
        const QString key = keyFor(candidate.room);
        const auto measured = measuredRooms.constFind(key);
        if (measured == measuredRooms.constEnd()) continue;
        RoomAnnotation annotation;
        annotation.room = measured->name.trimmed().isEmpty()
            ? candidate.room : measured->name.trimmed();
        annotation.sourceLayer = candidate.layer;
        annotation.x = candidate.x;
        annotation.y = candidate.y;
        annotation.areaSquareMeters = measured->areaSquareMeters;
        annotation.perimeterMeters = measured->perimeterMeters;
        annotation.label = QStringLiteral("A=%1 m²")
                               .arg(decimal(annotation.areaSquareMeters));
        if (includePerimeter && annotation.perimeterMeters > 0.0) {
            annotation.label += QStringLiteral("  P=%1 m")
                                    .arg(decimal(annotation.perimeterMeters));
        }
        result.annotations.append(annotation);
        matchedKeys.insert(key);
    }
    result.matchedRoomCount = matchedKeys.size();
    result.unmatchedRoomCount = result.measuredRoomCount -
                                result.matchedRoomCount;
    return result;
}
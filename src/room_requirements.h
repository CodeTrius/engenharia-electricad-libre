#ifndef ROOM_REQUIREMENTS_H
#define ROOM_REQUIREMENTS_H

#include "electrical_model.h"

#include <QList>
#include <QString>

struct RoomRequirementRules {
    double smallRoomAreaSquareMeters {6.0};
    double generalOutletSpacingMeters {5.0};
    double serviceOutletSpacingMeters {3.5};
    double lightingBaseAreaSquareMeters {6.0};
    double lightingAdditionalAreaSquareMeters {4.0};
};

struct RoomRequirementResult {
    QString room;
    QString category;
    double areaSquareMeters {0.0};
    double perimeterMeters {0.0};
    int installedLightingPoints {0};
    int requiredLightingPoints {0};
    int installedOutletPoints {0};
    int requiredOutletPoints {0};
    double referenceLightingLoadVA {0.0};
    double referenceOutletLoadVA {0.0};
    bool configured {false};
    bool meetsRequirements {false};
    QString status;
};

struct RoomRequirementsAnalysis {
    QList<RoomRequirementResult> results;
    int configuredRoomCount {0};
    int compliantRoomCount {0};
    int pendingRoomCount {0};
    int missingLightingPoints {0};
    int missingOutletPoints {0};
};

namespace RoomRequirementsAnalyzer {

QString inferCategory(const QString &roomName);
QString categoryLabel(const QString &category);
RoomRequirementsAnalysis analyze(const QList<ElectricalPoint> &points,
                                 const QList<RoomConfig> &rooms,
                                 const RoomRequirementRules &rules);
QString buildCsv(const RoomRequirementsAnalysis &analysis,
                 const RoomRequirementRules &rules);

} // namespace RoomRequirementsAnalyzer

#endif // ROOM_REQUIREMENTS_H
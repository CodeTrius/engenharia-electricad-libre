#ifndef PROTECTION_DEVICES_H
#define PROTECTION_DEVICES_H

#include "electrical_model.h"

#include <QList>
#include <QString>
#include <QStringList>

struct ProtectionRules {
    // Categorias de ambiente que exigem proteção diferencial-residual de
    // alta sensibilidade. Os padrões cobrem áreas molhadas e externas.
    QStringList rcdRoomCategories {
        QStringLiteral("BATHROOM"),
        QStringLiteral("SERVICE"),
        QStringLiteral("BALCONY")};
    // Variantes de símbolo que exigem DR onde quer que estejam.
    QStringList rcdSymbolVariants {QStringLiteral("EQUIP_CHUVEIRO")};
    double maximumSensitivityMa {30.0};
    // A alimentação por linha aérea é o caso em que o DPS é exigido.
    bool overheadSupply {true};
    bool externalLightningProtection {false};
};

struct CircuitProtectionResult {
    QString circuit;
    QString description;
    QString boardId;
    QStringList reasons;
    double designCurrentAmps {0.0};
    bool requiresRcd {false};
    bool covered {false};
    QString status;
};

struct BoardProtectionResult {
    QString boardId;
    bool hasRcd {false};
    double rcdAmps {0.0};
    double sensitivityMa {0.0};
    double protectedCurrentAmps {0.0};
    int circuitsRequiringRcd {0};
    int circuitsUncovered {0};
    bool sensitivityOk {false};
    bool ratingOk {false};
    bool spdPresent {false};
    QString status;
};

struct ProtectionAnalysis {
    QList<BoardProtectionResult> boards;
    QList<CircuitProtectionResult> circuits;
    int circuitsRequiringRcd {0};
    int circuitsUncovered {0};
    double protectedCurrentAmps {0.0};
    double configuredRcdAmps {0.0};
    double configuredSensitivityMa {0.0};
    bool hasRcd {false};
    bool rcdSensitivityOk {false};
    bool rcdRatingOk {false};
    bool spdRequired {false};
    bool spdPresent {false};
    QStringList findings;
};

namespace ProtectionDevices {

ProtectionAnalysis analyze(const QList<ElectricalPoint> &points,
                           const QList<CircuitSummary> &circuits,
                           const QList<RoomConfig> &rooms,
                           const BoardConfig &board,
                           const QList<BoardConfig> &boards,
                           bool hasBoard,
                           const ProtectionRules &rules);
QString buildCsv(const ProtectionAnalysis &analysis,
                 const ProtectionRules &rules);

} // namespace ProtectionDevices

#endif // PROTECTION_DEVICES_H

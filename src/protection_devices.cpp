#include "protection_devices.h"

#include "board_hierarchy.h"
#include "room_requirements.h"

#include <QMap>
#include <QSet>

#include <algorithm>
#include <cmath>

namespace {

QString normalizedId(const QString &value)
{
    return value.trimmed().toUpper();
}

QString number(double value, int decimals = 2)
{
    QString result = QString::number(value, 'f', decimals);
    while (result.contains(QLatin1Char('.')) &&
           result.endsWith(QLatin1Char('0'))) result.chop(1);
    if (result.endsWith(QLatin1Char('.'))) result.chop(1);
    return result.replace(QLatin1Char('.'), QLatin1Char(','));
}

QString csvField(QString value)
{
    const bool quote = value.contains(QLatin1Char(';')) ||
                       value.contains(QLatin1Char('"')) ||
                       value.contains(QLatin1Char('\n')) ||
                       value.contains(QLatin1Char('\r'));
    value.replace(QStringLiteral("\""), QStringLiteral("\"\""));
    return quote ? QStringLiteral("\"%1\"").arg(value) : value;
}

QString csvRow(const QStringList &fields)
{
    QStringList escaped;
    for (const QString &field : fields) escaped << csvField(field);
    return escaped.join(QLatin1Char(';'));
}

} // namespace

ProtectionAnalysis ProtectionDevices::analyze(
    const QList<ElectricalPoint> &points,
    const QList<CircuitSummary> &circuits,
    const QList<RoomConfig> &rooms,
    const BoardConfig &board,
    const QList<BoardConfig> &boards,
    bool hasBoard,
    const ProtectionRules &rules)
{
    ProtectionAnalysis analysis;
    analysis.hasRcd = hasBoard && board.hasRcd;
    analysis.configuredRcdAmps = hasBoard ? board.rcdAmps : 0.0;
    analysis.configuredSensitivityMa = hasBoard ? board.rcdSensitivityMa : 0.0;
    analysis.spdPresent = hasBoard && board.hasSpd;
    analysis.spdRequired = rules.overheadSupply ||
                           rules.externalLightningProtection;

    const QList<BoardConfig> hierarchy = boards.isEmpty()
        ? QList<BoardConfig>{board} : boards;
    QMap<QString, BoardConfig> boardById;
    for (const BoardConfig &entry : hierarchy) {
        boardById.insert(normalizedId(entry.id), entry);
    }

    QMap<QString, QString> categoryByRoom;
    for (const RoomConfig &room : rooms) {
        categoryByRoom.insert(normalizedId(room.name),
                              normalizedId(room.category));
    }
    QSet<QString> requiredCategories;
    for (const QString &category : rules.rcdRoomCategories) {
        requiredCategories.insert(normalizedId(category));
    }
    QSet<QString> requiredVariants;
    for (const QString &variant : rules.rcdSymbolVariants) {
        requiredVariants.insert(normalizedId(variant));
    }

    // Motivos por circuito: ambiente que exige DR ou equipamento que exige
    // DR onde quer que esteja, como o chuveiro.
    QMap<QString, double> protectedByBoard;
    QMap<QString, int> requiringByBoard;
    QMap<QString, int> uncoveredByBoard;
    QMap<QString, QStringList> reasonsByCircuit;
    for (const ElectricalPoint &point : points) {
        const QString circuit = normalizedId(point.circuit);
        if (circuit.isEmpty()) continue;

        const QString room = point.room.trimmed();
        if (!room.isEmpty()) {
            QString category = categoryByRoom.value(normalizedId(room));
            if (category.isEmpty()) {
                category = normalizedId(
                    RoomRequirementsAnalyzer::inferCategory(room));
            }
            if (requiredCategories.contains(category)) {
                const QString reason = QStringLiteral("%1 (%2)")
                    .arg(room, RoomRequirementsAnalyzer::categoryLabel(category));
                if (!reasonsByCircuit[circuit].contains(reason)) {
                    reasonsByCircuit[circuit].append(reason);
                }
            }
        }

        const QString variant = normalizedId(point.symbolVariant);
        if (requiredVariants.contains(variant)) {
            const QString reason = QStringLiteral("Equipamento %1").arg(variant);
            if (!reasonsByCircuit[circuit].contains(reason)) {
                reasonsByCircuit[circuit].append(reason);
            }
        }
    }

    const bool sensitivityOk = analysis.hasRcd &&
        analysis.configuredSensitivityMa > 0.0 &&
        analysis.configuredSensitivityMa <=
            rules.maximumSensitivityMa + 1.0e-9;
    analysis.rcdSensitivityOk = sensitivityOk;

    for (const CircuitSummary &summary : circuits) {
        CircuitProtectionResult result;
        result.circuit = summary.id;
        result.description = summary.description;
        result.designCurrentAmps = ElectricalModel::designCurrentAmps(summary);
        CircuitConfig reference;
        reference.boardId = summary.boardId;
        const QString ownerKey = boards.isEmpty()
            ? normalizedId(board.id)
            : BoardHierarchy::boardIdForCircuit(boards, reference);
        const BoardConfig owner = boardById.value(ownerKey, board);
        result.boardId = owner.id;
        result.reasons = reasonsByCircuit.value(normalizedId(summary.id));
        result.requiresRcd = !result.reasons.isEmpty();

        // Cobertura pelo DR do quadro a que o circuito pertence.
        const bool ownerHasRcd = hasBoard && owner.hasRcd;
        const bool ownerSensitivityOk = ownerHasRcd &&
            owner.rcdSensitivityMa > 0.0 &&
            owner.rcdSensitivityMa <= rules.maximumSensitivityMa + 1.0e-9;

        if (!result.requiresRcd) {
            result.status = QStringLiteral("Sem exigência identificada");
        } else if (!ownerHasRcd) {
            result.status = QStringLiteral("Exige DR e o quadro %1 não tem")
                                .arg(owner.id);
        } else if (!ownerSensitivityOk) {
            result.status = QStringLiteral(
                "DR de %1 acima de %2 mA para proteção de pessoas")
                .arg(owner.id, number(rules.maximumSensitivityMa, 0));
        } else {
            result.covered = true;
            result.status = QStringLiteral("Coberto pelo DR de %1").arg(owner.id);
        }

        if (result.requiresRcd) {
            ++analysis.circuitsRequiringRcd;
            analysis.protectedCurrentAmps += result.designCurrentAmps;
            if (!result.covered) ++analysis.circuitsUncovered;
            protectedByBoard[ownerKey] += result.designCurrentAmps;
            requiringByBoard[ownerKey] += 1;
            if (!result.covered) uncoveredByBoard[ownerKey] += 1;
        }
        analysis.circuits.append(result);
    }

    // Uma linha por quadro, com o que ele precisa proteger.
    for (const BoardConfig &entry : hierarchy) {
        const QString key = normalizedId(entry.id);
        BoardProtectionResult boardResult;
        boardResult.boardId = entry.id;
        boardResult.hasRcd = hasBoard && entry.hasRcd;
        boardResult.rcdAmps = entry.rcdAmps;
        boardResult.sensitivityMa = entry.rcdSensitivityMa;
        boardResult.spdPresent = hasBoard && entry.hasSpd;
        boardResult.protectedCurrentAmps = protectedByBoard.value(key, 0.0);
        boardResult.circuitsRequiringRcd = requiringByBoard.value(key, 0);
        boardResult.circuitsUncovered = uncoveredByBoard.value(key, 0);
        boardResult.sensitivityOk = boardResult.hasRcd &&
            entry.rcdSensitivityMa > 0.0 &&
            entry.rcdSensitivityMa <= rules.maximumSensitivityMa + 1.0e-9;
        boardResult.ratingOk = boardResult.hasRcd && entry.rcdAmps > 0.0 &&
            entry.rcdAmps + 1.0e-9 >= boardResult.protectedCurrentAmps;

        if (boardResult.circuitsRequiringRcd == 0) {
            boardResult.status = QStringLiteral("Nenhum circuito exige DR");
        } else if (!boardResult.hasRcd) {
            boardResult.status = QStringLiteral(
                "%1 circuito(s) exigem DR e o quadro não tem")
                .arg(boardResult.circuitsRequiringRcd);
        } else if (!boardResult.sensitivityOk) {
            boardResult.status = QStringLiteral(
                "Sensibilidade de %1 mA não protege pessoas")
                .arg(number(entry.rcdSensitivityMa, 0));
        } else if (!boardResult.ratingOk) {
            boardResult.status = QStringLiteral(
                "DR de %1 A abaixo dos %2 A protegidos")
                .arg(number(entry.rcdAmps),
                     number(boardResult.protectedCurrentAmps));
        } else {
            boardResult.status = QStringLiteral("Cobertura adequada");
        }
        analysis.boards.append(boardResult);
    }

    std::sort(analysis.boards.begin(), analysis.boards.end(),
              [](const BoardProtectionResult &left,
                 const BoardProtectionResult &right) {
                  return left.boardId < right.boardId;
              });

    std::sort(analysis.circuits.begin(), analysis.circuits.end(),
              [](const CircuitProtectionResult &left,
                 const CircuitProtectionResult &right) {
                  return left.circuit < right.circuit;
              });

    // A corrente nominal do DR precisa cobrir o que ele protege.
    analysis.rcdRatingOk = analysis.hasRcd &&
        analysis.configuredRcdAmps > 0.0 &&
        analysis.configuredRcdAmps + 1.0e-9 >= analysis.protectedCurrentAmps;

    if (analysis.circuitsRequiringRcd == 0) {
        analysis.findings.append(QStringLiteral(
            "Nenhum circuito atende ambiente ou equipamento que exija DR pelas "
            "regras informadas. Confirme se a classificação dos ambientes está "
            "completa antes de concluir."));
    }
    if (analysis.circuitsUncovered > 0) {
        analysis.findings.append(QStringLiteral(
            "%1 circuito(s) exigem DR e não estão cobertos pela configuração "
            "atual do quadro.").arg(analysis.circuitsUncovered));
    }
    if (analysis.hasRcd && !analysis.rcdSensitivityOk) {
        analysis.findings.append(QStringLiteral(
            "A sensibilidade cadastrada é de %1 mA. Para proteção de pessoas "
            "use no máximo %2 mA.")
                .arg(number(analysis.configuredSensitivityMa, 0),
                     number(rules.maximumSensitivityMa, 0)));
    }
    if (analysis.hasRcd && analysis.configuredRcdAmps <= 0.0) {
        analysis.findings.append(QStringLiteral(
            "A corrente nominal do DR não foi informada no quadro."));
    } else if (analysis.hasRcd && !analysis.rcdRatingOk) {
        analysis.findings.append(QStringLiteral(
            "O DR de %1 A é inferior à soma de %2 A dos circuitos que ele "
            "precisa proteger.")
                .arg(number(analysis.configuredRcdAmps),
                     number(analysis.protectedCurrentAmps)));
    }
    if (analysis.spdRequired && !analysis.spdPresent) {
        analysis.findings.append(QStringLiteral(
            "A alimentação informada pede DPS e o quadro está sem."));
    }
    if (!analysis.spdRequired && analysis.spdPresent) {
        analysis.findings.append(QStringLiteral(
            "O quadro tem DPS e a alimentação informada não o exige. Mantê-lo "
            "é uma decisão de projeto, não um erro."));
    }
    analysis.findings.append(QStringLiteral(
        "Esta verificação não dimensiona os dispositivos. A classe, a corrente "
        "de descarga e o nível de proteção do DPS, e o tipo do DR, dependem de "
        "dados que o plugin não conhece."));

    return analysis;
}

QString ProtectionDevices::buildCsv(const ProtectionAnalysis &analysis,
                                    const ProtectionRules &rules)
{
    QStringList rows;
    rows << csvRow({QStringLiteral("VERIFICAÇÃO DE DR E DPS ELECTRICAD")});
    rows << csvRow({QStringLiteral("Categorias que exigem DR"),
                    rules.rcdRoomCategories.join(QStringLiteral(", "))});
    rows << csvRow({QStringLiteral("Equipamentos que exigem DR"),
                    rules.rcdSymbolVariants.join(QStringLiteral(", "))});
    rows << csvRow({QStringLiteral("Sensibilidade máxima (mA)"),
                    number(rules.maximumSensitivityMa, 0)});
    rows << csvRow({QStringLiteral("Alimentação por linha aérea"),
                    rules.overheadSupply ? QStringLiteral("sim")
                                         : QStringLiteral("não")});
    rows << csvRow({QStringLiteral("Proteção externa contra descargas"),
                    rules.externalLightningProtection
                        ? QStringLiteral("sim") : QStringLiteral("não")});
    rows << QString();
    rows << csvRow({QStringLiteral("DR no quadro"),
                    analysis.hasRcd ? QStringLiteral("sim")
                                    : QStringLiteral("não")});
    rows << csvRow({QStringLiteral("Corrente nominal do DR (A)"),
                    number(analysis.configuredRcdAmps)});
    rows << csvRow({QStringLiteral("Sensibilidade do DR (mA)"),
                    number(analysis.configuredSensitivityMa, 0)});
    rows << csvRow({QStringLiteral("Corrente protegida somada (A)"),
                    number(analysis.protectedCurrentAmps)});
    rows << csvRow({QStringLiteral("DPS exigido"),
                    analysis.spdRequired ? QStringLiteral("sim")
                                         : QStringLiteral("não")});
    rows << csvRow({QStringLiteral("DPS no quadro"),
                    analysis.spdPresent ? QStringLiteral("sim")
                                        : QStringLiteral("não")});
    rows << QString();
    rows << csvRow({QStringLiteral("Circuito"),
                    QStringLiteral("Descrição"),
                    QStringLiteral("Quadro"),
                    QStringLiteral("Corrente (A)"),
                    QStringLiteral("Exige DR"),
                    QStringLiteral("Motivos"),
                    QStringLiteral("Situação")});
    for (const CircuitProtectionResult &result : analysis.circuits) {
        rows << csvRow({result.circuit,
                        result.description,
                        result.boardId,
                        number(result.designCurrentAmps),
                        result.requiresRcd ? QStringLiteral("sim")
                                           : QStringLiteral("não"),
                        result.reasons.join(QStringLiteral(", ")),
                        result.status});
    }
    rows << QString();
    rows << csvRow({QStringLiteral("OBSERVAÇÕES")});
    for (const QString &finding : analysis.findings) {
        rows << csvRow({finding});
    }
    return rows.join(QStringLiteral("\r\n")) + QStringLiteral("\r\n");
}

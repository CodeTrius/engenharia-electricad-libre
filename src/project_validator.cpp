#include "project_validator.h"

#include "board_hierarchy.h"
#include "wiring_plan.h"
#include "wiring_routes.h"

#include <QMap>
#include <QRegularExpression>
#include <QSet>
#include <QStringList>

namespace {

struct CommandGroupInfo {
    QString circuit;
    QString group;
    int lights {0};
    int simpleSwitches {0};
    int parallelSwitches {0};
    int intermediateSwitches {0};
};

QStringList normalizedGroups(const QString &value)
{
    QStringList result;
    const QStringList parts = value.toUpper().split(
        QRegularExpression(QStringLiteral("[,;/\\s]+")), Qt::SkipEmptyParts);
    for (const QString &part : parts) {
        const QString group = part.trimmed();
        if (!group.isEmpty() && !result.contains(group)) result.append(group);
    }
    return result;
}

ProjectIssue issue(ProjectIssueSeverity severity,
                   const QString &code,
                   const QString &message,
                   const QString &circuit = QString(),
                   const QString &group = QString())
{
    ProjectIssue result;
    result.severity = severity;
    result.code = code;
    result.circuit = circuit;
    result.group = group;
    result.message = message;
    return result;
}

void appendIssue(ProjectValidationResult *result, const ProjectIssue &value)
{
    result->issues.append(value);
    if (value.severity == ProjectIssueSeverity::Error) {
        ++result->errorCount;
    } else if (value.severity == ProjectIssueSeverity::Warning) {
        ++result->warningCount;
    } else {
        ++result->informationCount;
    }
}

bool sameConnection(const ManualRoute &route,
                    const WiringConnection &connection)
{
    if (route.circuit.compare(connection.circuit, Qt::CaseInsensitive) != 0) {
        return false;
    }
    const bool direct =
        route.fromPointId == connection.fromPointId &&
        route.toPointId == connection.toPointId;
    const bool reversed =
        route.fromPointId == connection.toPointId &&
        route.toPointId == connection.fromPointId;
    return direct || reversed;
}

} // namespace

QList<ProjectIssue> ProjectValidator::validateCommandGroups(
    const QList<ElectricalPoint> &points)
{
    QMap<QString, CommandGroupInfo> groupMap;
    QMap<QString, int> switchCountByCircuit;
    QList<ProjectIssue> issues;

    for (const ElectricalPoint &point : points) {
        const QString circuit = point.circuit.trimmed().toUpper();
        const QStringList groups = normalizedGroups(point.controlGroup);

        if (point.type == QStringLiteral("INT")) {
            ++switchCountByCircuit[circuit];

            int expectedGroups = 1;
            QString switchName = QStringLiteral("Interruptor simples");
            if (point.symbolVariant == QStringLiteral("INT_DUPLO")) {
                expectedGroups = 2;
                switchName = QStringLiteral("Interruptor de 2 seções");
            } else if (point.symbolVariant == QStringLiteral("INT_TRIPLO")) {
                expectedGroups = 3;
                switchName = QStringLiteral("Interruptor de 3 seções");
            } else if (point.symbolVariant == QStringLiteral("INT_PARALELO")) {
                switchName = QStringLiteral("Interruptor paralelo");
            } else if (point.symbolVariant ==
                       QStringLiteral("INT_INTERMEDIARIO")) {
                switchName = QStringLiteral("Interruptor intermediário");
            }

            const bool requiresExplicitGroup =
                expectedGroups > 1 ||
                point.symbolVariant == QStringLiteral("INT_PARALELO") ||
                point.symbolVariant == QStringLiteral("INT_INTERMEDIARIO");
            if (groups.isEmpty() && requiresExplicitGroup) {
                issues.append(issue(
                    ProjectIssueSeverity::Error,
                    QStringLiteral("COMMAND_GROUP_REQUIRED"),
                    QStringLiteral("%1 precisa de %2 grupo(s) de comando.")
                        .arg(switchName).arg(expectedGroups),
                    circuit));
            } else if (!groups.isEmpty() &&
                       groups.size() != expectedGroups) {
                issues.append(issue(
                    ProjectIssueSeverity::Error,
                    QStringLiteral("COMMAND_GROUP_COUNT"),
                    QStringLiteral("%1 recebeu %2 grupo(s); informe exatamente %3.")
                        .arg(switchName).arg(groups.size()).arg(expectedGroups),
                    circuit));
            }
        }

        for (const QString &group : groups) {
            const QString key = circuit + QLatin1Char('|') + group;
            CommandGroupInfo &info = groupMap[key];
            info.circuit = circuit;
            info.group = group;
            if (point.type == QStringLiteral("LUZ")) {
                ++info.lights;
            } else if (point.type == QStringLiteral("INT")) {
                if (point.symbolVariant == QStringLiteral("INT_PARALELO")) {
                    ++info.parallelSwitches;
                } else if (point.symbolVariant ==
                           QStringLiteral("INT_INTERMEDIARIO")) {
                    ++info.intermediateSwitches;
                } else {
                    ++info.simpleSwitches;
                }
            }
        }
    }

    for (const ElectricalPoint &point : points) {
        if (point.type != QStringLiteral("INT") ||
            !normalizedGroups(point.controlGroup).isEmpty()) {
            continue;
        }
        const QString circuit = point.circuit.trimmed().toUpper();
        if (switchCountByCircuit.value(circuit) <= 1) continue;
        issues.append(issue(
            ProjectIssueSeverity::Warning,
            QStringLiteral("COMMAND_GROUP_AMBIGUOUS"),
            QStringLiteral("Interruptor sem grupo em circuito com vários comandos."),
            circuit));
    }

    for (auto it = groupMap.constBegin(); it != groupMap.constEnd(); ++it) {
        const CommandGroupInfo &info = it.value();
        const int switchCount = info.simpleSwitches + info.parallelSwitches +
                                info.intermediateSwitches;
        if (info.lights == 0 && switchCount > 0) {
            issues.append(issue(
                ProjectIssueSeverity::Error,
                QStringLiteral("COMMAND_WITHOUT_LIGHT"),
                QStringLiteral("O grupo possui interruptor, mas nenhuma luminária correspondente."),
                info.circuit, info.group));
        }
        if (info.lights > 0 && switchCount == 0) {
            issues.append(issue(
                ProjectIssueSeverity::Warning,
                QStringLiteral("LIGHT_WITHOUT_COMMAND"),
                QStringLiteral("O grupo possui luminária, mas nenhum interruptor correspondente."),
                info.circuit, info.group));
        }

        if (info.parallelSwitches > 0 || info.intermediateSwitches > 0) {
            if (info.parallelSwitches != 2) {
                issues.append(issue(
                    ProjectIssueSeverity::Error,
                    QStringLiteral("PARALLEL_PAIR_INCOMPLETE"),
                    QStringLiteral("O comando paralelo possui %1 interruptor(es) paralelo(s); são necessários exatamente 2.")
                        .arg(info.parallelSwitches),
                    info.circuit, info.group));
            }
            if (info.simpleSwitches > 0) {
                issues.append(issue(
                    ProjectIssueSeverity::Error,
                    QStringLiteral("COMMAND_TYPES_MIXED"),
                    QStringLiteral("O grupo mistura interruptor simples ou múltiplo com comando paralelo."),
                    info.circuit, info.group));
            }
        } else if (info.simpleSwitches > 1) {
            issues.append(issue(
                ProjectIssueSeverity::Warning,
                QStringLiteral("MULTIPLE_SIMPLE_SWITCHES"),
                QStringLiteral("O grupo possui %1 comandos simples; confirme se deveria usar interruptores paralelos.")
                    .arg(info.simpleSwitches),
                info.circuit, info.group));
        }
    }

    return issues;
}

ProjectValidationResult ProjectValidator::validate(
    const QList<ElectricalPoint> &points,
    const QList<CircuitConfig> &circuits,
    const QList<ManualRoute> &routes,
    const BoardConfig &board,
    const DiagramConfig &diagram,
    bool hasBoard,
    bool hasDiagram,
    const QList<BoardConfig> &boards)
{
    ProjectValidationResult result;

    if (points.isEmpty()) {
        appendIssue(&result, issue(
            ProjectIssueSeverity::Error,
            QStringLiteral("NO_POINTS"),
            QStringLiteral("O desenho não possui pontos elétricos.")));
    }

    QList<BoardConfig> configuredBoards;
    QMap<QString, BoardConfig> boardById;
    if (!hasBoard) {
        appendIssue(&result, issue(
            ProjectIssueSeverity::Warning,
            QStringLiteral("BOARD_MISSING"),
            QStringLiteral("O quadro de distribuição ainda não foi configurado.")));
    } else {
        configuredBoards = boards.isEmpty()
            ? QList<BoardConfig>{board} : boards;
        for (const BoardConfig &configured : configuredBoards) {
            boardById.insert(configured.id.trimmed().toUpper(), configured);
        }

        if (!boards.isEmpty()) {
            const BoardHierarchyResult hierarchy =
                BoardHierarchy::validate(boards);
            for (const BoardHierarchyIssue &hierarchyIssue : hierarchy.issues) {
                appendIssue(&result, issue(
                    ProjectIssueSeverity::Error,
                    QStringLiteral("BOARD_HIERARCHY_INVALID"),
                    hierarchyIssue.message,
                    hierarchyIssue.boardId));
            }
        }

        for (const BoardConfig &configured : configuredBoards) {
            if (configured.mainBreakerAmps <= 0.0) {
                appendIssue(&result, issue(
                    ProjectIssueSeverity::Warning,
                    QStringLiteral("MAIN_BREAKER_MISSING"),
                    QStringLiteral(
                        "O disjuntor geral do quadro não possui corrente definida."),
                    configured.id));
            }
            if (configured.hasRcd && configured.rcdAmps <= 0.0) {
                appendIssue(&result, issue(
                    ProjectIssueSeverity::Warning,
                    QStringLiteral("RCD_CURRENT_MISSING"),
                    QStringLiteral(
                        "O DR está habilitado, mas sua corrente nominal não foi definida."),
                    configured.id));
            }
            if (configured.hasRcd &&
                configured.rcdSensitivityMa <= 0.0) {
                appendIssue(&result, issue(
                    ProjectIssueSeverity::Error,
                    QStringLiteral("RCD_SENSITIVITY_INVALID"),
                    QStringLiteral(
                        "A sensibilidade do DR deve ser maior que zero."),
                    configured.id));
            }
        }
    }

    if (!hasDiagram) {
        appendIssue(&result, issue(
            ProjectIssueSeverity::Information,
            QStringLiteral("WIRING_NOT_GENERATED"),
            QStringLiteral("A fiação na planta ainda não foi gerada.")));
    }

    const QList<CircuitSummary> summaries =
        ElectricalModel::summarize(points, circuits);
    QMap<QString, int> loadCount;
    QMap<QString, int> junctionCount;

    for (const ElectricalPoint &point : points) {
        const QString circuit = point.circuit.trimmed().toUpper();
        if (point.type == QStringLiteral("CX")) {
            ++junctionCount[circuit];
        } else if (point.type != QStringLiteral("INT")) {
            ++loadCount[circuit];
            if (point.powerWatts <= 0.0) {
                appendIssue(&result, issue(
                    ProjectIssueSeverity::Warning,
                    QStringLiteral("LOAD_WITHOUT_POWER"),
                    QStringLiteral("%1 não possui potência definida.")
                        .arg(ElectricalModel::typeLabel(point.type)),
                    circuit));
            }
        }
    }

    for (const CircuitSummary &summary : summaries) {
        if (!summary.configured) {
            appendIssue(&result, issue(
                ProjectIssueSeverity::Error,
                QStringLiteral("CIRCUIT_UNCONFIGURED"),
                QStringLiteral("O circuito possui pontos, mas ainda não foi configurado."),
                summary.id));
            continue;
        }
        if (summary.voltage <= 0 || summary.phases < 1 ||
            summary.phases > 3) {
            appendIssue(&result, issue(
                ProjectIssueSeverity::Error,
                QStringLiteral("CIRCUIT_SUPPLY_INVALID"),
                QStringLiteral("A tensão ou a quantidade de fases do circuito é inválida."),
                summary.id));
        }
        BoardConfig owner = board;
        bool ownerValid = hasBoard;
        if (hasBoard && !boards.isEmpty()) {
            CircuitConfig reference;
            reference.boardId = summary.boardId;
            const QString ownerId =
                BoardHierarchy::boardIdForCircuit(boards, reference);
            if (!boardById.contains(ownerId)) {
                ownerValid = false;
                appendIssue(&result, issue(
                    ProjectIssueSeverity::Error,
                    QStringLiteral("CIRCUIT_BOARD_INVALID"),
                    QStringLiteral(
                        "O circuito aponta para o quadro %1, que não existe.")
                        .arg(ownerId.isEmpty()
                                 ? QStringLiteral("(vazio)") : ownerId),
                    summary.id));
            } else {
                owner = boardById.value(ownerId);
            }
        }
        if (ownerValid && summary.phases > owner.phases) {
            appendIssue(&result, issue(
                ProjectIssueSeverity::Error,
                QStringLiteral("CIRCUIT_PHASES_EXCEED_BOARD"),
                QStringLiteral(
                    "O circuito usa mais fases que a alimentação do quadro %1.")
                    .arg(owner.id),
                summary.id));
        }
        if (ownerValid && summary.neutralRequired && !owner.neutralRequired) {
            appendIssue(&result, issue(
                ProjectIssueSeverity::Error,
                QStringLiteral("CIRCUIT_NEUTRAL_UNAVAILABLE"),
                QStringLiteral(
                    "O circuito exige neutro, mas o alimentador do quadro %1 não o possui.")
                    .arg(owner.id),
                summary.id));
        }
        if (summary.breakerAmps <= 0.0) {
            appendIssue(&result, issue(
                ProjectIssueSeverity::Warning,
                QStringLiteral("BREAKER_MISSING"),
                QStringLiteral("O disjuntor do circuito não possui corrente definida."),
                summary.id));
        }
        if (summary.cableSquareMm <= 0.0) {
            appendIssue(&result, issue(
                ProjectIssueSeverity::Warning,
                QStringLiteral("CABLE_MISSING"),
                QStringLiteral("A seção dos condutores do circuito não foi definida."),
                summary.id));
        }
        if (loadCount.value(summary.id) == 0) {
            appendIssue(&result, issue(
                ProjectIssueSeverity::Information,
                QStringLiteral("CIRCUIT_WITHOUT_LOAD"),
                QStringLiteral("O circuito está configurado, mas não possui carga lançada."),
                summary.id));
        } else if (junctionCount.value(summary.id) == 0) {
            appendIssue(&result, issue(
                ProjectIssueSeverity::Information,
                QStringLiteral("CIRCUIT_WITHOUT_JUNCTION"),
                QStringLiteral("O circuito não possui caixa de passagem; o traçado será direto."),
                summary.id));
        }
    }

    // Circuitos diferentes com o mesmo rótulo na planta, como 1 e C1: no
    // desenho parecem um só, mas cada um tem cargas e fiação próprias.
    QMap<QString, QStringList> circuitsByLabel;
    for (const CircuitSummary &summary : summaries) {
        const QString id = summary.id.trimmed();
        if (id.isEmpty()) continue;
        QStringList &ids = circuitsByLabel[ElectricalModel::circuitAnnotation(id)];
        if (!ids.contains(id)) ids.append(id);
    }
    for (auto label = circuitsByLabel.constBegin();
         label != circuitsByLabel.constEnd(); ++label) {
        if (label.value().size() < 2) continue;
        QStringList ids = label.value();
        ids.sort();
        appendIssue(&result, issue(
            ProjectIssueSeverity::Warning,
            QStringLiteral("CIRCUIT_LABEL_AMBIGUOUS"),
            QStringLiteral("Os circuitos %1 aparecem iguais na planta, como %2. "
                           "Junte-os em um só com Atribuir circuito.")
                .arg(ids.join(QStringLiteral(" e ")), label.key()),
            ids.first()));
    }

    const QList<ProjectIssue> commandIssues = validateCommandGroups(points);
    for (const ProjectIssue &commandIssue : commandIssues) {
        appendIssue(&result, commandIssue);
    }

    if (!routes.isEmpty()) {
        // As ligações da fiação desenhada, com cada circuito partindo do seu
        // quadro. Percursos e contornos só mudam a geometria dos trechos, não
        // quem se liga a quem.
        const QList<WiringConnection> connections = WiringPlan::connections(
            points, summaries, boards, QPointF(diagram.x, diagram.y));
        QSet<QString> measuredFeeders;
        for (const FeederPath &feeder : WiringPlan::feederPaths(boards, routes)) {
            measuredFeeders.insert(feeder.boardId);
        }
        for (const ManualRoute &route : routes) {
            // O percurso de alimentador vale enquanto o alimentador daquele
            // quadro for medido na planta.
            if (!route.boardId.isEmpty()) {
                if (!measuredFeeders.contains(route.boardId.trimmed().toUpper())) {
                    appendIssue(&result, issue(
                        ProjectIssueSeverity::Warning,
                        QStringLiteral("MANUAL_ROUTE_ORPHANED"),
                        QStringLiteral("O percurso manual do alimentador não "
                                       "corresponde mais a um alimentador medido "
                                       "na planta."),
                        route.boardId));
                }
                continue;
            }
            bool matched = false;
            for (const WiringConnection &connection : connections) {
                if (sameConnection(route, connection)) {
                    matched = true;
                    break;
                }
            }
            if (!matched) {
                appendIssue(&result, issue(
                    ProjectIssueSeverity::Warning,
                    QStringLiteral("MANUAL_ROUTE_ORPHANED"),
                    QStringLiteral("Um eletroduto manual não corresponde mais a uma ligação calculada."),
                    route.circuit));
            }
        }
    }

    return result;
}

QString ProjectValidator::severityLabel(ProjectIssueSeverity severity)
{
    if (severity == ProjectIssueSeverity::Error) {
        return QStringLiteral("Erro");
    }
    if (severity == ProjectIssueSeverity::Warning) {
        return QStringLiteral("Atenção");
    }
    return QStringLiteral("Informação");
}

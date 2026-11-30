#include "report_exporter.h"

#include "board_hierarchy.h"

#include <QMap>
#include <QSet>
#include <QStringList>

#include <algorithm>

namespace {

QString csvNumber(double value, int decimals = 2)
{
    QString result = QString::number(value, 'f', decimals);
    while (result.contains(QLatin1Char('.')) &&
           result.endsWith(QLatin1Char('0'))) {
        result.chop(1);
    }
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
    for (const QString &field : fields) escaped.append(csvField(field));
    return escaped.join(QLatin1Char(';'));
}

QString phaseDescription(int phases)
{
    if (phases == 1) return QStringLiteral("1F");
    if (phases == 2) return QStringLiteral("2F");
    if (phases == 3) return QStringLiteral("3F");
    return QStringLiteral("A definir");
}

QString yesNo(bool value)
{
    return value ? QStringLiteral("Sim") : QStringLiteral("Não");
}

} // namespace

QString ReportExporter::buildCsv(
    const QList<ElectricalPoint> &points,
    const QList<CircuitSummary> &circuits,
    const QList<ManualRoute> &routes,
    const QList<BoardConfig> &boards,
    const ProjectValidationResult &validation)
{
    QStringList rows;
    rows << csvRow({QStringLiteral("RELATÓRIO ELECTRICAD")});
    rows << QString();

    rows << csvRow({QStringLiteral("QUADROS")});
    rows << csvRow({QStringLiteral("Identificação"),
                    QStringLiteral("Descrição"),
                    QStringLiteral("Alimentado por"),
                    QStringLiteral("Tensão (V)"),
                    QStringLiteral("Fases"),
                    QStringLiteral("Condutores"),
                    QStringLiteral("Disjuntor geral (A)"),
                    QStringLiteral("Seções do alimentador"),
                    QStringLiteral("Comprimento do alimentador (m)"),
                    QStringLiteral("DR"),
                    QStringLiteral("DR (A)"),
                    QStringLiteral("Sensibilidade DR (mA)"),
                    QStringLiteral("DPS")});
    for (const BoardConfig &board : boards) {
        rows << csvRow({board.id,
                        board.description,
                        board.supplierId.trimmed().isEmpty()
                            ? QStringLiteral("Origem")
                            : board.supplierId.trimmed().toUpper(),
                        QString::number(board.voltage),
                        phaseDescription(board.phases),
                        ElectricalModel::boardConductorSet(board),
                        csvNumber(board.mainBreakerAmps),
                        ElectricalModel::boardFeederDescription(board),
                        csvNumber(board.feederLengthMeters),
                        yesNo(board.hasRcd),
                        board.hasRcd ? csvNumber(board.rcdAmps) : QString(),
                        board.hasRcd ? csvNumber(board.rcdSensitivityMa) : QString(),
                        yesNo(board.hasSpd)});
    }
    if (boards.isEmpty()) rows << csvRow({QStringLiteral("Não configurado")});
    rows << QString();

    // Cada quadro distribui as fases entre os seus circuitos, como no
    // quadro de cargas e no unifilar.
    QMap<QString, QString> ownerByCircuit;
    QMap<QString, QList<CircuitSummary>> circuitsByBoard;
    for (const CircuitSummary &circuit : circuits) {
        CircuitConfig reference;
        reference.boardId = circuit.boardId;
        const QString owner = BoardHierarchy::boardIdForCircuit(boards, reference);
        ownerByCircuit.insert(circuit.id, owner);
        circuitsByBoard[owner].append(circuit);
    }
    QMap<QString, QString> phaseByCircuit;
    for (auto group = circuitsByBoard.constBegin();
         group != circuitsByBoard.constEnd(); ++group) {
        int phases = 1;
        for (const BoardConfig &board : boards) {
            if (board.id.trimmed().toUpper() == group.key()) phases = board.phases;
        }
        const PhaseBalanceResult balance =
            ElectricalModel::balancePhases(group.value(), phases);
        for (auto phase = balance.circuitPhases.constBegin();
             phase != balance.circuitPhases.constEnd(); ++phase) {
            phaseByCircuit.insert(phase.key(), phase.value());
        }
    }

    rows << csvRow({QStringLiteral("CIRCUITOS")});
    rows << csvRow({QStringLiteral("Circuito"),
                    QStringLiteral("Quadro"),
                    QStringLiteral("Descrição"),
                    QStringLiteral("Situação"),
                    QStringLiteral("Tensão (V)"),
                    QStringLiteral("Fases"),
                    QStringLiteral("Fase atribuída"),
                    QStringLiteral("Pontos"),
                    QStringLiteral("Potência ativa (W)"),
                    QStringLiteral("Cargas em VA"),
                    QStringLiteral("Potência aparente total (VA)"),
                    QStringLiteral("Corrente calculada (A)"),
                    QStringLiteral("Disjuntor (A)"),
                    QStringLiteral("Cabo (mm²)"),
                    QStringLiteral("Condutores")});
    for (const CircuitSummary &circuit : circuits) {
        rows << csvRow({circuit.id,
                        ownerByCircuit.value(circuit.id),
                        circuit.description,
                        circuit.configured
                            ? QStringLiteral("Configurado")
                            : QStringLiteral("Pendente"),
                        circuit.voltage > 0
                            ? QString::number(circuit.voltage) : QString(),
                        phaseDescription(circuit.phases),
                        phaseByCircuit.value(circuit.id),
                        QString::number(circuit.pointCount),
                        csvNumber(circuit.totalPowerWatts),
                        csvNumber(circuit.totalApparentPowerVA),
                        csvNumber(ElectricalModel::apparentPowerVA(circuit)),
                        csvNumber(ElectricalModel::designCurrentAmps(circuit)),
                        csvNumber(circuit.breakerAmps),
                        csvNumber(circuit.cableSquareMm),
                        circuit.configured
                            ? ElectricalModel::conductorSet(circuit)
                            : QStringLiteral("A definir")});
    }
    rows << QString();

    struct RoomValues {
        int pointCount {0};
        QSet<QString> circuits;
        double powerWatts {0.0};
        double apparentVA {0.0};
    };
    QMap<QString, RoomValues> rooms;
    for (const ElectricalPoint &point : points) {
        const QString roomName = point.room.trimmed().isEmpty()
            ? QStringLiteral("Sem ambiente") : point.room.trimmed();
        RoomValues &values = rooms[roomName];
        ++values.pointCount;
        values.circuits.insert(point.circuit);
        if (point.type != QStringLiteral("INT") &&
            point.type != QStringLiteral("CX")) {
            if (point.powerUnit == QStringLiteral("VA")) {
                values.apparentVA += point.powerWatts;
            } else {
                values.powerWatts += point.powerWatts;
            }
        }
    }
    rows << csvRow({QStringLiteral("AMBIENTES")});
    rows << csvRow({QStringLiteral("Ambiente"),
                    QStringLiteral("Pontos"),
                    QStringLiteral("Circuitos"),
                    QStringLiteral("Potência ativa (W)"),
                    QStringLiteral("Cargas em VA")});
    for (auto room = rooms.constBegin(); room != rooms.constEnd(); ++room) {
        QStringList roomCircuits = room->circuits.values();
        roomCircuits.sort(Qt::CaseInsensitive);
        rows << csvRow({room.key(),
                        QString::number(room->pointCount),
                        roomCircuits.join(QStringLiteral(", ")),
                        csvNumber(room->powerWatts),
                        csvNumber(room->apparentVA)});
    }
    rows << QString();

    QList<ElectricalPoint> orderedPoints = points;
    std::sort(orderedPoints.begin(), orderedPoints.end(),
              [](const ElectricalPoint &left, const ElectricalPoint &right) {
                  if (left.circuit != right.circuit) {
                      return left.circuit < right.circuit;
                  }
                  if (left.type != right.type) return left.type < right.type;
                  return left.id < right.id;
              });
    rows << csvRow({QStringLiteral("PONTOS")});
    rows << csvRow({QStringLiteral("Identificador"),
                    QStringLiteral("Circuito"),
                    QStringLiteral("Ambiente"),
                    QStringLiteral("Tipo"),
                    QStringLiteral("Símbolo"),
                    QStringLiteral("Descrição"),
                    QStringLiteral("Grupo"),
                    QStringLiteral("Potência"),
                    QStringLiteral("Unidade"),
                    QStringLiteral("X"),
                    QStringLiteral("Y"),
                    QStringLiteral("Ângulo (°)")});
    for (const ElectricalPoint &point : orderedPoints) {
        rows << csvRow({point.id,
                        point.circuit,
                        point.room,
                        ElectricalModel::typeLabel(point.type),
                        point.symbolVariant,
                        point.description,
                        point.controlGroup,
                        point.type == QStringLiteral("INT") ||
                                point.type == QStringLiteral("CX")
                            ? QString() : csvNumber(point.powerWatts),
                        point.type == QStringLiteral("INT") ||
                                point.type == QStringLiteral("CX")
                            ? QString() : point.powerUnit,
                        csvNumber(point.x, 3),
                        csvNumber(point.y, 3),
                        csvNumber(point.rotationDegrees, 1)});
    }
    rows << QString();

    rows << csvRow({QStringLiteral("ELETRODUTOS MANUAIS")});
    rows << csvRow({QStringLiteral("Identificador"),
                    QStringLiteral("Circuito"),
                    QStringLiteral("Origem"),
                    QStringLiteral("Destino"),
                    QStringLiteral("Desvios")});
    for (const ManualRoute &route : routes) {
        if (!route.boardId.isEmpty()) {
            rows << csvRow({route.id,
                            QStringLiteral("Alimentador %1").arg(route.boardId),
                            QStringLiteral("Quadro alimentador"),
                            route.boardId,
                            QString::number(route.waypoints.size())});
            continue;
        }
        rows << csvRow({route.id,
                        route.circuit,
                        route.fromPointId.isEmpty()
                            ? QStringLiteral("QD") : route.fromPointId,
                        route.toPointId.isEmpty()
                            ? QStringLiteral("QD") : route.toPointId,
                        QString::number(route.waypoints.size())});
    }
    rows << QString();

    rows << csvRow({QStringLiteral("VERIFICAÇÃO DO PROJETO")});
    rows << csvRow({QStringLiteral("Nível"),
                    QStringLiteral("Circuito"),
                    QStringLiteral("Grupo"),
                    QStringLiteral("Código"),
                    QStringLiteral("Descrição")});
    if (validation.issues.isEmpty()) {
        rows << csvRow({QStringLiteral("OK"),
                        QString(),
                        QString(),
                        QStringLiteral("NO_ISSUES"),
                        QStringLiteral("Nenhuma pendência encontrada.")});
    } else {
        for (const ProjectIssue &entry : validation.issues) {
            rows << csvRow({ProjectValidator::severityLabel(entry.severity),
                            entry.circuit,
                            entry.group,
                            entry.code,
                            entry.message});
        }
    }

    return rows.join(QStringLiteral("\r\n")) + QStringLiteral("\r\n");
}

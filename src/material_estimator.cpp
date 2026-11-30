#include "material_estimator.h"

#include <QMap>
#include <QSet>
#include <QPointF>
#include <QStringList>

#include <algorithm>
#include <cmath>

namespace {

QString number(double value, int decimals = 2)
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

QString pointDescription(const ElectricalPoint &point)
{
    const QString variant = point.symbolVariant.trimmed().toUpper();
    static const QMap<QString, QString> names = {
        {QStringLiteral("TUG_BAIXA"), QStringLiteral("Tomada baixa")},
        {QStringLiteral("TUG_MEDIA"), QStringLiteral("Tomada média")},
        {QStringLiteral("TUG_ALTA"), QStringLiteral("Tomada alta")},
        {QStringLiteral("TUG_PISO"), QStringLiteral("Tomada no piso")},
        {QStringLiteral("LUZ_TETO"), QStringLiteral("Ponto de iluminação no teto")},
        {QStringLiteral("LUZ_PAREDE"), QStringLiteral("Ponto de iluminação na parede")},
        {QStringLiteral("LUZ_LINEAR"), QStringLiteral("Luminária linear")},
        {QStringLiteral("INT_SIMPLES"), QStringLiteral("Interruptor simples")},
        {QStringLiteral("INT_DUPLO"), QStringLiteral("Interruptor de duas seções")},
        {QStringLiteral("INT_TRIPLO"), QStringLiteral("Interruptor de três seções")},
        {QStringLiteral("INT_PARALELO"), QStringLiteral("Interruptor paralelo")},
        {QStringLiteral("INT_INTERMEDIARIO"), QStringLiteral("Interruptor intermediário")},
        {QStringLiteral("EQUIP_TUE"), QStringLiteral("Ponto para equipamento/TUE")},
        {QStringLiteral("EQUIP_CHUVEIRO"), QStringLiteral("Ponto para chuveiro")},
        {QStringLiteral("EQUIP_AR"), QStringLiteral("Ponto para ar-condicionado")},
        {QStringLiteral("EQUIP_MOTOR"), QStringLiteral("Ponto para motor")},
        {QStringLiteral("CX_PASSAGEM"), QStringLiteral("Caixa de passagem")}
    };
    const QString mapped = names.value(variant);
    return mapped.isEmpty() ? ElectricalModel::typeLabel(point.type) : mapped;
}

QString phasePoles(int phases)
{
    return QStringLiteral("%1P").arg(std::max(1, std::min(3, phases)));
}

QString conductorDescription(const QString &token)
{
    const QString normalized = token.trimmed().toUpper();
    if (normalized == QStringLiteral("F") || normalized.startsWith(QStringLiteral("F"))) {
        return QStringLiteral("Condutor fase");
    }
    if (normalized == QStringLiteral("N")) return QStringLiteral("Condutor neutro");
    if (normalized == QStringLiteral("T") || normalized == QStringLiteral("PE")) {
        return QStringLiteral("Condutor de proteção (terra)");
    }
    if (normalized.startsWith(QStringLiteral("R"))) return QStringLiteral("Condutor de retorno");
    if (normalized.startsWith(QStringLiteral("V"))) return QStringLiteral("Condutor viajante");
    return QStringLiteral("Condutor %1").arg(normalized);
}

QString conductorsFor(const CircuitSummary &circuit,
                      const WiringConnection &connection)
{
    switch (connection.conductorRole) {
    case WiringConductorRole::ParallelPhase: {
        QStringList parts {QStringLiteral("F")};
        if (circuit.protectiveEarth) parts << QStringLiteral("T");
        return parts.join(QLatin1Char('+'));
    }
    case WiringConductorRole::ParallelTravelers: {
        QStringList parts {QStringLiteral("V1"), QStringLiteral("V2")};
        if (circuit.protectiveEarth) parts << QStringLiteral("T");
        return parts.join(QLatin1Char('+'));
    }
    case WiringConductorRole::ParallelReturn: {
        QStringList parts {QStringLiteral("R")};
        if (circuit.protectiveEarth) parts << QStringLiteral("T");
        return parts.join(QLatin1Char('+'));
    }
    case WiringConductorRole::SimpleSwitch:
        return ElectricalModel::conductorSet(
            circuit, true, std::max(0, connection.returnGroups.size() - 1));
    case WiringConductorRole::Circuit:
        return ElectricalModel::conductorSet(
            circuit, false, connection.returnGroups.size());
    }
    return QString();
}

double connectionLength(const WiringConnection &connection)
{
    QList<QPointF> path;
    path.append(QPointF(connection.x1, connection.y1));
    for (const QPointF &waypoint : connection.waypoints) {
        if (path.isEmpty() || waypoint != path.last()) path.append(waypoint);
    }
    const QPointF end(connection.x2, connection.y2);
    if (path.isEmpty() || end != path.last()) path.append(end);

    double result = 0.0;
    for (int index = 1; index < path.size(); ++index) {
        result += std::hypot(path.at(index).x() - path.at(index - 1).x(),
                             path.at(index).y() - path.at(index - 1).y());
    }
    return result;
}

// Diâmetro do eletroduto pelo dimensionamento. Acima da tabela, nem o
// maior diâmetro cadastrado comporta os condutores do trecho.
QString conduitSpecification(const ConduitSizingResult *sizing)
{
    if (!sizing || !sizing->calculated || sizing->nominalConduitDiameterMm <= 0.0) {
        return QStringLiteral("Diâmetro a definir");
    }
    const QString nominal =
        QStringLiteral("DN %1").arg(number(sizing->nominalConduitDiameterMm));
    return sizing->withinLimit ? nominal : QStringLiteral("Acima do %1").arg(nominal);
}

QString aggregateKey(const MaterialItem &item)
{
    return QStringList({item.category, item.circuit, item.room, item.description,
                        item.specification, item.unit, item.notes})
        .join(QChar(0x001f));
}

void addItem(QMap<QString, MaterialItem> *items, const MaterialItem &item)
{
    const QString key = aggregateKey(item);
    auto current = items->find(key);
    if (current == items->end()) {
        items->insert(key, item);
    } else {
        current->quantity += item.quantity;
    }
}

} // namespace


QString MaterialEstimator::defaultVerticalRunTable()
{
    // Desnível de eletroduto em cada ponto, em metros: o trecho vertical
    // entre o percurso horizontal e o dispositivo. Os padrões supõem
    // tomadas alimentadas pelo piso e iluminação e comandos pelo teto.
    return QStringLiteral(
        "TUG_PISO=0,1;TUG_BAIXA=0,3;TUG_MEDIA=1,3;TUG_ALTA=2;"
        "LUZ_TETO=0;LUZ_LINEAR=0;LUZ_PAREDE=0,6;"
        "INT_SIMPLES=1,1;INT_DUPLO=1,1;INT_TRIPLO=1,1;"
        "INT_PARALELO=1,1;INT_INTERMEDIARIO=1,1;"
        "EQUIP_TUE=1,3;EQUIP_CHUVEIRO=0,2;EQUIP_AR=0,4;EQUIP_MOTOR=1,5;"
        "CX_PASSAGEM=0");
}

QMap<QString, double> MaterialEstimator::parseVerticalRuns(const QString &text,
                                                           bool *ok)
{
    QMap<QString, double> result;
    bool valid = true;
    const QStringList entries = text.split(QLatin1Char(';'), Qt::SkipEmptyParts);
    for (const QString &entry : entries) {
        const QStringList parts = entry.split(QLatin1Char('='));
        if (parts.size() != 2) {
            valid = false;
            continue;
        }
        const QString key = parts.at(0).trimmed().toUpper();
        bool numberOk = false;
        const double meters = QString(parts.at(1))
                                  .trimmed()
                                  .replace(QLatin1Char(','), QLatin1Char('.'))
                                  .toDouble(&numberOk);
        if (key.isEmpty() || !numberOk || meters < 0.0) {
            valid = false;
            continue;
        }
        result.insert(key, meters);
    }
    if (ok) *ok = valid && !result.isEmpty();
    return result;
}
MaterialEstimate MaterialEstimator::estimate(
    const QList<ElectricalPoint> &points,
    const QList<CircuitSummary> &circuits,
    const QList<WiringConnection> &connections,
    const QList<BoardConfig> &boards,
    bool hasWiringPlan,
    double drawingUnitToMeters,
    double reservePercent,
    const QMap<QString, double> &verticalRuns,
    const QList<ConduitSizingResult> &conduitSizing,
    double sharedPathToleranceMeters)
{
    MaterialEstimate result;
    result.connectionCount = connections.size();
    result.hasWiringPlan = hasWiringPlan;

    QMap<QString, MaterialItem> aggregated;
    for (const ElectricalPoint &point : points) {
        MaterialItem item;
        item.category = QStringLiteral("Pontos elétricos");
        item.circuit = point.circuit;
        item.room = point.room.trimmed().isEmpty()
            ? QStringLiteral("Sem ambiente") : point.room.trimmed();
        item.description = pointDescription(point);
        item.specification = point.symbolVariant;
        item.unit = QStringLiteral("un");
        item.quantity = 1.0;
        addItem(&aggregated, item);
    }

    for (const CircuitSummary &circuit : circuits) {
        MaterialItem breaker;
        breaker.category = QStringLiteral("Proteções");
        breaker.circuit = circuit.id;
        breaker.description = QStringLiteral("Disjuntor do circuito");
        breaker.specification = circuit.breakerAmps > 0.0
            ? QStringLiteral("%1 • %2 A")
                  .arg(phasePoles(circuit.phases), number(circuit.breakerAmps))
            : QStringLiteral("%1 • corrente a definir").arg(phasePoles(circuit.phases));
        breaker.unit = QStringLiteral("un");
        breaker.quantity = 1.0;
        if (!circuit.configured) {
            breaker.notes = QStringLiteral("Circuito ainda não configurado");
        }
        addItem(&aggregated, breaker);
    }

    for (const BoardConfig &board : boards) {
        MaterialItem mainBreaker;
        mainBreaker.category = QStringLiteral("Proteções do quadro");
        mainBreaker.circuit = board.id;
        mainBreaker.description = QStringLiteral("Disjuntor geral");
        mainBreaker.specification = board.mainBreakerAmps > 0.0
            ? QStringLiteral("%1 • %2 A")
                  .arg(phasePoles(board.phases), number(board.mainBreakerAmps))
            : QStringLiteral("%1 • corrente a definir").arg(phasePoles(board.phases));
        mainBreaker.unit = QStringLiteral("un");
        mainBreaker.quantity = 1.0;
        addItem(&aggregated, mainBreaker);

        if (board.hasRcd) {
            MaterialItem rcd;
            rcd.category = QStringLiteral("Proteções do quadro");
            rcd.circuit = board.id;
            rcd.description = QStringLiteral("Dispositivo DR");
            rcd.specification = QStringLiteral("%1 A • %2 mA")
                                    .arg(number(board.rcdAmps),
                                         number(board.rcdSensitivityMa));
            rcd.unit = QStringLiteral("un");
            rcd.quantity = 1.0;
            addItem(&aggregated, rcd);
        }
        if (board.hasSpd) {
            MaterialItem spd;
            spd.category = QStringLiteral("Proteções do quadro");
            spd.circuit = board.id;
            spd.description = QStringLiteral("Conjunto DPS");
            spd.specification = QStringLiteral("Características a definir");
            spd.unit = QStringLiteral("conjunto");
            spd.quantity = 1.0;
            addItem(&aggregated, spd);
        }
    }

    QMap<QString, CircuitSummary> circuitById;
    for (const CircuitSummary &circuit : circuits) {
        circuitById.insert(circuit.id, circuit);
    }

    const double meterFactor = std::max(0.0, drawingUnitToMeters);
    const double reserveFactor = 1.0 + std::max(0.0, reservePercent) / 100.0;

    // Alimentador de cada quadro: o do principal vem da entrada, o dos
    // demais vem do quadro que os alimenta, com o comprimento informado ou
    // medido na planta. O diâmetro vem do dimensionamento, quando houver.
    QMap<QString, const ConduitSizingResult *> feederSizing;
    for (const ConduitSizingResult &sizing : conduitSizing) {
        if (!sizing.feederBoardId.isEmpty()) {
            feederSizing.insert(sizing.feederBoardId, &sizing);
        }
    }
    for (const BoardConfig &board : boards) {
        if (board.feederLengthMeters <= 0.0) continue;
        const double feederMeters = board.feederLengthMeters * reserveFactor;

        MaterialItem feederConduit;
        feederConduit.category = QStringLiteral("Eletrodutos");
        feederConduit.circuit = board.id;
        feederConduit.description = QStringLiteral("Eletroduto do alimentador");
        feederConduit.specification = conduitSpecification(
            feederSizing.value(board.id.trimmed().toUpper(), nullptr));
        feederConduit.unit = QStringLiteral("m");
        feederConduit.quantity = feederMeters;
        feederConduit.notes =
            QStringLiteral("Inclui %1% de reserva").arg(number(reservePercent, 1));
        addItem(&aggregated, feederConduit);

        if (board.feederPhaseSquareMm <= 0.0) {
            MaterialItem pending;
            pending.category = QStringLiteral("Condutores do alimentador");
            pending.circuit = board.id;
            pending.description = QStringLiteral("Condutores a definir");
            pending.specification = QStringLiteral("Informe as seções do alimentador");
            pending.unit = QStringLiteral("m de percurso");
            pending.quantity = feederMeters;
            pending.notes = QStringLiteral("Quantidade de condutores ainda não calculada");
            addItem(&aggregated, pending);
            continue;
        }

        const auto addFeederConductor =
            [&](const QString &description, double section, int count) {
                if (section <= 0.0 || count <= 0) return;
                MaterialItem conductor;
                conductor.category = QStringLiteral("Condutores do alimentador");
                conductor.circuit = board.id;
                conductor.description = description;
                conductor.specification = QStringLiteral("%1 mm²")
                    .arg(number(section, 2));
                conductor.unit = QStringLiteral("m");
                conductor.quantity =
                    board.feederLengthMeters * count * reserveFactor;
                conductor.notes =
                    QStringLiteral("%1 condutor(es) × %2 m; inclui %3% de reserva")
                        .arg(count)
                        .arg(number(board.feederLengthMeters, 2))
                        .arg(number(reservePercent, 1));
                addItem(&aggregated, conductor);
            };
        addFeederConductor(
            QStringLiteral("Condutor fase do alimentador"),
            board.feederPhaseSquareMm,
            std::max(1, std::min(3, board.phases)));
        if (board.neutralRequired) {
            addFeederConductor(
                QStringLiteral("Condutor neutro do alimentador"),
                board.feederNeutralSquareMm, 1);
        }
        if (board.protectiveEarth) {
            addFeederConductor(
                QStringLiteral("Condutor de proteção do alimentador"),
                board.feederProtectiveEarthSquareMm, 1);
        }
    }

    // Desnível de cada ponto, contado uma única vez ainda que o ponto
    // apareça em mais de uma ligação.
    QMap<QString, ElectricalPoint> pointById;
    for (const ElectricalPoint &point : points) pointById.insert(point.id, point);
    QSet<QString> verticalCounted;

    // Diâmetro de cada trecho pelo dimensionamento. O eletroduto que vários
    // circuitos dividem entra uma vez só, com o maior diâmetro entre eles;
    // os condutores continuam por circuito, porque cada um tem os seus.
    QMap<int, const ConduitSizingResult *> sizingByConnection;
    for (const ConduitSizingResult &sizing : conduitSizing) {
        if (sizing.calculated) result.conduitsSized = true;
        if (sizing.connectionIndex < 0) continue;
        sizingByConnection.insert(sizing.connectionIndex, &sizing);
    }
    QList<double> diameters;
    for (int index = 0; index < connections.size(); ++index) {
        const ConduitSizingResult *sizing = sizingByConnection.value(index, nullptr);
        diameters.append(sizing && sizing->calculated
                             ? sizing->nominalConduitDiameterMm : 0.0);
    }
    const QList<double> exclusive = ConduitSizingAnalyzer::exclusiveLengths(
        connections, diameters, drawingUnitToMeters, sharedPathToleranceMeters);

    for (int index = 0; index < connections.size(); ++index) {
        const WiringConnection &connection = connections.at(index);
        const double routeMeters = connectionLength(connection) * meterFactor;
        if (routeMeters <= 0.0) continue;
        result.routeLengthMeters += routeMeters;

        double verticalMeters = 0.0;
        if (!connection.toPointId.isEmpty() &&
            !verticalCounted.contains(connection.toPointId) &&
            pointById.contains(connection.toPointId)) {
            const ElectricalPoint &target = pointById.value(connection.toPointId);
            const QString variant = target.symbolVariant.trimmed().toUpper();
            verticalMeters = verticalRuns.value(variant, 0.0);
            verticalCounted.insert(connection.toPointId);
        }
        result.verticalLengthMeters += verticalMeters;
        const double estimatedMeters =
            (routeMeters + verticalMeters) * reserveFactor;

        const double conduitMeters = exclusive.at(index) * meterFactor;
        result.conduitLengthMeters += conduitMeters;
        MaterialItem conduit;
        conduit.category = QStringLiteral("Eletrodutos");
        conduit.description = QStringLiteral("Eletroduto");
        conduit.specification =
            conduitSpecification(sizingByConnection.value(index, nullptr));
        conduit.unit = QStringLiteral("m");
        conduit.quantity = (conduitMeters + verticalMeters) * reserveFactor;
        conduit.notes = QStringLiteral("Inclui %1% de reserva").arg(number(reservePercent, 1));
        if (conduit.quantity > 0.0) addItem(&aggregated, conduit);

        const auto summary = circuitById.constFind(connection.circuit);
        if (summary == circuitById.constEnd() || !summary->configured) {
            MaterialItem pending;
            pending.category = QStringLiteral("Condutores");
            pending.circuit = connection.circuit;
            pending.description = QStringLiteral("Condutores a definir");
            pending.specification = QStringLiteral("Configure o circuito");
            pending.unit = QStringLiteral("m de percurso");
            pending.quantity = estimatedMeters;
            pending.notes = QStringLiteral("Quantidade de vias ainda não calculada");
            addItem(&aggregated, pending);
            continue;
        }

        const QString specification = summary->cableSquareMm > 0.0
            ? QStringLiteral("%1 mm²").arg(number(summary->cableSquareMm))
            : QStringLiteral("Seção a definir");
        const QStringList conductors = conductorsFor(*summary, connection)
                                           .split(QLatin1Char('+'), Qt::SkipEmptyParts);
        for (const QString &token : conductors) {
            MaterialItem conductor;
            conductor.category = QStringLiteral("Condutores");
            conductor.circuit = connection.circuit;
            conductor.description = conductorDescription(token);
            conductor.specification = specification;
            conductor.unit = QStringLiteral("m");
            conductor.quantity = estimatedMeters;
            conductor.notes = QStringLiteral("Inclui %1% de reserva").arg(number(reservePercent, 1));
            addItem(&aggregated, conductor);
        }
    }

    result.items = aggregated.values();
    std::sort(result.items.begin(), result.items.end(),
              [](const MaterialItem &left, const MaterialItem &right) {
                  if (left.category != right.category) return left.category < right.category;
                  if (left.circuit != right.circuit) return left.circuit < right.circuit;
                  if (left.room != right.room) return left.room < right.room;
                  if (left.description != right.description) {
                      return left.description < right.description;
                  }
                  return left.specification < right.specification;
              });
    return result;
}

QString MaterialEstimator::buildCsv(const MaterialEstimate &estimate,
                                    const QString &drawingUnitLabel,
                                    double reservePercent,
                                    const QString &verticalRunTable)
{
    QStringList rows;
    rows << csvRow({QStringLiteral("LISTA DE MATERIAIS ELECTRICAD")});
    rows << csvRow({QStringLiteral("Unidade do desenho"), drawingUnitLabel});
    rows << csvRow({QStringLiteral("Reserva aplicada (%)"), number(reservePercent, 1)});
    rows << csvRow({QStringLiteral("Desníveis por ponto (m)"), verticalRunTable});
    rows << csvRow({QStringLiteral("Fiação gerada na planta"),
                    estimate.hasWiringPlan ? QStringLiteral("Sim") : QStringLiteral("Não")});
    rows << csvRow({QStringLiteral("Trechos elétricos"),
                    QString::number(estimate.connectionCount)});
    rows << csvRow({QStringLiteral("Percurso sem reserva (m)"),
                    number(estimate.routeLengthMeters)});
    rows << csvRow({QStringLiteral("Eletroduto sem reserva, trecho dividido uma vez (m)"),
                    number(estimate.conduitLengthMeters)});
    rows << csvRow({QStringLiteral("Diâmetros dos eletrodutos"),
                    estimate.conduitsSized
                        ? QStringLiteral("Pelo dimensionamento de eletrodutos")
                        : QStringLiteral("A definir")});
    rows << csvRow({QStringLiteral("Desnível vertical somado (m)"),
                    number(estimate.verticalLengthMeters)});
    rows << QString();
    rows << csvRow({QStringLiteral("Categoria"),
                    QStringLiteral("Circuito/Quadro"),
                    QStringLiteral("Ambiente"),
                    QStringLiteral("Item"),
                    QStringLiteral("Especificação"),
                    QStringLiteral("Unidade"),
                    QStringLiteral("Quantidade"),
                    QStringLiteral("Observações")});
    for (const MaterialItem &item : estimate.items) {
        const bool discrete = item.unit == QStringLiteral("un") ||
                              item.unit == QStringLiteral("conjunto");
        rows << csvRow({item.category,
                        item.circuit,
                        item.room,
                        item.description,
                        item.specification,
                        item.unit,
                        number(item.quantity, discrete ? 0 : 2),
                        item.notes});
    }
    if (!estimate.hasWiringPlan) {
        rows << QString();
        rows << csvRow({QStringLiteral("OBSERVAÇÃO"),
                        QStringLiteral("Gere a fiação na planta para calcular eletrodutos e condutores.")});
    }
    return rows.join(QStringLiteral("\r\n")) + QStringLiteral("\r\n");
}

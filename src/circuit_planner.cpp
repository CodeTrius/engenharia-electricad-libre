#include "circuit_planner.h"

#include "room_requirements.h"

#include <QMap>
#include <QRegularExpression>
#include <QSet>
#include <QStringList>

#include <algorithm>

namespace {

QString csvField(QString value)
{
    value.replace(QLatin1Char('"'), QStringLiteral("\"\""));
    return QStringLiteral("\"%1\"").arg(value);
}

QStringList groupsFor(const ElectricalPoint &point)
{
    QStringList groups;
    const QStringList raw = point.controlGroup.toUpper().split(
        QRegularExpression(QStringLiteral("[,;/\\s]+")), Qt::SkipEmptyParts);
    for (const QString &entry : raw) {
        const QString group = entry.trimmed();
        if (!group.isEmpty() && !groups.contains(group)) groups.append(group);
    }
    return groups;
}

QString roomKey(const QString &room)
{
    return room.trimmed().toUpper();
}

QString pointLabel(const ElectricalPoint &point)
{
    return point.description.trimmed().isEmpty()
        ? ElectricalModel::typeLabel(point.type)
        : point.description.trimmed();
}

QMap<QString, CircuitConfig> newestCircuitMap(
    const QList<CircuitConfig> &circuits)
{
    QMap<QString, CircuitConfig> result;
    for (const CircuitConfig &circuit : circuits) {
        const QString key = circuit.id.trimmed().toUpper();
        if (key.isEmpty()) continue;
        const auto current = result.constFind(key);
        if (current == result.constEnd() || current->revision <= circuit.revision) {
            result.insert(key, circuit);
        }
    }
    return result;
}

double apparentLoad(const ElectricalPoint &point,
                    const QMap<QString, CircuitConfig> &circuits)
{
    const double power = std::max(0.0, point.powerWatts);
    if (point.powerUnit.compare(QStringLiteral("VA"), Qt::CaseInsensitive) == 0) {
        return power;
    }
    const CircuitConfig circuit = circuits.value(point.circuit.trimmed().toUpper());
    const double divisor = circuit.powerFactor * circuit.efficiency;
    return divisor > 0.01 ? power / divisor : power;
}

struct DisjointGroups {
    QMap<QString, QString> parent;

    void add(const QString &group)
    {
        if (!group.isEmpty() && !parent.contains(group)) parent.insert(group, group);
    }

    QString root(const QString &group)
    {
        add(group);
        QString current = group;
        while (parent.value(current) != current) current = parent.value(current);
        QString step = group;
        while (parent.value(step) != step) {
            const QString next = parent.value(step);
            parent[step] = current;
            step = next;
        }
        return current;
    }

    void unite(const QString &left, const QString &right)
    {
        if (left.isEmpty() || right.isEmpty()) return;
        const QString leftRoot = root(left);
        const QString rightRoot = root(right);
        if (leftRoot != rightRoot) parent[rightRoot] = leftRoot;
    }
};

struct PlanningUnit {
    QString key;
    QList<const ElectricalPoint *> points;
    double loadVA {0.0};
};

CircuitConfig makeCircuit(const QString &id,
                          const QString &description,
                          const QString &category,
                          const CircuitPlanningRules &rules)
{
    CircuitConfig result;
    result.id = id;
    result.description = description;
    result.voltage = rules.branchVoltage;
    result.phases = rules.branchVoltage >= 200 ? 2 : 1;
    result.powerFactor = 1.0;
    result.efficiency = 1.0;
    result.automaticConductors = true;
    result.neutralRequired = result.phases == 1;
    result.protectiveEarth = true;
    result.breakerAmps = 0.0;
    result.cableSquareMm = category == QStringLiteral("LIGHTING") ? 1.5 : 2.5;
    return result;
}

} // namespace

QString CircuitPlanner::categoryLabel(const QString &category)
{
    const QString value = category.trimmed().toUpper();
    if (value == QStringLiteral("LIGHTING")) return QStringLiteral("Iluminação");
    if (value == QStringLiteral("OUTLET_SERVICE")) {
        return QStringLiteral("TUG cozinha/serviço");
    }
    if (value == QStringLiteral("OUTLET_GENERAL")) return QStringLiteral("TUG geral");
    if (value == QStringLiteral("EQUIPMENT")) return QStringLiteral("Uso específico");
    if (value == QStringLiteral("JUNCTION")) return QStringLiteral("Caixa de passagem");
    return QStringLiteral("Mantido");
}

CircuitPlanResult CircuitPlanner::analyze(
    const QList<ElectricalPoint> &points,
    const QList<CircuitConfig> &circuits,
    const QList<RoomConfig> &rooms,
    const CircuitPlanningRules &rules)
{
    CircuitPlanResult result;
    const QMap<QString, CircuitConfig> circuitById = newestCircuitMap(circuits);

    QMap<QString, QString> roomCategories;
    QMap<QString, qint64> roomRevisions;
    for (const RoomConfig &room : rooms) {
        const QString key = roomKey(room.name);
        if (key.isEmpty()) continue;
        if (!roomRevisions.contains(key) || roomRevisions.value(key) <= room.revision) {
            roomCategories[key] = room.category.trimmed().toUpper();
            roomRevisions[key] = room.revision;
        }
    }

    QList<const ElectricalPoint *> active;
    for (const ElectricalPoint &point : points) {
        if (!point.deleted) active.append(&point);
    }
    std::sort(active.begin(), active.end(), [](const ElectricalPoint *left,
                                                const ElectricalPoint *right) {
        const QString leftRoom = roomKey(left->room);
        const QString rightRoom = roomKey(right->room);
        if (leftRoom != rightRoom) return leftRoom < rightRoom;
        if (left->type != right->type) return left->type < right->type;
        return left->id < right->id;
    });

    QMap<QString, double> loads;
    for (const ElectricalPoint *point : active) {
        loads.insert(point->id, apparentLoad(*point, circuitById));
    }

    int nextNumber = std::max(1, rules.firstCircuitNumber);
    QMap<QString, QString> suggested;
    QMap<QString, QString> categories;
    QMap<QString, QString> statuses;

    auto addCircuit = [&](const QString &category,
                          const QString &description,
                          const QList<const ElectricalPoint *> &members,
                          double loadVA) {
        const QString id = QStringLiteral("C%1").arg(nextNumber++);
        CircuitPlanCircuit planned;
        planned.config = makeCircuit(id, description, category, rules);
        planned.category = category;
        planned.pointCount = members.size();
        planned.loadVA = loadVA;
        result.circuits.append(planned);
        for (const ElectricalPoint *point : members) {
            suggested[point->id] = id;
            categories[point->id] = category;
            statuses[point->id] = QStringLiteral("Sugerido");
        }
        return id;
    };

    // Luminárias e interruptores formam unidades indivisíveis pelos grupos de comando.
    DisjointGroups connectedGroups;
    for (const ElectricalPoint *point : active) {
        if (point->type != QStringLiteral("LUZ") &&
            point->type != QStringLiteral("INT")) continue;
        const QStringList groups = groupsFor(*point);
        for (const QString &group : groups) connectedGroups.add(group);
        for (int index = 1; index < groups.size(); ++index) {
            connectedGroups.unite(groups.first(), groups.at(index));
        }
    }

    QMap<QString, PlanningUnit> lightingUnits;
    for (const ElectricalPoint *point : active) {
        if (point->type != QStringLiteral("LUZ")) continue;
        const QStringList groups = groupsFor(*point);
        const QString key = groups.isEmpty()
            ? QStringLiteral("POINT:%1").arg(point->id)
            : QStringLiteral("GROUP:%1").arg(connectedGroups.root(groups.first()));
        PlanningUnit &unit = lightingUnits[key];
        unit.key = key;
        unit.points.append(point);
        unit.loadVA += loads.value(point->id);
    }
    for (const ElectricalPoint *point : active) {
        if (point->type != QStringLiteral("INT")) continue;
        const QStringList groups = groupsFor(*point);
        if (groups.isEmpty()) continue;
        const QString key = QStringLiteral("GROUP:%1")
                                .arg(connectedGroups.root(groups.first()));
        if (lightingUnits.contains(key)) {
            lightingUnits[key].points.append(point);
        } else {
            suggested[point->id] = point->circuit.trimmed().toUpper();
            categories[point->id] = QStringLiteral("LIGHTING");
            statuses[point->id] = QStringLiteral("Revisar interruptor sem luminária no grupo");
        }
    }

    QList<PlanningUnit> lighting = lightingUnits.values();
    std::sort(lighting.begin(), lighting.end(), [](const PlanningUnit &left,
                                                    const PlanningUnit &right) {
        if (left.loadVA != right.loadVA) return left.loadVA > right.loadVA;
        return left.key < right.key;
    });
    QList<QList<const ElectricalPoint *>> lightingBins;
    QList<double> lightingLoads;
    for (const PlanningUnit &unit : lighting) {
        if (unit.points.isEmpty()) continue;
        int bin = -1;
        for (int index = 0; index < lightingBins.size(); ++index) {
            if (lightingLoads.at(index) + unit.loadVA <= rules.lightingMaxVA + 1.0e-9) {
                bin = index;
                break;
            }
        }
        if (bin < 0) {
            bin = lightingBins.size();
            lightingBins.append(QList<const ElectricalPoint *>());
            lightingLoads.append(0.0);
        }
        lightingBins[bin].append(unit.points);
        lightingLoads[bin] += unit.loadVA;
    }
    for (int index = 0; index < lightingBins.size(); ++index) {
        addCircuit(QStringLiteral("LIGHTING"),
                   QStringLiteral("Iluminação %1").arg(index + 1),
                   lightingBins.at(index), lightingLoads.at(index));
    }

    // Interruptores sem grupo seguem o único circuito de iluminação do ambiente.
    for (const ElectricalPoint *point : active) {
        if (point->type != QStringLiteral("INT") || !groupsFor(*point).isEmpty()) continue;
        QSet<QString> roomLighting;
        for (const ElectricalPoint *candidate : active) {
            if (candidate->type == QStringLiteral("LUZ") &&
                roomKey(candidate->room) == roomKey(point->room) &&
                suggested.contains(candidate->id)) {
                roomLighting.insert(suggested.value(candidate->id));
            }
        }
        categories[point->id] = QStringLiteral("LIGHTING");
        if (roomLighting.size() == 1) {
            suggested[point->id] = *roomLighting.constBegin();
            statuses[point->id] = QStringLiteral("Associado pela iluminação do ambiente");
            for (CircuitPlanCircuit &circuit : result.circuits) {
                if (circuit.config.id == suggested.value(point->id)) ++circuit.pointCount;
            }
        } else {
            suggested[point->id] = point->circuit.trimmed().toUpper();
            statuses[point->id] = QStringLiteral("Revisar interruptor sem grupo");
        }
    }

    auto packPoints = [&](const QList<const ElectricalPoint *> &members,
                          double maximumVA,
                          const QString &category,
                          const QString &description) {
        QList<QList<const ElectricalPoint *>> bins;
        QList<double> binLoads;
        for (const ElectricalPoint *point : members) {
            const double load = loads.value(point->id);
            int bin = -1;
            for (int index = 0; index < bins.size(); ++index) {
                if (binLoads.at(index) + load <= maximumVA + 1.0e-9) {
                    bin = index;
                    break;
                }
            }
            if (bin < 0) {
                bin = bins.size();
                bins.append(QList<const ElectricalPoint *>());
                binLoads.append(0.0);
            }
            bins[bin].append(point);
            binLoads[bin] += load;
        }
        for (int index = 0; index < bins.size(); ++index) {
            addCircuit(category,
                       bins.size() == 1
                           ? description
                           : QStringLiteral("%1 %2").arg(description).arg(index + 1),
                       bins.at(index), binLoads.at(index));
        }
    };

    QList<const ElectricalPoint *> generalOutlets;
    QList<const ElectricalPoint *> serviceOutlets;
    QList<const ElectricalPoint *> equipment;
    for (const ElectricalPoint *point : active) {
        if (point->type == QStringLiteral("TUG")) {
            const QString key = roomKey(point->room);
            const QString roomCategory = roomCategories.value(
                key, RoomRequirementsAnalyzer::inferCategory(point->room));
            if (roomCategory == QStringLiteral("SERVICE")) {
                serviceOutlets.append(point);
            } else {
                generalOutlets.append(point);
            }
        } else if (point->type == QStringLiteral("EQUIP")) {
            equipment.append(point);
        }
    }
    packPoints(generalOutlets, rules.generalOutletMaxVA,
               QStringLiteral("OUTLET_GENERAL"), QStringLiteral("Tomadas gerais"));
    packPoints(serviceOutlets, rules.serviceOutletMaxVA,
               QStringLiteral("OUTLET_SERVICE"), QStringLiteral("Tomadas cozinha/serviço"));

    if (rules.dedicatedEquipmentPerPoint) {
        int equipmentNumber = 1;
        for (const ElectricalPoint *point : equipment) {
            addCircuit(QStringLiteral("EQUIPMENT"),
                       point->description.trimmed().isEmpty()
                           ? QStringLiteral("Uso específico %1").arg(equipmentNumber++)
                           : point->description.trimmed(),
                       {point}, loads.value(point->id));
        }
    } else {
        packPoints(equipment, rules.serviceOutletMaxVA,
                   QStringLiteral("EQUIPMENT"), QStringLiteral("Equipamentos"));
    }

    // Uma caixa acompanha o único circuito sugerido no ambiente; casos ambíguos ficam visíveis.
    for (const ElectricalPoint *point : active) {
        if (point->type != QStringLiteral("CX")) continue;
        QSet<QString> roomCircuits;
        for (const ElectricalPoint *candidate : active) {
            if (candidate->type != QStringLiteral("CX") &&
                roomKey(candidate->room) == roomKey(point->room) &&
                suggested.contains(candidate->id) &&
                !suggested.value(candidate->id).isEmpty()) {
                roomCircuits.insert(suggested.value(candidate->id));
            }
        }
        categories[point->id] = QStringLiteral("JUNCTION");
        if (roomCircuits.size() == 1) {
            suggested[point->id] = *roomCircuits.constBegin();
            statuses[point->id] = QStringLiteral("Associada pelo ambiente");
            for (CircuitPlanCircuit &circuit : result.circuits) {
                if (circuit.config.id == suggested.value(point->id)) ++circuit.pointCount;
            }
        } else {
            suggested[point->id] = point->circuit.trimmed().toUpper();
            statuses[point->id] = QStringLiteral("Revisar caixa com vários circuitos");
        }
    }

    for (const ElectricalPoint *point : active) {
        CircuitPlanAssignment assignment;
        assignment.pointId = point->id;
        assignment.pointDescription = pointLabel(*point);
        assignment.room = point->room.trimmed();
        assignment.type = point->type;
        assignment.currentCircuit = point->circuit.trimmed().toUpper();
        assignment.suggestedCircuit = suggested.value(
            point->id, assignment.currentCircuit);
        assignment.category = categories.value(point->id, QStringLiteral("PRESERVED"));
        assignment.loadVA = loads.value(point->id);
        assignment.status = statuses.value(point->id, QStringLiteral("Mantido"));
        if (assignment.status.startsWith(QStringLiteral("Revisar"))) {
            ++result.pendingPointCount;
        }
        if (assignment.currentCircuit.compare(
                assignment.suggestedCircuit, Qt::CaseInsensitive) == 0) {
            ++result.unchangedPointCount;
        } else {
            ++result.reassignedPointCount;
        }
        result.assignments.append(assignment);
    }
    return result;
}

QMap<QString, QString> CircuitPlanner::assignmentMap(const CircuitPlanResult &plan)
{
    QMap<QString, QString> result;
    for (const CircuitPlanAssignment &assignment : plan.assignments) {
        if (!assignment.pointId.isEmpty() && !assignment.suggestedCircuit.isEmpty()) {
            result.insert(assignment.pointId, assignment.suggestedCircuit);
        }
    }
    return result;
}

QString CircuitPlanner::buildCsv(const CircuitPlanResult &plan,
                                 const CircuitPlanningRules &rules)
{
    QString output;
    output += QStringLiteral("PLANEJAMENTO AUTOMÁTICO DE CIRCUITOS\r\n");
    output += QStringLiteral("Tensão dos circuitos;Limite iluminação (VA);Limite TUG geral (VA);Limite TUG cozinha/serviço (VA);Equipamentos dedicados\r\n");
    output += QStringLiteral("%1;%2;%3;%4;%5\r\n\r\n")
                  .arg(rules.branchVoltage)
                  .arg(rules.lightingMaxVA, 0, 'f', 1)
                  .arg(rules.generalOutletMaxVA, 0, 'f', 1)
                  .arg(rules.serviceOutletMaxVA, 0, 'f', 1)
                  .arg(rules.dedicatedEquipmentPerPoint
                           ? QStringLiteral("Sim") : QStringLiteral("Não"));
    output += QStringLiteral("CIRCUITOS SUGERIDOS\r\n");
    output += QStringLiteral("Circuito;Descrição;Categoria;Pontos;Carga (VA);Tensão;Condutores;Seção inicial (mm²)\r\n");
    for (const CircuitPlanCircuit &circuit : plan.circuits) {
        output += QStringLiteral("%1;%2;%3;%4;%5;%6;%7;%8\r\n")
                      .arg(csvField(circuit.config.id),
                           csvField(circuit.config.description),
                           csvField(categoryLabel(circuit.category)))
                      .arg(circuit.pointCount)
                      .arg(circuit.loadVA, 0, 'f', 1)
                      .arg(circuit.config.voltage)
                      .arg(csvField(circuit.config.phases == 1
                                        ? QStringLiteral("F+N+PE")
                                        : QStringLiteral("2F+PE")))
                      .arg(circuit.config.cableSquareMm, 0, 'f', 2);
    }
    output += QStringLiteral("\r\nPONTOS\r\n");
    output += QStringLiteral("Descrição;Tipo;Ambiente;Categoria;Circuito atual;Circuito sugerido;Carga (VA);Situação;ID\r\n");
    for (const CircuitPlanAssignment &assignment : plan.assignments) {
        output += QStringLiteral("%1;%2;%3;%4;%5;%6;%7;%8;%9\r\n")
                      .arg(csvField(assignment.pointDescription),
                           csvField(ElectricalModel::typeLabel(assignment.type)),
                           csvField(assignment.room),
                           csvField(categoryLabel(assignment.category)),
                           csvField(assignment.currentCircuit),
                           csvField(assignment.suggestedCircuit))
                      .arg(assignment.loadVA, 0, 'f', 1)
                      .arg(csvField(assignment.status), csvField(assignment.pointId));
    }
    return output;
}

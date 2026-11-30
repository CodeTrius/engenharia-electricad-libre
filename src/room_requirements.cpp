#include "room_requirements.h"

#include <QStringList>

#include <algorithm>
#include <cmath>

namespace {

QString normalizedCategory(const QString &value)
{
    const QString category = value.trimmed().toUpper();
    if (category == QStringLiteral("SERVICE") ||
        category == QStringLiteral("BATHROOM") ||
        category == QStringLiteral("BALCONY")) {
        return category;
    }
    return QStringLiteral("GENERAL");
}

QString simplified(QString value)
{
    value = value.trimmed().toLower();
    value.replace(QChar(0x00e1), QLatin1Char('a'));
    value.replace(QChar(0x00e0), QLatin1Char('a'));
    value.replace(QChar(0x00e2), QLatin1Char('a'));
    value.replace(QChar(0x00e3), QLatin1Char('a'));
    value.replace(QChar(0x00e9), QLatin1Char('e'));
    value.replace(QChar(0x00ea), QLatin1Char('e'));
    value.replace(QChar(0x00ed), QLatin1Char('i'));
    value.replace(QChar(0x00f3), QLatin1Char('o'));
    value.replace(QChar(0x00f4), QLatin1Char('o'));
    value.replace(QChar(0x00f5), QLatin1Char('o'));
    value.replace(QChar(0x00fa), QLatin1Char('u'));
    value.replace(QChar(0x00fc), QLatin1Char('u'));
    value.replace(QChar(0x00e7), QLatin1Char('c'));
    return value;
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
    for (const QString &field : fields) escaped.append(csvField(field));
    return escaped.join(QLatin1Char(';'));
}

int roundedUpRatio(double value, double spacing)
{
    if (value <= 0.0 || spacing <= 0.0) return 0;
    return std::max(1, static_cast<int>(std::ceil(value / spacing - 1.0e-9)));
}

} // namespace

QString RoomRequirementsAnalyzer::inferCategory(const QString &roomName)
{
    const QString name = simplified(roomName);
    if (name.contains(QStringLiteral("banh")) ||
        name.contains(QStringLiteral("lavabo"))) {
        return QStringLiteral("BATHROOM");
    }
    if (name.contains(QStringLiteral("cozinha")) ||
        name.contains(QStringLiteral("copa")) ||
        name.contains(QStringLiteral("lavanderia")) ||
        name.contains(QStringLiteral("area de servico"))) {
        return QStringLiteral("SERVICE");
    }
    if (name.contains(QStringLiteral("varanda")) ||
        name.contains(QStringLiteral("sacada"))) {
        return QStringLiteral("BALCONY");
    }
    return QStringLiteral("GENERAL");
}

QString RoomRequirementsAnalyzer::categoryLabel(const QString &category)
{
    const QString normalized = normalizedCategory(category);
    if (normalized == QStringLiteral("SERVICE")) {
        return QStringLiteral("Cozinha, copa ou serviço");
    }
    if (normalized == QStringLiteral("BATHROOM")) {
        return QStringLiteral("Banheiro ou lavabo");
    }
    if (normalized == QStringLiteral("BALCONY")) {
        return QStringLiteral("Varanda ou sacada");
    }
    return QStringLiteral("Ambiente geral");
}

RoomRequirementsAnalysis RoomRequirementsAnalyzer::analyze(
    const QList<ElectricalPoint> &points,
    const QList<RoomConfig> &rooms,
    const RoomRequirementRules &rules)
{
    RoomRequirementsAnalysis analysis;
    QList<RoomConfig> ordered = rooms;
    std::sort(ordered.begin(), ordered.end(),
              [](const RoomConfig &left, const RoomConfig &right) {
                  return left.name.compare(right.name, Qt::CaseInsensitive) < 0;
              });

    for (const RoomConfig &config : ordered) {
        if (config.name.trimmed().isEmpty()) continue;
        RoomRequirementResult result;
        result.room = config.name.trimmed();
        result.category = normalizedCategory(config.category);
        result.areaSquareMeters = std::max(0.0, config.areaSquareMeters);
        result.perimeterMeters = std::max(0.0, config.perimeterMeters);

        for (const ElectricalPoint &point : points) {
            if (point.room.trimmed().compare(result.room, Qt::CaseInsensitive) != 0) {
                continue;
            }
            if (point.type == QStringLiteral("LUZ")) {
                ++result.installedLightingPoints;
            } else if (point.type == QStringLiteral("TUG")) {
                ++result.installedOutletPoints;
            }
        }

        const bool areaOk = result.areaSquareMeters > 0.0;
        bool perimeterOk = true;
        if (result.category == QStringLiteral("SERVICE") ||
            (result.category == QStringLiteral("GENERAL") &&
             result.areaSquareMeters > rules.smallRoomAreaSquareMeters)) {
            perimeterOk = result.perimeterMeters > 0.0;
        }
        result.configured = areaOk && perimeterOk;

        if (!result.configured) {
            result.status = !areaOk
                ? QStringLiteral("Informe a área do ambiente")
                : QStringLiteral("Informe o perímetro do ambiente");
            ++analysis.pendingRoomCount;
            analysis.results.append(result);
            continue;
        }

        result.requiredLightingPoints = 1;
        if (result.areaSquareMeters <= rules.lightingBaseAreaSquareMeters ||
            rules.lightingAdditionalAreaSquareMeters <= 0.0) {
            result.referenceLightingLoadVA = 100.0;
        } else {
            const int fullAdditionalAreas = static_cast<int>(std::floor(
                (result.areaSquareMeters - rules.lightingBaseAreaSquareMeters) /
                rules.lightingAdditionalAreaSquareMeters + 1.0e-9));
            result.referenceLightingLoadVA =
                100.0 + 60.0 * std::max(0, fullAdditionalAreas);
        }

        if (result.category == QStringLiteral("SERVICE")) {
            result.requiredOutletPoints = roundedUpRatio(
                result.perimeterMeters, rules.serviceOutletSpacingMeters);
            const int highLoadPoints = std::min(3, result.requiredOutletPoints);
            result.referenceOutletLoadVA =
                highLoadPoints * 600.0 +
                std::max(0, result.requiredOutletPoints - highLoadPoints) * 100.0;
        } else if (result.category == QStringLiteral("BATHROOM")) {
            result.requiredOutletPoints = 1;
            result.referenceOutletLoadVA = 600.0;
        } else if (result.category == QStringLiteral("BALCONY")) {
            result.requiredOutletPoints = 1;
            result.referenceOutletLoadVA = 100.0;
        } else {
            result.requiredOutletPoints =
                result.areaSquareMeters <= rules.smallRoomAreaSquareMeters
                    ? 1
                    : roundedUpRatio(result.perimeterMeters,
                                     rules.generalOutletSpacingMeters);
            result.referenceOutletLoadVA = result.requiredOutletPoints * 100.0;
        }

        ++analysis.configuredRoomCount;
        const int missingLights = std::max(
            0, result.requiredLightingPoints - result.installedLightingPoints);
        const int missingOutlets = std::max(
            0, result.requiredOutletPoints - result.installedOutletPoints);
        analysis.missingLightingPoints += missingLights;
        analysis.missingOutletPoints += missingOutlets;
        result.meetsRequirements = missingLights == 0 && missingOutlets == 0;
        if (result.meetsRequirements) {
            result.status = QStringLiteral("Atende aos mínimos calculados");
            ++analysis.compliantRoomCount;
        } else {
            QStringList missing;
            if (missingLights > 0) {
                missing << QStringLiteral("%1 iluminação").arg(missingLights);
            }
            if (missingOutlets > 0) {
                missing << QStringLiteral("%1 tomada(s)").arg(missingOutlets);
            }
            result.status = QStringLiteral("Faltam %1").arg(
                missing.join(QStringLiteral(" e ")));
        }
        analysis.results.append(result);
    }
    return analysis;
}

QString RoomRequirementsAnalyzer::buildCsv(
    const RoomRequirementsAnalysis &analysis,
    const RoomRequirementRules &rules)
{
    QStringList rows;
    rows << csvRow({QStringLiteral("VERIFICAÇÃO DE AMBIENTES ELECTRICAD")});
    rows << csvRow({QStringLiteral("Área limite de ambiente pequeno (m²)"),
                    number(rules.smallRoomAreaSquareMeters)});
    rows << csvRow({QStringLiteral("Espaçamento de TUG em ambiente geral (m)"),
                    number(rules.generalOutletSpacingMeters)});
    rows << csvRow({QStringLiteral("Espaçamento de TUG em cozinha/serviço (m)"),
                    number(rules.serviceOutletSpacingMeters)});
    rows << csvRow({QStringLiteral("Área-base de iluminação (m²)"),
                    number(rules.lightingBaseAreaSquareMeters)});
    rows << csvRow({QStringLiteral("Incremento de área da iluminação (m²)"),
                    number(rules.lightingAdditionalAreaSquareMeters)});
    rows << QString();
    rows << csvRow({QStringLiteral("Ambiente"),
                    QStringLiteral("Categoria"),
                    QStringLiteral("Área (m²)"),
                    QStringLiteral("Perímetro (m)"),
                    QStringLiteral("Iluminação instalada"),
                    QStringLiteral("Iluminação mínima"),
                    QStringLiteral("TUG instalada"),
                    QStringLiteral("TUG mínima"),
                    QStringLiteral("Carga de iluminação de referência (VA)"),
                    QStringLiteral("Carga de TUG de referência (VA)"),
                    QStringLiteral("Situação")});
    for (const RoomRequirementResult &result : analysis.results) {
        rows << csvRow({result.room,
                        categoryLabel(result.category),
                        number(result.areaSquareMeters),
                        number(result.perimeterMeters),
                        QString::number(result.installedLightingPoints),
                        result.configured
                            ? QString::number(result.requiredLightingPoints)
                            : QStringLiteral("—"),
                        QString::number(result.installedOutletPoints),
                        result.configured
                            ? QString::number(result.requiredOutletPoints)
                            : QStringLiteral("—"),
                        result.configured
                            ? number(result.referenceLightingLoadVA)
                            : QStringLiteral("—"),
                        result.configured
                            ? number(result.referenceOutletLoadVA)
                            : QStringLiteral("—"),
                        result.status});
    }
    rows << QString();
    rows << csvRow({QStringLiteral("RESUMO")});
    rows << csvRow({QStringLiteral("Ambientes configurados"),
                    QString::number(analysis.configuredRoomCount)});
    rows << csvRow({QStringLiteral("Ambientes que atendem"),
                    QString::number(analysis.compliantRoomCount)});
    rows << csvRow({QStringLiteral("Ambientes pendentes de dimensões"),
                    QString::number(analysis.pendingRoomCount)});
    rows << csvRow({QStringLiteral("Pontos de iluminação faltantes"),
                    QString::number(analysis.missingLightingPoints)});
    rows << csvRow({QStringLiteral("TUG faltantes"),
                    QString::number(analysis.missingOutletPoints)});
    rows << QString();
    rows << csvRow({QStringLiteral("OBSERVAÇÃO"),
                    QStringLiteral("Os valores são uma verificação assistida com parâmetros editáveis. Confirme os critérios aplicáveis e a edição normativa adotada no projeto.")});
    return rows.join(QStringLiteral("\r\n")) + QStringLiteral("\r\n");
}
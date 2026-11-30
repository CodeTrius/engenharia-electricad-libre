#include "feeder_sizing.h"

#include <QStringList>

#include <QMap>

#include <algorithm>
#include <cmath>

namespace {

QString number(double value, int decimals = 3)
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

double ampacityFor(double section,
                   const QList<AmpacityOption> &table)
{
    for (const AmpacityOption &option : table) {
        if (std::abs(option.sectionSquareMm - section) < 0.0001) {
            return option.baseAmpacityAmps;
        }
    }
    return 0.0;
}

double voltageDropPercent(double current,
                          double section,
                          double length,
                          double resistivity,
                          int phases,
                          int voltage)
{
    if (current <= 0.0 || section <= 0.0 || length <= 0.0 ||
        resistivity <= 0.0 || voltage <= 0) return 0.0;
    const double phaseFactor = phases == 3 ? std::sqrt(3.0) : 2.0;
    return phaseFactor * resistivity * length * current /
           section / voltage * 100.0;
}

} // namespace

FeederSizingResult FeederSizingAnalyzer::analyze(
    const DemandAnalysisResult &demand,
    const BoardConfig &board,
    double lengthMeters,
    double resistivityOhmSquareMmPerMeter,
    double voltageDropLimitPercent,
    double capacityCorrectionFactor,
    double minimumPhaseSectionSquareMm,
    const QList<AmpacityOption> &ampacityTable,
    const QList<double> &breakerRatings)
{
    FeederSizingResult result;
    result.installedApparentPowerVA = demand.installedApparentPowerVA;
    result.demandedApparentPowerVA = demand.demandedApparentPowerVA;
    result.maximumPhaseCurrentAmps = demand.maximumPhaseCurrentAmps;
    result.requiredCurrentAmps = demand.requiredMainCurrentAmps;
    result.lengthMeters = std::max(0.0, lengthMeters);
    result.configuredBreakerAmps = board.mainBreakerAmps;
    result.configuredPhaseSectionSquareMm = board.feederPhaseSquareMm;
    result.configuredNeutralSectionSquareMm = board.feederNeutralSquareMm;
    result.configuredProtectiveEarthSectionSquareMm =
        board.feederProtectiveEarthSquareMm;
    result.minimumUseSectionSquareMm =
        std::max(0.0, minimumPhaseSectionSquareMm);

    if (!demand.calculationComplete) {
        result.status = QStringLiteral(
            "Configure os circuitos com carga antes de dimensionar o alimentador");
        return result;
    }
    if (result.requiredCurrentAmps <= 0.0) {
        result.status = QStringLiteral("Demanda sem corrente calculável");
        return result;
    }
    if (board.voltage <= 0 || board.phases < 1 || board.phases > 3) {
        result.status = QStringLiteral("Alimentação do quadro inválida");
        return result;
    }
    if (result.lengthMeters <= 0.0 ||
        resistivityOhmSquareMmPerMeter <= 0.0 ||
        voltageDropLimitPercent <= 0.0 ||
        capacityCorrectionFactor <= 0.0 ||
        ampacityTable.isEmpty() || breakerRatings.isEmpty()) {
        result.status = QStringLiteral("Parâmetros do alimentador inválidos");
        return result;
    }

    result.calculationComplete = true;
    const double phaseFactor = board.phases == 3 ? std::sqrt(3.0) : 2.0;
    result.minimumVoltageDropSectionSquareMm =
        phaseFactor * resistivityOhmSquareMmPerMeter *
        result.lengthMeters * result.requiredCurrentAmps /
        (board.voltage * voltageDropLimitPercent / 100.0);

    for (double breaker : breakerRatings) {
        if (breaker + 1.0e-9 >= result.requiredCurrentAmps) {
            result.suggestedBreakerAmps = breaker;
            break;
        }
    }
    if (result.suggestedBreakerAmps <= 0.0) {
        result.status = QStringLiteral(
            "Corrente acima dos disjuntores gerais cadastrados");
        return result;
    }

    const double requiredSection = std::max(
        result.minimumUseSectionSquareMm,
        result.minimumVoltageDropSectionSquareMm);
    for (const AmpacityOption &option : ampacityTable) {
        const double correctedAmpacity =
            option.baseAmpacityAmps * capacityCorrectionFactor;
        if (option.sectionSquareMm + 1.0e-9 < requiredSection) continue;
        if (correctedAmpacity + 1.0e-9 < result.suggestedBreakerAmps) continue;

        result.suggestedPhaseSectionSquareMm = option.sectionSquareMm;
        result.suggestedNeutralSectionSquareMm =
            board.neutralRequired ? option.sectionSquareMm : 0.0;
        result.suggestedProtectiveEarthSectionSquareMm =
            board.protectiveEarth ? option.sectionSquareMm : 0.0;
        result.suggestedCorrectedAmpacityAmps = correctedAmpacity;
        result.suggestedVoltageDropPercent = voltageDropPercent(
            result.requiredCurrentAmps,
            option.sectionSquareMm,
            result.lengthMeters,
            resistivityOhmSquareMmPerMeter,
            board.phases,
            board.voltage);
        result.suggestionAvailable = true;
        break;
    }
    if (!result.suggestionAvailable) {
        result.status = QStringLiteral(
            "Nenhuma seção cadastrada atende à capacidade e à queda");
        return result;
    }

    const double configuredBaseAmpacity = ampacityFor(
        result.configuredPhaseSectionSquareMm, ampacityTable);
    result.configuredCorrectedAmpacityAmps =
        configuredBaseAmpacity * capacityCorrectionFactor;
    result.configuredVoltageDropPercent = voltageDropPercent(
        result.requiredCurrentAmps,
        result.configuredPhaseSectionSquareMm,
        result.lengthMeters,
        resistivityOhmSquareMmPerMeter,
        board.phases,
        board.voltage);

    const bool phaseOk =
        result.configuredPhaseSectionSquareMm + 1.0e-9 >=
            result.minimumUseSectionSquareMm &&
        result.configuredPhaseSectionSquareMm + 1.0e-9 >=
            result.minimumVoltageDropSectionSquareMm &&
        result.configuredCorrectedAmpacityAmps + 1.0e-9 >=
            result.configuredBreakerAmps;
    const bool breakerOk =
        result.configuredBreakerAmps + 1.0e-9 >= result.requiredCurrentAmps &&
        result.configuredBreakerAmps > 0.0;
    const bool neutralOk = !board.neutralRequired ||
        result.configuredNeutralSectionSquareMm + 1.0e-9 >=
            result.configuredPhaseSectionSquareMm;
    const bool protectiveEarthOk = !board.protectiveEarth ||
        result.configuredProtectiveEarthSectionSquareMm + 1.0e-9 >=
            result.configuredPhaseSectionSquareMm;
    const bool dropOk =
        result.configuredVoltageDropPercent <= voltageDropLimitPercent + 1.0e-9;

    result.currentConfigurationOk =
        configuredBaseAmpacity > 0.0 && phaseOk && breakerOk &&
        neutralOk && protectiveEarthOk && dropOk;
    result.status = result.currentConfigurationOk
        ? QStringLiteral("Configuração atual atende aos parâmetros informados")
        : QStringLiteral("Aplicar ou revisar a sugestão do alimentador");
    return result;
}

QString FeederSizingAnalyzer::buildCsv(
    const FeederSizingResult &result,
    const BoardConfig &board,
    const DemandFactors &factors,
    double demandMarginPercent,
    double resistivityOhmSquareMmPerMeter,
    double voltageDropLimitPercent,
    double capacityCorrectionFactor,
    double minimumPhaseSectionSquareMm,
    const QString &ampacityTable,
    const QString &breakerTable)
{
    QStringList rows;
    rows << csvRow({QStringLiteral("DIMENSIONAMENTO DO ALIMENTADOR ELECTRICAD")});
    rows << csvRow({QStringLiteral("Quadro"), board.id});
    rows << csvRow({QStringLiteral("Alimentação"),
                    ElectricalModel::boardConductorSet(board)});
    rows << csvRow({QStringLiteral("Tensão (V)"), QString::number(board.voltage)});
    rows << csvRow({QStringLiteral("Fases"), QString::number(board.phases)});
    rows << csvRow({QStringLiteral("Comprimento (m)"), number(result.lengthMeters)});
    rows << csvRow({QStringLiteral("Resistividade (ohm.mm2/m)"),
                    number(resistivityOhmSquareMmPerMeter, 5)});
    rows << csvRow({QStringLiteral("Limite de queda (%)"),
                    number(voltageDropLimitPercent)});
    rows << csvRow({QStringLiteral("Fator de correção da capacidade"),
                    number(capacityCorrectionFactor)});
    rows << csvRow({QStringLiteral("Seção mínima informada (mm2)"),
                    number(minimumPhaseSectionSquareMm)});
    rows << csvRow({QStringLiteral("Margem da demanda (%)"),
                    number(demandMarginPercent)});
    rows << csvRow({QStringLiteral("Fator iluminação (%)"),
                    number(factors.lightingPercent)});
    rows << csvRow({QStringLiteral("Fator TUG (%)"),
                    number(factors.generalOutletPercent)});
    rows << csvRow({QStringLiteral("Fator chuveiros (%)"),
                    number(factors.showerPercent)});
    rows << csvRow({QStringLiteral("Fator climatização (%)"),
                    number(factors.airConditioningPercent)});
    rows << csvRow({QStringLiteral("Fator motores (%)"),
                    number(factors.motorPercent)});
    rows << csvRow({QStringLiteral("Fator outros equipamentos (%)"),
                    number(factors.otherEquipmentPercent)});
    rows << csvRow({QStringLiteral("Tabela seção=capacidade"), ampacityTable});
    rows << csvRow({QStringLiteral("Disjuntores disponíveis"), breakerTable});
    rows << QString();
    rows << csvRow({QStringLiteral("Carga instalada (VA)"),
                    number(result.installedApparentPowerVA)});
    rows << csvRow({QStringLiteral("Demanda calculada (VA)"),
                    number(result.demandedApparentPowerVA)});
    rows << csvRow({QStringLiteral("Maior corrente de fase (A)"),
                    number(result.maximumPhaseCurrentAmps)});
    rows << csvRow({QStringLiteral("Corrente requerida com margem (A)"),
                    number(result.requiredCurrentAmps)});
    rows << csvRow({QStringLiteral("Seção mínima por queda (mm2)"),
                    number(result.minimumVoltageDropSectionSquareMm)});
    rows << QString();
    rows << csvRow({QStringLiteral("Item"),
                    QStringLiteral("Atual"),
                    QStringLiteral("Sugerido")});
    rows << csvRow({QStringLiteral("Disjuntor geral (A)"),
                    number(result.configuredBreakerAmps),
                    result.suggestionAvailable
                        ? number(result.suggestedBreakerAmps) : QString()});
    rows << csvRow({QStringLiteral("Fases (mm2)"),
                    number(result.configuredPhaseSectionSquareMm),
                    result.suggestionAvailable
                        ? number(result.suggestedPhaseSectionSquareMm) : QString()});
    rows << csvRow({QStringLiteral("Neutro (mm2)"),
                    board.neutralRequired
                        ? number(result.configuredNeutralSectionSquareMm)
                        : QStringLiteral("Não utilizado"),
                    board.neutralRequired && result.suggestionAvailable
                        ? number(result.suggestedNeutralSectionSquareMm)
                        : QStringLiteral("Não utilizado")});
    rows << csvRow({QStringLiteral("Proteção PE (mm2)"),
                    board.protectiveEarth
                        ? number(result.configuredProtectiveEarthSectionSquareMm)
                        : QStringLiteral("Não utilizado"),
                    board.protectiveEarth && result.suggestionAvailable
                        ? number(result.suggestedProtectiveEarthSectionSquareMm)
                        : QStringLiteral("Não utilizado")});
    rows << csvRow({QStringLiteral("Capacidade corrigida (A)"),
                    number(result.configuredCorrectedAmpacityAmps),
                    result.suggestionAvailable
                        ? number(result.suggestedCorrectedAmpacityAmps)
                        : QString()});
    rows << csvRow({QStringLiteral("Queda de tensão (%)"),
                    number(result.configuredVoltageDropPercent),
                    result.suggestionAvailable
                        ? number(result.suggestedVoltageDropPercent)
                        : QString()});
    rows << csvRow({QStringLiteral("Situação"), result.status});
    rows << QString();
    rows << csvRow({QStringLiteral("OBSERVAÇÃO"),
                    QStringLiteral("A sugestão usa as tabelas e fatores informados e mantém neutro e PE, quando presentes, com a mesma seção das fases. Confirme o método de instalação, os critérios da concessionária, curto-circuito, seletividade e demais requisitos do alimentador.")});
    return rows.join(QStringLiteral("\r\n")) + QStringLiteral("\r\n");
}

QList<BoardFeederResult> FeederSizingAnalyzer::analyzeHierarchy(
    const QList<BoardDemandResult> &demands,
    const QList<BoardConfig> &boards,
    double resistivityOhmSquareMmPerMeter,
    double voltageDropLimitPercent,
    double capacityCorrectionFactor,
    double minimumPhaseSectionSquareMm,
    const QList<AmpacityOption> &ampacityTable,
    const QList<double> &breakerRatings)
{
    QMap<QString, BoardConfig> configById;
    for (const BoardConfig &board : boards) {
        configById.insert(board.id.trimmed().toUpper(), board);
    }

    QList<BoardFeederResult> results;
    for (const BoardDemandResult &demand : demands) {
        const QString key = demand.boardId.trimmed().toUpper();
        const BoardConfig board = configById.value(key);

        // A demanda usada é a total do quadro, já com os subquadros: o
        // alimentador dele carrega tudo o que está abaixo.
        DemandAnalysisResult effective = demand.own;
        effective.demandedApparentPowerVA = demand.totalDemandedVA;
        effective.requiredMainCurrentAmps = demand.requiredCurrentAmps;
        effective.maximumPhaseCurrentAmps =
            std::max(demand.own.maximumPhaseCurrentAmps,
                     demand.requiredCurrentAmps);

        BoardFeederResult entry;
        entry.boardId = demand.boardId;
        entry.supplierId = demand.supplierId;
        entry.sizing = analyze(effective, board, board.feederLengthMeters,
                               resistivityOhmSquareMmPerMeter,
                               voltageDropLimitPercent,
                               capacityCorrectionFactor,
                               minimumPhaseSectionSquareMm,
                               ampacityTable, breakerRatings);
        results.append(entry);
    }
    return results;
}

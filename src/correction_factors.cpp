#include "correction_factors.h"

#include <QStringList>

#include <algorithm>

namespace {

double parseNumber(const QString &text, bool *ok)
{
    return QString(text)
        .trimmed()
        .replace(QLatin1Char(','), QLatin1Char('.'))
        .toDouble(ok);
}

} // namespace

QString CorrectionFactors::defaultTemperatureTable()
{
    // Faixa de temperatura ambiente = fator, para condutor de PVC com
    // temperatura máxima de 70 graus em ar. São valores de partida: a
    // tabela aplicável depende da isolação e do método de instalação e
    // deve ser conferida pelo responsável técnico.
    return QStringLiteral(
        "30=1;35=0,94;40=0,87;45=0,79;50=0,71;55=0,61;60=0,5");
}

QString CorrectionFactors::defaultGroupingTable()
{
    // Quantidade de circuitos agrupados = fator, para cabos reunidos em
    // um mesmo eletroduto. Também é um ponto de partida a conferir.
    return QStringLiteral(
        "1=1;2=0,8;3=0,7;4=0,65;5=0,6;6=0,57;7=0,54;8=0,52;9=0,5");
}

QList<TemperatureFactorOption> CorrectionFactors::parseTemperatureTable(
    const QString &text, bool *ok)
{
    QList<TemperatureFactorOption> result;
    bool valid = true;
    const QStringList entries = text.split(QLatin1Char(';'), Qt::SkipEmptyParts);
    for (const QString &entry : entries) {
        const QStringList parts = entry.split(QLatin1Char('='));
        if (parts.size() != 2) {
            valid = false;
            continue;
        }
        bool temperatureOk = false;
        bool factorOk = false;
        TemperatureFactorOption option;
        option.ambientCelsius = parseNumber(parts.at(0), &temperatureOk);
        option.factor = parseNumber(parts.at(1), &factorOk);
        if (!temperatureOk || !factorOk || option.factor <= 0.0) {
            valid = false;
            continue;
        }
        result.append(option);
    }
    std::sort(result.begin(), result.end(),
              [](const TemperatureFactorOption &left,
                 const TemperatureFactorOption &right) {
                  return left.ambientCelsius < right.ambientCelsius;
              });
    if (ok) *ok = valid && !result.isEmpty();
    return result;
}

QList<GroupingFactorOption> CorrectionFactors::parseGroupingTable(
    const QString &text, bool *ok)
{
    QList<GroupingFactorOption> result;
    bool valid = true;
    const QStringList entries = text.split(QLatin1Char(';'), Qt::SkipEmptyParts);
    for (const QString &entry : entries) {
        const QStringList parts = entry.split(QLatin1Char('='));
        if (parts.size() != 2) {
            valid = false;
            continue;
        }
        bool circuitsOk = false;
        bool factorOk = false;
        GroupingFactorOption option;
        option.circuits = parts.at(0).trimmed().toInt(&circuitsOk);
        option.factor = parseNumber(parts.at(1), &factorOk);
        if (!circuitsOk || !factorOk || option.circuits < 1 ||
            option.factor <= 0.0) {
            valid = false;
            continue;
        }
        result.append(option);
    }
    std::sort(result.begin(), result.end(),
              [](const GroupingFactorOption &left,
                 const GroupingFactorOption &right) {
                  return left.circuits < right.circuits;
              });
    if (ok) *ok = valid && !result.isEmpty();
    return result;
}

CorrectionFactorResult CorrectionFactors::combine(
    double ambientCelsius,
    int groupedCircuits,
    const QList<TemperatureFactorOption> &temperatures,
    const QList<GroupingFactorOption> &groupings)
{
    CorrectionFactorResult result;
    result.ambientCelsius = ambientCelsius;
    result.groupedCircuits = std::max(1, groupedCircuits);

    // Menor faixa que ainda cubra a temperatura informada. Acima da última
    // faixa cadastrada, aplica-se a última — a mais severa.
    for (const TemperatureFactorOption &option : temperatures) {
        if (ambientCelsius <= option.ambientCelsius + 1.0e-9) {
            result.temperatureFactor = option.factor;
            result.temperatureMatched = true;
            break;
        }
    }
    if (!result.temperatureMatched && !temperatures.isEmpty()) {
        result.temperatureFactor = temperatures.last().factor;
    }

    // Maior quantidade cadastrada que não ultrapasse a real; a última
    // linha vale para qualquer quantidade acima dela.
    for (const GroupingFactorOption &option : groupings) {
        if (option.circuits <= result.groupedCircuits) {
            result.groupingFactor = option.factor;
            result.groupingMatched = true;
        }
    }
    if (!result.groupingMatched && !groupings.isEmpty()) {
        result.groupingFactor = groupings.first().factor;
    }

    result.combinedFactor = result.temperatureFactor * result.groupingFactor;
    return result;
}

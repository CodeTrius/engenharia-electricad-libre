#ifndef CORRECTION_FACTORS_H
#define CORRECTION_FACTORS_H

#include <QList>
#include <QMap>
#include <QString>

struct TemperatureFactorOption {
    double ambientCelsius {0.0};
    double factor {1.0};
};

struct GroupingFactorOption {
    int circuits {1};
    double factor {1.0};
};

struct CorrectionFactorResult {
    double ambientCelsius {30.0};
    int groupedCircuits {1};
    double temperatureFactor {1.0};
    double groupingFactor {1.0};
    double combinedFactor {1.0};
    bool temperatureMatched {false};
    bool groupingMatched {false};
};

namespace CorrectionFactors {

QString defaultTemperatureTable();
QString defaultGroupingTable();

QList<TemperatureFactorOption> parseTemperatureTable(const QString &text,
                                                     bool *ok = nullptr);
QList<GroupingFactorOption> parseGroupingTable(const QString &text,
                                               bool *ok = nullptr);

// Fator combinado de capacidade: temperatura ambiente vezes agrupamento.
//
// A temperatura usa a menor faixa cadastrada que ainda cubra o valor
// informado, de modo que 38 graus caia na faixa de 40 e não na de 35 —
// arredondar para baixo superestimaria a capacidade do cabo. O
// agrupamento usa a maior quantidade cadastrada que não ultrapasse a
// quantidade real, e a última linha vale para tudo acima dela.
CorrectionFactorResult combine(double ambientCelsius,
                               int groupedCircuits,
                               const QList<TemperatureFactorOption> &temperatures,
                               const QList<GroupingFactorOption> &groupings);

} // namespace CorrectionFactors

#endif // CORRECTION_FACTORS_H

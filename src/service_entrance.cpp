#include "service_entrance.h"

#include <QRegularExpression>

#include <algorithm>
#include <cmath>

namespace {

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

// Número com vírgula ou ponto decimal, seguido ou não de uma das
// unidades aceitas, que volta em unit. Um campo vazio é inválido.
double numberWithUnit(const QString &text,
                      const QStringList &units,
                      QString *unit,
                      bool *ok)
{
    static const QRegularExpression pattern(QStringLiteral(
        "^\\s*([0-9]+(?:[.,][0-9]+)?)\\s*(\\S*)\\s*$"));
    *ok = false;
    const QRegularExpressionMatch match = pattern.match(text);
    if (!match.hasMatch()) return 0.0;
    const QString found = match.captured(2);
    if (!found.isEmpty()) {
        bool known = false;
        for (const QString &candidate : units) {
            if (found.compare(candidate, Qt::CaseInsensitive) == 0) {
                known = true;
                if (unit) *unit = candidate;
                break;
            }
        }
        if (!known) return 0.0;
    } else if (unit) {
        unit->clear();
    }
    QString digits = match.captured(1);
    return digits.replace(QLatin1Char(','), QLatin1Char('.')).toDouble(ok);
}

// Cabo e eletroduto podem faltar na tabela: vazio vale zero.
double optionalNumber(QString text, const QStringList &units, bool *ok)
{
    text = text.trimmed();
    if (text.startsWith(QStringLiteral("DN"), Qt::CaseInsensitive)) {
        text = text.mid(2);
    }
    text = text.trimmed();
    if (text.isEmpty() || text == QStringLiteral("-") || text == QStringLiteral("—")) {
        *ok = true;
        return 0.0;
    }
    const double value = numberWithUnit(text, units, nullptr, ok);
    if (value <= 0.0) *ok = false;
    return value;
}

int phasesFrom(const QString &text, bool *ok)
{
    static const QRegularExpression pattern(
        QStringLiteral("^\\s*([123])\\s*F?\\s*$"),
        QRegularExpression::CaseInsensitiveOption);
    const QRegularExpressionMatch match = pattern.match(text);
    *ok = match.hasMatch();
    return *ok ? match.captured(1).toInt() : 0;
}

// Concorda com "categoria": monofásica, bifásica, trifásica.
QString categoryPhaseLabel(int phases)
{
    switch (phases) {
    case 1: return QStringLiteral("monofásica");
    case 2: return QStringLiteral("bifásica");
    case 3: return QStringLiteral("trifásica");
    default: return QStringLiteral("com %1 fases").arg(phases);
    }
}

// A carga comparada com o limite, no critério da categoria.
bool fits(const ServiceCategory &category, const ServiceEntranceAnalysis &analysis)
{
    const double load = category.installedLoadLimit ? analysis.installedPowerKw
                                                    : analysis.demandKva;
    return load <= category.limit + 1.0e-9;
}

QString loadText(const ServiceEntranceAnalysis &analysis)
{
    return QStringLiteral("%1 kVA de demanda e %2 kW instalados")
        .arg(number(analysis.demandKva), number(analysis.installedPowerKw));
}

} // namespace

QString ServiceEntrance::defaultCategoryTable()
{
    return QStringLiteral(
        "# EXEMPLO sem valor normativo: troque pelas categorias da sua "
        "concessionária e apague esta linha.\n"
        "# categoria; fases; limite (kVA de demanda ou kW de carga instalada); "
        "disjuntor (A); cabo (mm²); eletroduto (DN)\n"
        "M1; 1; 5 kVA; 40; 10; 25\n"
        "M2; 1; 8 kVA; 63; 16; 32\n"
        "B1; 2; 12 kVA; 63; 16; 32\n"
        "B2; 2; 15 kVA; 70; 25; 40\n"
        "T1; 3; 23 kVA; 63; 16; 32\n"
        "T2; 3; 38 kVA; 100; 35; 50\n"
        "T3; 3; 57 kVA; 150; 70; 60\n");
}

QList<ServiceCategory> ServiceEntrance::parseCategories(const QString &text,
                                                       bool *ok,
                                                       QString *invalidLine)
{
    bool valid = true;
    QList<ServiceCategory> result;
    if (invalidLine) invalidLine->clear();
    const auto reject = [&valid, invalidLine](const QString &line) {
        if (valid && invalidLine) *invalidLine = line;
        valid = false;
    };
    const QStringList lines = text.split(
        QRegularExpression(QStringLiteral("[\\r\\n]+")), Qt::SkipEmptyParts);
    for (const QString &raw : lines) {
        const QString line = raw.trimmed();
        if (line.isEmpty() || line.startsWith(QLatin1Char('#'))) continue;
        const QStringList fields = line.split(QLatin1Char(';'));
        if (fields.size() < 4 || fields.size() > 6) {
            reject(line);
            continue;
        }

        ServiceCategory category;
        category.name = fields.at(0).trimmed();
        bool phasesOk = false;
        category.phases = phasesFrom(fields.at(1), &phasesOk);
        bool limitOk = false;
        QString limitUnit;
        category.limit = numberWithUnit(
            fields.at(2), {QStringLiteral("kVA"), QStringLiteral("kW")},
            &limitUnit, &limitOk);
        category.installedLoadLimit = limitUnit == QStringLiteral("kW");
        bool breakerOk = false;
        category.breakerAmps = numberWithUnit(
            fields.at(3), {QStringLiteral("A")}, nullptr, &breakerOk);
        bool cableOk = true;
        if (fields.size() > 4) {
            category.cableSquareMm = optionalNumber(
                fields.at(4),
                {QStringLiteral("mm²"), QStringLiteral("mm2"), QStringLiteral("mm")},
                &cableOk);
        }
        bool conduitOk = true;
        if (fields.size() > 5) {
            category.conduitNominalMm = optionalNumber(
                fields.at(5), {QStringLiteral("mm")}, &conduitOk);
        }

        if (category.name.isEmpty() || !phasesOk || !limitOk ||
            category.limit <= 0.0 || !breakerOk || category.breakerAmps <= 0.0 ||
            !cableOk || !conduitOk) {
            reject(line);
            continue;
        }
        result.append(category);
    }
    if (result.isEmpty()) valid = false;
    if (ok) *ok = valid;
    return result;
}

bool ServiceEntrance::isExampleTable(const QString &text)
{
    static const QRegularExpression pattern(
        QStringLiteral("^\\s*#\\s*EXEMPLO"),
        QRegularExpression::CaseInsensitiveOption |
            QRegularExpression::MultilineOption);
    return pattern.match(text).hasMatch();
}

QString ServiceEntrance::limitText(const ServiceCategory &category)
{
    return QStringLiteral("%1 %2").arg(
        number(category.limit),
        category.installedLoadLimit ? QStringLiteral("kW") : QStringLiteral("kVA"));
}

ServiceEntranceAnalysis ServiceEntrance::analyze(
    const QList<CircuitSummary> &circuits,
    const QList<BoardConfig> &boards,
    const QList<BoardDemandResult> &demand,
    const QList<ServiceCategory> &categories,
    const QList<AmpacityOption> &feederAmpacities,
    double feederCorrectionFactor)
{
    ServiceEntranceAnalysis result;

    // Carga instalada em potência ativa: o que foi lançado em W entra como
    // está, e o que foi lançado em VA, pelo fator de potência do circuito.
    double installedWatts = 0.0;
    for (const CircuitSummary &circuit : circuits) {
        const double factor = std::max(0.0, std::min(1.0, circuit.powerFactor));
        installedWatts += circuit.totalPowerWatts +
                          circuit.totalApparentPowerVA * factor;
    }
    result.installedPowerKw = installedWatts / 1000.0;

    // A entrada alimenta os quadros sem quadro acima deles. Com mais de
    // um, vale a alimentação de mais fases.
    QList<BoardConfig> roots;
    for (const BoardConfig &board : boards) {
        if (board.supplierId.trimmed().isEmpty()) roots.append(board);
    }
    if (roots.isEmpty()) {
        result.status = QStringLiteral(
            "Configure o quadro alimentado pela entrada antes de enquadrar a categoria.");
        result.issues << result.status;
        return result;
    }
    BoardConfig supply = roots.first();
    for (const BoardConfig &board : roots) {
        if (board.phases > supply.phases) supply = board;
    }
    result.supplyPhases = supply.phases;
    result.voltage = supply.voltage;

    for (const BoardDemandResult &entry : demand) {
        if (!entry.own.calculationComplete) result.demandComplete = false;
        if (entry.supplierId.trimmed().isEmpty()) {
            result.demandKva += entry.totalDemandedVA / 1000.0;
        }
    }
    const double divisor = result.supplyPhases == 3
        ? std::sqrt(3.0) * result.voltage
        : result.voltage;
    if (divisor > 0.0) {
        result.demandCurrentAmps = result.demandKva * 1000.0 / divisor;
    }

    if (!result.demandComplete) {
        result.issues << QStringLiteral(
            "Há circuitos com carga ainda sem configuração: a demanda usada no "
            "enquadramento está incompleta.");
    }
    if (result.voltage <= 0) {
        result.issues << QStringLiteral(
            "Informe a tensão do quadro %1 para calcular a corrente de demanda.")
            .arg(supply.id);
    }

    for (const ServiceCategory &category : categories) {
        if (category.phases == result.supplyPhases && fits(category, result)) {
            result.category = category;
            result.categoryFound = true;
            break;
        }
    }
    if (!result.categoryFound) {
        for (const ServiceCategory &category : categories) {
            if (category.phases > result.supplyPhases && fits(category, result)) {
                result.alternative = category;
                result.alternativeFound = true;
                break;
            }
        }
        if (result.alternativeFound) {
            result.issues << QStringLiteral(
                "Nenhuma categoria %1 da tabela comporta %2; a primeira que "
                "comporta é %3, %4. Mude a alimentação do quadro %5 ou confira "
                "a tabela.")
                .arg(categoryPhaseLabel(result.supplyPhases), loadText(result),
                     result.alternative.name,
                     categoryPhaseLabel(result.alternative.phases), supply.id);
        } else {
            result.issues << QStringLiteral(
                "Nenhuma categoria da tabela comporta %1; consulte a "
                "concessionária sobre a forma de atendimento.")
                .arg(loadText(result));
        }
        result.status = result.issues.last();
        return result;
    }

    const double entranceBreaker = result.category.breakerAmps;
    if (result.demandCurrentAmps > entranceBreaker + 1.0e-9) {
        result.issues << QStringLiteral(
            "A corrente de demanda, %1 A, passa do disjuntor de %2 A da "
            "categoria %3; confira a tabela.")
            .arg(number(result.demandCurrentAmps), number(entranceBreaker),
                 result.category.name);
    }

    // O disjuntor do padrão protege o alimentador de cada quadro de origem.
    double minimumSection = 0.0;
    if (feederCorrectionFactor > 0.0) {
        for (const AmpacityOption &option : feederAmpacities) {
            if (option.baseAmpacityAmps * feederCorrectionFactor + 1.0e-9 <
                entranceBreaker) continue;
            if (minimumSection <= 0.0 || option.sectionSquareMm < minimumSection) {
                minimumSection = option.sectionSquareMm;
            }
        }
    }
    const bool ampacityKnown = !feederAmpacities.isEmpty() &&
                               feederCorrectionFactor > 0.0;
    for (const BoardConfig &board : roots) {
        EntranceBoardCheck check;
        check.boardId = board.id;
        check.mainBreakerAmps = board.mainBreakerAmps;
        check.breakerChecked = board.mainBreakerAmps > 0.0;
        check.breakerOk = check.breakerChecked &&
                          board.mainBreakerAmps <= entranceBreaker + 1.0e-9;
        check.feederSectionSquareMm = board.feederPhaseSquareMm;
        check.minimumFeederSectionSquareMm = ampacityKnown ? minimumSection : 0.0;

        double baseAmpacity = 0.0;
        if (board.feederPhaseSquareMm > 0.0 && ampacityKnown) {
            check.feederChecked = true;
            for (const AmpacityOption &option : feederAmpacities) {
                if (std::abs(option.sectionSquareMm - board.feederPhaseSquareMm) < 0.0001) {
                    baseAmpacity = option.baseAmpacityAmps;
                    break;
                }
            }
            check.feederAmpacityAmps = baseAmpacity * feederCorrectionFactor;
            check.feederOk = baseAmpacity > 0.0 &&
                             check.feederAmpacityAmps + 1.0e-9 >= entranceBreaker;
        }

        QStringList problems;
        if (check.breakerChecked && !check.breakerOk) {
            problems << QStringLiteral(
                "disjuntor geral de %1 A acima do disjuntor de %2 A da entrada")
                .arg(number(board.mainBreakerAmps), number(entranceBreaker));
        }
        if (check.feederChecked && !check.feederOk) {
            if (baseAmpacity <= 0.0) {
                problems << QStringLiteral(
                    "alimentador de %1 mm², seção fora da tabela de capacidade")
                    .arg(number(board.feederPhaseSquareMm));
            } else {
                problems << QStringLiteral(
                    "alimentador de %1 mm² (%2 A) sem proteção do disjuntor de "
                    "%3 A da entrada; %4")
                    .arg(number(board.feederPhaseSquareMm),
                         number(check.feederAmpacityAmps),
                         number(entranceBreaker),
                         minimumSection > 0.0
                             ? QStringLiteral("use ao menos %1 mm²")
                                   .arg(number(minimumSection))
                             : QStringLiteral("nenhuma seção da tabela basta"));
            }
        }
        QStringList missing;
        if (!check.breakerChecked) missing << QStringLiteral("disjuntor geral não informado");
        if (board.feederPhaseSquareMm <= 0.0) {
            missing << QStringLiteral("seção do alimentador não informada");
        } else if (!ampacityKnown) {
            missing << QStringLiteral("sem tabela de capacidade do alimentador");
        }

        for (const QString &problem : problems) {
            result.issues << QStringLiteral("Quadro %1: %2.").arg(board.id, problem);
        }
        if (!problems.isEmpty()) {
            QString text = problems.join(QStringLiteral("; "));
            text[0] = text.at(0).toUpper();
            check.status = text + QLatin1Char('.');
        } else if (!missing.isEmpty()) {
            check.status = QStringLiteral("Não verificado: %1.")
                               .arg(missing.join(QStringLiteral("; ")));
        } else {
            check.status = QStringLiteral("Coordenado com a entrada.");
        }
        result.boards << check;
    }

    result.ok = result.issues.isEmpty();
    if (!result.ok) {
        result.status = result.issues.first();
    } else if (result.category.installedLoadLimit) {
        result.status = QStringLiteral(
            "Categoria %1, até %2: disjuntor de %3 A para %4 kW instalados "
            "(%5 kVA de demanda, %6 A).")
            .arg(result.category.name, limitText(result.category),
                 number(entranceBreaker), number(result.installedPowerKw),
                 number(result.demandKva), number(result.demandCurrentAmps));
    } else {
        result.status = QStringLiteral(
            "Categoria %1, até %2: disjuntor de %3 A para %4 kVA de demanda (%5 A).")
            .arg(result.category.name, limitText(result.category),
                 number(entranceBreaker), number(result.demandKva),
                 number(result.demandCurrentAmps));
    }
    return result;
}

QString ServiceEntrance::buildCsv(const ServiceEntranceAnalysis &analysis,
                                  const QList<ServiceCategory> &categories,
                                  const QString &utility,
                                  bool exampleTable)
{
    const QString dash = QStringLiteral("—");
    auto valueOrDash = [&dash](double value) {
        return value > 0.0 ? number(value) : dash;
    };

    QStringList rows;
    rows << csvRow({QStringLiteral("ENTRADA DE SERVIÇO ELECTRICAD")});
    rows << csvRow({QStringLiteral("Concessionária"),
                    utility.trimmed().isEmpty() ? dash : utility.trimmed()});
    rows << csvRow({QStringLiteral("Tabela de categorias"),
                    exampleTable ? QStringLiteral("exemplo do plugin, sem valor normativo")
                                 : QStringLiteral("informada pelo projetista")});
    rows << csvRow({QStringLiteral("Fornecimento do quadro de origem"),
                    analysis.supplyPhases > 0
                        ? QStringLiteral("%1F, %2 V").arg(analysis.supplyPhases)
                              .arg(analysis.voltage)
                        : dash});
    rows << csvRow({QStringLiteral("Carga instalada (kW)"),
                    number(analysis.installedPowerKw)});
    rows << csvRow({QStringLiteral("Demanda (kVA)"), number(analysis.demandKva)});
    rows << csvRow({QStringLiteral("Corrente de demanda (A)"),
                    number(analysis.demandCurrentAmps)});
    rows << csvRow({QStringLiteral("Demanda completa"),
                    analysis.demandComplete ? QStringLiteral("Sim")
                                            : QStringLiteral("Não")});
    rows << csvRow({QStringLiteral("Categoria"),
                    analysis.categoryFound ? analysis.category.name : dash});
    if (analysis.categoryFound) {
        rows << csvRow({QStringLiteral("Limite da categoria"),
                        limitText(analysis.category)});
        rows << csvRow({QStringLiteral("Disjuntor da entrada (A)"),
                        number(analysis.category.breakerAmps)});
        rows << csvRow({QStringLiteral("Cabo do ramal de entrada (mm²)"),
                        valueOrDash(analysis.category.cableSquareMm)});
        rows << csvRow({QStringLiteral("Eletroduto da entrada (DN)"),
                        valueOrDash(analysis.category.conduitNominalMm)});
    }
    if (analysis.alternativeFound) {
        rows << csvRow({QStringLiteral("Categoria com mais fases que comporta a carga"),
                        analysis.alternative.name});
    }
    rows << csvRow({QStringLiteral("Situação"), analysis.status});

    if (!analysis.boards.isEmpty()) {
        rows << QString();
        rows << csvRow({QStringLiteral("Quadro"), QStringLiteral("Disjuntor geral (A)"),
                        QStringLiteral("Alimentador (mm²)"),
                        QStringLiteral("Capacidade corrigida (A)"),
                        QStringLiteral("Seção mínima protegida (mm²)"),
                        QStringLiteral("Situação")});
        for (const EntranceBoardCheck &check : analysis.boards) {
            rows << csvRow({check.boardId, valueOrDash(check.mainBreakerAmps),
                            valueOrDash(check.feederSectionSquareMm),
                            check.feederChecked ? number(check.feederAmpacityAmps) : dash,
                            valueOrDash(check.minimumFeederSectionSquareMm),
                            check.status});
        }
    }

    if (!analysis.issues.isEmpty()) {
        rows << QString();
        rows << csvRow({QStringLiteral("Pendências")});
        for (const QString &issue : analysis.issues) rows << csvRow({issue});
    }

    rows << QString();
    rows << csvRow({QStringLiteral("Categoria"), QStringLiteral("Fases"),
                    QStringLiteral("Limite"), QStringLiteral("Disjuntor (A)"),
                    QStringLiteral("Cabo (mm²)"), QStringLiteral("Eletroduto (DN)")});
    for (const ServiceCategory &category : categories) {
        rows << csvRow({category.name, QString::number(category.phases),
                        limitText(category), number(category.breakerAmps),
                        valueOrDash(category.cableSquareMm),
                        valueOrDash(category.conduitNominalMm)});
    }
    return rows.join(QStringLiteral("\r\n")) + QStringLiteral("\r\n");
}

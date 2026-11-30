#include "memorial.h"

#include "board_hierarchy.h"

#include <QMap>
#include <QRegularExpression>

#include <algorithm>
#include <cmath>

namespace {

QString number(double value, int decimals = 2)
{
    QString result = QString::number(value, 'f', decimals);
    if (result.contains(QLatin1Char('.'))) {
        while (result.endsWith(QLatin1Char('0'))) result.chop(1);
        if (result.endsWith(QLatin1Char('.'))) result.chop(1);
    }
    if (result == QStringLiteral("-0")) result = QStringLiteral("0");
    return result.replace(QLatin1Char('.'), QLatin1Char(','));
}

// Potência arredondada, com separador de milhar: 48.960.
QString power(double value)
{
    const qint64 rounded = qRound64(value);
    QString digits = QString::number(qAbs(rounded));
    for (int index = digits.size() - 3; index > 0; index -= 3) {
        digits.insert(index, QLatin1Char('.'));
    }
    return rounded < 0 ? QStringLiteral("-") + digits : digits;
}

QString valueOrDash(double value, int decimals = 2)
{
    return value > 0.0 ? number(value, decimals) : QStringLiteral("—");
}

QString textOrDash(const QString &text)
{
    const QString trimmed = text.trimmed();
    return trimmed.isEmpty() ? QStringLiteral("—") : trimmed;
}

QString phaseText(int phases)
{
    return phases >= 1 && phases <= 3 ? QStringLiteral("%1F").arg(phases)
                                      : QStringLiteral("—");
}

QString yesNo(bool value)
{
    return value ? QStringLiteral("Sim") : QStringLiteral("Não");
}

QString key(const QString &id)
{
    return id.trimmed().toUpper();
}

// Ordem natural dos identificadores: C2 antes de C10.
bool naturalLess(const QString &left, const QString &right)
{
    static const QRegularExpression pattern(QStringLiteral("^(.*?)(\\d+)$"));
    const QRegularExpressionMatch first = pattern.match(key(left));
    const QRegularExpressionMatch second = pattern.match(key(right));
    if (first.hasMatch() && second.hasMatch() &&
        first.captured(1) == second.captured(1)) {
        const qint64 a = first.captured(2).toLongLong();
        const qint64 b = second.captured(2).toLongLong();
        if (a != b) return a < b;
    }
    return key(left) < key(right);
}

// Número e unidade não se separam na quebra de linha: "220 V", "35 mm²".
QString glueUnits(const QString &text)
{
    static const QRegularExpression pattern(QStringLiteral(
        "(\\d) (?=(?:kVA|VA|kW|W|kA|mA|A|V|mm²|m²|cm|m|°C|%|s|Ω)(?![\\w²]))"));
    QString result = text;
    return result.replace(pattern, QStringLiteral("\\1") + QChar(0x00A0));
}

MemorialBlock paragraph(const QString &text)
{
    MemorialBlock block;
    block.kind = MemorialBlock::Kind::Paragraph;
    block.text = glueUnits(text);
    return block;
}

MemorialBlock subheading(const QString &text)
{
    MemorialBlock block;
    block.kind = MemorialBlock::Kind::Subheading;
    block.text = text;
    return block;
}

MemorialBlock list(const QStringList &items)
{
    MemorialBlock block;
    block.kind = MemorialBlock::Kind::List;
    for (const QString &item : items) block.items << glueUnits(item);
    return block;
}

MemorialBlock table(const QStringList &header,
                    const QList<QStringList> &rows,
                    const QList<int> &widths = {})
{
    MemorialBlock block;
    block.kind = MemorialBlock::Kind::Table;
    block.table.header = header;
    for (const QStringList &row : rows) {
        QStringList cells;
        for (const QString &cell : row) cells << glueUnits(cell);
        block.table.rows << cells;
    }
    block.table.widths = widths;
    return block;
}

// Quadros da origem para as pontas, na ordem em que a energia chega.
QList<BoardConfig> orderedBoards(const QList<BoardConfig> &boards)
{
    QList<BoardConfig> ordered = boards;
    std::stable_sort(ordered.begin(), ordered.end(),
                     [&boards](const BoardConfig &left, const BoardConfig &right) {
        const int leftDepth = BoardHierarchy::supplyChain(boards, left.id).size();
        const int rightDepth = BoardHierarchy::supplyChain(boards, right.id).size();
        if (leftDepth != rightDepth) return leftDepth < rightDepth;
        return naturalLess(left.id, right.id);
    });
    return ordered;
}

QString boardOf(const QList<BoardConfig> &boards, const QString &declaredBoard)
{
    CircuitConfig reference;
    reference.boardId = declaredBoard;
    return key(BoardHierarchy::boardIdForCircuit(boards, reference));
}

template <typename T>
QList<T> sortedByCircuit(QList<T> values)
{
    std::sort(values.begin(), values.end(), [](const T &left, const T &right) {
        return naturalLess(left.circuit, right.circuit);
    });
    return values;
}

MemorialSection identification(const MemorialInfo &info)
{
    MemorialSection section;
    section.title = QStringLiteral("Identificação");
    MemorialBlock block = table(
        {QStringLiteral("Item"), QStringLiteral("Informação")},
        {{QStringLiteral("Obra"), textOrDash(info.project)},
         {QStringLiteral("Proprietário"), textOrDash(info.client)},
         {QStringLiteral("Endereço"), textOrDash(info.address)},
         {QStringLiteral("Responsável técnico"), textOrDash(info.responsible)},
         {QStringLiteral("Registro profissional"), textOrDash(info.registration)},
         {QStringLiteral("Concessionária"), textOrDash(info.utility)},
         {QStringLiteral("Data"), textOrDash(info.date)}},
        {30, 70});
    block.table.alignNumbers = false;
    section.blocks << block;
    return section;
}

MemorialSection purpose(const MemorialInfo &info)
{
    MemorialSection section;
    section.title = QStringLiteral("Objetivo");
    const QString work = info.project.trimmed().isEmpty()
        ? QString()
        : QStringLiteral(" da obra %1").arg(info.project.trimmed());
    section.blocks << paragraph(QStringLiteral(
        "Este memorial descreve a instalação elétrica de baixa tensão%1: os "
        "critérios adotados, a previsão de cargas, a divisão dos circuitos e o "
        "dimensionamento dos condutores, das proteções e dos eletrodutos. Deve "
        "ser lido em conjunto com as pranchas do projeto, que indicam a "
        "localização dos pontos, dos quadros e dos percursos.").arg(work));
    return section;
}

MemorialSection standards(const MemorialInfo &info)
{
    MemorialSection section;
    section.title = QStringLiteral("Normas e referências");
    const QString utility = info.utility.trimmed();
    section.blocks << list({
        QStringLiteral("ABNT NBR 5410:2004 — Instalações elétricas de baixa tensão."),
        utility.isEmpty()
            ? QStringLiteral("Normas técnicas de fornecimento de energia da concessionária local.")
            : QStringLiteral("Normas técnicas de fornecimento de energia da concessionária: %1.")
                  .arg(utility),
        QStringLiteral("NR 10 — Segurança em instalações e serviços em eletricidade.")});
    return section;
}

double originDemandVA(const MemorialInputs &inputs)
{
    double total = 0.0;
    for (const BoardDemandResult &entry : inputs.demand) {
        if (entry.supplierId.trimmed().isEmpty()) total += entry.totalDemandedVA;
    }
    return total;
}

MemorialSection overview(const MemorialInputs &inputs)
{
    MemorialSection section;
    section.title = QStringLiteral("Descrição geral");

    int lighting = 0;
    int outlets = 0;
    int switches = 0;
    int equipment = 0;
    int boxes = 0;
    for (const ElectricalPoint &point : inputs.points) {
        if (point.type == QStringLiteral("LUZ")) ++lighting;
        else if (point.type == QStringLiteral("TUG")) ++outlets;
        else if (point.type == QStringLiteral("INT")) ++switches;
        else if (point.type == QStringLiteral("EQUIP")) ++equipment;
        else if (point.type == QStringLiteral("CX")) ++boxes;
    }
    double installedVA = 0.0;
    for (const CircuitSummary &circuit : inputs.circuits) {
        installedVA += ElectricalModel::apparentPowerVA(circuit);
    }

    QList<QStringList> rows = {
        {QStringLiteral("Quadros de distribuição"), QString::number(inputs.boards.size())},
        {QStringLiteral("Circuitos"), QString::number(inputs.circuits.size())},
        {QStringLiteral("Pontos de iluminação"), QString::number(lighting)},
        {QStringLiteral("Tomadas"), QString::number(outlets)},
        {QStringLiteral("Interruptores"), QString::number(switches)},
        {QStringLiteral("Equipamentos de uso específico"), QString::number(equipment)},
        {QStringLiteral("Caixas de passagem"), QString::number(boxes)},
        {QStringLiteral("Potência instalada"), QStringLiteral("%1 VA").arg(power(installedVA))}};
    if (inputs.demandAvailable && !inputs.demand.isEmpty()) {
        rows << QStringList{QStringLiteral("Demanda na origem"),
                            QStringLiteral("%1 VA").arg(power(originDemandVA(inputs)))};
    }
    section.blocks << table({QStringLiteral("Item"), QStringLiteral("Quantidade")},
                            rows, {60, 40});
    return section;
}

// Itens de uma enumeração: "a, b e c".
QString joinedList(const QStringList &items)
{
    if (items.size() <= 1) return items.join(QString());
    return QStringList(items.mid(0, items.size() - 1)).join(QStringLiteral(", ")) +
           QStringLiteral(" e ") + items.last();
}

// Concorda com "categoria": monofásica, bifásica, trifásica.
QString categoryPhases(int phases)
{
    switch (phases) {
    case 1: return QStringLiteral("monofásica");
    case 2: return QStringLiteral("bifásica");
    case 3: return QStringLiteral("trifásica");
    default: return QStringLiteral("com %1 fases").arg(phases);
    }
}

// Categoria de atendimento e coordenação do padrão com os quadros que
// ele alimenta.
QList<MemorialBlock> entranceBlocks(const QString &utility,
                                    const MemorialInputs &inputs)
{
    QList<MemorialBlock> blocks;
    if (!inputs.entranceAvailable) return blocks;
    const ServiceEntranceAnalysis &entrance = inputs.entrance;
    blocks << subheading(QStringLiteral("Entrada de serviço"));

    if (!entrance.categoryFound) {
        QString text = QStringLiteral(
            "Nenhuma categoria da tabela %1 comporta a carga do projeto: %2 kVA "
            "de demanda e %3 kW instalados.")
            .arg(utility, number(entrance.demandKva),
                 number(entrance.installedPowerKw));
        text += entrance.alternativeFound
            ? QStringLiteral(" A primeira que comporta é a %1, %2, com mais fases "
                             "que o quadro de origem.")
                  .arg(entrance.alternative.name,
                       categoryPhases(entrance.alternative.phases))
            : QStringLiteral(" A forma de atendimento precisa ser definida com a "
                             "concessionária.");
        blocks << paragraph(text);
        return blocks;
    }

    const ServiceCategory &category = entrance.category;
    const QString load = category.installedLoadLimit
        ? QStringLiteral("o projeto tem %1 kW instalados e demanda %2 kVA")
              .arg(number(entrance.installedPowerKw), number(entrance.demandKva))
        : QStringLiteral("o projeto demanda %1 kVA").arg(number(entrance.demandKva));
    QStringList parts;
    parts << QStringLiteral("disjuntor de %1 A").arg(number(category.breakerAmps, 1));
    if (category.cableSquareMm > 0.0) {
        parts << QStringLiteral("ramal de entrada em cabo de %1 mm²")
                     .arg(number(category.cableSquareMm));
    }
    if (category.conduitNominalMm > 0.0) {
        parts << QStringLiteral("eletroduto DN %1").arg(number(category.conduitNominalMm, 0));
    }
    blocks << paragraph(QStringLiteral(
        "Pela tabela de categorias %1, o atendimento se enquadra na categoria "
        "%2, %3, que vai até %4 de %5; %6, ou %7 A em %8 V. O padrão de entrada "
        "leva %9.")
        .arg(utility, category.name, categoryPhases(category.phases),
             ServiceEntrance::limitText(category),
             category.installedLoadLimit ? QStringLiteral("carga instalada")
                                         : QStringLiteral("demanda"),
             load, number(entrance.demandCurrentAmps),
             QString::number(entrance.voltage), joinedList(parts)));
    if (inputs.entranceExampleTable) {
        blocks << paragraph(QStringLiteral(
            "A tabela de categorias usada é o exemplo do plugin, sem valor "
            "normativo: a categoria precisa ser conferida na norma de "
            "fornecimento da concessionária."));
    }

    if (entrance.boards.isEmpty()) return blocks;
    blocks << paragraph(QStringLiteral(
        "O disjuntor do padrão protege o alimentador de cada quadro ligado à "
        "entrada, por isso a capacidade desse cabo não pode ficar abaixo dele, "
        "e o disjuntor geral do quadro não deve passar dele. A tabela mostra a "
        "verificação de cada quadro."));
    QList<QStringList> rows;
    for (const EntranceBoardCheck &check : entrance.boards) {
        rows << QStringList{
            check.boardId,
            valueOrDash(check.mainBreakerAmps, 1),
            valueOrDash(check.feederSectionSquareMm),
            check.feederChecked ? number(check.feederAmpacityAmps, 1)
                                : QStringLiteral("—"),
            check.status};
    }
    blocks << table({QStringLiteral("Quadro"), QStringLiteral("Disjuntor geral (A)"),
                     QStringLiteral("Alimentador (mm²)"), QStringLiteral("Iz (A)"),
                     QStringLiteral("Situação")},
                    rows, {12, 16, 16, 12, 44});
    return blocks;
}

MemorialSection supply(const MemorialInfo &info, const MemorialInputs &inputs)
{
    MemorialSection section;
    section.title = QStringLiteral("Fornecimento de energia e aterramento");

    if (inputs.boards.isEmpty()) {
        section.blocks << paragraph(QStringLiteral(
            "O quadro de distribuição ainda não foi configurado; a forma de "
            "fornecimento fica pendente."));
    }
    const QString utility = info.utility.trimmed().isEmpty()
        ? QStringLiteral("da concessionária")
        : QStringLiteral("da concessionária (%1)").arg(info.utility.trimmed());
    for (const BoardConfig &board : orderedBoards(inputs.boards)) {
        if (!board.supplierId.trimmed().isEmpty()) continue;
        QString feeder = QStringLiteral(" As seções do alimentador ainda não foram definidas.");
        if (board.feederPhaseSquareMm > 0.0) {
            feeder = QStringLiteral(" O alimentador é composto por %1%2.")
                .arg(ElectricalModel::boardFeederDescription(board),
                     board.feederLengthMeters > 0.0
                         ? QStringLiteral(", com %1 m")
                               .arg(number(board.feederLengthMeters, 1))
                         : QString());
        }
        // Um único arg() com todos os valores: o nome da concessionária e
        // a descrição do quadro são texto livre e não podem ser
        // reinterpretados como marcadores %N por uma substituição seguinte.
        section.blocks << paragraph(QStringLiteral(
            "A instalação é alimentada pela rede de baixa tensão %1, em %2 V, "
            "com os condutores %3 chegando ao quadro %4 (%5).%6")
            .arg(utility,
                 QString::number(board.voltage),
                 ElectricalModel::boardConductorSet(board),
                 board.id,
                 textOrDash(board.description),
                 feeder));
    }

    section.blocks << entranceBlocks(utility, inputs);

    int withEarth = 0;
    for (const CircuitSummary &circuit : inputs.circuits) {
        if (circuit.configured && circuit.protectiveEarth) ++withEarth;
    }
    QString earth;
    if (!inputs.circuits.isEmpty()) {
        earth = withEarth == inputs.circuits.size()
            ? QStringLiteral(" O condutor de proteção (PE) acompanha todos os circuitos.")
            : QStringLiteral(" O condutor de proteção (PE) acompanha %1 de %2 circuitos.")
                  .arg(withEarth).arg(inputs.circuits.size());
    }
    const QString scheme = info.earthingScheme.trimmed();
    section.blocks << paragraph(QStringLiteral("Esquema de aterramento: %1.%2")
        .arg(scheme.isEmpty() ? QStringLiteral("a definir") : scheme, earth));
    return section;
}

MemorialSection roomLoads(const MemorialInputs &inputs)
{
    MemorialSection section;
    section.title = QStringLiteral("Previsão de cargas por ambiente");
    const RoomRequirementRules &rules = inputs.roomRules;
    section.blocks << paragraph(QStringLiteral(
        "A previsão mínima segue o item 9.5.2 da NBR 5410. Iluminação: ao menos "
        "um ponto por ambiente, com 100 VA para os primeiros %1 m² e mais 60 VA "
        "a cada %2 m² inteiros adicionais. Tomadas de uso geral: em cozinhas, "
        "copas e áreas de serviço, uma a cada %3 m de perímetro, com 600 VA nas "
        "três primeiras e 100 VA nas demais; em banheiros, uma de 600 VA junto "
        "ao lavatório; em varandas, uma; nos demais ambientes, uma a cada %4 m "
        "de perímetro, ou uma só quando a área não passa de %5 m², com 100 VA "
        "cada.")
        .arg(number(rules.lightingBaseAreaSquareMeters),
             number(rules.lightingAdditionalAreaSquareMeters),
             number(rules.serviceOutletSpacingMeters),
             number(rules.generalOutletSpacingMeters),
             number(rules.smallRoomAreaSquareMeters)));

    const RoomRequirementsAnalysis &analysis = inputs.rooms;
    if (analysis.results.isEmpty()) {
        section.blocks << paragraph(QStringLiteral(
            "Nenhum ponto tem ambiente atribuído; a previsão por ambiente não "
            "pôde ser conferida."));
        return section;
    }

    QList<QStringList> rows;
    for (const RoomRequirementResult &room : analysis.results) {
        const bool measured = room.configured;
        rows << QStringList{
            room.room,
            RoomRequirementsAnalyzer::categoryLabel(room.category),
            measured ? number(room.areaSquareMeters) : QStringLiteral("—"),
            measured ? number(room.perimeterMeters) : QStringLiteral("—"),
            measured ? QStringLiteral("%1 / %2").arg(room.installedLightingPoints)
                                                .arg(room.requiredLightingPoints)
                     : QString::number(room.installedLightingPoints),
            measured ? power(room.referenceLightingLoadVA) : QStringLiteral("—"),
            measured ? QStringLiteral("%1 / %2").arg(room.installedOutletPoints)
                                                .arg(room.requiredOutletPoints)
                     : QString::number(room.installedOutletPoints),
            measured ? power(room.referenceOutletLoadVA) : QStringLiteral("—"),
            room.status};
    }
    section.blocks << table(
        {QStringLiteral("Ambiente"), QStringLiteral("Tipo"),
         QStringLiteral("Área (m²)"), QStringLiteral("Perímetro (m)"),
         QStringLiteral("Pontos de luz / mínimo"),
         QStringLiteral("Carga de luz mínima (VA)"),
         QStringLiteral("Tomadas / mínimo"),
         QStringLiteral("Carga de TUG mínima (VA)"),
         QStringLiteral("Situação")},
        rows, {12, 13, 7, 10, 9, 10, 9, 10, 20});

    QString summary = QStringLiteral("%1 de %2 ambiente(s) medido(s) atendem aos mínimos.")
                          .arg(analysis.compliantRoomCount)
                          .arg(analysis.configuredRoomCount);
    if (analysis.missingLightingPoints > 0 || analysis.missingOutletPoints > 0) {
        summary += QStringLiteral(" Faltam %1 ponto(s) de iluminação e %2 tomada(s).")
                       .arg(analysis.missingLightingPoints)
                       .arg(analysis.missingOutletPoints);
    }
    section.blocks << paragraph(summary);
    return section;
}

MemorialSection boardsSection(const MemorialInputs &inputs)
{
    MemorialSection section;
    section.title = QStringLiteral("Quadros de distribuição");
    if (inputs.boards.isEmpty()) {
        section.blocks << paragraph(QStringLiteral("Nenhum quadro configurado."));
        return section;
    }

    const QList<BoardConfig> boards = orderedBoards(inputs.boards);
    QList<QStringList> rows;
    for (const BoardConfig &board : boards) {
        rows << QStringList{
            board.id,
            textOrDash(board.description),
            board.supplierId.trimmed().isEmpty() ? QStringLiteral("Origem")
                                                 : board.supplierId.trimmed(),
            QStringLiteral("%1 V · %2").arg(board.voltage)
                                       .arg(ElectricalModel::boardConductorSet(board)),
            valueOrDash(board.mainBreakerAmps, 1),
            board.feederPhaseSquareMm > 0.0
                ? ElectricalModel::boardFeederDescription(board)
                : QStringLiteral("A definir"),
            valueOrDash(board.feederLengthMeters, 1),
            board.hasRcd ? QStringLiteral("%1 A / %2 mA")
                               .arg(valueOrDash(board.rcdAmps, 1),
                                    number(board.rcdSensitivityMa, 0))
                         : QStringLiteral("Não"),
            yesNo(board.hasSpd)};
    }
    section.blocks << table(
        {QStringLiteral("Quadro"), QStringLiteral("Descrição"),
         QStringLiteral("Alimentado por"), QStringLiteral("Alimentação"),
         QStringLiteral("Disjuntor geral (A)"), QStringLiteral("Alimentador"),
         QStringLiteral("Extensão (m)"), QStringLiteral("DR"),
         QStringLiteral("DPS")},
        rows, {8, 14, 11, 12, 10, 19, 9, 10, 7});

    section.blocks << subheading(QStringLiteral("Demanda"));
    if (!inputs.demandAvailable) {
        section.blocks << paragraph(QStringLiteral(
            "A demanda não foi calculada: a tabela de disjuntores de Calcular "
            "demanda do quadro não pôde ser lida."));
        return section;
    }
    const DemandFactors &factors = inputs.demandFactors;
    section.blocks << paragraph(QStringLiteral(
        "A demanda aplica fatores de simultaneidade sobre a potência instalada, "
        "e a de cada quadro inclui a dos subquadros que ele alimenta%1. "
        "Fatores adotados:")
        .arg(inputs.demandMarginPercent > 0.0
                 ? QStringLiteral("; a corrente de projeto do disjuntor geral leva "
                                  "margem de %1 %").arg(number(inputs.demandMarginPercent))
                 : QString()));
    section.blocks << list({
        QStringLiteral("Iluminação: %1 %").arg(number(factors.lightingPercent)),
        QStringLiteral("Tomadas de uso geral: %1 %").arg(number(factors.generalOutletPercent)),
        QStringLiteral("Chuveiros: %1 %").arg(number(factors.showerPercent)),
        QStringLiteral("Ar-condicionado: %1 %").arg(number(factors.airConditioningPercent)),
        QStringLiteral("Motores: %1 %").arg(number(factors.motorPercent)),
        QStringLiteral("Demais equipamentos: %1 %").arg(number(factors.otherEquipmentPercent))});

    QMap<QString, BoardDemandResult> demandById;
    for (const BoardDemandResult &entry : inputs.demand) {
        demandById.insert(key(entry.boardId), entry);
    }
    QList<QStringList> demandRows;
    for (const BoardConfig &board : boards) {
        const auto entry = demandById.constFind(key(board.id));
        if (entry == demandById.constEnd()) continue;
        demandRows << QStringList{
            board.id,
            power(entry->own.installedApparentPowerVA),
            power(entry->own.demandedApparentPowerVA),
            power(entry->totalDemandedVA),
            valueOrDash(entry->requiredCurrentAmps),
            valueOrDash(entry->configuredMainBreakerAmps, 1),
            entry->suggestionAvailable ? number(entry->suggestedMainBreakerAmps, 1)
                                       : QStringLiteral("—"),
            entry->status};
    }
    section.blocks << table(
        {QStringLiteral("Quadro"), QStringLiteral("Instalada (VA)"),
         QStringLiteral("Demandada no quadro (VA)"),
         QStringLiteral("Demandada total (VA)"),
         QStringLiteral("IB (A)"),
         QStringLiteral("Disjuntor geral (A)"), QStringLiteral("Sugerido (A)"),
         QStringLiteral("Situação")},
        demandRows, {8, 10, 11, 11, 8, 10, 9, 33});
    return section;
}

MemorialSection loadSchedule(const MemorialInputs &inputs)
{
    MemorialSection section;
    section.title = QStringLiteral("Circuitos terminais");
    if (inputs.circuits.isEmpty()) {
        section.blocks << paragraph(QStringLiteral("Nenhum circuito cadastrado."));
        return section;
    }
    section.blocks << paragraph(QStringLiteral(
        "Quadro de cargas de cada quadro de distribuição. A corrente de projeto "
        "(IB) é a potência aparente dividida pela tensão do circuito, ou por √3 "
        "vezes a tensão nos circuitos trifásicos. A coluna de fases indica "
        "também as fases do quadro ocupadas pelo circuito."));

    QMap<QString, QList<CircuitSummary>> byBoard;
    for (const CircuitSummary &circuit : inputs.circuits) {
        byBoard[boardOf(inputs.boards, circuit.boardId)].append(circuit);
    }

    // Quadros configurados primeiro, na ordem da hierarquia; circuitos que
    // apontam para um quadro inexistente vêm depois, para não sumirem.
    QList<QPair<QString, BoardConfig>> groups;
    for (const BoardConfig &board : orderedBoards(inputs.boards)) {
        if (byBoard.contains(key(board.id))) groups << qMakePair(key(board.id), board);
    }
    for (auto it = byBoard.constBegin(); it != byBoard.constEnd(); ++it) {
        bool known = false;
        for (const auto &group : groups) known = known || group.first == it.key();
        if (known) continue;
        BoardConfig missing;
        missing.id = it.key();
        missing.description.clear();
        missing.phases = 1;
        groups << qMakePair(it.key(), missing);
    }

    for (const auto &group : groups) {
        const BoardConfig &board = group.second;
        QList<CircuitSummary> circuits = byBoard.value(group.first);
        std::sort(circuits.begin(), circuits.end(),
                  [](const CircuitSummary &left, const CircuitSummary &right) {
                      return naturalLess(left.id, right.id);
                  });

        if (board.id.isEmpty()) {
            section.blocks << subheading(QStringLiteral("Circuitos sem quadro configurado"));
        } else if (board.description.trimmed().isEmpty()) {
            section.blocks << subheading(QStringLiteral("Quadro %1").arg(board.id));
        } else {
            section.blocks << subheading(QStringLiteral("Quadro %1 — %2")
                                             .arg(board.id, board.description.trimmed()));
        }

        const PhaseBalanceResult balance =
            ElectricalModel::balancePhases(circuits, board.phases);
        QList<QStringList> rows;
        double totalVA = 0.0;
        for (const CircuitSummary &circuit : circuits) {
            const double apparent = ElectricalModel::apparentPowerVA(circuit);
            totalVA += apparent;
            // Número de fases e as fases do quadro que o circuito ocupa.
            const QString assigned = balance.circuitPhases.value(circuit.id);
            const QString phases = assigned.isEmpty() || circuit.phases <= 0
                ? phaseText(circuit.phases)
                : QStringLiteral("%1 (%2)").arg(phaseText(circuit.phases), assigned);
            rows << QStringList{
                circuit.id,
                textOrDash(circuit.description),
                power(apparent),
                circuit.voltage > 0 ? QString::number(circuit.voltage) : QStringLiteral("—"),
                phases,
                valueOrDash(ElectricalModel::designCurrentAmps(circuit)),
                valueOrDash(circuit.cableSquareMm),
                valueOrDash(circuit.breakerAmps, 1),
                circuit.configured ? ElectricalModel::conductorSet(circuit)
                                   : QStringLiteral("—")};
        }
        rows << QStringList{QStringLiteral("Total"), QString(), power(totalVA), QString(),
                            QString(), QString(), QString(), QString(), QString()};
        section.blocks << table(
            {QStringLiteral("Circuito"), QStringLiteral("Descrição"),
             QStringLiteral("Potência (VA)"), QStringLiteral("Tensão (V)"),
             QStringLiteral("Fases"), QStringLiteral("IB (A)"),
             QStringLiteral("Seção (mm²)"), QStringLiteral("Disjuntor (A)"),
             QStringLiteral("Condutores")},
            rows, {9, 28, 9, 8, 9, 8, 8, 10, 11});

        if (balance.phaseLoadsVA.size() > 1) {
            QStringList loads;
            double highest = 0.0;
            double lowest = -1.0;
            for (auto it = balance.phaseLoadsVA.constBegin();
                 it != balance.phaseLoadsVA.constEnd(); ++it) {
                loads << QStringLiteral("%1 = %2 VA").arg(it.key(), power(it.value()));
                highest = std::max(highest, it.value());
                lowest = lowest < 0.0 ? it.value() : std::min(lowest, it.value());
            }
            const double unbalance =
                highest > 0.0 ? (highest - lowest) / highest * 100.0 : 0.0;
            section.blocks << paragraph(
                QStringLiteral("Carga por fase: %1. Desequilíbrio de %2 %.")
                    .arg(loads.join(QStringLiteral("; ")), number(unbalance, 1)));
        }
    }
    return section;
}

MemorialSection sizingSection(const MemorialInputs &inputs)
{
    MemorialSection section;
    section.title = QStringLiteral("Dimensionamento dos condutores e das proteções");
    if (!inputs.sizingAvailable) {
        section.blocks << paragraph(QStringLiteral(
            "O dimensionamento não foi incluído: as tabelas de Dimensionar "
            "circuitos não puderam ser lidas."));
        return section;
    }
    section.blocks << paragraph(QStringLiteral(
        "Cada circuito é verificado pela seção mínima, pela capacidade de "
        "condução de corrente e pela queda de tensão (NBR 5410, 6.2.6, 6.2.5 e "
        "6.2.7). Seções mínimas: %1 mm² nos circuitos de iluminação e %2 mm² "
        "nos demais. A capacidade de condução (Iz) é corrigida pela temperatura "
        "ambiente de %3 °C e pelo fator de agrupamento dos circuitos que "
        "dividem o eletroduto, e o disjuntor deve atender a IB ≤ In ≤ Iz. A "
        "seção mínima da tabela é a menor que atende aos três critérios.")
        .arg(number(inputs.minimumLightingSectionSquareMm),
             number(inputs.minimumOtherSectionSquareMm),
             number(inputs.ambientCelsius, 1)));

    QList<QStringList> rows;
    int compliant = 0;
    for (const CircuitSizingResult &result : sortedByCircuit(inputs.sizing)) {
        if (result.currentConfigurationOk) ++compliant;
        rows << QStringList{
            result.circuit,
            result.calculated ? number(result.designCurrentAmps) : QStringLiteral("—"),
            QString::number(result.groupedCircuitCount),
            number(result.appliedCorrectionFactor),
            valueOrDash(result.configuredCorrectedAmpacityAmps, 1),
            valueOrDash(result.configuredCableSquareMm),
            result.suggestionAvailable ? number(result.suggestedCableSquareMm)
                                       : QStringLiteral("—"),
            valueOrDash(result.configuredBreakerAmps, 1),
            result.status};
    }
    section.blocks << table(
        {QStringLiteral("Circuito"), QStringLiteral("IB (A)"),
         QStringLiteral("Agrupados"), QStringLiteral("Fator"),
         QStringLiteral("Iz (A)"), QStringLiteral("Seção (mm²)"),
         QStringLiteral("Seção mínima (mm²)"), QStringLiteral("Disjuntor (A)"),
         QStringLiteral("Situação")},
        rows, {9, 7, 10, 7, 7, 8, 9, 10, 33});
    section.blocks << paragraph(
        QStringLiteral("%1 de %2 circuito(s) atendem aos critérios com o cadastro atual.")
            .arg(compliant).arg(inputs.sizing.size()));
    return section;
}

MemorialSection voltageDropSection(const MemorialInputs &inputs)
{
    MemorialSection section;
    section.title = QStringLiteral("Queda de tensão");
    if (!inputs.hasWiringPlan) {
        section.blocks << paragraph(QStringLiteral(
            "A queda de tensão depende dos percursos da fiação, que ainda não "
            "foi gerada na planta."));
        return section;
    }
    section.blocks << paragraph(QStringLiteral(
        "Calculada pelo método dos momentos: a corrente de cada trecho da "
        "fiação é multiplicada pelo seu comprimento, até a carga mais "
        "desfavorável. Resistividade de %1 Ω·mm²/m e reatância de %2 Ω/m. A "
        "queda no circuito é somada à dos alimentadores a montante, e o total "
        "é comparado ao limite de %3 % (NBR 5410, 6.2.7).")
        .arg(number(inputs.resistivityOhmSquareMmPerMeter, 5),
             number(inputs.reactanceOhmPerMeter, 5),
             number(inputs.voltageDropLimitPercent)));

    QList<QStringList> rows;
    const VoltageDropResult *worst = nullptr;
    int aboveLimit = 0;
    const QList<VoltageDropResult> results = sortedByCircuit(inputs.voltageDrop);
    for (const VoltageDropResult &result : results) {
        if (result.calculated) {
            if (!result.withinLimit) ++aboveLimit;
            if (!worst || result.totalDropPercent > worst->totalDropPercent) {
                worst = &result;
            }
        }
        rows << QStringList{
            result.circuit,
            textOrDash(result.boardId),
            result.calculated ? number(result.lengthMeters, 1) : QStringLiteral("—"),
            valueOrDash(result.currentAmps),
            valueOrDash(result.cableSquareMm),
            result.calculated ? number(result.voltageDropPercent) : QStringLiteral("—"),
            result.calculated ? number(result.feederDropPercent) : QStringLiteral("—"),
            result.calculated ? number(result.totalDropPercent) : QStringLiteral("—"),
            !result.calculated ? result.status
                : result.withinLimit ? QStringLiteral("Atende")
                                     : QStringLiteral("Acima do limite")};
    }
    section.blocks << table(
        {QStringLiteral("Circuito"), QStringLiteral("Quadro"),
         QStringLiteral("Percurso (m)"), QStringLiteral("IB (A)"),
         QStringLiteral("Seção (mm²)"), QStringLiteral("ΔU circuito (%)"),
         QStringLiteral("ΔU montante (%)"), QStringLiteral("ΔU total (%)"),
         QStringLiteral("Situação")},
        rows, {9, 8, 9, 7, 8, 9, 10, 8, 32});
    if (worst) {
        QString summary = QStringLiteral("Maior queda total: %1 % no circuito %2.")
                              .arg(number(worst->totalDropPercent), worst->circuit);
        if (aboveLimit > 0) {
            summary += QStringLiteral(" %1 circuito(s) acima do limite.").arg(aboveLimit);
        }
        section.blocks << paragraph(summary);
    }
    return section;
}

MemorialSection feedersSection(const MemorialInputs &inputs)
{
    MemorialSection section;
    section.title = QStringLiteral("Alimentadores");
    if (inputs.boards.isEmpty()) {
        section.blocks << paragraph(QStringLiteral("Nenhum quadro configurado."));
        return section;
    }
    if (!inputs.feedersAvailable) {
        section.blocks << paragraph(QStringLiteral(
            "Os alimentadores não foram verificados: as tabelas de Dimensionar "
            "alimentador não puderam ser lidas."));
        return section;
    }
    section.blocks << paragraph(QStringLiteral(
        "O alimentador de cada quadro é verificado pela demanda total que ele "
        "carrega, incluída a dos subquadros, com as seções cadastradas no "
        "quadro."));

    QMap<QString, FeederSizingResult> byId;
    for (const BoardFeederResult &entry : inputs.feeders) {
        byId.insert(key(entry.boardId), entry.sizing);
    }
    QList<QStringList> rows;
    for (const BoardConfig &board : orderedBoards(inputs.boards)) {
        const auto found = byId.constFind(key(board.id));
        if (found == byId.constEnd()) continue;
        const FeederSizingResult &sizing = found.value();
        rows << QStringList{
            board.id,
            valueOrDash(sizing.lengthMeters, 1),
            valueOrDash(sizing.requiredCurrentAmps),
            QStringLiteral("%1 / %2 / %3")
                .arg(valueOrDash(sizing.configuredPhaseSectionSquareMm),
                     valueOrDash(sizing.configuredNeutralSectionSquareMm),
                     valueOrDash(sizing.configuredProtectiveEarthSectionSquareMm)),
            valueOrDash(sizing.configuredBreakerAmps, 1),
            valueOrDash(sizing.configuredCorrectedAmpacityAmps, 1),
            sizing.calculationComplete ? number(sizing.configuredVoltageDropPercent)
                                       : QStringLiteral("—"),
            sizing.status};
    }
    section.blocks << table(
        {QStringLiteral("Quadro"), QStringLiteral("Extensão (m)"),
         QStringLiteral("IB (A)"),
         QStringLiteral("Fase / neutro / PE (mm²)"),
         QStringLiteral("Disjuntor (A)"), QStringLiteral("Iz (A)"),
         QStringLiteral("ΔU (%)"), QStringLiteral("Situação")},
        rows, {9, 9, 8, 14, 10, 8, 7, 35});
    return section;
}

MemorialSection protectionSection(const MemorialInputs &inputs)
{
    MemorialSection section;
    section.title = QStringLiteral("Proteção diferencial-residual e contra surtos");
    const ProtectionRules &rules = inputs.protectionRules;
    const ProtectionAnalysis &analysis = inputs.protection;

    QStringList places;
    for (const QString &category : rules.rcdRoomCategories) {
        places << RoomRequirementsAnalyzer::categoryLabel(category).toLower();
    }
    for (const QString &variant : rules.rcdSymbolVariants) {
        places << (variant == QStringLiteral("EQUIP_CHUVEIRO")
                       ? QStringLiteral("chuveiros elétricos")
                       : variant);
    }
    section.blocks << paragraph(QStringLiteral(
        "Recebem proteção diferencial-residual de alta sensibilidade, com "
        "corrente diferencial-residual nominal de no máximo %1 mA, os circuitos "
        "que atendem: %2 (NBR 5410, 5.1.3.2.2).")
        .arg(number(rules.maximumSensitivityMa, 0),
             places.isEmpty() ? QStringLiteral("nenhuma categoria informada")
                              : places.join(QStringLiteral("; "))));
    if (inputs.boards.isEmpty()) {
        section.blocks << paragraph(QStringLiteral(
            "O quadro de distribuição ainda não foi configurado; a proteção "
            "diferencial e contra surtos não pôde ser verificada."));
        return section;
    }

    if (!analysis.boards.isEmpty()) {
        QList<QStringList> rows;
        for (const BoardProtectionResult &board : analysis.boards) {
            rows << QStringList{
                board.boardId,
                board.hasRcd ? QStringLiteral("%1 A / %2 mA")
                                   .arg(valueOrDash(board.rcdAmps, 1),
                                        number(board.sensitivityMa, 0))
                             : QStringLiteral("Não"),
                QString::number(board.circuitsRequiringRcd),
                QString::number(board.circuitsUncovered),
                yesNo(board.spdPresent),
                board.status};
        }
        section.blocks << table(
            {QStringLiteral("Quadro"), QStringLiteral("DR"),
             QStringLiteral("Circuitos que exigem DR"),
             QStringLiteral("Sem cobertura"), QStringLiteral("DPS"),
             QStringLiteral("Situação")},
            rows, {9, 15, 12, 11, 7, 46});
    }

    QList<QStringList> required;
    for (const CircuitProtectionResult &circuit : sortedByCircuit(analysis.circuits)) {
        if (!circuit.requiresRcd) continue;
        required << QStringList{circuit.circuit, textOrDash(circuit.description),
                                circuit.reasons.join(QStringLiteral("; ")),
                                circuit.status};
    }
    if (!required.isEmpty()) {
        section.blocks << table(
            {QStringLiteral("Circuito"), QStringLiteral("Descrição"),
             QStringLiteral("Motivo"), QStringLiteral("Situação")},
            required, {10, 25, 40, 25});
    }

    QString surge;
    if (analysis.spdRequired && analysis.spdPresent) {
        surge = QStringLiteral("A alimentação informada exige DPS, previsto no quadro.");
    } else if (analysis.spdRequired) {
        surge = QStringLiteral("A alimentação informada exige DPS, e o quadro está sem.");
    } else if (analysis.spdPresent) {
        surge = QStringLiteral("O quadro tem DPS, embora a alimentação informada não o exija.");
    } else {
        surge = QStringLiteral("A alimentação informada não exige DPS.");
    }
    section.blocks << paragraph(surge + QStringLiteral(
        " O tipo do DR e a classe, a corrente de descarga e o nível de proteção "
        "do DPS devem ser especificados pelo responsável técnico."));
    return section;
}

MemorialSection shortCircuitSection(const MemorialInputs &inputs)
{
    MemorialSection section;
    section.title = QStringLiteral("Curto-circuito e seletividade");
    const ShortCircuitAnalysis &analysis = inputs.shortCircuit;
    const ShortCircuitRules &rules = inputs.shortCircuitRules;
    if (inputs.boards.isEmpty()) {
        section.blocks << paragraph(QStringLiteral(
            "Não calculado: o quadro de distribuição ainda não foi configurado."));
        return section;
    }
    if (!analysis.boardCalculated) {
        section.blocks << paragraph(QStringLiteral(
            "Não calculado: informe a corrente de curto-circuito presumida na "
            "origem em Analisar curto-circuito."));
        return section;
    }
    section.blocks << paragraph(QStringLiteral(
        "Corrente de curto-circuito presumida na origem: %1 kA, informada para "
        "o ponto de entrega. Os valores em cada quadro e no fim de cada "
        "circuito seguem o método das impedâncias. Capacidade de interrupção "
        "adotada para os disjuntores: %2 kA; atuação magnética a %3 vezes a "
        "corrente nominal; solicitação térmica verificada por S ≥ I·√t / k, "
        "com t = %4 s e k = %5.")
        .arg(number(analysis.originKiloamps),
             number(rules.breakingCapacityKiloamps),
             number(rules.magneticTripMultiple, 1),
             number(rules.clearingTimeSeconds, 3),
             number(rules.thermalConstantK, 0)));

    QList<QStringList> boardRows;
    for (const BoardShortCircuitResult &board : analysis.boards) {
        boardRows << QStringList{
            board.boardId,
            board.calculated ? number(board.kiloamps) : QStringLiteral("—"),
            board.calculated ? (board.breakingCapacityOk ? QStringLiteral("Atende")
                                                         : QStringLiteral("Insuficiente"))
                             : QStringLiteral("—"),
            valueOrDash(board.thermalMinimumSquareMm),
            board.status};
    }
    if (!boardRows.isEmpty()) {
        section.blocks << table(
            {QStringLiteral("Quadro"), QStringLiteral("Icc (kA)"),
             QStringLiteral("Capacidade de interrupção"),
             QStringLiteral("Seção térmica mínima do alimentador (mm²)"),
             QStringLiteral("Situação")},
            boardRows, {12, 12, 18, 22, 36});
    }

    QList<QStringList> rows;
    for (const CircuitShortCircuitResult &circuit : sortedByCircuit(analysis.circuits)) {
        const bool calculated = circuit.calculated;
        rows << QStringList{
            circuit.circuit,
            calculated ? number(circuit.maximumKiloamps) : QStringLiteral("—"),
            calculated ? number(circuit.minimumKiloamps) : QStringLiteral("—"),
            calculated ? yesNo(circuit.tripsOnFault) : QStringLiteral("—"),
            calculated ? circuit.selectivityStatus : QStringLiteral("—"),
            calculated ? circuit.thermalStatus : QStringLiteral("—"),
            circuit.status};
    }
    if (!rows.isEmpty()) {
        section.blocks << table(
            {QStringLiteral("Circuito"), QStringLiteral("Icc máximo (kA)"),
             QStringLiteral("Icc mínimo (kA)"),
             QStringLiteral("Atua na falta remota"), QStringLiteral("Seletividade"),
             QStringLiteral("Solicitação térmica"), QStringLiteral("Situação")},
            rows, {9, 9, 9, 9, 22, 22, 20});
    }
    section.blocks << paragraph(QStringLiteral(
        "Método simplificado: não considera a contribuição de motores, a "
        "assimetria inicial nem a impedância de arco, e a seletividade "
        "verificada é apenas amperimétrica."));
    return section;
}

MemorialSection conductorsSection(const MemorialInfo &info)
{
    MemorialSection section;
    section.title = QStringLiteral("Condutores");
    const QString specification = info.conductorSpecification.trimmed();
    section.blocks << paragraph(specification.isEmpty()
        ? QStringLiteral("Especificação dos condutores a definir.")
        : QStringLiteral("Condutores de %1.").arg(specification));
    section.blocks << paragraph(QStringLiteral(
        "Identificação por cores, conforme 6.1.5.3 da NBR 5410: neutro em "
        "azul-claro; condutor de proteção em verde-amarelo ou verde; fases e "
        "retornos em cores diferentes dessas."));
    section.blocks << paragraph(QStringLiteral(
        "Os condutores formam trechos contínuos entre caixas, sem emendas nem "
        "derivações no interior dos eletrodutos. As seções de cada circuito "
        "estão no quadro de cargas."));
    return section;
}

MemorialSection conduitsSection(const MemorialInfo &info,
                                const MemorialInputs &inputs)
{
    MemorialSection section;
    section.title = QStringLiteral("Eletrodutos e caixas");
    const QString specification = info.conduitSpecification.trimmed();
    section.blocks << paragraph(specification.isEmpty()
        ? QStringLiteral("Especificação dos eletrodutos a definir.")
        : QStringLiteral("Eletrodutos de %1.").arg(specification));

    if (!inputs.hasWiringPlan) {
        section.blocks << paragraph(QStringLiteral(
            "Os diâmetros dependem dos percursos da fiação, que ainda não foi "
            "gerada na planta."));
    } else if (!inputs.conduitsAvailable) {
        section.blocks << paragraph(QStringLiteral(
            "Os diâmetros não foram verificados: as tabelas de Dimensionar "
            "eletrodutos não puderam ser lidas."));
    } else {
        section.blocks << paragraph(QStringLiteral(
            "Diâmetros definidos para que os condutores ocupem no máximo %1 % "
            "da seção interna (NBR 5410, 6.2.11.1.6), somando os circuitos que "
            "dividem o mesmo trecho.")
            .arg(number(inputs.conduitFillLimitPercent)));

        QMap<double, int> byDiameter;
        int pending = 0;
        int aboveLimit = 0;
        const ConduitSizingResult *fullest = nullptr;
        for (const ConduitSizingResult &result : inputs.conduits) {
            if (!result.calculated || result.nominalConduitDiameterMm <= 0.0) {
                ++pending;
                continue;
            }
            byDiameter[result.nominalConduitDiameterMm] += 1;
            if (!result.withinLimit) ++aboveLimit;
            if (!fullest || result.fillPercent > fullest->fillPercent) fullest = &result;
        }
        QList<QStringList> rows;
        for (auto it = byDiameter.constBegin(); it != byDiameter.constEnd(); ++it) {
            rows << QStringList{QStringLiteral("DN %1").arg(number(it.key(), 0)),
                                QString::number(it.value())};
        }
        if (pending > 0) {
            rows << QStringList{QStringLiteral("A definir"), QString::number(pending)};
        }
        if (!rows.isEmpty()) {
            section.blocks << table(
                {QStringLiteral("Diâmetro nominal"),
                 QStringLiteral("Trechos")},
                rows, {50, 50});
        }
        if (fullest) {
            QString summary = QStringLiteral("Maior ocupação: %1 %, no trecho %2 → %3.")
                .arg(number(fullest->fillPercent, 1),
                     textOrDash(fullest->fromLabel), textOrDash(fullest->toLabel));
            if (aboveLimit > 0) {
                summary += QStringLiteral(" %1 trecho(s) acima do limite.").arg(aboveLimit);
            }
            section.blocks << paragraph(summary);
        }
    }

    int boxes = 0;
    for (const ElectricalPoint &point : inputs.points) {
        if (point.type == QStringLiteral("CX")) ++boxes;
    }
    if (boxes > 0) {
        section.blocks << paragraph(
            QStringLiteral("Caixas de passagem lançadas na planta: %1.").arg(boxes));
    }
    return section;
}

MemorialSection materialsSection(const MemorialInputs &inputs)
{
    MemorialSection section;
    section.title = QStringLiteral("Relação de materiais");

    // A lista do plugin separa os itens por circuito e ambiente; aqui eles
    // são somados, como numa relação de compra.
    struct Line {
        QString category;
        QString description;
        QString specification;
        QString unit;
        double quantity {0.0};
    };
    QMap<QString, Line> lines;
    for (const MaterialItem &item : inputs.materials.items) {
        const QString id = QStringList{item.category, item.description,
                                       item.specification, item.unit}
                               .join(QChar(0x1f));
        Line &line = lines[id];
        line.category = item.category;
        line.description = item.description;
        line.specification = item.specification;
        line.unit = item.unit;
        line.quantity += item.quantity;
    }

    QString basis = QStringLiteral(
        "Quantidades estimadas a partir dos pontos da planta e dos percursos "
        "da fiação");
    if (inputs.materialReservePercent > 0.0) {
        basis += QStringLiteral(", com reserva de %1 % para cortes e sobras nos "
                                "condutores e eletrodutos")
                     .arg(number(inputs.materialReservePercent, 1));
    }
    basis += QStringLiteral(".");
    if (!inputs.hasWiringPlan) {
        basis += QStringLiteral(" Sem a fiação na planta, os comprimentos de "
                                "condutores e eletrodutos não estão incluídos.");
    }
    section.blocks << paragraph(basis);

    if (lines.isEmpty()) {
        section.blocks << paragraph(QStringLiteral("Nenhum material foi estimado."));
        return section;
    }
    QList<QStringList> rows;
    int index = 1;
    for (const Line &line : lines) {
        const bool continuous = line.unit.startsWith(QLatin1Char('m'));
        rows << QStringList{QString::number(index++), line.category, line.description,
                            textOrDash(line.specification), line.unit,
                            continuous ? number(line.quantity, 1)
                                       : number(line.quantity, 0)};
    }
    section.blocks << table(
        {QStringLiteral("Item"), QStringLiteral("Grupo"), QStringLiteral("Descrição"),
         QStringLiteral("Especificação"), QStringLiteral("Unidade"),
         QStringLiteral("Quantidade")},
        rows, {6, 14, 30, 26, 10, 14});
    return section;
}

// A mesma mensagem repetida em vários circuitos vira uma linha só, com a
// lista dos circuitos. Sem isso, um critério rigoroso aplicado a todo o
// quadro enterra as demais pendências.
class CircuitIssues
{
public:
    void add(const QString &circuit, const QString &message)
    {
        for (auto &entry : m_entries) {
            if (entry.first != message) continue;
            if (!entry.second.contains(circuit)) entry.second << circuit;
            return;
        }
        m_entries.append(qMakePair(message, QStringList{circuit}));
    }

    QStringList lines() const
    {
        QStringList result;
        for (const auto &entry : m_entries) {
            result << (entry.second.size() == 1
                ? QStringLiteral("Circuito %1: %2").arg(entry.second.first(), entry.first)
                : QStringLiteral("Circuitos %1: %2")
                      .arg(entry.second.join(QStringLiteral(", ")), entry.first));
        }
        return result;
    }

private:
    QList<QPair<QString, QStringList>> m_entries;
};

QStringList pendingItems(const MemorialInputs &inputs)
{
    QStringList items;
    for (const ProjectIssue &issue : inputs.validation.issues) {
        if (issue.severity == ProjectIssueSeverity::Information) continue;
        QString location = issue.circuit;
        if (!issue.group.isEmpty()) {
            location += location.isEmpty() ? issue.group
                                            : QStringLiteral("/%1").arg(issue.group);
        }
        items << (location.isEmpty()
            ? QStringLiteral("%1: %2").arg(ProjectValidator::severityLabel(issue.severity),
                                           issue.message)
            : QStringLiteral("%1 — %2: %3").arg(ProjectValidator::severityLabel(issue.severity),
                                                location, issue.message));
    }
    items << inputs.skippedAnalyses;

    for (const RoomRequirementResult &room : inputs.rooms.results) {
        if (room.configured && room.meetsRequirements) continue;
        items << QStringLiteral("Ambiente %1: %2").arg(room.room, room.status);
    }
    for (const BoardDemandResult &board : inputs.demand) {
        if (board.mainBreakerOk) continue;
        items << QStringLiteral("Quadro %1: %2").arg(board.boardId, board.status);
    }
    if (inputs.feedersAvailable) {
        for (const BoardFeederResult &feeder : inputs.feeders) {
            if (feeder.sizing.currentConfigurationOk) continue;
            items << QStringLiteral("Alimentador do quadro %1: %2")
                         .arg(feeder.boardId, feeder.sizing.status);
        }
    }
    if (inputs.entranceAvailable) {
        if (inputs.entranceExampleTable) {
            items << QStringLiteral(
                "Entrada de serviço: a tabela de categorias é o exemplo do plugin; "
                "troque pela da concessionária em Dimensionar entrada de serviço.");
        }
        for (const QString &issue : inputs.entrance.issues) {
            items << QStringLiteral("Entrada de serviço: %1").arg(issue);
        }
    }
    if (inputs.sizingAvailable) {
        CircuitIssues sizing;
        for (const CircuitSizingResult &result : sortedByCircuit(inputs.sizing)) {
            if (!result.currentConfigurationOk) sizing.add(result.circuit, result.status);
        }
        items << sizing.lines();
    }
    for (const VoltageDropResult &result : sortedByCircuit(inputs.voltageDrop)) {
        if (!result.calculated || result.withinLimit) continue;
        items << QStringLiteral("Circuito %1: queda total de %2 %, acima do limite de %3 %")
                     .arg(result.circuit, number(result.totalDropPercent),
                          number(inputs.voltageDropLimitPercent));
    }
    CircuitIssues protection;
    for (const CircuitProtectionResult &circuit : sortedByCircuit(inputs.protection.circuits)) {
        if (circuit.requiresRcd && !circuit.covered) {
            protection.add(circuit.circuit, circuit.status);
        }
    }
    items << protection.lines();
    for (const BoardProtectionResult &board : inputs.protection.boards) {
        if (!board.hasRcd || board.circuitsRequiringRcd == 0) continue;
        if (board.sensitivityOk && board.ratingOk) continue;
        items << QStringLiteral("Quadro %1: %2").arg(board.boardId, board.status);
    }
    if (inputs.protection.spdRequired && !inputs.protection.spdPresent) {
        items << QStringLiteral("A alimentação informada exige DPS e o quadro está sem.");
    }
    if (inputs.shortCircuit.boardCalculated) {
        for (const BoardShortCircuitResult &board : inputs.shortCircuit.boards) {
            if (!board.calculated) continue;
            const bool thermalChecked = board.feederSectionSquareMm > 0.0 &&
                                        board.thermalMinimumSquareMm > 0.0;
            if (board.breakingCapacityOk && (!thermalChecked || board.thermalOk)) continue;
            items << QStringLiteral("Quadro %1: %2").arg(board.boardId, board.status);
        }
        CircuitIssues faults;
        for (const CircuitShortCircuitResult &circuit :
             sortedByCircuit(inputs.shortCircuit.circuits)) {
            if (!circuit.calculated) continue;
            if (!circuit.breakingCapacityOk || !circuit.tripsOnFault) {
                faults.add(circuit.circuit, circuit.status);
            }
            if (circuit.breakerAmps > 0.0 && circuit.upstreamBreakerAmps > 0.0 &&
                !circuit.selective) {
                faults.add(circuit.circuit, circuit.selectivityStatus);
            }
            if (circuit.thermalMinimumSectionSquareMm > 0.0 && !circuit.thermalOk) {
                faults.add(circuit.circuit, circuit.thermalStatus);
            }
        }
        items << faults.lines();
    }
    return items;
}

MemorialSection pendingSection(const QStringList &items)
{
    MemorialSection section;
    section.title = QStringLiteral("Pendências");
    if (items.isEmpty()) {
        section.blocks << paragraph(QStringLiteral(
            "Nenhuma pendência encontrada pelas verificações do plugin."));
        return section;
    }
    section.blocks << paragraph(QStringLiteral(
        "Itens a resolver antes da entrega, apontados pelas verificações do "
        "plugin:"));
    section.blocks << list(items);
    return section;
}

MemorialSection closing(const MemorialInfo &info)
{
    MemorialSection section;
    section.title = QStringLiteral("Responsabilidade técnica");
    section.blocks << paragraph(QStringLiteral(
        "Os cálculos deste memorial foram feitos pelo ElectriCAD Libre com os "
        "dados do desenho e os parâmetros informados pelo projetista. Cabe ao "
        "responsável técnico conferi-los, completar a especificação e responder "
        "pela conformidade da instalação."));

    QStringList signature;
    signature << QStringLiteral("______________________________________");
    signature << textOrDash(info.responsible);
    if (!info.registration.trimmed().isEmpty()) {
        signature << QStringLiteral("Registro profissional: %1").arg(info.registration.trimmed());
    }
    if (!info.date.trimmed().isEmpty()) signature << info.date.trimmed();
    section.blocks << paragraph(signature.join(QLatin1Char('\n')));
    return section;
}

QString escape(const QString &text)
{
    return text.toHtmlEscaped().replace(QLatin1Char('\n'), QStringLiteral("<br>"));
}

bool numericCell(const QString &text)
{
    static const QRegularExpression pattern(
        QStringLiteral("^[-+]?[0-9][0-9.,]*(?:[ \\x{00A0}]?%)?$"));
    return pattern.match(text.trimmed()).hasMatch();
}

} // namespace

MemorialDocument Memorial::build(const MemorialInfo &info,
                                 const MemorialInputs &inputs)
{
    MemorialDocument document;
    document.title = QStringLiteral("Memorial descritivo");
    document.subtitle = info.project.trimmed().isEmpty()
        ? QStringLiteral("Instalações elétricas de baixa tensão")
        : QStringLiteral("Instalações elétricas de baixa tensão — %1")
              .arg(info.project.trimmed());

    document.sections << identification(info)
                      << purpose(info)
                      << standards(info)
                      << overview(inputs)
                      << supply(info, inputs)
                      << roomLoads(inputs)
                      << boardsSection(inputs)
                      << loadSchedule(inputs)
                      << sizingSection(inputs)
                      << voltageDropSection(inputs)
                      << feedersSection(inputs)
                      << protectionSection(inputs)
                      << shortCircuitSection(inputs)
                      << conductorsSection(info)
                      << conduitsSection(info, inputs)
                      << materialsSection(inputs);

    const QStringList pending = pendingItems(inputs);
    document.pendingCount = pending.size();
    document.sections << pendingSection(pending);

    if (!info.notes.trimmed().isEmpty()) {
        MemorialSection notes;
        notes.title = QStringLiteral("Observações");
        for (const QString &line : info.notes.split(QLatin1Char('\n'))) {
            if (!line.trimmed().isEmpty()) notes.blocks << paragraph(line.trimmed());
        }
        document.sections << notes;
    }
    document.sections << closing(info);
    return document;
}

bool Memorial::alignsRight(const MemorialTable &table, const QString &cell)
{
    return table.alignNumbers && numericCell(cell);
}

QString Memorial::toHtml(const MemorialDocument &document)
{
    QString html = QStringLiteral(
        "<!DOCTYPE html>\n<html lang=\"pt-BR\"><head><meta charset=\"utf-8\">"
        "<title>%1</title><style>"
        "body { font-family: Arial, Helvetica, sans-serif; font-size: 10pt;"
        " color: #1b2a33; max-width: 190mm; margin: 12mm auto; }"
        "h1 { font-size: 18pt; margin-bottom: 2pt; }"
        "h2 { font-size: 13pt; margin-top: 16pt; color: #0b4f6c; }"
        "h3 { font-size: 11pt; margin-top: 10pt; }"
        "p.subtitle { font-size: 11pt; color: #4a5a64; margin-top: 0; }"
        "table { border-collapse: collapse; margin: 4pt 0 8pt 0; }"
        "th, td { border: 1px solid #9aa9b3; padding: 3pt 5pt; vertical-align: top;"
        " font-size: 9pt; }"
        "th { background-color: #e6edf2; text-align: left; font-size: 8pt; }"
        "@media print { body { margin: 0; max-width: none; } }"
        "</style></head><body>\n")
        .arg(document.title.toHtmlEscaped());
    html += QStringLiteral("<h1>%1</h1>\n").arg(escape(document.title));
    if (!document.subtitle.isEmpty()) {
        html += QStringLiteral("<p class=\"subtitle\">%1</p>\n")
                    .arg(escape(document.subtitle));
    }

    int sectionNumber = 1;
    for (const MemorialSection &section : document.sections) {
        html += QStringLiteral("<h2>%1. %2</h2>\n")
                    .arg(sectionNumber++)
                    .arg(escape(section.title));
        for (const MemorialBlock &block : section.blocks) {
            switch (block.kind) {
            case MemorialBlock::Kind::Paragraph:
                html += QStringLiteral("<p>%1</p>\n").arg(escape(block.text));
                break;
            case MemorialBlock::Kind::Subheading:
                html += QStringLiteral("<h3>%1</h3>\n").arg(escape(block.text));
                break;
            case MemorialBlock::Kind::List:
                html += QStringLiteral("<ul>\n");
                for (const QString &item : block.items) {
                    html += QStringLiteral("<li>%1</li>\n").arg(escape(item));
                }
                html += QStringLiteral("</ul>\n");
                break;
            case MemorialBlock::Kind::Table: {
                const MemorialTable &data = block.table;
                html += QStringLiteral(
                    "<table border=\"1\" cellspacing=\"0\" cellpadding=\"4\" "
                    "width=\"100%\">\n<thead><tr>");
                for (int column = 0; column < data.header.size(); ++column) {
                    const QString width = column < data.widths.size()
                        ? QStringLiteral(" width=\"%1%\"").arg(data.widths.at(column))
                        : QString();
                    html += QStringLiteral("<th align=\"left\"%1>%2</th>")
                                .arg(width, escape(data.header.at(column)));
                }
                html += QStringLiteral("</tr></thead>\n<tbody>\n");
                for (const QStringList &row : data.rows) {
                    html += QStringLiteral("<tr>");
                    for (const QString &cell : row) {
                        html += alignsRight(data, cell)
                            ? QStringLiteral("<td align=\"right\">%1</td>").arg(escape(cell))
                            : QStringLiteral("<td>%1</td>").arg(escape(cell));
                    }
                    html += QStringLiteral("</tr>\n");
                }
                html += QStringLiteral("</tbody></table>\n");
                break;
            }
            }
        }
    }
    html += QStringLiteral("</body></html>\n");
    return html;
}

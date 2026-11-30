#ifndef SERVICE_ENTRANCE_H
#define SERVICE_ENTRANCE_H

#include "circuit_sizing.h"
#include "demand_analyzer.h"
#include "electrical_model.h"

#include <QList>
#include <QString>
#include <QStringList>

// Entrada de serviço: a categoria de atendimento da concessionária e o
// padrão que ela pede. As categorias mudam de uma concessionária para
// outra, por isso vêm de uma tabela informada pelo projetista.

// Uma linha da tabela da concessionária.
struct ServiceCategory {
    QString name;
    int phases {0};
    double limit {0.0};
    // O limite é de carga instalada, em kW. Desligado, é de demanda, em kVA.
    bool installedLoadLimit {false};
    double breakerAmps {0.0};
    // Cabo do ramal de entrada e eletroduto do padrão; zero quando a
    // tabela não informa.
    double cableSquareMm {0.0};
    double conduitNominalMm {0.0};
};

// Quadro alimentado direto pela entrada. O alimentador dele sai do
// disjuntor do padrão, que é quem protege esse cabo.
struct EntranceBoardCheck {
    QString boardId;
    double mainBreakerAmps {0.0};
    // Geral do quadro até o disjuntor da entrada. Sem geral informado,
    // fica sem verificar.
    bool breakerChecked {false};
    bool breakerOk {false};
    double feederSectionSquareMm {0.0};
    // Capacidade do alimentador já com o fator de correção.
    double feederAmpacityAmps {0.0};
    bool feederChecked {false};
    bool feederOk {false};
    // Menor seção da tabela de capacidade que o disjuntor da entrada
    // protege; zero quando nenhuma basta.
    double minimumFeederSectionSquareMm {0.0};
    QString status;
};

struct ServiceEntranceAnalysis {
    // Potência ativa de todos os pontos, para o limite em kW.
    double installedPowerKw {0.0};
    // Demanda dos quadros de origem, já com a dos subquadros.
    double demandKva {0.0};
    double demandCurrentAmps {0.0};
    int supplyPhases {0};
    int voltage {0};
    // Falso quando há circuito com carga ainda sem configuração: a demanda
    // fica menor do que será.
    bool demandComplete {true};
    bool categoryFound {false};
    ServiceCategory category;
    // Sem categoria com as fases do quadro, a primeira com mais fases que
    // comporta a carga.
    bool alternativeFound {false};
    ServiceCategory alternative;
    QList<EntranceBoardCheck> boards;
    QStringList issues;
    bool ok {false};
    QString status;
};

namespace ServiceEntrance {

// Tabela de exemplo, sem valor normativo, marcada para ser trocada.
QString defaultCategoryTable();

// Uma categoria por linha: nome; fases; limite; disjuntor; cabo; eletroduto.
// O limite leva kVA (demanda) ou kW (carga instalada); sem unidade vale
// kVA. Cabo e eletroduto podem ficar vazios. Linhas com # são comentário.
// A primeira linha que não pôde ser lida volta em invalidLine.
QList<ServiceCategory> parseCategories(const QString &text,
                                       bool *ok = nullptr,
                                       QString *invalidLine = nullptr);

// Se a tabela ainda é o exemplo do plugin: um comentário começando por
// EXEMPLO, como o da tabela de exemplo.
bool isExampleTable(const QString &text);

// A categoria é a primeira, na ordem da tabela, com as fases do quadro de
// origem e um limite que comporta a carga no critério dela. A capacidade
// do alimentador usa a mesma tabela e o mesmo fator do dimensionamento do
// alimentador; sem tabela, ele fica sem verificar.
ServiceEntranceAnalysis analyze(const QList<CircuitSummary> &circuits,
                                const QList<BoardConfig> &boards,
                                const QList<BoardDemandResult> &demand,
                                const QList<ServiceCategory> &categories,
                                const QList<AmpacityOption> &feederAmpacities,
                                double feederCorrectionFactor);

// Limite com a unidade do critério: "23 kVA" ou "12 kW".
QString limitText(const ServiceCategory &category);

QString buildCsv(const ServiceEntranceAnalysis &analysis,
                 const QList<ServiceCategory> &categories,
                 const QString &utility,
                 bool exampleTable);

} // namespace ServiceEntrance

#endif // SERVICE_ENTRANCE_H

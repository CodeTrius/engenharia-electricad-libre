#ifndef MEMORIAL_H
#define MEMORIAL_H

#include "circuit_sizing.h"
#include "conduit_sizing.h"
#include "demand_analyzer.h"
#include "electrical_model.h"
#include "feeder_sizing.h"
#include "material_estimator.h"
#include "project_validator.h"
#include "protection_devices.h"
#include "room_requirements.h"
#include "service_entrance.h"
#include "short_circuit.h"
#include "voltage_drop.h"

#include <QList>
#include <QString>
#include <QStringList>

// Memorial descritivo do projeto.
//
// O documento resume o que está gravado no desenho e o resultado das
// análises, calculadas com os últimos parâmetros informados em cada uma.
// Nada é presumido: o que o projeto ainda não define aparece como
// pendência, nunca como um valor inventado.

// Identificação da obra e especificações que o desenho não guarda.
struct MemorialInfo {
    QString project;
    QString client;
    QString address;
    QString responsible;
    QString registration;   // CREA ou CAU do responsável técnico
    QString date;
    QString utility;        // concessionária
    QString earthingScheme;
    QString conductorSpecification;
    QString conduitSpecification;
    QString notes;
};

// Dados do projeto e resultados das análises. Cada análise que não pôde
// ser feita fica marcada como indisponível e vira pendência no documento.
struct MemorialInputs {
    QList<ElectricalPoint> points;
    QList<CircuitSummary> circuits;
    QList<BoardConfig> boards;
    bool hasWiringPlan {false};

    RoomRequirementsAnalysis rooms;
    RoomRequirementRules roomRules;

    QList<BoardDemandResult> demand;
    DemandFactors demandFactors;
    double demandMarginPercent {0.0};
    bool demandAvailable {false};

    QList<BoardFeederResult> feeders;
    bool feedersAvailable {false};

    ServiceEntranceAnalysis entrance;
    bool entranceAvailable {false};
    // A tabela de categorias ainda é o exemplo do plugin, não a da
    // concessionária.
    bool entranceExampleTable {false};

    QList<CircuitSizingResult> sizing;
    bool sizingAvailable {false};
    double ambientCelsius {30.0};
    double minimumLightingSectionSquareMm {1.5};
    double minimumOtherSectionSquareMm {2.5};

    QList<VoltageDropResult> voltageDrop;
    double resistivityOhmSquareMmPerMeter {0.0237};
    double reactanceOhmPerMeter {0.0001};
    double voltageDropLimitPercent {4.0};

    ProtectionAnalysis protection;
    ProtectionRules protectionRules;

    ShortCircuitAnalysis shortCircuit;
    ShortCircuitRules shortCircuitRules;

    QList<ConduitSizingResult> conduits;
    bool conduitsAvailable {false};
    double conduitFillLimitPercent {40.0};

    MaterialEstimate materials;
    double materialReservePercent {0.0};

    ProjectValidationResult validation;
    // Análises deixadas de fora porque uma tabela não pôde ser lida.
    QStringList skippedAnalyses;
};

struct MemorialTable {
    QStringList header;
    QList<QStringList> rows;
    // Largura de cada coluna em porcentagem da página; vazia deixa a
    // distribuição para quem abre o documento.
    QList<int> widths;
    // Números alinhados à direita. Desligado onde um número é um código,
    // como o registro profissional.
    bool alignNumbers {true};
};

struct MemorialBlock {
    enum class Kind {
        Paragraph,
        Subheading,
        List,
        Table
    };
    Kind kind {Kind::Paragraph};
    QString text;
    QStringList items;
    MemorialTable table;
};

struct MemorialSection {
    QString title;
    QList<MemorialBlock> blocks;
};

struct MemorialDocument {
    QString title;
    QString subtitle;
    QList<MemorialSection> sections;
    // Itens da seção de pendências, para o aviso ao usuário.
    int pendingCount {0};
};

namespace Memorial {

MemorialDocument build(const MemorialInfo &info, const MemorialInputs &inputs);

// Página HTML autocontida, para abrir no navegador. O ODT sai de
// OdtWriter, a partir do mesmo documento.
QString toHtml(const MemorialDocument &document);

// Se a célula vai alinhada à direita: número, numa tabela que alinha
// números. Vale para o HTML e para o ODT.
bool alignsRight(const MemorialTable &table, const QString &cell);

} // namespace Memorial

#endif // MEMORIAL_H

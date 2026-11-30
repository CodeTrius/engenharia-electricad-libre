#include "electricad_plugin.h"

#include "board_hierarchy.h"
#include "dialogs.h"
#include "drawing_service.h"
#include "electrical_model.h"

#include "document_interface.h"

#include <QDateTime>
#include <QInputDialog>
#include <QMessageBox>
#include <QPointF>
#include <QRegularExpression>
#include <QSettings>
#include <QStringList>

namespace {

bool validBoardId(const QString &id)
{
    static const QRegularExpression expression(QStringLiteral("^[A-Z0-9_.-]+$"));
    return expression.match(id).hasMatch();
}

double panelUnit()
{
    QSettings settings(QSettings::IniFormat,
                       QSettings::UserScope,
                       QStringLiteral("LibreCAD"),
                       QStringLiteral("electricad_plugin"));
    return settings.value(QStringLiteral("drawing/symbolSize"), 0.20).toDouble();
}

QString compactNumber(double value, int decimals = 1)
{
    QString result = QString::number(value, 'f', decimals);
    while (result.contains(QLatin1Char('.')) && result.endsWith(QLatin1Char('0'))) {
        result.chop(1);
    }
    if (result.endsWith(QLatin1Char('.'))) result.chop(1);
    return result;
}

QString balanceDescription(const PhaseBalanceResult &balance)
{
    QStringList values;
    for (auto phase = balance.phaseLoadsVA.constBegin();
         phase != balance.phaseLoadsVA.constEnd(); ++phase) {
        values << QStringLiteral("%1: %2 VA")
                      .arg(phase.key(), compactNumber(phase.value()));
    }
    return values.join(QStringLiteral(" | "));
}

bool configureNewBoard(Document_Interface *document,
                       QWidget *parent,
                       BoardConfig *board)
{
    BoardDialog dialog(*board, {}, false, parent);
    if (dialog.exec() != QDialog::Accepted) return false;

    BoardConfig configured = dialog.board();
    if (!validBoardId(configured.id) || configured.voltage <= 0) {
        QMessageBox::warning(
            parent,
            QStringLiteral("ElectriCAD Libre"),
            QStringLiteral("Informe uma identificação válida e uma tensão maior que zero."));
        return false;
    }
    configured.revision = QDateTime::currentMSecsSinceEpoch();
    DrawingService::saveBoardMarker(document, configured);
    *board = configured;
    return true;
}

} // namespace

void ElectricadPlugin::configureBoard(Document_Interface *document, QWidget *parent)
{
    const ElectricalProjectData project = DrawingService::readProject(document);
    BoardDialog dialog(project.board, project.boards, project.hasBoard, parent);
    if (dialog.exec() != QDialog::Accepted) return;

    BoardConfig board = dialog.board();
    if (!validBoardId(board.id) || board.voltage <= 0) {
        QMessageBox::warning(
            parent,
            name(),
            QStringLiteral("Informe uma identificação válida e uma tensão maior que zero."));
        return;
    }

    board.revision = QDateTime::currentMSecsSinceEpoch();
    DrawingService::saveBoardMarker(document, board);

    // Redesenha todos os quadros posicionados: a camada é limpa de uma
    // vez, então desenhar só este apagaria os demais.
    {
        const ElectricalProjectData current = DrawingService::readProject(document);
        bool anyPlaced = false;
        for (const BoardConfig &candidate : current.boards) {
            if (candidate.diagramPlaced) anyPlaced = true;
        }
        if (anyPlaced) {
            const QList<CircuitSummary> summaries =
                ElectricalModel::summarize(current.points, current.circuits);
            DrawingService::drawAllPanels(document, current.boards, summaries);
            document->updateView();
        }
    }

    // Depois de salvar, confere se a árvore de quadros continua coerente.
    // Avisar aqui é melhor do que deixar o erro aparecer numa análise.
    const ElectricalProjectData refreshed = DrawingService::readProject(document);
    const BoardHierarchyResult hierarchy =
        BoardHierarchy::validate(refreshed.boards);
    QString warning;
    if (!hierarchy.valid) {
        QStringList lines;
        for (const BoardHierarchyIssue &issue : hierarchy.issues) {
            lines.append(issue.message);
        }
        warning = QStringLiteral("\n\nRevise a hierarquia:\n• %1")
                      .arg(lines.join(QStringLiteral("\n• ")));
    }

    QMessageBox::information(
        parent,
        name(),
        QStringLiteral("O quadro %1 foi salvo.\nAlimentado por: %4.\n"
                       "Alimentação: %2 em %3 V.")
            .arg(board.id, ElectricalModel::boardConductorSet(board))
            .arg(board.voltage)
            .arg(board.supplierId.isEmpty()
                     ? QStringLiteral("origem da instalação") : board.supplierId)
            + warning);
}

void ElectricadPlugin::generatePanel(Document_Interface *document, QWidget *parent)
{
    ElectricalProjectData project = DrawingService::readProject(document);
    const QList<CircuitSummary> summaries =
        ElectricalModel::summarize(project.points, project.circuits);
    if (summaries.isEmpty()) {
        QMessageBox::information(
            parent,
            name(),
            QStringLiteral("Insira pontos ou configure ao menos um circuito antes de gerar o quadro."));
        return;
    }

    BoardConfig board = project.board;
    if (!project.hasBoard && !configureNewBoard(document, parent, &board)) return;

    // Com mais de um quadro, o desenho é de um por vez: cada um tem a sua
    // posição e a sua tabela de cargas.
    if (project.boards.size() > 1) {
        QStringList choices;
        for (const BoardConfig &candidate : project.boards) {
            choices.append(candidate.diagramPlaced
                ? QStringLiteral("%1 (já posicionado)").arg(candidate.id)
                : candidate.id);
        }
        bool picked = false;
        const QString chosen = QInputDialog::getItem(
            parent, name(),
            QStringLiteral("Qual quadro deseja posicionar?"),
            choices, 0, false, &picked);
        if (!picked) return;
        const int index = choices.indexOf(chosen);
        if (index >= 0) board = project.boards.at(index);
    }

    QPointF position;
    if (!document->getPoint(
            &position,
            QStringLiteral("Indique a posição do quadro de cargas e do diagrama unifilar"))) {
        return;
    }

    board.diagramPlaced = true;
    board.diagramX = position.x();
    board.diagramY = position.y();
    board.diagramUnit = panelUnit();
    board.revision = QDateTime::currentMSecsSinceEpoch();
    DrawingService::saveBoardMarker(document, board);

    // Redesenha todos: a camada é limpa de uma vez, então desenhar só o
    // escolhido apagaria os quadros já posicionados.
    const ElectricalProjectData refreshed = DrawingService::readProject(document);
    DrawingService::drawAllPanels(document, refreshed.boards, summaries);
    document->updateView();

    // Só os circuitos deste quadro entram no seu resumo.
    QList<CircuitSummary> own;
    int pending = 0;
    for (const CircuitSummary &circuit : summaries) {
        CircuitConfig reference;
        reference.boardId = circuit.boardId;
        if (BoardHierarchy::boardIdForCircuit(refreshed.boards, reference) !=
            board.id.trimmed().toUpper()) {
            continue;
        }
        own.append(circuit);
        if (!circuit.configured) ++pending;
    }
    const PhaseBalanceResult balance =
        ElectricalModel::balancePhases(own, board.phases);

    QString message = QStringLiteral(
        "Quadro %1: cargas e diagrama unifilar gerados com %2 circuito(s).\n"
        "Alimentação: %3 — %4 V.\nBalanceamento: %5")
                          .arg(board.id)
                          .arg(own.size())
                          .arg(ElectricalModel::boardConductorSet(board))
                          .arg(board.voltage)
                          .arg(balanceDescription(balance));
    if (pending > 0) {
        message += QStringLiteral("\n%1 circuito(s) aparecem como pendentes de configuração.")
                       .arg(pending);
    }
    int placed = 0;
    for (const BoardConfig &candidate : refreshed.boards) {
        if (candidate.diagramPlaced) ++placed;
    }
    if (refreshed.boards.size() > 1) {
        message += QStringLiteral("\n%1 de %2 quadros posicionados no desenho.")
                       .arg(placed).arg(refreshed.boards.size());
    }
    QMessageBox::information(parent, name(), message);
}

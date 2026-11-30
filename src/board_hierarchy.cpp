#include "board_hierarchy.h"

#include <QMap>
#include <QSet>

namespace {

QString normalizedId(const QString &value)
{
    return value.trimmed().toUpper();
}

QMap<QString, BoardConfig> byId(const QList<BoardConfig> &boards)
{
    QMap<QString, BoardConfig> result;
    for (const BoardConfig &board : boards) {
        result.insert(normalizedId(board.id), board);
    }
    return result;
}

} // namespace

QList<BoardConfig> BoardHierarchy::supplyChain(const QList<BoardConfig> &boards,
                                               const QString &boardId)
{
    const QMap<QString, BoardConfig> index = byId(boards);
    QList<BoardConfig> chain;
    QSet<QString> visited;

    QString current = normalizedId(boardId);
    while (!current.isEmpty()) {
        if (visited.contains(current)) return {};
        const auto board = index.constFind(current);
        if (board == index.constEnd()) return {};
        visited.insert(current);
        chain.append(*board);
        current = normalizedId(board->supplierId);
    }
    return chain;
}

double BoardHierarchy::totalFeederLengthMeters(const QList<BoardConfig> &boards,
                                               const QString &boardId)
{
    double total = 0.0;
    for (const BoardConfig &board : supplyChain(boards, boardId)) {
        total += board.feederLengthMeters;
    }
    return total;
}

QString BoardHierarchy::boardIdForCircuit(const QList<BoardConfig> &boards,
                                          const CircuitConfig &circuit)
{
    const QString declared = normalizedId(circuit.boardId);
    if (!declared.isEmpty()) return declared;
    for (const BoardConfig &board : boards) {
        if (normalizedId(board.supplierId).isEmpty()) {
            return normalizedId(board.id);
        }
    }
    return boards.isEmpty() ? QString() : normalizedId(boards.first().id);
}

BoardHierarchyResult BoardHierarchy::validate(const QList<BoardConfig> &boards)
{
    BoardHierarchyResult result;
    if (boards.isEmpty()) {
        result.issues.append({QString(),
                              QStringLiteral("Nenhum quadro configurado.")});
        return result;
    }

    QSet<QString> seen;
    const QMap<QString, BoardConfig> index = byId(boards);
    for (const BoardConfig &board : boards) {
        const QString id = normalizedId(board.id);
        if (id.isEmpty()) {
            result.issues.append({board.id,
                                  QStringLiteral("Quadro sem identificador.")});
            continue;
        }
        if (seen.contains(id)) {
            result.issues.append({board.id,
                QStringLiteral("Identificador repetido: dois quadros usam %1.")
                    .arg(board.id)});
            continue;
        }
        seen.insert(id);

        const QString supplier = normalizedId(board.supplierId);
        if (supplier.isEmpty()) {
            result.rootIds.append(board.id);
            continue;
        }
        if (supplier == id) {
            result.issues.append({board.id,
                QStringLiteral("O quadro %1 aparece alimentando a si mesmo.")
                    .arg(board.id)});
            continue;
        }
        if (!index.contains(supplier)) {
            result.issues.append({board.id,
                QStringLiteral("O quadro %1 é alimentado por %2, que não existe.")
                    .arg(board.id, board.supplierId)});
            continue;
        }
        // Ciclo: subir a cadeia e ver se ela alcança a origem.
        if (supplyChain(boards, board.id).isEmpty()) {
            result.issues.append({board.id,
                QStringLiteral("A alimentação de %1 forma um ciclo e não chega "
                               "à origem.").arg(board.id)});
        }
    }

    if (result.rootIds.isEmpty()) {
        result.issues.append({QString(),
            QStringLiteral("Nenhum quadro é alimentado pela origem. Deixe o "
                           "campo do quadro alimentador vazio no principal.")});
    } else if (result.rootIds.size() > 1) {
        result.issues.append({QString(),
            QStringLiteral("Mais de um quadro é alimentado pela origem: %1. "
                           "Cada instalação tem uma entrada.")
                .arg(result.rootIds.join(QStringLiteral(", ")))});
    }

    result.valid = result.issues.isEmpty();
    return result;
}

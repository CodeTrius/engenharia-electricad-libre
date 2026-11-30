#ifndef BOARD_HIERARCHY_H
#define BOARD_HIERARCHY_H

#include "electrical_model.h"

#include <QList>
#include <QString>
#include <QStringList>

// Hierarquia de quadros. Cada quadro declara quem o alimenta pelo
// supplierId; vazio significa alimentado pela origem da instalação.
// Um projeto bem formado é uma árvore com uma única raiz.
struct BoardHierarchyIssue {
    QString boardId;
    QString message;
};

struct BoardHierarchyResult {
    QStringList rootIds;
    QList<BoardHierarchyIssue> issues;
    bool valid {false};
};

namespace BoardHierarchy {

// Cadeia do quadro até a origem, do próprio quadro para cima. Devolve
// lista vazia quando o quadro não existe ou quando a cadeia tem ciclo,
// porque nesse caso não há origem a alcançar.
QList<BoardConfig> supplyChain(const QList<BoardConfig> &boards,
                               const QString &boardId);

// Soma dos comprimentos de alimentador da cadeia, em metros.
double totalFeederLengthMeters(const QList<BoardConfig> &boards,
                               const QString &boardId);

// Quadro a que um circuito pertence. Circuito sem quadro declarado fica
// no principal, que é a raiz da árvore.
QString boardIdForCircuit(const QList<BoardConfig> &boards,
                          const CircuitConfig &circuit);

BoardHierarchyResult validate(const QList<BoardConfig> &boards);

} // namespace BoardHierarchy

#endif // BOARD_HIERARCHY_H

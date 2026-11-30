#ifndef SHEET_LAYOUT_H
#define SHEET_LAYOUT_H

#include <QList>
#include <QString>

// Prancha e carimbo.
//
// Os formatos e as margens seguem a série A da ABNT NBR 10068: margem
// esquerda de 25 mm para encadernação e 10 mm nos demais lados, exceto no
// A4, cuja margem menor é de 7 mm. O carimbo fica no canto inferior
// direito, encostado na margem.
struct SheetFormat {
    QString name;
    double widthMm {0.0};
    double heightMm {0.0};
    double bindingMarginMm {25.0};
    double marginMm {10.0};
};

struct SheetTitleBlock {
    QString project;
    QString client;
    QString drawingTitle;
    QString author;
    QString responsible;
    QString registration;   // CREA ou CAU do responsável técnico
    QString sheetNumber;
    QString revision;
    QString date;
    QString notes;
};

struct SheetConfig {
    QString formatName {QStringLiteral("A1")};
    bool landscape {true};
    // Denominador da escala: 50 significa 1:50.
    double scaleDenominator {50.0};
    double drawingUnitToMeters {1.0};
    double x {0.0};
    double y {0.0};
    bool placed {false};
    SheetTitleBlock titleBlock;
    qint64 revision {0};
};

// Retângulo em unidades de desenho.
struct SheetRect {
    double left {0.0};
    double bottom {0.0};
    double right {0.0};
    double top {0.0};

    double width() const { return right - left; }
    double height() const { return top - bottom; }
};

struct SheetGeometry {
    SheetRect border;      // limite do papel
    SheetRect frame;       // quadro interno, após as margens
    SheetRect titleBlock;  // carimbo, no canto inferior direito do quadro
    double unitsPerMm {0.0};
    bool valid {false};
};

namespace SheetLayout {

QList<SheetFormat> formats();
SheetFormat formatByName(const QString &name);

// Quantas unidades de desenho vale um milímetro de papel na escala dada.
double unitsPerMillimetre(double scaleDenominator, double drawingUnitToMeters);

SheetGeometry geometry(const SheetConfig &config);

// Rótulo e valor de cada campo do carimbo, na ordem em que são desenhados.
QList<QPair<QString, QString>> titleBlockFields(const SheetConfig &config);

} // namespace SheetLayout

#endif // SHEET_LAYOUT_H

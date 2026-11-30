#include "sheet_layout.h"

#include <QPair>

#include <algorithm>

namespace {

// Largura do carimbo conforme a NBR 10068: até 175 mm, reduzida no A4,
// onde a área útil não comporta essa largura com folga.
double titleBlockWidthMm(const QString &format)
{
    return format == QStringLiteral("A4") ? 178.0 : 175.0;
}

constexpr double kTitleBlockRowMm = 9.0;
constexpr int kTitleBlockRows = 5;

} // namespace

QList<SheetFormat> SheetLayout::formats()
{
    return {
        // Todos os formatos são armazenados na orientação paisagem; em
        // retrato, geometry() troca largura e altura.
        {QStringLiteral("A4"), 297.0, 210.0, 25.0, 7.0},
        {QStringLiteral("A3"), 420.0, 297.0, 25.0, 10.0},
        {QStringLiteral("A2"), 594.0, 420.0, 25.0, 10.0},
        {QStringLiteral("A1"), 841.0, 594.0, 25.0, 10.0},
        {QStringLiteral("A0"), 1189.0, 841.0, 25.0, 10.0}};
}

SheetFormat SheetLayout::formatByName(const QString &name)
{
    const QString wanted = name.trimmed().toUpper();
    for (const SheetFormat &format : formats()) {
        if (format.name == wanted) return format;
    }
    return formats().at(3); // A1, o mais usado em prancha de instalação
}

double SheetLayout::unitsPerMillimetre(double scaleDenominator,
                                       double drawingUnitToMeters)
{
    if (scaleDenominator <= 0.0 || drawingUnitToMeters <= 0.0) return 0.0;
    // Um milímetro de papel representa scaleDenominator milímetros reais,
    // isto é, scaleDenominator/1000 metros, convertidos para a unidade do
    // desenho.
    return scaleDenominator / 1000.0 / drawingUnitToMeters;
}

SheetGeometry SheetLayout::geometry(const SheetConfig &config)
{
    SheetGeometry result;
    const SheetFormat format = formatByName(config.formatName);
    const double unit = unitsPerMillimetre(config.scaleDenominator,
                                           config.drawingUnitToMeters);
    if (unit <= 0.0) return result;
    result.unitsPerMm = unit;

    // Em retrato, largura e altura do formato trocam de papel.
    const double widthMm = config.landscape ? format.widthMm : format.heightMm;
    const double heightMm = config.landscape ? format.heightMm : format.widthMm;

    result.border.left = config.x;
    result.border.bottom = config.y;
    result.border.right = config.x + widthMm * unit;
    result.border.top = config.y + heightMm * unit;

    // A margem de encadernação fica sempre à esquerda do papel.
    result.frame.left = result.border.left + format.bindingMarginMm * unit;
    result.frame.bottom = result.border.bottom + format.marginMm * unit;
    result.frame.right = result.border.right - format.marginMm * unit;
    result.frame.top = result.border.top - format.marginMm * unit;

    double blockWidthMm = titleBlockWidthMm(format.name);
    const double frameWidthMm = result.frame.width() / unit;
    // Num formato pequeno o carimbo não pode passar da área útil.
    blockWidthMm = std::min(blockWidthMm, frameWidthMm);
    const double blockHeightMm = kTitleBlockRowMm * kTitleBlockRows;

    result.titleBlock.right = result.frame.right;
    result.titleBlock.bottom = result.frame.bottom;
    result.titleBlock.left = result.frame.right - blockWidthMm * unit;
    result.titleBlock.top = result.frame.bottom + blockHeightMm * unit;

    result.valid = result.frame.width() > 0.0 && result.frame.height() > 0.0 &&
                   result.titleBlock.height() < result.frame.height();
    return result;
}

QList<QPair<QString, QString>> SheetLayout::titleBlockFields(
    const SheetConfig &config)
{
    const SheetTitleBlock &block = config.titleBlock;
    const QString scale = QStringLiteral("1:%1")
        .arg(QString::number(config.scaleDenominator, 'f', 0));
    return {
        {QStringLiteral("Obra"), block.project},
        {QStringLiteral("Cliente"), block.client},
        {QStringLiteral("Título"), block.drawingTitle},
        {QStringLiteral("Desenho"), block.author},
        {QStringLiteral("Responsável técnico"), block.responsible},
        {QStringLiteral("CREA/CAU"), block.registration},
        {QStringLiteral("Escala"), scale},
        {QStringLiteral("Formato"), formatByName(config.formatName).name},
        {QStringLiteral("Data"), block.date},
        {QStringLiteral("Prancha"), block.sheetNumber},
        {QStringLiteral("Revisão"), block.revision},
        {QStringLiteral("Observações"), block.notes}};
}

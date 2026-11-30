#include "odt_writer.h"

#include <QStringList>
#include <QVector>
#include <QXmlStreamWriter>

#include <algorithm>

namespace {

const QString kOffice = QStringLiteral("urn:oasis:names:tc:opendocument:xmlns:office:1.0");
const QString kStyle = QStringLiteral("urn:oasis:names:tc:opendocument:xmlns:style:1.0");
const QString kText = QStringLiteral("urn:oasis:names:tc:opendocument:xmlns:text:1.0");
const QString kTable = QStringLiteral("urn:oasis:names:tc:opendocument:xmlns:table:1.0");
const QString kFo = QStringLiteral("urn:oasis:names:tc:opendocument:xmlns:xsl-fo-compatible:1.0");
const QString kSvg = QStringLiteral("urn:oasis:names:tc:opendocument:xmlns:svg-compatible:1.0");
const QString kManifest = QStringLiteral("urn:oasis:names:tc:opendocument:xmlns:manifest:1.0");
const QString kMimeType = QStringLiteral("application/vnd.oasis.opendocument.text");

// Folha A4 com 2,5 cm de margem à esquerda e 2 cm à direita: sobram
// 16,5 cm para o texto e as tabelas.
constexpr double kTextWidthCm = 16.5;

struct Attribute {
    QString space;
    QString name;
    QString value;
};

void declareNamespaces(QXmlStreamWriter &xml)
{
    xml.writeNamespace(kOffice, QStringLiteral("office"));
    xml.writeNamespace(kStyle, QStringLiteral("style"));
    xml.writeNamespace(kText, QStringLiteral("text"));
    xml.writeNamespace(kTable, QStringLiteral("table"));
    xml.writeNamespace(kFo, QStringLiteral("fo"));
    xml.writeNamespace(kSvg, QStringLiteral("svg"));
}

void writeEmpty(QXmlStreamWriter &xml,
                const QString &space,
                const QString &name,
                const QList<Attribute> &attributes)
{
    xml.writeEmptyElement(space, name);
    for (const Attribute &attribute : attributes) {
        xml.writeAttribute(attribute.space, attribute.name, attribute.value);
    }
}

// Quebras de linha do texto viram text:line-break; o resto vai como está.
void writeText(QXmlStreamWriter &xml, const QString &text)
{
    const QStringList lines = text.split(QLatin1Char('\n'));
    for (int index = 0; index < lines.size(); ++index) {
        if (index > 0) xml.writeEmptyElement(kText, QStringLiteral("line-break"));
        xml.writeCharacters(lines.at(index));
    }
}

void writeParagraph(QXmlStreamWriter &xml, const QString &style, const QString &text)
{
    xml.writeStartElement(kText, QStringLiteral("p"));
    xml.writeAttribute(kText, QStringLiteral("style-name"), style);
    writeText(xml, text);
    xml.writeEndElement();
}

void writeHeading(QXmlStreamWriter &xml, const QString &style, int level,
                  const QString &text)
{
    xml.writeStartElement(kText, QStringLiteral("h"));
    xml.writeAttribute(kText, QStringLiteral("style-name"), style);
    xml.writeAttribute(kText, QStringLiteral("outline-level"), QString::number(level));
    writeText(xml, text);
    xml.writeEndElement();
}

void paragraphStyle(QXmlStreamWriter &xml,
                    const QString &name,
                    const QList<Attribute> &paragraph,
                    const QList<Attribute> &text,
                    const QString &parent = QString(),
                    int outlineLevel = 0)
{
    xml.writeStartElement(kStyle, QStringLiteral("style"));
    xml.writeAttribute(kStyle, QStringLiteral("name"), name);
    xml.writeAttribute(kStyle, QStringLiteral("family"), QStringLiteral("paragraph"));
    if (!parent.isEmpty()) {
        xml.writeAttribute(kStyle, QStringLiteral("parent-style-name"), parent);
    }
    if (outlineLevel > 0) {
        xml.writeAttribute(kStyle, QStringLiteral("default-outline-level"),
                           QString::number(outlineLevel));
    }
    if (!paragraph.isEmpty()) {
        writeEmpty(xml, kStyle, QStringLiteral("paragraph-properties"), paragraph);
    }
    if (!text.isEmpty()) writeEmpty(xml, kStyle, QStringLiteral("text-properties"), text);
    xml.writeEndElement();
}

QString centimetres(double value)
{
    return QStringLiteral("%1cm").arg(value, 0, 'f', 3);
}

QString tableName(int number)
{
    return QStringLiteral("Tabela%1").arg(number);
}

// Pesos das colunas; sem larguras informadas, todas iguais.
QList<int> columnWeights(const MemorialTable &table)
{
    QList<int> weights;
    const int columns = table.header.size();
    for (int column = 0; column < columns; ++column) {
        weights << (table.widths.size() == columns
                        ? std::max(1, table.widths.at(column)) : 1);
    }
    return weights;
}

void writeTableStyles(QXmlStreamWriter &xml, int number, const MemorialTable &table)
{
    const QString name = tableName(number);
    xml.writeStartElement(kStyle, QStringLiteral("style"));
    xml.writeAttribute(kStyle, QStringLiteral("name"), name);
    xml.writeAttribute(kStyle, QStringLiteral("family"), QStringLiteral("table"));
    writeEmpty(xml, kStyle, QStringLiteral("table-properties"),
               {{kStyle, QStringLiteral("width"), centimetres(kTextWidthCm)},
                {kTable, QStringLiteral("align"), QStringLiteral("margins")},
                {kTable, QStringLiteral("border-model"), QStringLiteral("collapsing")},
                {kFo, QStringLiteral("margin-top"), QStringLiteral("0.1cm")},
                {kFo, QStringLiteral("margin-bottom"), QStringLiteral("0.3cm")}});
    xml.writeEndElement();

    // A largura absoluta e a relativa juntas: o LibreOffice usa a
    // relativa, e leitores mais simples, a absoluta.
    const QList<int> weights = columnWeights(table);
    int total = 0;
    for (int weight : weights) total += weight;
    for (int column = 0; column < weights.size(); ++column) {
        xml.writeStartElement(kStyle, QStringLiteral("style"));
        xml.writeAttribute(kStyle, QStringLiteral("name"),
                           QStringLiteral("%1.C%2").arg(name).arg(column + 1));
        xml.writeAttribute(kStyle, QStringLiteral("family"), QStringLiteral("table-column"));
        writeEmpty(xml, kStyle, QStringLiteral("table-column-properties"),
                   {{kStyle, QStringLiteral("column-width"),
                     centimetres(kTextWidthCm * weights.at(column) / total)},
                    {kStyle, QStringLiteral("rel-column-width"),
                     QStringLiteral("%1*").arg(weights.at(column) * 100)}});
        xml.writeEndElement();
    }
}

void writeCellStyle(QXmlStreamWriter &xml, const QString &name, bool header)
{
    xml.writeStartElement(kStyle, QStringLiteral("style"));
    xml.writeAttribute(kStyle, QStringLiteral("name"), name);
    xml.writeAttribute(kStyle, QStringLiteral("family"), QStringLiteral("table-cell"));
    QList<Attribute> properties = {
        {kFo, QStringLiteral("border"), QStringLiteral("0.5pt solid #9aa9b3")},
        {kFo, QStringLiteral("padding"), QStringLiteral("0.07cm")}};
    if (header) {
        properties << Attribute{kFo, QStringLiteral("background-color"),
                                QStringLiteral("#e6edf2")};
    }
    writeEmpty(xml, kStyle, QStringLiteral("table-cell-properties"), properties);
    xml.writeEndElement();
}

void writeRow(QXmlStreamWriter &xml, const MemorialTable &table,
              const QStringList &cells, bool header)
{
    xml.writeStartElement(kTable, QStringLiteral("table-row"));
    // Uma linha curta é completada com células vazias: o ODF exige o
    // mesmo número de células em todas.
    for (int column = 0; column < table.header.size(); ++column) {
        const QString cell = column < cells.size() ? cells.at(column) : QString();
        xml.writeStartElement(kTable, QStringLiteral("table-cell"));
        xml.writeAttribute(kTable, QStringLiteral("style-name"),
                           header ? QStringLiteral("CelulaCabecalho")
                                  : QStringLiteral("Celula"));
        xml.writeAttribute(kOffice, QStringLiteral("value-type"), QStringLiteral("string"));
        writeParagraph(xml,
                       header ? QStringLiteral("Cabecalho")
                              : Memorial::alignsRight(table, cell)
                                    ? QStringLiteral("ConteudoNumero")
                                    : QStringLiteral("Conteudo"),
                       cell);
        xml.writeEndElement();
    }
    xml.writeEndElement();
}

void writeTable(QXmlStreamWriter &xml, int number, const MemorialTable &table)
{
    const QString name = tableName(number);
    xml.writeStartElement(kTable, QStringLiteral("table"));
    xml.writeAttribute(kTable, QStringLiteral("name"), name);
    xml.writeAttribute(kTable, QStringLiteral("style-name"), name);
    for (int column = 0; column < table.header.size(); ++column) {
        writeEmpty(xml, kTable, QStringLiteral("table-column"),
                   {{kTable, QStringLiteral("style-name"),
                     QStringLiteral("%1.C%2").arg(name).arg(column + 1)}});
    }
    // O cabeçalho se repete no alto de cada página que a tabela ocupa.
    xml.writeStartElement(kTable, QStringLiteral("table-header-rows"));
    writeRow(xml, table, table.header, true);
    xml.writeEndElement();
    for (const QStringList &row : table.rows) writeRow(xml, table, row, false);
    xml.writeEndElement();
}

QByteArray manifestXml()
{
    QByteArray data;
    QXmlStreamWriter xml(&data);
    xml.writeStartDocument();
    xml.writeNamespace(kManifest, QStringLiteral("manifest"));
    xml.writeStartElement(kManifest, QStringLiteral("manifest"));
    xml.writeAttribute(kManifest, QStringLiteral("version"), QStringLiteral("1.2"));
    writeEmpty(xml, kManifest, QStringLiteral("file-entry"),
               {{kManifest, QStringLiteral("full-path"), QStringLiteral("/")},
                {kManifest, QStringLiteral("version"), QStringLiteral("1.2")},
                {kManifest, QStringLiteral("media-type"), kMimeType}});
    for (const QString &part : {QStringLiteral("content.xml"), QStringLiteral("styles.xml")}) {
        writeEmpty(xml, kManifest, QStringLiteral("file-entry"),
                   {{kManifest, QStringLiteral("full-path"), part},
                    {kManifest, QStringLiteral("media-type"), QStringLiteral("text/xml")}});
    }
    xml.writeEndElement();
    xml.writeEndDocument();
    return data;
}

void putUInt16(QByteArray &out, quint16 value)
{
    out.append(char(value & 0xff));
    out.append(char((value >> 8) & 0xff));
}

void putUInt32(QByteArray &out, quint32 value)
{
    for (int shift = 0; shift < 32; shift += 8) out.append(char((value >> shift) & 0xff));
}

} // namespace

QByteArray OdtWriter::contentXml(const MemorialDocument &document)
{
    QByteArray data;
    QXmlStreamWriter xml(&data);
    // Sem formatação automática: espaços entre elementos dentro de um
    // parágrafo seriam lidos como texto.
    xml.setAutoFormatting(false);
    xml.writeStartDocument();
    declareNamespaces(xml);
    xml.writeStartElement(kOffice, QStringLiteral("document-content"));
    xml.writeAttribute(kOffice, QStringLiteral("version"), QStringLiteral("1.2"));

    xml.writeStartElement(kOffice, QStringLiteral("automatic-styles"));
    writeCellStyle(xml, QStringLiteral("CelulaCabecalho"), true);
    writeCellStyle(xml, QStringLiteral("Celula"), false);
    int tableNumber = 0;
    for (const MemorialSection &section : document.sections) {
        for (const MemorialBlock &block : section.blocks) {
            if (block.kind == MemorialBlock::Kind::Table) {
                writeTableStyles(xml, ++tableNumber, block.table);
            }
        }
    }
    xml.writeEndElement();

    xml.writeStartElement(kOffice, QStringLiteral("body"));
    xml.writeStartElement(kOffice, QStringLiteral("text"));
    writeHeading(xml, QStringLiteral("Titulo"), 1, document.title);
    if (!document.subtitle.isEmpty()) {
        writeParagraph(xml, QStringLiteral("Subtitulo"), document.subtitle);
    }

    tableNumber = 0;
    int sectionNumber = 1;
    for (const MemorialSection &section : document.sections) {
        writeHeading(xml, QStringLiteral("Secao"), 2,
                     QStringLiteral("%1. %2").arg(sectionNumber++).arg(section.title));
        for (const MemorialBlock &block : section.blocks) {
            switch (block.kind) {
            case MemorialBlock::Kind::Paragraph:
                // Justificar um parágrafo com quebras manuais espalha as
                // palavras de cada linha; esses, como a assinatura, ficam
                // alinhados à esquerda.
                writeParagraph(xml,
                               block.text.contains(QLatin1Char('\n'))
                                   ? QStringLiteral("Linhas")
                                   : QStringLiteral("Texto"),
                               block.text);
                break;
            case MemorialBlock::Kind::Subheading:
                writeHeading(xml, QStringLiteral("Subsecao"), 3, block.text);
                break;
            case MemorialBlock::Kind::List:
                xml.writeStartElement(kText, QStringLiteral("list"));
                xml.writeAttribute(kText, QStringLiteral("style-name"),
                                   QStringLiteral("Marcadores"));
                for (const QString &item : block.items) {
                    xml.writeStartElement(kText, QStringLiteral("list-item"));
                    writeParagraph(xml, QStringLiteral("Item"), item);
                    xml.writeEndElement();
                }
                xml.writeEndElement();
                break;
            case MemorialBlock::Kind::Table:
                writeTable(xml, ++tableNumber, block.table);
                break;
            }
        }
    }
    xml.writeEndElement(); // office:text
    xml.writeEndElement(); // office:body
    xml.writeEndElement(); // office:document-content
    xml.writeEndDocument();
    return data;
}

QByteArray OdtWriter::stylesXml(const QString &footer)
{
    QByteArray data;
    QXmlStreamWriter xml(&data);
    xml.setAutoFormatting(false);
    xml.writeStartDocument();
    declareNamespaces(xml);
    xml.writeStartElement(kOffice, QStringLiteral("document-styles"));
    xml.writeAttribute(kOffice, QStringLiteral("version"), QStringLiteral("1.2"));

    xml.writeStartElement(kOffice, QStringLiteral("font-face-decls"));
    writeEmpty(xml, kStyle, QStringLiteral("font-face"),
               {{kStyle, QStringLiteral("name"), QStringLiteral("Arial")},
                {kSvg, QStringLiteral("font-family"), QStringLiteral("Arial")},
                {kStyle, QStringLiteral("font-family-generic"), QStringLiteral("swiss")},
                {kStyle, QStringLiteral("font-pitch"), QStringLiteral("variable")}});
    xml.writeEndElement();

    xml.writeStartElement(kOffice, QStringLiteral("styles"));
    xml.writeStartElement(kStyle, QStringLiteral("default-style"));
    xml.writeAttribute(kStyle, QStringLiteral("family"), QStringLiteral("paragraph"));
    writeEmpty(xml, kStyle, QStringLiteral("paragraph-properties"),
               {{kFo, QStringLiteral("margin-top"), QStringLiteral("0cm")},
                {kFo, QStringLiteral("margin-bottom"), QStringLiteral("0.2cm")}});
    writeEmpty(xml, kStyle, QStringLiteral("text-properties"),
               {{kStyle, QStringLiteral("font-name"), QStringLiteral("Arial")},
                {kFo, QStringLiteral("font-size"), QStringLiteral("10pt")},
                {kFo, QStringLiteral("language"), QStringLiteral("pt")},
                {kFo, QStringLiteral("country"), QStringLiteral("BR")},
                {kFo, QStringLiteral("color"), QStringLiteral("#1b2a33")}});
    xml.writeEndElement();

    const auto bold = Attribute{kFo, QStringLiteral("font-weight"), QStringLiteral("bold")};
    const auto keepWithNext =
        Attribute{kFo, QStringLiteral("keep-with-next"), QStringLiteral("always")};
    paragraphStyle(xml, QStringLiteral("Texto"),
                   {{kFo, QStringLiteral("margin-bottom"), QStringLiteral("0.2cm")},
                    {kFo, QStringLiteral("text-align"), QStringLiteral("justify")}},
                   {});
    paragraphStyle(xml, QStringLiteral("Linhas"),
                   {{kFo, QStringLiteral("text-align"), QStringLiteral("start")},
                    {kFo, QStringLiteral("keep-together"), QStringLiteral("always")}},
                   {}, QStringLiteral("Texto"));
    paragraphStyle(xml, QStringLiteral("Titulo"),
                   {{kFo, QStringLiteral("margin-bottom"), QStringLiteral("0.05cm")},
                    keepWithNext},
                   {{kFo, QStringLiteral("font-size"), QStringLiteral("18pt")}, bold},
                   QString(), 1);
    paragraphStyle(xml, QStringLiteral("Subtitulo"),
                   {{kFo, QStringLiteral("margin-bottom"), QStringLiteral("0.4cm")}},
                   {{kFo, QStringLiteral("font-size"), QStringLiteral("11pt")},
                    {kFo, QStringLiteral("color"), QStringLiteral("#4a5a64")}});
    paragraphStyle(xml, QStringLiteral("Secao"),
                   {{kFo, QStringLiteral("margin-top"), QStringLiteral("0.45cm")},
                    {kFo, QStringLiteral("margin-bottom"), QStringLiteral("0.15cm")},
                    keepWithNext},
                   {{kFo, QStringLiteral("font-size"), QStringLiteral("13pt")}, bold,
                    {kFo, QStringLiteral("color"), QStringLiteral("#0b4f6c")}},
                   QString(), 2);
    paragraphStyle(xml, QStringLiteral("Subsecao"),
                   {{kFo, QStringLiteral("margin-top"), QStringLiteral("0.3cm")},
                    {kFo, QStringLiteral("margin-bottom"), QStringLiteral("0.1cm")},
                    keepWithNext},
                   {{kFo, QStringLiteral("font-size"), QStringLiteral("11pt")}, bold},
                   QString(), 3);
    paragraphStyle(xml, QStringLiteral("Item"),
                   {{kFo, QStringLiteral("margin-bottom"), QStringLiteral("0.08cm")}}, {});
    paragraphStyle(xml, QStringLiteral("Conteudo"),
                   {{kFo, QStringLiteral("margin-top"), QStringLiteral("0cm")},
                    {kFo, QStringLiteral("margin-bottom"), QStringLiteral("0cm")}},
                   {{kFo, QStringLiteral("font-size"), QStringLiteral("9pt")}});
    paragraphStyle(xml, QStringLiteral("ConteudoNumero"),
                   {{kFo, QStringLiteral("text-align"), QStringLiteral("end")}}, {},
                   QStringLiteral("Conteudo"));
    // Cabeçalho um ponto menor que o conteúdo: cabe em colunas estreitas
    // sem quebrar palavras.
    paragraphStyle(xml, QStringLiteral("Cabecalho"), {},
                   {bold, {kFo, QStringLiteral("font-size"), QStringLiteral("8pt")}},
                   QStringLiteral("Conteudo"));
    paragraphStyle(xml, QStringLiteral("Rodape"),
                   {{kFo, QStringLiteral("text-align"), QStringLiteral("center")},
                    {kFo, QStringLiteral("margin-bottom"), QStringLiteral("0cm")}},
                   {{kFo, QStringLiteral("font-size"), QStringLiteral("8pt")},
                    {kFo, QStringLiteral("color"), QStringLiteral("#607d8b")}});

    // Marcador com recuo deslocado: as linhas seguintes do item alinham com
    // o texto, não com o marcador.
    xml.writeStartElement(kText, QStringLiteral("list-style"));
    xml.writeAttribute(kStyle, QStringLiteral("name"), QStringLiteral("Marcadores"));
    xml.writeStartElement(kText, QStringLiteral("list-level-style-bullet"));
    xml.writeAttribute(kText, QStringLiteral("level"), QStringLiteral("1"));
    xml.writeAttribute(kText, QStringLiteral("bullet-char"), QString(QChar(0x2022)));
    xml.writeStartElement(kStyle, QStringLiteral("list-level-properties"));
    xml.writeAttribute(kText, QStringLiteral("list-level-position-and-space-mode"),
                       QStringLiteral("label-alignment"));
    writeEmpty(xml, kStyle, QStringLiteral("list-level-label-alignment"),
               {{kText, QStringLiteral("label-followed-by"), QStringLiteral("listtab")},
                {kText, QStringLiteral("list-tab-stop-position"), QStringLiteral("0.6cm")},
                {kFo, QStringLiteral("text-indent"), QStringLiteral("-0.4cm")},
                {kFo, QStringLiteral("margin-left"), QStringLiteral("0.6cm")}});
    xml.writeEndElement(); // style:list-level-properties
    xml.writeEndElement(); // text:list-level-style-bullet
    xml.writeEndElement(); // text:list-style
    xml.writeEndElement(); // office:styles

    xml.writeStartElement(kOffice, QStringLiteral("automatic-styles"));
    xml.writeStartElement(kStyle, QStringLiteral("page-layout"));
    xml.writeAttribute(kStyle, QStringLiteral("name"), QStringLiteral("Pagina"));
    writeEmpty(xml, kStyle, QStringLiteral("page-layout-properties"),
               {{kFo, QStringLiteral("page-width"), QStringLiteral("21cm")},
                {kFo, QStringLiteral("page-height"), QStringLiteral("29.7cm")},
                {kStyle, QStringLiteral("print-orientation"), QStringLiteral("portrait")},
                {kFo, QStringLiteral("margin-top"), QStringLiteral("2cm")},
                {kFo, QStringLiteral("margin-bottom"), QStringLiteral("1.5cm")},
                {kFo, QStringLiteral("margin-left"), QStringLiteral("2.5cm")},
                {kFo, QStringLiteral("margin-right"), QStringLiteral("2cm")}});
    xml.writeStartElement(kStyle, QStringLiteral("footer-style"));
    writeEmpty(xml, kStyle, QStringLiteral("header-footer-properties"),
               {{kFo, QStringLiteral("min-height"), QStringLiteral("0.5cm")},
                {kFo, QStringLiteral("margin-top"), QStringLiteral("0.4cm")}});
    xml.writeEndElement(); // style:footer-style
    xml.writeEndElement(); // style:page-layout
    xml.writeEndElement(); // office:automatic-styles

    xml.writeStartElement(kOffice, QStringLiteral("master-styles"));
    xml.writeStartElement(kStyle, QStringLiteral("master-page"));
    xml.writeAttribute(kStyle, QStringLiteral("name"), QStringLiteral("Standard"));
    xml.writeAttribute(kStyle, QStringLiteral("page-layout-name"), QStringLiteral("Pagina"));
    xml.writeStartElement(kStyle, QStringLiteral("footer"));
    xml.writeStartElement(kText, QStringLiteral("p"));
    xml.writeAttribute(kText, QStringLiteral("style-name"), QStringLiteral("Rodape"));
    if (!footer.trimmed().isEmpty()) {
        xml.writeCharacters(footer.trimmed() + QStringLiteral(" · "));
    }
    xml.writeCharacters(QStringLiteral("Página "));
    xml.writeStartElement(kText, QStringLiteral("page-number"));
    xml.writeAttribute(kText, QStringLiteral("select-page"), QStringLiteral("current"));
    xml.writeCharacters(QStringLiteral("1"));
    xml.writeEndElement();
    xml.writeCharacters(QStringLiteral(" de "));
    xml.writeStartElement(kText, QStringLiteral("page-count"));
    xml.writeCharacters(QStringLiteral("1"));
    xml.writeEndElement();
    xml.writeEndElement(); // text:p
    xml.writeEndElement(); // style:footer
    xml.writeEndElement(); // style:master-page
    xml.writeEndElement(); // office:master-styles

    xml.writeEndElement(); // office:document-styles
    xml.writeEndDocument();
    return data;
}

quint32 OdtWriter::crc32(const QByteArray &data)
{
    static const QVector<quint32> table = [] {
        QVector<quint32> values(256);
        for (quint32 entry = 0; entry < 256; ++entry) {
            quint32 value = entry;
            for (int bit = 0; bit < 8; ++bit) {
                value = (value & 1u) ? 0xEDB88320u ^ (value >> 1) : value >> 1;
            }
            values[int(entry)] = value;
        }
        return values;
    }();
    quint32 crc = 0xFFFFFFFFu;
    for (const char byte : data) {
        crc = table.at(int((crc ^ quint8(byte)) & 0xFFu)) ^ (crc >> 8);
    }
    return crc ^ 0xFFFFFFFFu;
}

QByteArray OdtWriter::zip(const QList<QPair<QString, QByteArray>> &files)
{
    // Data fixa (1/1/1980): o mesmo memorial gera sempre o mesmo pacote.
    constexpr quint16 kTime = 0;
    constexpr quint16 kDate = (1 << 5) | 1;
    QByteArray archive;
    QByteArray directory;
    for (const auto &file : files) {
        const QByteArray name = file.first.toUtf8();
        const QByteArray &data = file.second;
        const quint32 checksum = crc32(data);
        const quint32 offset = quint32(archive.size());

        putUInt32(archive, 0x04034b50u);
        putUInt16(archive, 20);     // versão necessária para extrair: 2.0
        putUInt16(archive, 0);      // sem sinalizadores
        putUInt16(archive, 0);      // armazenado, sem compressão
        putUInt16(archive, kTime);
        putUInt16(archive, kDate);
        putUInt32(archive, checksum);
        putUInt32(archive, quint32(data.size()));
        putUInt32(archive, quint32(data.size()));
        putUInt16(archive, quint16(name.size()));
        putUInt16(archive, 0);      // sem campo extra
        archive.append(name);
        archive.append(data);

        putUInt32(directory, 0x02014b50u);
        putUInt16(directory, 20);   // criado pela versão 2.0
        putUInt16(directory, 20);
        putUInt16(directory, 0);
        putUInt16(directory, 0);
        putUInt16(directory, kTime);
        putUInt16(directory, kDate);
        putUInt32(directory, checksum);
        putUInt32(directory, quint32(data.size()));
        putUInt32(directory, quint32(data.size()));
        putUInt16(directory, quint16(name.size()));
        putUInt16(directory, 0);    // campo extra
        putUInt16(directory, 0);    // comentário
        putUInt16(directory, 0);    // disco inicial
        putUInt16(directory, 0);    // atributos internos
        putUInt32(directory, 0);    // atributos externos
        putUInt32(directory, offset);
        directory.append(name);
    }

    const quint32 directoryOffset = quint32(archive.size());
    archive.append(directory);
    putUInt32(archive, 0x06054b50u);
    putUInt16(archive, 0);
    putUInt16(archive, 0);
    putUInt16(archive, quint16(files.size()));
    putUInt16(archive, quint16(files.size()));
    putUInt32(archive, quint32(directory.size()));
    putUInt32(archive, directoryOffset);
    putUInt16(archive, 0);          // sem comentário
    return archive;
}

QByteArray OdtWriter::write(const MemorialDocument &document, const QString &footer)
{
    // O tipo do documento vem primeiro e sem compressão: é por ele que o
    // leitor reconhece o formato antes de abrir o resto do pacote.
    return zip({{QStringLiteral("mimetype"), kMimeType.toUtf8()},
                {QStringLiteral("META-INF/manifest.xml"), manifestXml()},
                {QStringLiteral("styles.xml"), stylesXml(footer)},
                {QStringLiteral("content.xml"), contentXml(document)}});
}

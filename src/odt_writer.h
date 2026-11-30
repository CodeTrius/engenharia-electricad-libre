#ifndef ODT_WRITER_H
#define ODT_WRITER_H

#include "memorial.h"

#include <QByteArray>
#include <QList>
#include <QPair>
#include <QString>

// Grava o memorial em ODT (OpenDocument 1.2), que abre no LibreOffice
// Writer e no Word.
//
// O arquivo é montado aqui, sem o conversor do Qt: aquele grava a largura
// das colunas num formato que o LibreOffice ignora, transforma o fundo de
// célula em marca-texto e não define página nem rodapé. O pacote é um ZIP
// sem compressão, o que o formato permite, com o tipo do documento como
// primeira entrada.
namespace OdtWriter {

// Documento completo. O rodapé leva o texto informado e a numeração
// "Página N de M".
QByteArray write(const MemorialDocument &document, const QString &footer);

// Partes do pacote, expostas para os testes.
QByteArray contentXml(const MemorialDocument &document);
QByteArray stylesXml(const QString &footer);
QByteArray zip(const QList<QPair<QString, QByteArray>> &files);
quint32 crc32(const QByteArray &data);

} // namespace OdtWriter

#endif // ODT_WRITER_H

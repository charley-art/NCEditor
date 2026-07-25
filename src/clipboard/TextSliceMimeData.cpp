#include "clipboard/TextSliceMimeData.h"

#include <QClipboard>
#include <QGuiApplication>

#include <utility>

namespace {

const QString PlainTextMimeType = QStringLiteral("text/plain");

}

TextSliceMimeData::TextSliceMimeData(TextSlice slice)
    : m_slice(std::move(slice))
{
}

bool TextSliceMimeData::isMaterialized() const
{
    return m_materialized;
}

int TextSliceMimeData::textLength() const
{
    return m_slice.length();
}

const TextSlice& TextSliceMimeData::textSlice() const
{
    return m_slice;
}

QStringList TextSliceMimeData::formats() const
{
    return { PlainTextMimeType };
}

bool TextSliceMimeData::hasFormat(const QString& mimeType) const
{
    return mimeType == PlainTextMimeType;
}

QVariant TextSliceMimeData::retrieveData(const QString& mimeType,
                                         QVariant::Type preferredType) const
{
    if (mimeType != PlainTextMimeType) {
        return {};
    }
    const QString& text = materializedText();
    if (preferredType == QVariant::ByteArray) {
        return text.toUtf8();
    }
    return text;
}

const QString& TextSliceMimeData::materializedText() const
{
    if (!m_materialized) {
        m_text = m_slice.toString();
        m_materialized = true;
    }
    return m_text;
}

bool setClipboardTextSlice(TextSlice slice)
{
    QClipboard* clipboard = QGuiApplication::clipboard();
    if (!clipboard || slice.isEmpty()) {
        return false;
    }
    clipboard->setMimeData(new TextSliceMimeData(std::move(slice)));
    return true;
}

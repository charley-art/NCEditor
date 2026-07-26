#include "clipboard/EditorClipboard.h"

#include "editing/EditorLimits.h"

#include <utility>

bool EditorClipboard::setText(QString text)
{
    if (text.isEmpty()
        || text.length() > EditorLimits::MaximumClipboardQChars) {
        return false;
    }
    text.squeeze();
    m_text = std::move(text);
    return true;
}

const QString& EditorClipboard::text() const
{
    return m_text;
}

bool EditorClipboard::isEmpty() const
{
    return m_text.isEmpty();
}

void EditorClipboard::clear()
{
    QString().swap(m_text);
}

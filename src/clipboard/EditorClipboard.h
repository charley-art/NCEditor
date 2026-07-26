#pragma once

#include <QString>

class EditorClipboard final {
public:
    bool setText(QString text);
    const QString& text() const;
    bool isEmpty() const;
    void clear();

private:
    QString m_text;
};

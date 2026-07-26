#pragma once

#include <QString>

class TextDocumentReader {
public:
    virtual ~TextDocumentReader() = default;

    virtual int length() const = 0;
    virtual int lineCount() const = 0;
    virtual int revision() const = 0;
    virtual int lineStartOffset(int line) const = 0;
    virtual int lineEndOffset(int line) const = 0;
    virtual int lineLength(int line) const = 0;
    virtual int lineFromOffset(int offset) const = 0;
    virtual int columnFromOffset(int offset) const = 0;
    virtual int offsetFromLineColumn(int line, int column) const = 0;
    virtual QString text(int offset, int length) const = 0;
};

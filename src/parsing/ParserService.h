#pragma once

#include "decorations/TextDecoration.h"

#include <QString>
#include <QVector>

class ParserService {
public:
    QVector<TextDecoration> parseVisibleText(
        int documentOffset,
        const QString& text) const;
};

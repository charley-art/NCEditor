#pragma once

#include <QColor>

struct Token {
    int line = 0;
    int startColumn = 0;
    int length = 0;
    QColor color;
};

#pragma once

#include <algorithm>

struct SelectionRange {
    int anchor = 0;
    int head = 0;

    int start() const
    {
        return std::min(anchor, head);
    }

    int end() const
    {
        return std::max(anchor, head);
    }

    bool isEmpty() const
    {
        return anchor == head;
    }

    int cursorOffset() const
    {
        return head;
    }
};

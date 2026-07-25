#pragma once

#include "rendering/RenderContext.h"

class QPainter;

class Renderer {
public:
    void paint(QPainter& painter, const RenderContext& context) const;
};

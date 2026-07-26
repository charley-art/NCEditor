#pragma once

class QPainter;
struct RenderFrame;

class Renderer {
public:
    void paint(QPainter& painter, const RenderFrame& frame) const;
};

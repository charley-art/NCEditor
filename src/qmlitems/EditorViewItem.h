#pragma once

#include <QMutex>
#include <QPointer>
#include <QPointF>
#include <QQuickPaintedItem>
#include <QTimer>

#include <memory>

class EditorSession;
class QInputMethodEvent;
class QKeyEvent;
class QMouseEvent;
class QWheelEvent;
struct RenderFrame;

class EditorViewItem : public QQuickPaintedItem {
    Q_OBJECT
    Q_PROPERTY(QObject* session READ session WRITE setSession NOTIFY sessionChanged)

public:
    explicit EditorViewItem(QQuickItem* parent = nullptr);

    QObject* session() const;
    void setSession(QObject* session);

    void paint(QPainter* painter) override;

signals:
    void sessionChanged();
    void activated();
    void longPressed(qreal x, qreal y);

protected:
    void keyPressEvent(QKeyEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    void inputMethodEvent(QInputMethodEvent* event) override;
    QVariant inputMethodQuery(Qt::InputMethodQuery query) const override;
    void geometryChanged(const QRectF& newGeometry, const QRectF& oldGeometry) override;

private:
    void scheduleFrameRefresh();
    void refreshFrame();
    void publishFrame(const std::shared_ptr<const RenderFrame>& frame);
    void updateAutoScrollState(const QPointF& point, Qt::MouseButtons buttons);
    bool isNearAutoScrollEdge(const QPointF& point) const;

private:
    QPointer<EditorSession> m_session;
    QTimer m_longPressTimer;
    QTimer m_autoScrollTimer;
    QPointF m_pressPoint;
    QPointF m_lastDragPoint;
    QMutex m_frameMutex;
    std::shared_ptr<const RenderFrame> m_publishedFrame;
    bool m_dragSelecting = false;
    bool m_frameRefreshPending = false;
};

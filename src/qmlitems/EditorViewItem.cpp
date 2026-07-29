#include "qmlitems/EditorViewItem.h"

#include "cursor/EditorCursor.h"
#include "document/DocumentModel.h"
#include "rendering/RenderFrame.h"
#include "rendering/Renderer.h"
#include "session/EditorSession.h"

#include <QFont>
#include <QGuiApplication>
#include <QImage>
#include <QInputMethod>
#include <QInputMethodEvent>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QMutexLocker>
#include <QPainter>
#include <QQuickWindow>
#include <QThread>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>
#include <limits>

EditorViewItem::EditorViewItem(QQuickItem* parent)
    : QQuickPaintedItem(parent)
{
    setAcceptedMouseButtons(Qt::AllButtons);
    setAcceptHoverEvents(true);
    setFlag(QQuickItem::ItemAcceptsInputMethod, true);
    setAntialiasing(false);
    setOpaquePainting(true);
    setRenderTarget(QQuickPaintedItem::Image);
    m_longPressTimer.setSingleShot(true);
    m_longPressTimer.setInterval(650);
    connect(&m_longPressTimer, &QTimer::timeout, this, [this]() {
        emit longPressed(m_pressPoint.x(), m_pressPoint.y());
    });
    m_autoScrollTimer.setInterval(35);
    connect(&m_autoScrollTimer, &QTimer::timeout, this, [this]() {
        if (!m_session || !m_dragSelecting || !m_session->multiSelectMode()
            || !isNearAutoScrollEdge(m_lastDragPoint)) {
            m_autoScrollTimer.stop();
            return;
        }
        if (!m_session->updateSelectionFromPoint(m_lastDragPoint)) {
            m_autoScrollTimer.stop();
        }
    });
}

QObject* EditorViewItem::session() const
{
    return m_session;
}

void EditorViewItem::setSession(QObject* sessionObject)
{
    auto* session = qobject_cast<EditorSession*>(sessionObject);
    if (m_session == session) {
        return;
    }

    if (m_session) {
        disconnect(m_session, nullptr, this, nullptr);
    }
    m_autoScrollTimer.stop();
    m_dragSelecting = false;

    m_session = session;

    if (m_session) {
        connect(m_session, &EditorSession::frameInvalidated,
                this, &EditorViewItem::scheduleFrameRefresh);
        connect(m_session, &EditorSession::inputMethodStateChanged,
                this, []() {
            QGuiApplication::inputMethod()->update(
                Qt::ImCursorRectangle
                | Qt::ImSurroundingText
                | Qt::ImCursorPosition
                | Qt::ImAnchorPosition);
        });
        connect(m_session, &QObject::destroyed, this, [this]() {
            m_session = nullptr;
            m_autoScrollTimer.stop();
            m_dragSelecting = false;
            scheduleFrameRefresh();
            emit sessionChanged();
        });
        m_session->setViewportSize(boundingRect().size());
    }

    emit sessionChanged();
    refreshFrame();
}

void EditorViewItem::paint(QPainter* painter)
{
    std::shared_ptr<const QImage> image;
    {
        QMutexLocker locker(&m_imageMutex);
        image = m_publishedImage;
    }
    if (!image || image->isNull()) {
        painter->fillRect(
            painter->viewport(), QColor(15, 22, 35));
        return;
    }

    const qreal imageDpr =
        image->devicePixelRatio() > 0.0
        ? image->devicePixelRatio()
        : 1.0;
    const QSizeF logicalSize(
        image->width() / imageDpr,
        image->height() / imageDpr);
    painter->drawImage(
        QRectF(QPointF(0.0, 0.0), logicalSize),
        *image,
        QRectF(image->rect()));
}

void EditorViewItem::scheduleFrameRefresh()
{
    if (QThread::currentThread() != thread()) {
        QMetaObject::invokeMethod(
            this,
            [this]() { scheduleFrameRefresh(); },
            Qt::QueuedConnection);
        return;
    }
    if (m_frameRefreshPending) {
        return;
    }
    m_frameRefreshPending = true;
    QTimer::singleShot(0, this, [this]() {
        refreshFrame();
    });
}

void EditorViewItem::refreshFrame()
{
    if (QThread::currentThread() != thread()) {
        QMetaObject::invokeMethod(
            this,
            [this]() { refreshFrame(); },
            Qt::QueuedConnection);
        return;
    }
    m_frameRefreshPending = false;
    if (!m_session) {
        publishImage(std::shared_ptr<const QImage>());
        update();
        return;
    }

    const QRectF exposedRect(
        QPointF(0.0, 0.0), boundingRect().size());
    const qreal devicePixelRatio =
        window() ? window()->devicePixelRatio() : 1.0;
    const qreal safeDevicePixelRatio =
        std::isfinite(devicePixelRatio)
            && devicePixelRatio > 0.0
        ? devicePixelRatio
        : 1.0;
    const qreal pixelWidth =
        exposedRect.width() * safeDevicePixelRatio;
    const qreal pixelHeight =
        exposedRect.height() * safeDevicePixelRatio;
    if (!std::isfinite(pixelWidth)
        || !std::isfinite(pixelHeight)
        || pixelWidth <= 0.0
        || pixelHeight <= 0.0
        || pixelWidth > std::numeric_limits<int>::max()
        || pixelHeight > std::numeric_limits<int>::max()) {
        publishImage(std::shared_ptr<const QImage>());
        update();
        return;
    }

    const QSize pixelSize(
        std::max(1, static_cast<int>(std::ceil(pixelWidth))),
        std::max(1, static_cast<int>(std::ceil(pixelHeight))));
    std::shared_ptr<QImage> image(
        new QImage(
            pixelSize,
            QImage::Format_ARGB32_Premultiplied));
    if (image->isNull()) {
        publishImage(std::shared_ptr<const QImage>());
        update();
        return;
    }
    image->setDevicePixelRatio(safeDevicePixelRatio);
    image->fill(QColor(15, 22, 35));

    const RenderFrame frame =
        m_session->buildRenderFrame(
            exposedRect,
            safeDevicePixelRatio);
    QPainter imagePainter(image.get());
    Renderer renderer;
    renderer.paint(imagePainter, frame);
    imagePainter.end();

    publishImage(image);
    update();
}

void EditorViewItem::publishImage(
    const std::shared_ptr<const QImage>& image)
{
    QMutexLocker locker(&m_imageMutex);
    m_publishedImage = image;
}

void EditorViewItem::keyPressEvent(QKeyEvent* event)
{
    if (!m_session || !m_session->isEnabled()) {
        event->ignore();
        return;
    }
    const Qt::KeyboardModifiers modifiers = event->modifiers();
    if (modifiers.testFlag(Qt::ControlModifier)
        || modifiers.testFlag(Qt::AltModifier)
        || modifiers.testFlag(Qt::MetaModifier)) {
        event->ignore();
        return;
    }

    switch (event->key()) {
    case Qt::Key_Left:
        m_session->cursor()->moveLeft();
        break;
    case Qt::Key_Right:
        m_session->cursor()->moveRight();
        break;
    case Qt::Key_Up:
        m_session->cursor()->moveUp();
        break;
    case Qt::Key_Down:
        m_session->cursor()->moveDown();
        break;
    case Qt::Key_Home:
        m_session->cursor()->moveToLineStart();
        break;
    case Qt::Key_End:
        m_session->cursor()->moveToLineEnd();
        break;
    case Qt::Key_PageUp:
        m_session->moveCursorPageUp(false);
        break;
    case Qt::Key_PageDown:
        m_session->moveCursorPageDown(false);
        break;
    case Qt::Key_Backspace:
        m_session->deleteBackward();
        break;
    case Qt::Key_Delete:
        m_session->deleteForward();
        break;
    case Qt::Key_Return:
    case Qt::Key_Enter:
        m_session->insertText(QStringLiteral("\n"));
        break;
    default: {
        const QString text = event->text();
        if (!text.isEmpty()
            && (text.at(0).isPrint() || text.at(0) == QLatin1Char('\t'))) {
            m_session->insertText(text);
            event->accept();
        } else {
            event->ignore();
        }
        return;
    }
    }
    event->accept();
}

void EditorViewItem::mousePressEvent(QMouseEvent* event)
{
    forceActiveFocus();
    emit activated();
    m_pressPoint = event->localPos();
    m_lastDragPoint = m_pressPoint;
    if (!m_session || !m_session->isEnabled()) {
        event->ignore();
        return;
    }
    m_dragSelecting = event->button() == Qt::LeftButton
        && m_session->multiSelectMode();
    m_longPressTimer.start();
    if (event->button() == Qt::LeftButton) {
        m_session->setCursorFromPoint(event->localPos(), false);
    }
    event->accept();
}

void EditorViewItem::mouseMoveEvent(QMouseEvent* event)
{
    if ((event->localPos() - m_pressPoint).manhattanLength() > 8.0) {
        m_longPressTimer.stop();
    }
    m_lastDragPoint = event->localPos();
    updateAutoScrollState(m_lastDragPoint, event->buttons());
    if (!m_session || !m_session->isEnabled()) {
        event->ignore();
        return;
    }
    if (m_dragSelecting && event->buttons().testFlag(Qt::LeftButton)) {
        m_session->updateSelectionFromPoint(event->localPos());
    }
    event->accept();
}

void EditorViewItem::mouseReleaseEvent(QMouseEvent* event)
{
    m_longPressTimer.stop();
    m_autoScrollTimer.stop();
    m_dragSelecting = false;
    if (!m_session || !m_session->isEnabled()) {
        event->ignore();
        return;
    }
    event->accept();
}

void EditorViewItem::updateAutoScrollState(const QPointF& point, Qt::MouseButtons buttons)
{
    const bool shouldRun = m_session
        && m_dragSelecting
        && buttons.testFlag(Qt::LeftButton)
        && m_session->multiSelectMode()
        && isNearAutoScrollEdge(point);
    if (shouldRun) {
        if (!m_autoScrollTimer.isActive()) {
            m_autoScrollTimer.start();
        }
    } else {
        m_autoScrollTimer.stop();
    }
}

bool EditorViewItem::isNearAutoScrollEdge(const QPointF& point) const
{
    constexpr qreal margin = 28.0;
    return point.x() < margin
        || point.x() > width() - margin
        || point.y() < margin
        || point.y() > height() - margin;
}

void EditorViewItem::wheelEvent(QWheelEvent* event)
{
    if (!m_session || !m_session->isEnabled()) {
        event->ignore();
        return;
    }
    const QPoint pixelDelta = event->pixelDelta();
    const QPoint angleDelta = event->angleDelta();
    const qreal dx = pixelDelta.x() != 0 ? -pixelDelta.x() : -angleDelta.x() / 3.0;
    const qreal dy = pixelDelta.y() != 0 ? -pixelDelta.y() : -angleDelta.y() / 3.0;
    m_session->scrollBy(dx, dy);
    event->accept();
}

void EditorViewItem::inputMethodEvent(QInputMethodEvent* event)
{
    if (!m_session || !m_session->isEnabled()) {
        event->ignore();
        return;
    }
    int preeditCursor = event->preeditString().length();
    for (const QInputMethodEvent::Attribute& attribute : event->attributes()) {
        if (attribute.type == QInputMethodEvent::Cursor) {
            preeditCursor = attribute.start;
            break;
        }
    }
    if (!event->commitString().isEmpty() || event->replacementLength() > 0) {
        m_session->commitInputMethodText(event->commitString(),
                                         event->replacementStart(),
                                         event->replacementLength());
    }
    m_session->setPreeditText(event->preeditString(), preeditCursor);
    QGuiApplication::inputMethod()->update(
        Qt::ImCursorRectangle
        | Qt::ImCursorPosition
        | Qt::ImAnchorPosition
        | Qt::ImSurroundingText);
    event->accept();
}

QVariant EditorViewItem::inputMethodQuery(Qt::InputMethodQuery query) const
{
    if (!m_session) {
        return QQuickPaintedItem::inputMethodQuery(query);
    }

    constexpr int ContextRadius = 2048;
    constexpr int MaximumSelectionForInputMethod = 4096;
    const DocumentModel* document = m_session->document();
    const EditorCursor* editorCursor = m_session->cursor();
    const SelectionRange selection = editorCursor->selection();
    const int cursor = editorCursor->position();
    const int contextStart = std::max(0, cursor - ContextRadius);
    const int contextEnd = std::min(document->length(), cursor + ContextRadius);

    switch (query) {
    case Qt::ImEnabled:
        return m_session->isEnabled();
    case Qt::ImCursorRectangle: {
        return m_session->inputMethodCursorRect();
    }
    case Qt::ImFont: {
        return m_session->editorFont();
    }
    case Qt::ImCursorPosition:
        return cursor - contextStart;
    case Qt::ImAnchorPosition:
        return selection.anchor >= contextStart && selection.anchor <= contextEnd
            ? selection.anchor - contextStart
            : cursor - contextStart;
    case Qt::ImAbsolutePosition:
        return cursor;
    case Qt::ImSurroundingText:
        return document->text(contextStart, contextEnd - contextStart);
    case Qt::ImTextBeforeCursor:
        return document->text(contextStart, cursor - contextStart);
    case Qt::ImTextAfterCursor:
        return document->text(cursor, contextEnd - cursor);
    case Qt::ImCurrentSelection:
        return selection.end() - selection.start() <= MaximumSelectionForInputMethod
            ? document->text(selection.start(), selection.end() - selection.start())
            : QString();
    case Qt::ImMaximumTextLength:
        return std::numeric_limits<int>::max();
    case Qt::ImHints:
        return static_cast<int>(Qt::ImhNone);
    default:
        return QQuickPaintedItem::inputMethodQuery(query);
    }
}

void EditorViewItem::geometryChanged(const QRectF& newGeometry, const QRectF& oldGeometry)
{
    QQuickPaintedItem::geometryChanged(newGeometry, oldGeometry);
    if (!m_session) {
        return;
    }

    m_session->setViewportSize(newGeometry.size());
    scheduleFrameRefresh();
}

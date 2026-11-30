#pragma once
#define GL_GLEXT_PROTOTYPES

// No GL/GLEW includes here.  This header uses no GL type or function -- only
// Qt's QOpenGLWidget/QOpenGLContext -- and pulling glew.h in ahead of them made
// Qt warn, once per translation unit that includes this header:
//
//   qopenglfunctions.h is not compatible with GLEW, GLEW defines will be undefined
//   To use GLEW with Qt, do not include <qopengl.h> or <QOpenGLFunctions> after glew.h
//
// which is not merely noise: Qt undefines GLEW's macros when it wins the race.
// Code that genuinely needs GLEW uses glewsupport.h, which keeps it in a
// translation unit free of Qt's OpenGL headers.

#include <map>
#include <QOpenGLWidget>
#include <QOpenGLContext>
#include <QString>

class QLabel;
class QResizeEvent;

#include "cad/storage/document.h"
#include "cad/storage/entitycontainer.h"
#include "drawitems/lcvdrawitem.h"

#include "events/mousemoveevent.h"

#include <cad/events/addentityevent.h>
#include <cad/events/removeentityevent.h>

#include <events/drawevent.h>
#include <events/mousereleaseevent.h>
#include <events/selecteditemsevent.h>

#include <managers/dragmanager.h>
#include <managers/hookmanager.h>

#include "documentcanvas.h"

#include "painters/createpainter.h"

#include <QOpenGLDebugMessage>

namespace lc {
namespace ui {
struct MouseEvent {
    enum Modifier {
        NoModifer = 0,
        SHIFT = 1,
        META = 2,
        CTRL = 4,
        ALT = 8,
        UNICODE_ACCEL = 16
    };

    enum Button {
        NoButton = 0,
        LeftButton = 1,
        RightButton = 2,
        MidButton = 4
    };

    enum Type {
        move = 1,
        scroll = 2,
        click = 3,
        release = 4,
        drag = 5
    };


    Type eventType;
    unsigned int buttons;
    unsigned int modifiers;
    int mouseX;
    int mouseY;
    int scale;
};

// Retained documents/previews may outlive the Qt view. Disconnect their Nano
// subscriptions automatically instead of leaving callbacks to deleted widgets.
class LCADViewer : public QOpenGLWidget, public Nano::Observer
{
    Q_OBJECT

public:
    LCADViewer(QWidget* parent = 0);

    ~LCADViewer();

    void setDocument(std::shared_ptr<lc::storage::Document> document, meta::Block_CSPtr viewport=nullptr);

    void setSnapManager(std::shared_ptr<lc::viewer::manager::SnapManager> snapmanager);

    void setDragManager(lc::viewer::manager::DragManager_SPtr dragManager);

    std::shared_ptr<lc::viewer::DocumentCanvas> documentCanvas() const;

    /**
     * @brief User-facing text for an OpenGL initialization failure.
     *
     * The drawing canvas cannot render without a working GL context. A
     * failure used to leave a transparent widget with only a log line; this
     * message states the cause so the user has something actionable to try.
     * When `platformName` (QGuiApplication::platformName()) is a Wayland
     * platform it also suggests running on xcb instead.
     */
    static QString glInitializationFailureMessage(const QString& detail, const QString& platformName);

    void autoScale() const {
        if (_glInitializationFailure.isEmpty()
            && _docCanvas != nullptr && _documentPainter != nullptr) {
            _docCanvas->autoScale(*_documentPainter);
        }
    }

    void setOperationActive(bool operationActiveIn);

    bool operationActive() const;

    const std::shared_ptr<lc::viewer::DocumentCanvas>& docCanvas() const;

    void updateHelper();

    void setContextMenuManagerId(int contextMenuManagerId);

protected:
    void paintGL();

    virtual void mousePressEvent(QMouseEvent* event);

    virtual void mouseMoveEvent(QMouseEvent* event);

    virtual void mouseReleaseEvent(QMouseEvent* event);

    virtual void wheelEvent(QWheelEvent* event);

    virtual void keyPressEvent(QKeyEvent* event);

    virtual void keyReleaseEvent(QKeyEvent* event);

    void resizeGL(int w, int h);

    void resizeEvent(QResizeEvent* event) override;

    void contextMenuEvent(QContextMenuEvent* event) override;

signals:
    void mouseMoveEvent();

    void mousePressEvent();

    void mouseReleaseEvent();

    void selectionChangeEvent();

    void keyPressEvent(int);

    void drawEvent(const lc::viewer::event::DrawEvent&);

    void selectedItemsEvent(const lc::viewer::event::SelectedItemsEvent&);

public slots:
    void messageLogged(const QOpenGLDebugMessage &msg);

private:
    void _selectionChanged();

    bool dragHandler(lc::ui::HookEvent&);
    bool selectHandler(lc::ui::HookEvent&);
    bool panHandler(lc::ui::HookEvent&);

    void initializeGL();

    void reportGlInitializationFailure(const QString& detail);

    void createPainters(unsigned int width, unsigned int height);

    void deletePainters();

    void updateBackground();

    void updateDocument();

    void on_commitProcessEvent(const lc::event::CommitProcessEvent& event);

    /* for panning */
    bool _altKeyActive;
    // For selection
    bool _ctrlKeyActive;
    std::shared_ptr<lc::viewer::DocumentCanvas> _docCanvas;
    bool _mouseScrollKeyActive;

    bool _operationActive;

    std::map<lc::viewer::LcPainter*, QImage*> imagemaps;

    double _scale;
    double _zoomMin;
    double _zoomMax;

    // When set to true, the line width on screen will scale with the zoom factor
    bool _scaleLineWidth;

    // Fit the document to the view once the widget has a real device size.
    bool _autoScalePending;

    // Non-empty once OpenGL initialization has failed; keeps the failure
    // text from being shown again if the context is recreated.
    QString _glInitializationFailure;

    // Covers the dead canvas with the failure explanation. Kept as a child
    // widget rather than a dialog: it needs no second platform window and no
    // nested event loop while the GL context is being set up.
    QLabel* _glFailureOverlay;

    QPoint startSelectPos;

    // Entity container that track's all entities within the document
    std::shared_ptr<lc::storage::Document> _document;
    std::shared_ptr<lc::viewer::manager::SnapManager> _snapManager;
    lc::viewer::manager::DragManager_SPtr _dragManager;
    lc::ui::HookManager _hookManager;

    lc::viewer::LcPainter* _backgroundPainter;
    lc::viewer::LcPainter* _documentPainter;
    lc::viewer::LcPainter* _foregroundPainter;

    int _contextMenuManagerId;
};
}
}

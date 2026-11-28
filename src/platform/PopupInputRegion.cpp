#include "platform/PopupInputRegion.h"

#include <QGuiApplication>
#include <QRect>
#include <QRegion>
#include <QWindow>

#include <algorithm>
#include <cmath>
#include <vector>

// After Qt's headers, which define Q_OS_MACOS.
#ifdef Q_OS_MACOS
#include "platform/mac/MacClickThrough.h"
#endif

#ifdef SPEECHER_WITH_X11
// Last: Xlib's macros (None, Status, Bool) would clash with Qt's headers.
#include <X11/Xlib.h>
#include <X11/extensions/shape.h>
#endif

namespace speecher {

namespace {

#ifdef SPEECHER_WITH_X11
// Only rect takes the pointer; the window's shape, which also clips what is
// drawn, stays whole.
void setX11InputShape(Display *display, const QWindow &window, const QRect &rect)
{
    const qreal ratio = window.devicePixelRatio();
    const QRect native = QRectF(QPointF(rect.topLeft()) * ratio, QSizeF(rect.size()) * ratio).toAlignedRect();
    XRectangle shape{short(native.x()), short(native.y()), ushort(native.width()), ushort(native.height())};
    XShapeCombineRectangles(display, window.winId(), ShapeInput, 0, 0, &shape, 1, ShapeSet, Unsorted);
    XFlush(display);
}

// Whether a compositing manager runs on the window's screen. Without one the
// window's transparent room is drawn opaque, a big square around the capsule.
bool x11Composited(Display *display)
{
    const QByteArray name = "_NET_WM_CM_S" + QByteArray::number(DefaultScreen(display));
    const Atom selection = XInternAtom(display, name.constData(), False);
    return XGetSelectionOwner(display, selection) != 0;
}

// Without a compositor, the window's bounding shape clips it to rect with
// rounded corners (the capsule's 22 px radius), so only the capsule shows;
// the shadow, which needs blending, is dropped.
void setX11BoundingShape(Display *display, const QWindow &window, const QRect &rect)
{
    const qreal ratio = window.devicePixelRatio();
    const QRect native = QRectF(QPointF(rect.topLeft()) * ratio, QSizeF(rect.size()) * ratio).toAlignedRect();
    std::vector<XRectangle> rects;
    if (!native.isEmpty()) {
        const int r = std::min({int(22 * ratio), native.width() / 2, native.height() / 2});
        for (int y = 0; y < r; ++y) {
            const double dy = r - y - 0.5;
            const int dx = int(std::lround(r - std::sqrt(std::max(0.0, double(r) * r - dy * dy))));
            const ushort w = ushort(std::max(0, native.width() - 2 * dx));
            rects.push_back({short(native.x() + dx), short(native.y() + y), w, 1});
            rects.push_back({short(native.x() + dx), short(native.bottom() - y), w, 1});
        }
        if (native.height() > 2 * r) {
            rects.push_back({short(native.x()), short(native.y() + r), ushort(native.width()),
                             ushort(native.height() - 2 * r)});
        }
    }
    if (rects.empty()) {
        rects.push_back({0, 0, 0, 0});
    }
    XShapeCombineRectangles(display, window.winId(), ShapeBounding, 0, 0, rects.data(), int(rects.size()),
                            ShapeSet, Unsorted);
}
#endif

} // namespace

void setPopupInputRegion(QWindow &window, const QRect &inputRegion, const QRect &shadowRegion)
{
#if defined(Q_OS_MACOS)
    // Cocoa's mask clips drawing too, which cut the shadow off.
    Q_UNUSED(shadowRegion);
    mac::takeClicksOnlyIn(&window, inputRegion);
#elif defined(Q_OS_WIN)
    // The mask is the window region, which clips drawing too, so it takes in
    // the shadow. A click on the shadow, a ring 20 pixels wide at the sides,
    // 12 above the capsule and 28 below it, stays with the popup.
    Q_UNUSED(inputRegion);
    window.setMask(QRegion(shadowRegion));
#else
    Q_UNUSED(shadowRegion);
#ifdef SPEECHER_WITH_X11
    // On X11 the mask would be the window's shape, cutting off the shadow and
    // the capsule wherever it moves past the region, so only the input shape
    // is set. By name: offscreen also answers to QX11Application, with no
    // display.
    if (QGuiApplication::platformName() == QLatin1String("xcb")) {
        Display *display = qGuiApp->nativeInterface<QNativeInterface::QX11Application>()->display();
        if (!x11Composited(display)) {
            setX11BoundingShape(display, window, inputRegion);
        }
        setX11InputShape(display, window, inputRegion);
        return;
    }
#endif
    // On Wayland the mask is the surface's input region.
    window.setMask(QRegion(inputRegion));
#endif
}

} // namespace speecher

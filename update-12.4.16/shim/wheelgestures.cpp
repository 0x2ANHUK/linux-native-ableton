// Alt+wheel and touchpad pinch zoom (issue #16).
//
// Alt+wheel (LIVE_ALT_WHEEL=0 turns this off): Qt 5's xcb plugin swaps the two
// wheel axes while Alt is held (its own "Alt scrolls horizontally" rule), so
// Live got Alt+vertical wheel as a horizontal one and its Alt+wheel actions
// (track height in the Arrangement) never ran; Alt with a sideways scroll did
// them instead. The shim wraps the plugin's one call into
// QWindowSystemInterface::handleWheelEvent and swaps the axes back while Alt is
// held, so Live sees the wheel as it does on Windows and macOS.
//
// Pinch zoom (LIVE_PINCH_ZOOM=0 turns this off): Qt 5.15 does not read the
// touchpad gestures of XInput 2.4 (Xwayland 23.1 and later, X.Org with
// libinput). The shim asks for pinch events on Live's windows over its own X
// connection, read by a thread, and turns each scale change into Ctrl+wheel
// (Live's zoom: Ctrl+wheel) at the pointer, in the main thread: pinching out
// zooms in, and a pinch that doubles the scale doubles the zoom (in the
// Arrangement; 280 wheel units).
#include <QGuiApplication>
#include <QPointer>
#include <QTimer>
#include <QWindow>
#include <xcb/xcb.h>
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <dlfcn.h>
#include <thread>

void menufixTrace(const char *fmt, int a = 0, int b = 0, int c = 0);
bool shimPatchGot(const char *library, const char *name, void *replacement); // dragcursor.cpp

namespace {

using WheelFn = bool (*)(QWindow *, ulong, const QPointF &, const QPointF &, QPoint, QPoint, Qt::KeyboardModifiers,
                         Qt::ScrollPhase, Qt::MouseEventSource, bool);
WheelFn realWheel;

constexpr char kWheelSymbol[] =
    "_ZN22QWindowSystemInterface16handleWheelEventEP7QWindowmRK7QPointFS4_6QPointS5_6QFlagsIN2Qt16KeyboardModifierEENS7_11ScrollPhaseENS7_16MouseEventSourceEb";

bool wheelFromXcb(QWindow *window, ulong time, const QPointF &local, const QPointF &global, QPoint pixelDelta,
                  QPoint angleDelta, Qt::KeyboardModifiers mods, Qt::ScrollPhase phase,
                  Qt::MouseEventSource source, bool inverted)
{
#ifdef PINCH_TEST
    static int traced = 0;
    if (++traced <= 60)
        menufixTrace("wheelgestures: xcb wheel angle %d,%d mods 0x%x\n", angleDelta.x(), angleDelta.y(), int(mods));
#endif
    if (mods & Qt::AltModifier) { // undo the plugin's swap
        pixelDelta = pixelDelta.transposed();
        angleDelta = angleDelta.transposed();
    }
    return realWheel(window, time, local, global, pixelDelta, angleDelta, mods, phase, source, inverted);
}

// ---- pinch ----------------------------------------------------------------

constexpr uint16_t kPinchBegin = 27, kPinchUpdate = 28, kPinchEnd = 29; // XI_GesturePinch*, XI 2.4
constexpr uint32_t kPinchCancelled = 1;                                  // XIGesturePinchEventCancelled
constexpr double kUnitsPerDoubling = 280; // wheel units (120 = one notch) per doubling of the pinch scale

struct EventMask {
    uint16_t deviceid, mask_len;
    uint32_t mask;
};
struct QueryVersionReply {
    uint8_t response_type, pad0;
    uint16_t sequence;
    uint32_t length;
    uint16_t major_version, minor_version;
    uint8_t pad1[20];
};
using QueryVersionFn = xcb_void_cookie_t (*)(xcb_connection_t *, uint16_t, uint16_t); // cookie: one uint
using QueryVersionReplyFn = QueryVersionReply *(*)(xcb_connection_t *, xcb_void_cookie_t, xcb_generic_error_t **);
using SelectFn = xcb_void_cookie_t (*)(xcb_connection_t *, xcb_window_t, uint16_t, const EventMask *);
SelectFn selectEvents;

xcb_connection_t *own;
uint8_t xiOpcode;

// XIGesturePinchEvent as libxcb hands it over: the 32-byte event, libxcb's
// full sequence number, then the rest of the event.
struct PinchEvent {
    uint8_t response_type, extension;
    uint16_t sequence;
    uint32_t length;
    uint16_t event_type, deviceid;
    uint32_t time, detail, root, event, child;
    uint32_t full_sequence;
    int32_t root_x, root_y, event_x, event_y; // 16.16 fixed point
    int32_t delta_x, delta_y, delta_unaccel_x, delta_unaccel_y;
    int32_t scale, delta_angle;
    uint16_t sourceid, pad0;
    uint32_t mods_base, mods_latched, mods_locked, mods_effective;
    uint8_t group[4];
    uint32_t flags;
};
static_assert(sizeof(PinchEvent) == 104, "XIGesturePinchEvent layout");

struct Pinch {
    QPointer<QWindow> window;
    double lastScale = 1;
    double units = 0; // not yet sent, in wheel units
} pinch;

QWindow *windowOf(uint32_t id)
{
    for (QWindow *w : QGuiApplication::topLevelWindows())
        if (w->handle() && w->winId() == id)
            return w;
    return nullptr;
}

// Main thread.
void handlePinch(uint16_t type, uint32_t window, uint32_t time, QPointF local, QPointF global, double scale,
                 uint32_t flags, Qt::KeyboardModifiers mods)
{
    if (type == kPinchBegin) {
        pinch = Pinch{windowOf(window), 1, 0};
        static int traced = 0;
        if (++traced <= 3)
            menufixTrace("wheelgestures: pinch on window 0x%x (Live window: %d)\n", int(window), pinch.window ? 1 : 0);
        return;
    }
    if (!pinch.window || scale <= 0)
        return;
    if (type == kPinchUpdate || (type == kPinchEnd && !(flags & kPinchCancelled))) {
        pinch.units += std::log2(scale / pinch.lastScale) * kUnitsPerDoubling;
        pinch.lastScale = scale;
        const int whole = int(pinch.units); // toward zero; the rest is kept
        if (whole) {
            pinch.units -= whole;
#ifdef PINCH_TEST
            menufixTrace("wheelgestures: pinch wheel %d mods 0x%x\n", whole, int(mods | Qt::ControlModifier));
#endif
            realWheel(pinch.window, time, local, global, QPoint(), QPoint(0, whole),
                      mods | Qt::ControlModifier, Qt::NoScrollPhase,
                      Qt::MouseEventNotSynthesized, false);
        }
    }
    if (type == kPinchEnd)
        pinch = Pinch{};
}

// The keyboard modifiers of an X event as Qt's, without Alt (Live's Ctrl+Alt+wheel
// is not zoom).
Qt::KeyboardModifiers modifiersOf(uint32_t x)
{
    Qt::KeyboardModifiers m;
    if (x & 1)
        m |= Qt::ShiftModifier;
    if (x & 0x40)
        m |= Qt::MetaModifier;
    return m;
}

void readEvents()
{
    int device = -1; // the device of the pinch in progress; others are left out
    while (xcb_generic_event_t *e = xcb_wait_for_event(own)) {
        if ((e->response_type & 0x7f) == XCB_GE_GENERIC) {
            const auto *p = reinterpret_cast<const PinchEvent *>(e);
            if (p->extension == xiOpcode && p->event_type >= kPinchBegin && p->event_type <= kPinchEnd) {
                const uint16_t type = p->event_type;
                if (type == kPinchBegin ? device != -1 : device != p->deviceid) {
                    free(e);
                    continue;
                }
                device = type == kPinchEnd ? -1 : p->deviceid;
                const Qt::KeyboardModifiers mods = modifiersOf(p->mods_effective);
                const uint32_t window = p->event, time = p->time, flags = p->flags;
                const QPointF local(p->event_x / 65536.0, p->event_y / 65536.0);
                const QPointF global(p->root_x / 65536.0, p->root_y / 65536.0);
                const double scale = p->scale / 65536.0;
                QMetaObject::invokeMethod(
                    qApp, [=] { handlePinch(type, window, time, local, global, scale, flags, mods); },
                    Qt::QueuedConnection);
            }
        }
        free(e);
    }
}

void selectPinch(uint32_t window)
{
    const EventMask mask{1 /* XIAllMasterDevices */, 1,
                         (1u << kPinchBegin) | (1u << kPinchUpdate) | (1u << kPinchEnd)};
    selectEvents(own, window, 1, &mask);
    xcb_flush(own);
}

// Asks for pinch events on each of Live's top-level windows when it is shown.
class PinchWindows : public QObject {
public:
    bool eventFilter(QObject *obj, QEvent *ev) override
    {
        if (ev->type() == QEvent::Show && obj->isWindowType()) {
            auto *w = static_cast<QWindow *>(obj);
            if (w->isTopLevel() && w->handle() && w->type() != Qt::Popup && w->type() != Qt::ToolTip)
                selectPinch(uint32_t(w->winId()));
        }
        return false;
    }
};

bool startPinch()
{
    if (const char *off = getenv("LIVE_PINCH_ZOOM"); off && *off == '0')
        return false;
    if (QGuiApplication::platformName() != QLatin1String("xcb"))
        return false;
    void *xi = dlopen("libxcb-xinput.so.0", RTLD_NOW | RTLD_NOLOAD);
    if (!xi)
        xi = dlopen("libxcb-xinput.so.0", RTLD_NOW);
    if (!xi)
        return false;
    auto queryVersion = reinterpret_cast<QueryVersionFn>(dlsym(xi, "xcb_input_xi_query_version"));
    auto queryVersionReply = reinterpret_cast<QueryVersionReplyFn>(dlsym(xi, "xcb_input_xi_query_version_reply"));
    selectEvents = reinterpret_cast<SelectFn>(dlsym(xi, "xcb_input_xi_select_events"));
    if (!queryVersion || !queryVersionReply || !selectEvents)
        return false;
    own = xcb_connect(nullptr, nullptr);
    if (xcb_connection_has_error(own)) {
        xcb_disconnect(own);
        own = nullptr;
        return false;
    }
    xcb_query_extension_reply_t *ext =
        xcb_query_extension_reply(own, xcb_query_extension(own, 15, "XInputExtension"), nullptr);
    if (ext && ext->present)
        xiOpcode = ext->major_opcode;
    free(ext);
    QueryVersionReply *version = xiOpcode ? queryVersionReply(own, queryVersion(own, 2, 4), nullptr) : nullptr;
    const bool gestures = version && (version->major_version > 2 || (version->major_version == 2 && version->minor_version >= 4));
    menufixTrace("wheelgestures: XInput %d.%d on the server\n", version ? version->major_version : 0,
                 version ? version->minor_version : 0);
    free(version);
    if (!gestures) {
        xcb_disconnect(own);
        own = nullptr;
        return false;
    }
    std::thread(readEvents).detach();
    qApp->installEventFilter(new PinchWindows);
    for (QWindow *w : QGuiApplication::topLevelWindows())
        if (w->isVisible() && w->handle() && w->type() != Qt::Popup && w->type() != Qt::ToolTip)
            selectPinch(uint32_t(w->winId()));
    return true;
}


#ifdef PINCH_TEST
// Test builds only: write "X Y SCALE..." into the file LIVE_PINCH_TEST names; the
// shim plays one pinch at screen position X,Y on Live's main window (one update per
// 40 ms) and deletes the file.
void testPinch()
{
    const char *file = getenv("LIVE_PINCH_TEST");
    if (!file)
        return;
    auto *timer = new QTimer(qApp);
    QObject::connect(timer, &QTimer::timeout, [path = QByteArray(file)] {
        FILE *f = fopen(path.constData(), "r");
        if (!f)
            return;
        char buf[1024] = {};
        fread(buf, 1, sizeof buf - 1, f);
        fclose(f);
        remove(path.constData());
        const QList<QByteArray> parts = QByteArray(buf).simplified().split(' ');
        QWindow *main = nullptr;
        for (QWindow *w : QGuiApplication::topLevelWindows())
            if (w->isVisible() && (!main || w->width() * w->height() > main->width() * main->height()))
                main = w;
        if (!main || parts.size() < 3)
            return;
        const QPointF global(parts[0].toDouble(), parts[1].toDouble());
        const QPointF local = global - QPointF(main->geometry().topLeft());
        const uint32_t id = uint32_t(main->winId());
        menufixTrace("wheelgestures: test pinch, %d updates\n", parts.size() - 2);
        handlePinch(kPinchBegin, id, 0, local, global, 1, 0, {});
        for (int i = 2; i < parts.size(); ++i) {
            const double scale = parts[i].toDouble();
            const bool last = i == parts.size() - 1;
            QTimer::singleShot(40 * (i - 1), [=] {
                handlePinch(last ? kPinchEnd : kPinchUpdate, id, 0, local, global, scale, 0, {});
            });
        }
    });
    timer->start(300);
}
#endif

} // namespace

void installWheelGestures()
{
    // After the event loop starts: the xcb plugin is loaded by then.
    QTimer::singleShot(0, [] {
        realWheel = reinterpret_cast<WheelFn>(dlvsym(RTLD_DEFAULT, kWheelSymbol, "Qt_5_PRIVATE_API"));
        if (!realWheel) {
            menufixTrace("wheelgestures: no handleWheelEvent in this Qt, left alone\n");
            return;
        }
        const char *alt = getenv("LIVE_ALT_WHEEL");
        if (!(alt && *alt == '0'))
            menufixTrace(shimPatchGot("libQt5XcbQpa.so", kWheelSymbol, reinterpret_cast<void *>(&wheelFromXcb))
                             ? "wheelgestures: Alt+wheel axes kept\n"
                             : "wheelgestures: Alt+wheel not hooked\n");
        menufixTrace(startPinch() ? "wheelgestures: pinch zoom on\n" : "wheelgestures: pinch zoom off\n");
#ifdef PINCH_TEST
        testPinch();
#endif
    });
}

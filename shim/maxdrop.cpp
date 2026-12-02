// Files dragged from Live's browser onto a Max for Live device (Granulator's or
// Simpler-like "Drop Sample Here" areas, live.drop) reach the device.
//
// Live's browser drag is a Qt drag whose data is the file's text/uri-list. A Max
// device draws in an X window of the Max runtime (maxviews.cpp), inside a host
// window inside Live's; that window takes XDND drops. Qt's drag (QXcbDrag::move)
// walks the windows under the pointer from the root down and stops at the first
// one with XdndAware: Live's own. So the drop went to Live, which replaced the
// device with a Simpler holding the sample. On Windows the drop reaches Max's
// own window (an OLE drop target).
//
// While Live drags and the pointer is over a foreign XdndAware window inside
// Live's, Qt's XdndAware lookups (xcb_get_property through libQt5XcbQpa's GOT)
// of Live's own windows answer "not aware", so Qt walks on to Max's window and
// runs XDND with it. Three more things make the exchange work:
//   - XdndSelection: Max reads the files through it, so Live must own it.
//     Taking it during a drag (as Qt does at the start of one, which
//     dragcursor.cpp skips for Live's drags) makes KWin start its own X-to-
//     Wayland drag, which shows its "not-allowed" cursor for the rest of the
//     drag. KWin does that only while a button is held, so Live's main
//     window takes XdndSelection while no button is: shortly after start,
//     after each of Live's drags and after a drop from another program
//     (which hands the selection to that program). Qt answers requests for it
//     whatever window owns it. If another program has it when a drag reaches
//     Max, Live takes it then (and KWin's cursor shows for that drag).
//   - Live hides a device's view when it switches the detail view to the
//     track under the pointer during a drag; Qt picks a new target only when
//     the pointer moves, so a drop without moving went to the hidden Max
//     window. While a Max window is the target, a timer checks it is still
//     shown and otherwise passes Qt's drag a move at the pointer.
//   - Max asks for the data with timestamps Qt does not match (the position
//     word and the window, not the XdndPosition/XdndDrop time), and Qt then
//     refuses. Such SelectionRequests from the drop target get the time of
//     Qt's last XdndPosition/XdndDrop (event functions in the GOT).
//   - After QDrag::exec, Live clears its drag state (0x9c0e540, view +0x58)
//     only when the result is "ignored"; for any other result it expects its
//     own drop handler to have done it. A drop on Max returns Copy, and Live's
//     next drag never started. dragcursor.cpp's exec wrapper passes Ignore to
//     Live when the drop went to Max (maxDropEnd).
// Drops from other programs (a file manager): the other program (or KWin for
// Wayland programs) picks Live's top-level window as the XDND target, and Qt
// handled the drop, so Live again replaced the device. Incoming XDND messages
// are now read before Qt sees them (Qt's event functions in the GOT, on Qt's
// event-reader thread): while the drop position is over a Max window inside
// Live's, Live forwards them to that window with Live's window as the source
// (Max then answers Live), and forwards Max's XdndStatus/XdndFinished to the
// real source as Live's own (KWin checks that they name the window it sent to).
// Qt gets an XdndLeave when the pointer moves onto Max and a new XdndEnter when
// it comes back; messages it must not see are sent to no window. Max reads the
// files from the source's selection itself.
//
// Only drags of files go to Max, and not Live's own documents (devices, presets,
// racks, sets, clips, grooves, packs): Live's device drags carry an empty
// text/uri-list, and dropped on a Max device's body they must still insert or
// replace devices as before (Max accepts every drop over its view).
// Live 11 (11.3.43) drags files from its browser as Qt drags too (0x1b9bd20,
// with the files' URLs; its other drags are its own): dragcursor.cpp runs them
// through the same code as Live 12's.
// LIVE_MAX_DROP=0 turns it off.
#include <QCursor>
#include <QFileInfo>
#include <QMouseEvent>
#include <QTimer>
#include <QGuiApplication>
#include <QMimeData>
#include <QUrl>
#include <QThread>
#include <QWindow>
#include <xcb/xcb.h>
#include <algorithm>
#include <dlfcn.h>
#include <stdlib.h>
#include <string.h>

void menufixTrace(const char *fmt, int a = 0, int b = 0, int c = 0);

namespace {
using GetPropFn = xcb_get_property_cookie_t (*)(xcb_connection_t *, uint8_t, xcb_window_t, xcb_atom_t, xcb_atom_t, uint32_t, uint32_t);
using SendFn = xcb_void_cookie_t (*)(xcb_connection_t *, uint8_t, xcb_window_t, uint32_t, const char *);
using EventFn = xcb_generic_event_t *(*)(xcb_connection_t *);
using OwnerFn = xcb_void_cookie_t (*)(xcb_connection_t *, xcb_window_t, xcb_atom_t, xcb_timestamp_t);

GetPropFn realGetProperty;
SendFn realSendEvent;
EventFn realWaitEvent, realPollEvent, realPollQueued;
OwnerFn realSetOwner;
xcb_atom_t xdndAware, notAware, xdndSelection, xdndEnter, xdndPosition, xdndDrop;
bool active;              // hooks installed
bool inDrag;              // inside Live's QDrag::exec
bool droppedOnMax;        // this drag's drop went to a Max window
xcb_window_t maxTarget;   // the Max window Qt last sent XdndPosition / XdndDrop to
xcb_timestamp_t maxTime;  // that message's time
xcb_window_t maxShown;    // the Max window Qt currently targets (XdndEnter..XdndLeave/Drop)
xcb_connection_t *qtConnection; // Qt's, seen in its calls
xcb_atom_t xdndLeave, xdndFinished, xdndStatus, xdndTypeList;

// A drag from another program over Live, while forwarded to a Max window.
struct Incoming {
    xcb_window_t source = 0;  // the other program's (or KWin's) drag window
    xcb_window_t target = 0;  // Live's window that got XdndEnter
    xcb_client_message_event_t enter{};
    xcb_window_t max = 0;     // the Max window it is forwarded to, or 0 (Qt has it)
    bool dropped = false;
} incoming;
bool ownSelection = true; // Live takes XdndSelection when idle (Live 12: its drags reach Max)                   // touched on Qt's event-reader thread only

xcb_atom_t atom(xcb_connection_t *c, const char *name)
{
    xcb_intern_atom_reply_t *r = xcb_intern_atom_reply(c, xcb_intern_atom(c, 0, strlen(name), name), nullptr);
    const xcb_atom_t a = r ? r->atom : 0;
    free(r);
    return a;
}

bool isLiveWindow(xcb_window_t w)
{
    for (QWindow *win : QGuiApplication::allWindows())
        if (win->handle() && xcb_window_t(win->winId()) == w)
            return true;
    return false;
}

bool hasXdndAware(xcb_connection_t *c, xcb_window_t w)
{
    xcb_get_property_reply_t *r =
        xcb_get_property_reply(c, realGetProperty(c, 0, w, xdndAware, XCB_GET_PROPERTY_TYPE_ANY, 0, 0), nullptr);
    const bool aware = r && r->type != XCB_NONE;
    free(r);
    return aware;
}

// Live's main window (any of Live's X windows would do: Qt routes
// XdndSelection requests by the selection, not by the window).
xcb_window_t ownerWindow()
{
    xcb_window_t best = 0;
    int area = 0;
    for (QWindow *win : QGuiApplication::topLevelWindows())
        if (win->handle() && win->isVisible() && win->width() * win->height() > area)
            area = win->width() * win->height(), best = xcb_window_t(win->winId());
    return best;
}

bool buttonHeld(xcb_connection_t *c)
{
    const xcb_screen_t *screen = xcb_setup_roots_iterator(xcb_get_setup(c)).data;
    xcb_query_pointer_reply_t *p = xcb_query_pointer_reply(c, xcb_query_pointer(c, screen->root), nullptr);
    const bool held = !p || (p->mask & (XCB_BUTTON_MASK_1 | XCB_BUTTON_MASK_2 | XCB_BUTTON_MASK_3));
    free(p);
    return held;
}

bool qtWindow(xcb_connection_t *c, xcb_window_t w);

// Whether one of Live's windows owns XdndSelection.
bool liveOwnsSelection(xcb_connection_t *c)
{
    xcb_get_selection_owner_reply_t *r = xcb_get_selection_owner_reply(c, xcb_get_selection_owner(c, xdndSelection), nullptr);
    const xcb_window_t owner = r ? r->owner : 0;
    free(r);
    return owner && (isLiveWindow(owner) || qtWindow(c, owner));
}

// Takes XdndSelection for Live's main window when no button is held.
void takeSelectionIdle()
{
    xcb_connection_t *c = qtConnection;
    if (!active || inDrag || !ownSelection)
        return;
    if (!c) { // Qt has not made a call through the hooks yet
        QTimer::singleShot(1000, takeSelectionIdle);
        return;
    }
    if (liveOwnsSelection(c))
        return;
    const xcb_window_t w = ownerWindow();
    if (!w || buttonHeld(c)) {
        QTimer::singleShot(1000, takeSelectionIdle); // try again
        return;
    }
    realSetOwner(c, w, xdndSelection, XCB_CURRENT_TIME);
    xcb_flush(c);
    menufixTrace("maxdrop: XdndSelection taken by 0x%x\n", int(w));
}

// Max window that Qt targets got hidden: let Qt's drag pick its target again.
void recheckTarget()
{
    if (!inDrag || !maxShown || !qtConnection)
        return;
    xcb_get_window_attributes_reply_t *a =
        xcb_get_window_attributes_reply(qtConnection, xcb_get_window_attributes(qtConnection, maxShown), nullptr);
    const bool shown = a && a->map_state == XCB_MAP_STATE_VIEWABLE;
    free(a);
    if (!shown) {
        QWindow *win = nullptr;
        for (QWindow *w : QGuiApplication::topLevelWindows())
            if (w->handle() && xcb_window_t(w->winId()) == ownerWindow())
                win = w;
        if (win) {
            menufixTrace("maxdrop: target 0x%x hidden, drag target checked again\n", int(maxShown));
            const QPoint global = QCursor::pos();
            QMouseEvent move(QEvent::MouseMove, win->mapFromGlobal(global), global, Qt::NoButton, Qt::LeftButton,
                             QGuiApplication::keyboardModifiers());
            QCoreApplication::sendEvent(win, &move); // Qt's drag filters application events
        }
        maxShown = 0; // done; Live 11 may destroy the window, so Qt's XdndLeave is not seen
    }
    if (inDrag && maxShown)
        QTimer::singleShot(100, recheckTarget);
}

// Whether a window under the pointer below Live's window `top` takes drops and is not Live's.
bool maxWindowUnderPointer(xcb_connection_t *c, xcb_window_t top)
{
    xcb_window_t w = top;
    for (int depth = 0; depth < 8; ++depth) {
        xcb_query_pointer_reply_t *p = xcb_query_pointer_reply(c, xcb_query_pointer(c, w), nullptr);
        const xcb_window_t child = p ? p->child : 0;
        free(p);
        if (!child)
            return false;
        w = child;
        if (!isLiveWindow(w) && hasXdndAware(c, w))
            return true;
    }
    return false;
}

xcb_get_property_cookie_t getProperty(xcb_connection_t *c, uint8_t del, xcb_window_t w, xcb_atom_t prop,
                                      xcb_atom_t type, uint32_t offset, uint32_t length)
{
    qtConnection = c;
    if (inDrag && prop == xdndAware && QThread::currentThread() == qApp->thread() && isLiveWindow(w)
        && maxWindowUnderPointer(c, w))
        prop = notAware; // a property no window has: Qt reads "not aware" and walks on
    return realGetProperty(c, del, w, prop, type, offset, length);
}

// Whether `w` lies inside one of Live's windows (a Max view), not another program's.
bool insideLive(xcb_connection_t *c, xcb_window_t w)
{
    for (int depth = 0; depth < 10 && w; ++depth) {
        xcb_query_tree_reply_t *t = xcb_query_tree_reply(c, xcb_query_tree(c, w), nullptr);
        if (!t)
            return false;
        const xcb_window_t parent = t->parent, root = t->root;
        free(t);
        if (parent == root || !parent)
            return false;
        if (isLiveWindow(parent))
            return true;
        w = parent;
    }
    return false;
}

xcb_void_cookie_t sendEvent(xcb_connection_t *c, uint8_t propagate, xcb_window_t dest, uint32_t mask, const char *event)
{
    qtConnection = c;
    if (inDrag && (event[0] & 0x7f) == XCB_CLIENT_MESSAGE && !isLiveWindow(dest) && insideLive(c, dest)) {
        auto *m = reinterpret_cast<const xcb_client_message_event_t *>(event);
        if (m->type == xdndEnter) {
            if (!liveOwnsSelection(c)) {
                xcb_get_selection_owner_reply_t *r =
                    xcb_get_selection_owner_reply(c, xcb_get_selection_owner(c, xdndSelection), nullptr);
                menufixTrace("maxdrop: XdndSelection (owner 0x%x) taken during the drag\n", r ? int(r->owner) : -1);
                free(r);
                realSetOwner(c, m->data.data32[0], xdndSelection, XCB_CURRENT_TIME);
            }
            menufixTrace("maxdrop: drag entered Max window 0x%x\n", int(dest));
            if (!maxShown)
                QTimer::singleShot(100, recheckTarget);
            maxShown = dest;
        } else if (m->type == xdndPosition) {
            maxTarget = dest, maxTime = m->data.data32[3];
        } else if (m->type == xdndLeave) {
            maxShown = 0;
        } else if (m->type == xdndDrop) {
            maxTarget = dest, maxTime = m->data.data32[2], droppedOnMax = true, maxShown = 0;
            menufixTrace("maxdrop: dropped on Max window 0x%x\n", int(dest));
        }
    } else if (active && (event[0] & 0x7f) == XCB_CLIENT_MESSAGE
               && reinterpret_cast<const xcb_client_message_event_t *>(event)->type == xdndFinished) {
        // A drop from another program ended (its selection): take it back once the button is up.
        QTimer::singleShot(500, takeSelectionIdle);
    }
    return realSendEvent(c, propagate, dest, mask, event);
}

// Whether `w` was made by Qt's connection (Live's Qt windows); safe on any thread.
bool qtWindow(xcb_connection_t *c, xcb_window_t w)
{
    const xcb_setup_t *setup = xcb_get_setup(c);
    return (w & ~setup->resource_id_mask) == setup->resource_id_base;
}

// The XdndAware version of `w`, 0 when it takes no drops.
uint32_t xdndVersion(xcb_connection_t *c, xcb_window_t w)
{
    xcb_get_property_reply_t *r =
        xcb_get_property_reply(c, realGetProperty(c, 0, w, xdndAware, XCB_GET_PROPERTY_TYPE_ANY, 0, 1), nullptr);
    uint32_t v = 0;
    if (r && r->type != XCB_NONE)
        v = xcb_get_property_value_length(r) >= 4 ? *static_cast<uint32_t *>(xcb_get_property_value(r)) : 3;
    free(r);
    return v;
}

// The Max window (foreign, takes drops) at root position x, y inside Live's window `top`, or 0.
xcb_window_t maxWindowAt(xcb_connection_t *c, xcb_window_t top, int16_t x, int16_t y)
{
    const xcb_window_t root = xcb_setup_roots_iterator(xcb_get_setup(c)).data->root;
    xcb_window_t w = top;
    for (int depth = 0; depth < 8; ++depth) {
        xcb_translate_coordinates_reply_t *t =
            xcb_translate_coordinates_reply(c, xcb_translate_coordinates(c, root, w, x, y), nullptr);
        const xcb_window_t child = t ? t->child : 0;
        free(t);
        if (!child)
            return 0;
        w = child;
        if (!qtWindow(c, w) && xdndVersion(c, w))
            return w;
    }
    return 0;
}

void sendTo(xcb_connection_t *c, xcb_window_t dest, xcb_client_message_event_t m)
{
    m.response_type = XCB_CLIENT_MESSAGE;
    m.window = dest;
    realSendEvent(c, 0, dest, XCB_EVENT_MASK_NO_EVENT, reinterpret_cast<const char *>(&m));
}

// Forwards an XDND message from the source to Max, as from Live's window.
void toMax(xcb_connection_t *c, const xcb_client_message_event_t &from)
{
    xcb_client_message_event_t m = from;
    m.data.data32[0] = incoming.target;
    sendTo(c, incoming.max, m);
}

void enterMax(xcb_connection_t *c, xcb_window_t max)
{
    incoming.max = max;
    xcb_client_message_event_t m = incoming.enter;
    const uint32_t version = std::min<uint32_t>(m.data.data32[1] >> 24, xdndVersion(c, max));
    m.data.data32[1] = (m.data.data32[1] & 0x00ffffff) | (version << 24);
    if (m.data.data32[1] & 1) { // more than 3 types: Max reads XdndTypeList from the source it is told, Live's window
        xcb_get_property_reply_t *r = xcb_get_property_reply(
            c, realGetProperty(c, 0, incoming.source, xdndTypeList, XCB_ATOM_ATOM, 0, 4096), nullptr);
        if (r && r->type == XCB_ATOM_ATOM)
            xcb_change_property(c, XCB_PROP_MODE_REPLACE, incoming.target, xdndTypeList, XCB_ATOM_ATOM, 32,
                                xcb_get_property_value_length(r) / 4, xcb_get_property_value(r));
        free(r);
    }
    toMax(c, m);
    menufixTrace("maxdrop: drop from another program forwarded to Max window 0x%x\n", int(max));
}

void leaveMax(xcb_connection_t *c)
{
    xcb_client_message_event_t m{};
    m.format = 32;
    m.type = xdndLeave;
    toMax(c, m);
    incoming.max = 0;
}

void retakeLater(int ms)
{
    QMetaObject::invokeMethod(qApp, [ms] { QTimer::singleShot(ms, takeSelectionIdle); }, Qt::QueuedConnection);
}

// An XDND message for one of Live's windows, before Qt sees it. Messages Qt
// must not see get window 0 (Qt has no window for it and drops them).
void incomingMessage(xcb_connection_t *c, xcb_client_message_event_t *m)
{
    const uint32_t type = m->type;
    if (type == xdndEnter) {
        incoming = Incoming();
        incoming.source = m->data.data32[0];
        incoming.target = m->window;
        incoming.enter = *m;
        return; // Qt has it until the pointer is over Max
    }
    if (!incoming.source || m->window != incoming.target)
        return;
    if (type == xdndPosition && m->data.data32[0] == incoming.source && !incoming.dropped) {
        const int16_t x = int16_t(m->data.data32[2] >> 16), y = int16_t(m->data.data32[2] & 0xffff);
        const xcb_window_t max = maxWindowAt(c, incoming.target, x, y);
        if (max && max == incoming.max) {
            toMax(c, *m);
            m->window = XCB_NONE;
        } else if (max) {
            const xcb_client_message_event_t position = *m;
            if (incoming.max) {
                leaveMax(c);
                m->window = XCB_NONE;
            } else { // Qt had it: this message becomes Qt's XdndLeave
                m->type = xdndLeave;
                m->data.data32[1] = m->data.data32[2] = m->data.data32[3] = m->data.data32[4] = 0;
            }
            enterMax(c, max);
            toMax(c, position);
        } else if (incoming.max) { // back over Live: Qt gets XdndEnter now and this position after it
            leaveMax(c);
            const xcb_client_message_event_t position = *m;
            *m = incoming.enter;
            sendTo(c, incoming.target, position);
        }
        return;
    }
    if (!incoming.max)
        return;
    if (type == xdndLeave && m->data.data32[0] == incoming.source) {
        leaveMax(c);
        m->window = XCB_NONE;
        incoming = Incoming();
    } else if (type == xdndDrop && m->data.data32[0] == incoming.source) {
        toMax(c, *m);
        m->window = XCB_NONE;
        incoming.dropped = true;
        menufixTrace("maxdrop: drop from another program on Max window 0x%x\n", int(incoming.max));
    } else if ((type == xdndStatus || type == xdndFinished) && m->data.data32[0] == incoming.max) {
        // Max's answer: to the source, as Live's window's
        xcb_client_message_event_t answer = *m;
        answer.data.data32[0] = incoming.target;
        sendTo(c, incoming.source, answer);
        m->window = XCB_NONE;
        if (type == xdndFinished) {
            incoming = Incoming();
            retakeLater(500);
        }
    }
}

xcb_generic_event_t *fixRequest(xcb_generic_event_t *e)
{
    if (e && (e->response_type & 0x7f) == XCB_CLIENT_MESSAGE && active && qtConnection) {
        auto *m = reinterpret_cast<xcb_client_message_event_t *>(e);
        if (m->format == 32 && qtWindow(qtConnection, m->window)
            && (m->type == xdndEnter || m->type == xdndPosition || m->type == xdndLeave || m->type == xdndDrop
                || m->type == xdndStatus || m->type == xdndFinished))
            incomingMessage(qtConnection, m);
        return e;
    }
    if (e && (e->response_type & 0x7f) == XCB_SELECTION_REQUEST && maxTarget) {
        auto *r = reinterpret_cast<xcb_selection_request_event_t *>(e);
        if (r->selection == xdndSelection && r->requestor == maxTarget)
            r->time = maxTime;
    }
    return e;
}
xcb_generic_event_t *waitEvent(xcb_connection_t *c) { return fixRequest(realWaitEvent(c)); }
xcb_generic_event_t *pollEvent(xcb_connection_t *c) { return fixRequest(realPollEvent(c)); }
xcb_generic_event_t *pollQueued(xcb_connection_t *c) { return fixRequest(realPollQueued(c)); }
// Whether this drag is one for Max: local files, none of them a Live document.
bool forMax(const QMimeData *data)
{
    if (!data || !data->hasUrls())
        return false;
    const QList<QUrl> urls = data->urls();
    if (urls.isEmpty())
        return false;
    static const char *const live[] = {"adv", "adg", "amxd", "als", "alc", "agr", "alp", "ams", "asd", "ask", "adh", "amxdpatch"};
    for (const QUrl &url : urls) {
        if (!url.isLocalFile())
            return false;
        const QString suffix = QFileInfo(url.toLocalFile()).suffix().toLower();
        for (const char *s : live)
            if (suffix == QLatin1String(s))
                return false;
    }
    return true;
}

} // namespace

// The hooks: from installDragCursor (2 s after start, Qt's xcb plugin is loaded
// by then) or at Live 12's first drag, whichever comes first. liveDrags: Live's
// own drags can reach Max (Live 12), so Live owns XdndSelection when idle.
void maxDropInstall(bool (*patchGot)(const char *, const char *, void *), bool liveDrags)
{
    static bool tried = false;
    if (!tried) {
        tried = true;
        ownSelection = liveDrags;
        const char *off = getenv("LIVE_MAX_DROP");
        if (off && *off == '0')
            return;
        realGetProperty = reinterpret_cast<GetPropFn>(dlsym(RTLD_DEFAULT, "xcb_get_property"));
        realSendEvent = reinterpret_cast<SendFn>(dlsym(RTLD_DEFAULT, "xcb_send_event"));
        realWaitEvent = reinterpret_cast<EventFn>(dlsym(RTLD_DEFAULT, "xcb_wait_for_event"));
        realPollEvent = reinterpret_cast<EventFn>(dlsym(RTLD_DEFAULT, "xcb_poll_for_event"));
        realPollQueued = reinterpret_cast<EventFn>(dlsym(RTLD_DEFAULT, "xcb_poll_for_queued_event"));
        realSetOwner = reinterpret_cast<OwnerFn>(dlsym(RTLD_DEFAULT, "xcb_set_selection_owner"));
        xcb_connection_t *c = xcb_connect(nullptr, nullptr); // atoms only
        if (xcb_connection_has_error(c) == 0) {
            xdndAware = atom(c, "XdndAware");
            notAware = atom(c, "_LIVE_MAX_DROP_NOT_AWARE");
            xdndSelection = atom(c, "XdndSelection");
            xdndEnter = atom(c, "XdndEnter");
            xdndPosition = atom(c, "XdndPosition");
            xdndDrop = atom(c, "XdndDrop");
            xdndLeave = atom(c, "XdndLeave");
            xdndFinished = atom(c, "XdndFinished");
            xdndStatus = atom(c, "XdndStatus");
            xdndTypeList = atom(c, "XdndTypeList");
        }
        xcb_disconnect(c);
        if (!realGetProperty || !realSendEvent || !realWaitEvent || !realPollQueued || !realSetOwner || !xdndAware
            || !notAware || !xdndSelection || !xdndEnter || !xdndPosition || !xdndDrop || !xdndLeave || !xdndFinished || !xdndStatus || !xdndTypeList) {
            menufixTrace("maxdrop: not hooked (xcb functions or atoms missing)\n");
            return;
        }
        // GOT entries: all or nothing for the drag-target part; the event entries are
        // whichever of them Qt imports.
        if (!patchGot("libQt5XcbQpa.so", "xcb_get_property", reinterpret_cast<void *>(&getProperty))) {
            menufixTrace("maxdrop: not hooked (no xcb_get_property in Qt's xcb plugin)\n");
            return;
        }
        patchGot("libQt5XcbQpa.so", "xcb_send_event", reinterpret_cast<void *>(&sendEvent));
        patchGot("libQt5XcbQpa.so", "xcb_wait_for_event", reinterpret_cast<void *>(&waitEvent));
        if (realPollEvent)
            patchGot("libQt5XcbQpa.so", "xcb_poll_for_event", reinterpret_cast<void *>(&pollEvent));
        patchGot("libQt5XcbQpa.so", "xcb_poll_for_queued_event", reinterpret_cast<void *>(&pollQueued));
        active = true;
        menufixTrace("maxdrop: hooked\n");
        QTimer::singleShot(1000, takeSelectionIdle);
    }
}

// From dragcursor.cpp's QDrag::exec wrapper, before Live's drag runs.
void maxDropBegin(bool (*patchGot)(const char *, const char *, void *), const QMimeData *data)
{
    maxDropInstall(patchGot, true);
    maxShown = 0;
    inDrag = active && forMax(data);
    droppedOnMax = false;
}

// After Live's drag: whether its drop went to a Max window (Live must then see "ignored").
bool maxDropEnd()
{
    inDrag = false;
    maxShown = 0;
    if (active)
        QTimer::singleShot(200, takeSelectionIdle); // the button is up again
    return droppedOnMax;
}

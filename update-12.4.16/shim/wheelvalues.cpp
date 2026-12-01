// Mouse wheel / trackpad scroll over knobs, sliders and number boxes (LIVE_WHEEL_VALUES=0 turns it
// off).
//
// Live's TQtView::wheelEvent already forwards every wheel event to
// AViewEventHandler::DispatchMouseWheelEvent, which hit-tests the view tree and
// asks each view whether it wants the wheel: view vtable slot 102
// (bool WantsWheel(point, delta, axis), base: return false) and then calls slot
// 104 (void OnWheel(point, delta, axis), base: nothing), but only views with a flag
// bit set (see kWheelHitFlag) are asked. Only scrollers
// (AScrollerView) implement them, so a wheel over a knob, fader or number box did
// nothing. The classes below get both slots and the wheel becomes a vertical drag, so values,
// undo, automation and modulation behave as for a mouse drag: through the class's own OnDrag
// (slot 96) where it has one (knobs, number boxes, most sliders), else through a synthetic
// press, move and release (the mixer's volume pack, vertical sliders such as the clip Gain).
// About 3 px per notch, a fifth of that with Ctrl or Shift held. Fractions of a pixel are
// carried over so touchpads scroll smoothly.
//
// Addresses are Live 12.4.7's and 12.4.16's (vtables found by RTTI); other builds are left alone.
#include "livebuild.h"
#include <QApplication>
#include <QCursor>
#include <QMouseEvent>
#include <QTimer>
#include <QWidget>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <elf.h>
#include <link.h>
#include <string>
#include <sys/mman.h>
#include <unistd.h>
#include <vector>

void menufixTrace(const char *fmt, int a = 0, int b = 0, int c = 0);

namespace {

constexpr int kSlotDrag = 96, kSlotWants = 102, kSlotWheel = 104;
constexpr int kSlotHit = 70; // bool Hit(point, hit type): called while the pointer moves over the view
// AView defaults, set per build in installWheelValues(). 12.4.16 values mapped from 12.4.7 through
// RTTI: the same slot holds one value across all 1182 shared view classes.
uintptr_t kBaseWants, kBaseWheel, kBaseHit;
// A view only joins the wheel hit list (hit type 4) when bit 9 of its flags word
// (offset 0x40; bit 8 is the mouse hit type) is set. Scrollers set it themselves; the
// value controls get it here, the first time the pointer is over them, which is always
// before they are scrolled.
constexpr int kFlags = 0x40;
constexpr uint32_t kWheelHitFlag = 0x200;
uintptr_t kBaseDrag; // AView default OnDrag (does nothing)
constexpr int kSlotValueDrag = 108;
uintptr_t kBaseValueDrag; // AValueControl default of kSlotValueDrag
constexpr double kPixelsPerDelta = 0.04, kFinePixelsPerDelta = 0.008;

uintptr_t base;

// Itanium RTTI: the vtable's slot -1 is the type_info, whose second word is the mangled name.
const char *className(void **vt)
{
    auto **ti = static_cast<void **>(vt[-1]);
    return ti ? static_cast<const char *>(ti[1]) : nullptr;
}

// Knobs ("Poti"), sliders, number boxes and the mixer's volume pack; not text fields, buttons or
// dialogs.
bool wantedClass(const char *name)
{
    const std::string n(name);
    static const char *const want[] = {"Slider", "Poti", "EditField", "VolumePack", "Fader"};
    static const char *const skip[] = {"Dialog", "Converter", "Title", "SingleLine", "History", "Time", "Peak",
                                       "Button", "Member", "WeakPtr", "Manager", "Displayer", "Remoteable", "Check"};
    for (const char *s : skip)
        if (n.find(s) != std::string::npos)
            return false;
    for (const char *w : want)
        if (n.find(w) != std::string::npos)
            return true;
    return false;
}

using HitFn = bool (*)(void *, uint64_t, int);
HitFn originalHit;

// Live 12.4.16 view layout (read from the running program): the frame (left, top, right,
// bottom, relative to the parent) at +0x30, the child list (std::list, child at node+0x10)
// at +0x48, the parent at +0x60.
struct ViewRect {
    int32_t left, top, right, bottom;
};
constexpr int kViewRect = 0x30, kViewChildren = 0x48, kViewParent = 0x60;
constexpr int kHitWheel = 4;

const ViewRect &viewRect(void *view)
{
    return *reinterpret_cast<const ViewRect *>(static_cast<char *>(view) + kViewRect);
}

void *viewParent(void *view)
{
    return *reinterpret_cast<void **>(static_cast<char *>(view) + kViewParent);
}

template <typename Visit> void forEachChild(void *view, Visit visit)
{
    char *head = static_cast<char *>(view) + kViewChildren;
    int guard = 0;
    for (char *node = *reinterpret_cast<char **>(head); node && node != head && guard < 256;
         ++guard, node = *reinterpret_cast<char **>(node))
        visit(*reinterpret_cast<void **>(node + 0x10));
}

bool classContains(void *view, const char *part)
{
    const char *name = className(*static_cast<void ***>(view));
    return name && strstr(name, part);
}

void *findDescendant(void *view, const char *part, int depth)
{
    void *found = nullptr;
    forEachChild(view, [&](void *child) {
        if (!found && child)
            found = classContains(child, part) ? child : (depth > 0 ? findDescendant(child, part, depth - 1) : nullptr);
    });
    return found;
}

// The nearest view of a class inside an ancestor up to three levels above view.
void *nearbyView(void *view, const char *part)
{
    void *ancestor = view;
    for (int up = 0; up < 3 && ancestor; ++up) {
        ancestor = viewParent(ancestor);
        if (void *found = ancestor ? findDescendant(ancestor, part, 4) : nullptr)
            return found;
    }
    return nullptr;
}

bool insideOwnRect(void *view, uint64_t point)
{
    const ViewRect &r = viewRect(view);
    const int x = int32_t(point), y = int32_t(point >> 32);
    return x >= 0 && y >= 0 && x < r.right - r.left && y < r.bottom - r.top;
}

std::vector<void **> wholeRectVtables; // AVolumePack: the wheel anywhere in its rectangle

bool wholeRectWheel(void *view)
{
    void **vt = *static_cast<void ***>(view);
    for (void **known : wholeRectVtables)
        if (known == vt)
            return true;
    return false;
}

// LIVE_WHEEL_TRACE=1 (with MENUFIX_DEBUG=<file>): every view class the pointer moves over, once per
// change, so a wheel target can be found for an area that does not react yet. Reads only.
bool traceHits()
{
    static const int on = [] {
        const char *e = getenv("LIVE_WHEEL_TRACE");
        return e && *e == '1';
    }();
    return on;
}

void logHit(void *self, uint64_t point, int type)
{
    static const char *last;
    const char *name = className(*static_cast<void ***>(self));
    const char *path = getenv("MENUFIX_DEBUG");
    if (name == last || !path)
        return;
    last = name;
    if (FILE *f = fopen(path, "a")) {
        fprintf(f, "wheelhit %s view=%p type=%d at=%d,%d\n", name ? name : "?", self, type, int32_t(point),
                int32_t(point >> 32));
        fclose(f);
    }
}

bool hitAndTrace(void *self, uint64_t point, int type)
{
    const bool hit = originalHit(self, point, type);
    if (hit)
        logHit(self, point, type);
    return hit;
}

bool hitAndMarkWheel(void *self, uint64_t point, int type)
{
    if (traceHits())
        logHit(self, point, type);
    bool hit = originalHit(self, point, type);
    if (!hit && type == kHitWheel && wholeRectWheel(self))
        hit = insideOwnRect(self,
                            point); // the mixer volume strip: meter and scale too, not only the fader
    if (traceHits() && type == kHitWheel)
        menufixTrace("wheelhit4 hit=%d x=%d y=%d\n", hit, int32_t(point), int32_t(point >> 32));
    if (hit)
        *reinterpret_cast<uint32_t *>(static_cast<char *>(self) + kFlags) |= kWheelHitFlag;
    return hit;
}

int wantsWheel(void *, uint64_t, int delta, int)
{
    return delta != 0;
}

// Controls without a usable OnDrag follow mouse events instead: a synthetic press, move and
// release on the view under the pointer. Live reads the pointer itself during a drag, so
// wheelSynthPointer() (pointerwarp.cpp) reports a virtual pointer while it runs.
bool synthActive;
QPoint synthPointer;

// from: where the press lands relative to the pointer (view units = widget pixels).
void synthDrag(QPoint from, int dx, int dy)
{
    if (synthActive)
        return;
    const QPoint pointer = QCursor::pos();
    QWidget *view = QApplication::widgetAt(pointer);
    if (!view)
        return;
    const Qt::KeyboardModifiers mods = QGuiApplication::keyboardModifiers();
    const QPointF local = view->mapFromGlobal(pointer);
    auto send = [&](QEvent::Type type, const QPointF &at, Qt::MouseButtons buttons) {
        QMouseEvent ev(type, at, view->mapToGlobal(at.toPoint()), Qt::LeftButton, buttons, mods);
        QCoreApplication::sendEvent(view, &ev);
    };
    synthActive = true;
    const QPoint global = pointer + from;
    const QPointF start = local + QPointF(from);
    const QPointF end = start + QPointF(dx, dy);
    synthPointer = global;
    send(QEvent::MouseButtonPress, start, Qt::LeftButton);
    synthPointer = global + QPoint(dx, dy);
    send(QEvent::MouseMove, end, Qt::LeftButton);
    send(QEvent::MouseButtonRelease, end, Qt::NoButton);
    synthActive = false;
}

// Whole pixels of drag for a wheel delta; the fraction stays in carry.
int wheelPixels(double &carry, int delta)
{
    const bool fine = QGuiApplication::keyboardModifiers() & (Qt::ControlModifier | Qt::ShiftModifier);
    carry += -delta * (fine ? kFinePixelsPerDelta : kPixelsPerDelta);
    const int dy = int(carry);
    carry -= dy;
    return dy;
}

void applyWheelSynth(void *, uint64_t, int delta, int)
{
    static double carry;
    const int dy = wheelPixels(carry, delta);
    if (!dy)
        return;
    QTimer::singleShot(0, [dy] { synthDrag(QPoint(), 0, dy); }); // not from inside Live's wheel dispatch
}

void applyWheel(void *self, uint64_t, int delta, int)
{
    static void *last;
    static double carry;
    if (self != last) {
        last = self;
        carry = 0;
    }
    const int dy = wheelPixels(carry, delta);
    if (!dy)
        return;
    void **vt = *reinterpret_cast<void ***>(self);
    using DragFn = void (*)(void *, uint64_t, int, int);
    reinterpret_cast<DragFn>(vt[kSlotDrag])(self, uint64_t(uint32_t(dy)) << 32, 0, 1);
}

// Displays without a value of their own pass the wheel to the control they show.
// Wavetable's waveform display: the oscillator's position slider (its own OnDrag).
// Where target's centre is, seen from point inside self (both in Live's view units).
QPoint offsetToCentre(void *self, uint64_t point, void *target)
{
    auto origin = [](void *view) {
        QPoint at;
        for (int guard = 0; view && guard < 64; ++guard, view = viewParent(view))
            at += QPoint(viewRect(view).left, viewRect(view).top);
        return at;
    };
    const ViewRect &r = viewRect(target);
    const QPoint centre = origin(viewParent(target)) + QPoint((r.left + r.right) / 2, (r.top + r.bottom) / 2);
    return centre - (origin(self) + QPoint(int32_t(point), int32_t(point >> 32)));
}

void traceProxy(const char *what, void *target)
{
    if (traceHits())
        menufixTrace(target ? "wheelproxy %d: target\n" : "wheelproxy %d: no target\n", what[0]);
}

// Wavetable's waveform display: the oscillator's position slider, pressed where it is.
void applyWheelToPosition(void *self, uint64_t point, int delta, int)
{
    static double carry;
    const int step = wheelPixels(carry, delta);
    void *slider = nearbyView(self, "WireSlider");
    traceProxy("position", slider);
    if (!step || !slider)
        return;
    const QPoint offset = offsetToCentre(self, point, slider);
    QTimer::singleShot(0, [offset, step] { synthDrag(offset, 0, step); });
}

// Wavetable's filter display: the nearest filter handle, dragged sideways (frequency).
// The handles react to mouse presses only, so this presses on the handle itself.
void applyWheelToFilterHandle(void *self, uint64_t point, int delta, int)
{
    static double carry;
    const int step = wheelPixels(carry, delta);
    if (!step)
        return;
    const int x = int32_t(point), y = int32_t(point >> 32);
    void *best = nullptr;
    long bestDistance = 0;
    QPoint offset;
    forEachChild(self, [&](void *child) {
        if (!child || !classContains(child, "XyHotSpot"))
            return;
        const ViewRect &r = viewRect(child);
        const QPoint centre((r.left + r.right) / 2 - x, (r.top + r.bottom) / 2 - y);
        const long distance = long(centre.x()) * centre.x() + long(centre.y()) * centre.y();
        if (!best || distance < bestDistance) {
            best = child;
            bestDistance = distance;
            offset = centre;
        }
    });
    traceProxy("filter", best);
    if (best) {
        offset = offsetToCentre(self, point, best);
        QTimer::singleShot(0, [offset, step] { synthDrag(offset, -step, 0); }); // wheel up: higher frequency
    }
}

// A view and its ancestors up to stop are shown (flags word bit 0x40; a card stack shows one card).
bool shownUpTo(void *view, void *stop)
{
    for (int guard = 0; view && view != stop && guard < 64; ++guard, view = viewParent(view))
        if (!(*reinterpret_cast<uint32_t *>(static_cast<char *>(view) + kFlags) & 0x40))
            return false;
    return view == stop;
}

QPoint viewOrigin(void *view)
{
    QPoint at;
    for (int guard = 0; view && guard < 64; ++guard, view = viewParent(view))
        at += QPoint(viewRect(view).left, viewRect(view).top);
    return at;
}

void collect(void *view, const char *exactClass, int depth, std::vector<void *> &out)
{
    forEachChild(view, [&](void *child) {
        if (!child)
            return;
        const char *name = className(*static_cast<void ***>(child));
        if (name && !strcmp(name, exactClass))
            out.push_back(child);
        if (depth > 0)
            collect(child, exactClass, depth - 1, out);
    });
}

// EQ Eight's display: the selected band's Q, the lowest number box of the shown band card in
// the device's left column (Freq, Gain, Q from top to bottom).
void applyWheelToEqQ(void *self, uint64_t point, int delta, int axis)
{
    void *eq = self;
    for (int up = 0; eq && up < 32 && !classContains(eq, "AEq8View"); ++up)
        eq = viewParent(eq);
    if (!eq || !classContains(eq, "AEq8View")) {
        traceProxy("eq8", nullptr);
        return;
    }
    std::vector<void *> fields;
    collect(eq, "16ASliderEditField", 40, fields);
    void *q = nullptr;
    QPoint qAt;
    int left = INT32_MAX;
    for (void *field : fields)
        if (shownUpTo(field, eq))
            left = std::min(left, viewOrigin(field).x());
    for (void *field : fields) {
        const QPoint at = viewOrigin(field);
        if (at.x() == left && shownUpTo(field, eq) && (!q || at.y() > qAt.y())) {
            q = field;
            qAt = at;
        }
    }
    traceProxy("eq8", q);
    if (!q || synthActive)
        return;
    // Live warps the pointer to a value it changes; the real pointer stays over the display.
    synthActive = true;
    synthPointer = QCursor::pos();
    applyWheel(q, point, delta, axis);
    synthActive = false;
}

struct WheelProxy {
    const char *className;
    void (*onWheel)(void *, uint64_t, int, int);
};
const WheelProxy kProxies[] = {
    {"20AWavetableSpriteView", &applyWheelToPosition},
    {"23AWavetableFilterControl", &applyWheelToFilterHandle},
    {"13AEq8XyControl", &applyWheelToEqQ},
};

// The device lane's scroller (inside LTrackDeviceChainView) scrolls sideways with a plain wheel,
// as it already does with Shift; Live's own scroller does the scrolling.
using WheelFn = void (*)(void *, uint64_t, int, int);
using WantsFn = int (*)(void *, uint64_t, int, int);
WheelFn scrollerWheel;
WantsFn scrollerWants;

bool inDeviceLane(void *view)
{
    for (int up = 0; view && up < 8; ++up, view = viewParent(view))
        if (classContains(view, "LTrackDeviceChainView"))
            return true;
    return false;
}

constexpr int kAxisHorizontal = 0, kAxisVertical = 1; // OnWheel/WantsWheel axis (traced)

int laneAxis(void *self, int axis)
{
    return axis == kAxisVertical && inDeviceLane(self) ? kAxisHorizontal : axis;
}

void deviceLaneWheel(void *self, uint64_t point, int delta, int axis)
{
    scrollerWheel(self, point, delta, laneAxis(self, axis));
}

int deviceLaneWants(void *self, uint64_t point, int delta, int axis)
{
    return scrollerWants(self, point, delta, laneAxis(self, axis));
}

void installDeviceLaneScroller(void **vt, long page)
{
    if (liveBuild() != LiveBuild::Live12_4_16 || scrollerWheel)
        return;
    void **slot = &vt[kSlotWheel];
    const uintptr_t lo = reinterpret_cast<uintptr_t>(slot) & ~uintptr_t(page - 1);
    if (mprotect(reinterpret_cast<void *>(lo), page * 2, PROT_READ | PROT_WRITE))
        return;
    scrollerWheel = reinterpret_cast<WheelFn>(*slot);
    *slot = reinterpret_cast<void *>(&deviceLaneWheel);
    scrollerWants = reinterpret_cast<WantsFn>(vt[kSlotWants]);
    vt[kSlotWants] = reinterpret_cast<void *>(&deviceLaneWants);
}

// Patches a display class from kProxies (Live 12.4.16 only: the view layout above is read from
// that build). Returns whether name was one of them.
bool installProxy(void **vt, const char *name, long page)
{
    if (liveBuild() != LiveBuild::Live12_4_16)
        return false;
    for (const WheelProxy &proxy : kProxies) {
        if (strcmp(name, proxy.className) != 0)
            continue;
        void **first = &vt[kSlotHit];
        const uintptr_t lo = reinterpret_cast<uintptr_t>(first) & ~uintptr_t(page - 1);
        const uintptr_t hi = (reinterpret_cast<uintptr_t>(&vt[kSlotWheel + 1]) + page - 1) & ~uintptr_t(page - 1);
        if (mprotect(reinterpret_cast<void *>(lo), hi - lo, PROT_READ | PROT_WRITE))
            return true;
        vt[kSlotHit] = reinterpret_cast<void *>(&hitAndMarkWheel);
        vt[kSlotWants] = reinterpret_cast<void *>(&wantsWheel);
        vt[kSlotWheel] = reinterpret_cast<void *>(proxy.onWheel);
        menufixTrace("wheelvalues: proxy for a display class\n");
        return true;
    }
    return false;
}

} // namespace

// The pointer Live's drag code reads while a wheel drag runs (nullptr: only ask whether one does).
bool wheelSynthPointer(QPoint *position)
{
    if (!synthActive)
        return false;
    if (position)
        *position = synthPointer;
    return true;
}

void installWheelValues()
{
    const char *off = getenv("LIVE_WHEEL_VALUES");
    if (off && *off == '0')
        return;
    if (!live12())
        return;
    kBaseWants = live12Pick<uintptr_t>(0x20ab4d0, 0x2113f20);
    kBaseWheel = live12Pick<uintptr_t>(0x20ab550, 0x2113fa0);
    kBaseHit = live12Pick<uintptr_t>(0x20aad80, 0x21137d0);
    kBaseDrag = live12Pick<uintptr_t>(0x20ab460, 0x2113eb0);
    kBaseValueDrag = live12Pick<uintptr_t>(0x2198140, 0x2202240);
    dl_iterate_phdr(
        [](dl_phdr_info *info, size_t, void *out) {
            *static_cast<uintptr_t *>(out) = info->dlpi_addr; // first entry = main program
            return 1;
        },
        &base);
    int patched = 0, seen = 0;
    const long page = sysconf(_SC_PAGESIZE);
    struct Scan {
        std::vector<void **> found;
    } scan;
    // Every vtable of a view class holds AView's default hit function in slot 70:
    // find them by scanning the program's data for that pointer.
    dl_iterate_phdr(
        [](dl_phdr_info *info, size_t, void *out) {
            auto *s = static_cast<Scan *>(out);
            for (int i = 0; i < info->dlpi_phnum; ++i) {
                const ElfW(Phdr) &ph = info->dlpi_phdr[i];
                if (ph.p_type != PT_LOAD || !(ph.p_flags & PF_R) || (ph.p_flags & PF_X))
                    continue;
                auto *lo = reinterpret_cast<uintptr_t *>(info->dlpi_addr + ph.p_vaddr);
                auto *hi = lo + ph.p_filesz / 8;
                for (uintptr_t *p = lo + kSlotHit + 2; p < hi; ++p)
                    if (*p == base + kBaseHit && p[-kSlotHit - 1] && !p[-kSlotHit - 2])
                        s->found.push_back(reinterpret_cast<void **>(p - kSlotHit));
            }
            return 1; // the main program only
        },
        &scan);
    originalHit = reinterpret_cast<HitFn>(base + kBaseHit);
    for (void **vt : scan.found) {
        const char *name = className(vt);
        if (name && installProxy(vt, name, page))
            continue;
        if (name && !strcmp(name, "13AScrollerView"))
            installDeviceLaneScroller(vt, page);
        if (name && traceHits() && !wantedClass(name)) {
            void **slot = &vt[kSlotHit];
            const uintptr_t lo = reinterpret_cast<uintptr_t>(slot) & ~uintptr_t(page - 1);
            if (!mprotect(reinterpret_cast<void *>(lo), page * 2, PROT_READ | PROT_WRITE))
                *slot = reinterpret_cast<void *>(&hitAndTrace);
            continue;
        }
        if (!name || !wantedClass(name))
            continue;
        ++seen;
        // AModulatedVerticalSlider (the clip Gain slider) has an OnDrag, but it only works inside a
        // press: called without one it does nothing. Vertical sliders take the synthetic-mouse path.
        const bool dragSlot = reinterpret_cast<uintptr_t>(vt[kSlotDrag]) != base + kBaseDrag
                              && !strstr(name, "VerticalSlider") && !strstr(name, "WireSlider");
        if (reinterpret_cast<uintptr_t>(vt[kSlotDrag]) == base + kBaseDrag
            && reinterpret_cast<uintptr_t>(vt[kSlotValueDrag]) == base + kBaseValueDrag)
            continue; // neither drag path
        if (reinterpret_cast<uintptr_t>(vt[kSlotWants]) != base + kBaseWants
            || reinterpret_cast<uintptr_t>(vt[kSlotWheel]) != base + kBaseWheel)
            continue; // already handles the wheel (scrollers) or another layout
        void **first = &vt[kSlotHit];
        const uintptr_t lo = reinterpret_cast<uintptr_t>(first) & ~uintptr_t(page - 1);
        const uintptr_t hi = (reinterpret_cast<uintptr_t>(&vt[kSlotWheel + 1]) + page - 1) & ~uintptr_t(page - 1);
        if (mprotect(reinterpret_cast<void *>(lo), hi - lo, PROT_READ | PROT_WRITE))
            continue;
        originalHit = reinterpret_cast<HitFn>(base + kBaseHit);
        vt[kSlotHit] = reinterpret_cast<void *>(&hitAndMarkWheel);
        vt[kSlotWants] = reinterpret_cast<void *>(&wantsWheel);
        vt[kSlotWheel] = reinterpret_cast<void *>(dragSlot ? &applyWheel : &applyWheelSynth);
        if (strstr(name, "VolumePack"))
            wholeRectVtables.push_back(vt);
        ++patched;
    }
    menufixTrace("wheelvalues: %d patched of %d candidate classes\n", patched, seen);
}
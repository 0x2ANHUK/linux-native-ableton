// Native menu bar for AbletonLive12.
//
// Windows Live keeps its menus in a platform-neutral tree (LMenu holding
// AEntry items, each with a four-char command id) and mirrors it into a Win32
// HMENU: it builds the tree with CreateMenu/AppendMenuW, refreshes each popup's
// labels, enabled and checked state from the command manager before it opens
// (SetMenuItemInfoW), and runs the chosen command id on WM_COMMAND.
//
// The Push build has the same tree but draws it itself: an AMenuBarView band at
// the top of each main window plus Live-drawn popup windows. This file does
// what the Windows build does, with Qt instead of Win32: every Live main window
// gets a QMenuBar built from the same LMenu tree, refreshed from the same
// command-manager queries, and dispatching through Live's own menu-command
// entry point. The bar covers Live's AMenuBarView band exactly, so Live's layout
// and window geometry stay as Live computes them (Live places its view at the
// window origin itself and would fight a QMainWindow menu bar). The band height
// is the height of Live's AMenuBarView, read from Live's view tree.
// LIVE_NATIVE_MENU=0 turns it off.
//
// Two looks from PR #7 (Live 12), on unless set to 0: the drop-down menus are
// drawn as Live draws its own context menus (square body, one-line frame,
// full-width separators, fixed row height, chrome.h MenuStyle) in Live's menu
// font, also on the bar, with each submenu's first row level with the row
// that opens it; LIVE_MENU_LOOK=0 gives them the style sheet below in the
// system font instead. The main window's title bar takes Live's band colour
// on KDE (window.cpp); LIVE_TITLE_COLOUR=0 leaves it to the desktop's theme.
//
// Addresses are file-relative virtual addresses in AbletonLive12 (PIE).
#include "chrome.h"
#include "livebuild.h"
#include <QApplication>
#include <QFileInfo>
#include <QFontInfo>
#include <QFontMetrics>
#include <QMainWindow>
#include <QMenu>
#include <QMenuBar>
#include <QPainter>
#include <QPointer>
#include <QLayout>
#include <QResizeEvent>
#include <QTimer>
#include <QtMath>
#include <QVariant>
#include <link.h>
#include <sys/mman.h>
#include <unistd.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>

void menufixTrace(const char *fmt, int a = 0, int b = 0, int c = 0);
void applyTitleBarColours(const QColor &band, const QColor &text); // window.cpp

namespace {

// Globals and functions in AbletonLive12 (Live 12.4.7, then 12.4.16).
const uintptr_t kRootMenu = live12Pick<uintptr_t>(0x9c0e2d8, 0x9f008f8);         // LMenu *: the main menu tree
const uintptr_t kLMenuVtable = live12Pick<uintptr_t>(0x945d1e0, 0x97591f0);      // LMenu vtable address point
const uintptr_t kCommandManager = live12Pick<uintptr_t>(0x20e2d20, 0x214beb0);   // () -> manager
const uintptr_t kIsEnabled = live12Pick<uintptr_t>(0x20e2e40, 0x214bfd0);        // (manager, id) -> bool
const uintptr_t kHasCheckmark = live12Pick<uintptr_t>(0x20e5fc0, 0x214f0f0);     // (manager, id) -> bool
const uintptr_t kIsChecked = live12Pick<uintptr_t>(0x20e5ff0, 0x214f120);        // (manager, id) -> bool
const uintptr_t kFindCommand = live12Pick<uintptr_t>(0x20e5d90, 0x214eea0);      // (manager, id, searchAll) -> command
const uintptr_t kCommandTitle = live12Pick<uintptr_t>(0x2071310, 0x20d9170);     // (TString *out, command): dynamic title ("Nothing to Undo")
const uintptr_t kFreeString = live12Pick<uintptr_t>(0x1d8db00, 0x1decbb0);       // frees a TString block whose refcount hit 0
const uintptr_t kRunMenuCommand = live12Pick<uintptr_t>(0x160ba80, 0x165bf10);   // (id, validate): posts an AMenuCmdEvent
constexpr size_t kManagerCurrentId = 0x94;         // int: command id a shared handler is answering for

// LMenu / AEntry layout (Linux build; the Windows layout differs by the MSVC ABI).
constexpr size_t kEntryId = 0x24;        // int, four-char command id; 0 for separators and submenus
constexpr size_t kEntryKey = 0x28;       // int, key code of the shortcut (0: none)
const size_t kEntryModifiers = live12Pick<size_t>(0x30, 0x2c); // int, 1 Shift, 2 Alt, 4|8 Ctrl (12.4.16 dropped the int at 0x2c)
constexpr size_t kEntryTitle = 0x58;     // TString block *
constexpr size_t kMenuChildren = 0xc0;   // std::vector<AEntry *>: all entries, in order
constexpr size_t kMenuSubmenus = 0xd8;   // std::vector<LMenu *>: the submenus that are shown (not "Hidden")
constexpr size_t kMenuWillOpen = 0xb0;   // void (*)(void *) + argument at 0xb8; fills dynamic menus

uintptr_t base;

template <typename T> T field(uintptr_t obj, size_t offset)
{
    return *reinterpret_cast<T *>(obj + offset);
}

template <typename Fn> Fn live(uintptr_t address)
{
    return reinterpret_cast<Fn>(base + address);
}

// TString block: int refcount, int size in bytes including the terminator, UTF-16 text at +0x10.
QString fromTString(uintptr_t block)
{
    if (!block)
        return {};
    const int units = field<int>(block, 4) / 2 - 1;
    return units > 0 ? QString::fromUtf16(reinterpret_cast<const char16_t *>(block + 0x10), units) : QString();
}

bool isMenu(uintptr_t entry)
{
    return entry && field<uintptr_t>(entry, 0) == base + kLMenuVtable;
}

QVector<uintptr_t> vectorAt(uintptr_t menu, size_t offset)
{
    QVector<uintptr_t> out;
    for (auto p = field<uintptr_t *>(menu, offset); p && p < field<uintptr_t *>(menu, offset + 8); ++p)
        out.append(*p);
    return out;
}

QVector<uintptr_t> children(uintptr_t menu)
{
    return vectorAt(menu, kMenuChildren);
}

// Submenus Live keeps out of its menus (the "Hidden" menu of key-only commands).
bool isHiddenSubmenu(uintptr_t parent, uintptr_t entry)
{
    return isMenu(entry) && !vectorAt(parent, kMenuSubmenus).contains(entry);
}

uintptr_t rootMenu()
{
    return *reinterpret_cast<uintptr_t *>(base + kRootMenu);
}

// Resolves a menu from its index path below the root, so a QMenu never holds
// on to an LMenu that Live may have rebuilt.
uintptr_t resolve(const QVariantList &path)
{
    uintptr_t menu = rootMenu();
    for (const QVariant &i : path) {
        if (!isMenu(menu))
            return 0;
        const QVector<uintptr_t> items = children(menu);
        if (i.toInt() >= items.size())
            return 0;
        menu = items[i.toInt()];
    }
    return isMenu(menu) ? menu : 0;
}

// Key names, as Live formats them (Windows: FUN_142f3f080).
QString keyName(int key)
{
    if (key >= 1 && key <= 10)
        return QString::number(key - 1);
    if (key >= 0x0b && key < 0x0b + 26)
        return QChar('A' + key - 0x0b);
    if (key >= 0x34 && key <= 0x43)
        return QString("F%1").arg(key - 0x33);
    switch (key) {
    case 0x25: return QStringLiteral("←");
    case 0x26: return QStringLiteral("↑");
    case 0x27: return QStringLiteral("→");
    case 0x28: return QStringLiteral("↓");
    case 0x29: return QStringLiteral("Enter");
    case 0x2a: return QStringLiteral("Tab");
    case 0x2b: return QStringLiteral("Space");
    case 0x2c: return QStringLiteral("Escape");
    case 0x2d: return QStringLiteral("BS");
    case 0x2e: return QStringLiteral("Del");
    case 0x44: return QStringLiteral("+");
    case 0x45: return QStringLiteral("±");
    case 0x46: return QStringLiteral("≠");
    case 0x47: return QStringLiteral("-");
    case 0x48: return QStringLiteral("_");
    case 0x49: return QStringLiteral("–");
    case 0x4a: return QStringLiteral("—");
    case 0x4b: return QStringLiteral("=");
    case 0x4d: return QStringLiteral(",");
    case 0x4e: return QStringLiteral("<");
    case 0x4f: return QStringLiteral(">");
    case 0x50: return QStringLiteral("/");
    case 0x51: return QStringLiteral("\\");
    case 0x52: return QStringLiteral("(");
    case 0x53: return QStringLiteral(")");
    case 0x54: return QStringLiteral("?");
    case 0x55: return QStringLiteral("[");
    case 0x56: return QStringLiteral("]");
    }
    return {};
}

QString shortcutText(uintptr_t entry)
{
    const QString key = keyName(field<int>(entry, kEntryKey));
    if (key.isEmpty())
        return {};
    const int mods = field<int>(entry, kEntryModifiers);
    QString text;
    if (mods & 0xc)
        text += "Ctrl+";
    if (mods & 1)
        text += "Shift+";
    if (mods & 2)
        text += "Alt+";
    return text + key;
}

void *commandManager()
{
    return live<void *(*)()>(kCommandManager)();
}

// Titles that depend on state ("Hide Browser", "Go to Arrangement"): the
// menu tree has a placeholder there. Like the manager's own queries, the
// handler is told which id it answers for (Windows: FUN_14312cc80).
QString dynamicTitle(int id)
{
    void *manager = commandManager();
    void *command = live<void *(*)(void *, int, bool)>(kFindCommand)(manager, id, true);
    if (!command)
        return {};
    struct {
        uintptr_t block;
        char rest[16];
    } title{};
    int &currentId = *reinterpret_cast<int *>(static_cast<char *>(manager) + kManagerCurrentId);
    const int savedId = currentId;
    currentId = id;
    live<void *(*)(void *, void *)>(kCommandTitle)(&title, command);
    currentId = savedId;
    const QString text = fromTString(title.block);
    if (title.block && --*reinterpret_cast<int *>(title.block) == 0)
        live<void (*)(uintptr_t)>(kFreeString)(title.block);
    return text;
}

void fillMenu(QMenu *menu);

bool menuLookOn()
{
    static const bool on = qgetenv("LIVE_MENU_LOOK") != "0";
    return on;
}

bool titleColourOn()
{
    static const bool on = qgetenv("LIVE_TITLE_COLOUR") != "0";
    return on;
}

// The drop-down menus' style (chrome.h), shared by every menu; restyle() keeps
// its colours and sizes on Live's theme and band.
chrome::MenuStyle *menuStyle()
{
    static auto *style = new chrome::MenuStyle;
    return style;
}

// Live's menu font, from the installed Live next to the executable; empty
// when it cannot be loaded (the menus and the bar keep their font then).
QString menuFontFamily()
{
    static const QString family = [] {
        const QString exe = QFileInfo(QStringLiteral("/proc/self/exe")).canonicalFilePath();
        const QString f = chrome::loadFontFamily(QFileInfo(exe).absolutePath()
                                                 + QStringLiteral("/products/push3/assets/fonts/AbletonSansSmall-Regular.otf"));
        menufixTrace("nativemenu: Live's menu font loaded %d\n", !f.isEmpty());
        return f;
    }();
    return family;
}

// Live's menu text: 10 px at 100 % in Live's font (capitals 7 px, as Live's
// own menus), else the fallback size.
QFont menuFont(QFont font)
{
    const QString family = menuFontFamily();
    if (family.isEmpty()) {
        font.setPixelSize(menuStyle()->look.fontPixels);
        return font;
    }
    font.setFamily(family);
    font.setPixelSize(qMax(1, qRound(10 * menuStyle()->look.unit)));
    return font;
}

// Traces whether `widget` draws in Live's menu font (its resolved font), as
// "<trace> 1" or "<trace> 0", once and again when that changes (`last`).
void traceInLiveFont(const char *trace, int &last, QWidget *widget)
{
    const QString family = menuFontFamily();
    const int inLive = !family.isEmpty() && QFontInfo(widget->font()).family() == family;
    if (inLive != last)
        menufixTrace(trace, inLive);
    last = inLive;
}

QMenu *addSubmenu(QWidget *parent, const QString &title, const QVariantList &path)
{
    auto *menu = new QMenu(QString(title).replace('&', "&&"), parent);
    menu->setProperty("livePath", path);
    if (!menuLookOn()) {
        QObject::connect(menu, &QMenu::aboutToShow, menu, [menu] { fillMenu(menu); });
        return menu;
    }
    chrome::placeSubmenus(menu);
    menu->setStyle(menuStyle());
    QObject::connect(menu, &QMenu::aboutToShow, menu, [menu] {
        menu->setFont(menuFont(menu->font()));
        static int menuInLive = -1;
        traceInLiveFont("nativemenu: drop-down in Live's menu font %d\n", menuInLive, menu);
        fillMenu(menu);
    });
    return menu;
}

// Rebuilds a popup from its LMenu right before it opens, like the Windows
// build does for each HMENU (FUN_1431af6f0).
void fillMenu(QMenu *menu)
{
    const QVariantList path = menu->property("livePath").toList();
    const uintptr_t lmenu = resolve(path);
    for (QAction *a : menu->actions())
        if (QMenu *sub = a->menu())
            sub->deleteLater();
    menu->clear();
    if (!lmenu)
        return;
    // Let Live fill dynamic menus (Open Recent Set, ...).
    if (auto willOpen = field<void (*)(void *)>(lmenu, kMenuWillOpen))
        willOpen(field<void *>(lmenu, kMenuWillOpen + 8));

    void *manager = commandManager();
    const QVector<uintptr_t> items = children(lmenu);
    for (int i = 0; i < items.size(); ++i) {
        const uintptr_t entry = items[i];
        if (!entry)
            continue;
        if (isHiddenSubmenu(lmenu, entry))
            continue;
        const QString title = fromTString(field<uintptr_t>(entry, kEntryTitle));
        if (isMenu(entry)) {
            menu->addMenu(addSubmenu(menu, title, QVariantList(path) << i));
            continue;
        }
        const int id = field<int>(entry, kEntryId);
        if (id == 0 || title.isEmpty()) {
            menu->addSeparator();
            continue;
        }
        QString label = dynamicTitle(id);
        if (label.isEmpty())
            label = title;
        label.replace('&', "&&");
        // Text after a tab is drawn as the shortcut column but not bound, so
        // the keys keep going to Live's own key handling.
        const QString shortcut = shortcutText(entry);
        QAction *action = menu->addAction(shortcut.isEmpty() ? label : label + '\t' + shortcut);
        action->setEnabled(live<bool (*)(void *, int)>(kIsEnabled)(manager, id));
        if (live<bool (*)(void *, int)>(kHasCheckmark)(manager, id)) {
            action->setCheckable(true);
            action->setChecked(live<bool (*)(void *, int)>(kIsChecked)(manager, id));
        }
        QObject::connect(action, &QAction::triggered, [id] {
            // Run it once the popup has closed and focus is back in Live's window.
            QTimer::singleShot(0, [id] { live<void (*)(int, bool)>(kRunMenuCommand)(id, true); });
        });
    }
    menufixTrace("nativemenu: menu with %d entries, %d px high\n", menu->actions().size(), menu->sizeHint().height());
}

QString signature()
{
    QString sig;
    const uintptr_t root = rootMenu();
    if (!isMenu(root))
        return sig;
    for (uintptr_t entry : children(root))
        sig += fromTString(entry ? field<uintptr_t>(entry, kEntryTitle) : 0) + '\n';
    return sig;
}

void buildBar(QMenuBar *bar)
{
    for (QAction *a : bar->actions())
        if (QMenu *sub = a->menu())
            sub->deleteLater();
    bar->clear();
    const uintptr_t root = rootMenu();
    if (!isMenu(root))
        return;
    const QVector<uintptr_t> items = children(root);
    for (int i = 0; i < items.size(); ++i)
        if (isMenu(items[i]) && !isHiddenSubmenu(root, items[i]))
            bar->addMenu(addSubmenu(bar, fromTString(field<uintptr_t>(items[i], kEntryTitle)), {i}));
    bar->setProperty("liveSignature", signature());
}

// Colours follow Live's theme: the bar takes the colour Live paints its own
// menu bar band with (Windows Live paints its HMENU bar in the theme too).
// Popups use a slightly smaller font and tighter rows than the bar, close to
// Live's own menus, so long ones (View) fit on screen.
// Bar font: 11.5 px at Live's 100 % band of 24 px.
int barFontSize(int bandHeight)
{
    return qRound(bandHeight * 11.5 / 24);
}

// Bar item padding: the items are laid out for Live's 22-unit menu bar
// (as Live's own band, the 2-unit strip under them stays empty): the
// highlight (the clickable area) nearly as tall as the menu bar, with the
// text above centre (top padding one step, 1 px at 100 %, smaller than the
// bottom padding). No
// spacing between items, the room is inside them instead.
int itemRowHeight(int bandHeight)
{
    return qRound(bandHeight * 22.0 / 24);
}

QString itemPadding(int bandHeight)
{
    QFont font = QApplication::font();
    font.setPixelSize(barFontSize(bandHeight));
    const int centred = qMax(0, (itemRowHeight(bandHeight) - QFontMetrics(font).height()) / 2);
    const int step = qMax(1, qRound(bandHeight / 24.0));
    return QStringLiteral("%1px %2px %3px")
        .arg(qMax(0, centred - 2 * step))
        .arg(qRound(bandHeight * 8.0 / 24))
        .arg(qMax(0, centred - step));
}

// Colours come from Live's theme as Live paints with it: the colour table of
// its ATheme, after the theme's brightness, colour intensity and hue settings
// (GetTheme, GetColor). Desktop is the colour of the menu band,
// SurfaceBackground of panels, ControlForeground and TextDisabled of text.
// Ids are the entries of Live's colour name table (0x9c0f220).
// Live 11.3.43: GetTheme 0x1dc47d0, GetColor 0x1dc4860 (out *, ATheme *, id): the
// same ids (3, 6, 11, 212, checked against its themes' files at runtime), the
// colour table at ATheme + 0x10b0, ARGB.
uintptr_t kGetTheme = 0x2260750; // () -> ATheme *, created on first use
uintptr_t kGetColor = 0x2260840; // (ATheme *, id) -> ARGB
const unsigned char kGetThemePrologue[] = {0x53, 0x48, 0x83, 0xec, 0x10};
const unsigned char kGetColorPrologue[] = {0x48, 0x63, 0xc6, 0x48, 0x8b, 0x8f, 0x78, 0x12, 0x00, 0x00};
const unsigned char kGetThemePrologue11[] = {0x50, 0x48, 0x8b, 0x05, 0xd0, 0xa2, 0x3e, 0x06, 0x48, 0x85, 0xc0};
const unsigned char kGetColorPrologue11[] = {0x48, 0x89, 0xf8, 0x48, 0x63, 0xca, 0x48, 0x8b, 0x96, 0xb0, 0x10, 0x00, 0x00};
constexpr int kDesktop = 3;
constexpr int kSurfaceBackground = 6;
constexpr int kControlForeground = 11;
constexpr int kTextDisabled = 212;
constexpr int kMenuBackground = 51; // Live's own context menus

// Change notifications. Whenever ATheme recomputes its colour table (a theme
// switch, every brightness, colour intensity, hue or grid change), it then
// calls its notifier (ATheme + 0x1668) through Live's generic Notify
// (0x14b6620, notifier -> calls every listener), which is how Live's own
// views learn of it. The hook passes every Notify on and only looks at the
// theme's.
// Live 11.3.43: instance 0x81aeab0, override 0x81aeaa8, notifier ATheme + 0x1560
// (notified from 0x1df8a70, its recompute), Notify 0x1a1b390.
uintptr_t kTheme = 0x9c29828;         // ATheme *, GetTheme's instance
uintptr_t kThemeOverride = 0x9c29820; // ATheme *, returned instead when set
size_t kThemeNotifier = 0x1668;
uintptr_t kNotify = 0x14b6620; // (notifier)
const unsigned char kNotifyPrologue[] = {0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54, 0x53, 0x48, 0x83, 0xec, 0x30};
const unsigned char kNotifyPrologue11[] = {0x41, 0x57, 0x41, 0x56, 0x41, 0x54, 0x53, 0x50, 0x48, 0x89, 0xfb, 0x48, 0x8b, 0x07};

// Live's views (AView): the rectangle {left, top, right, bottom} at +0x30, in
// the window's pixels after zoom (0x20ac7b0 reads it so); the children as a
// std::list of {next, prev, AView *} at +0x48 (AddChild, 0x20a9f50). A
// window's view manager is its root view (AWindow), and holds its zoom state
// at +0xf0, the zoom at state + 0xd4 (GetZoom, 0x20c40d0; SetZoom 0x20c4110
// stores it there and lays the window out again). Coordinates are Live's
// units, before zoom. AMenuBarView (created at 0x21ba040) is identified by
// its vtable.
constexpr size_t kZoomState = 0xf0;
constexpr size_t kZoom = 0xd4;
// The bar also covers the toolbar's top margin under the menu bar (2 units,
// in the band's colour), as Live's band looks: 24 px at 100 %.
constexpr int kBandMargin = 2;
constexpr size_t kViewRect = 0x30;
constexpr size_t kViewChildren = 0x48;
const uintptr_t kMenuBarViewVtable = live12Pick<uintptr_t>(0x94c3c00, 0x97bf9c0);      // address point
const uintptr_t kMenuBarViewDestructor = live12Pick<uintptr_t>(0x21c0f90, 0x222b0e0); // its first entry, checked

struct ThemeColours {
    QColor band, surface, text, disabled;
};

bool liveColours; // GetTheme and GetColor are the expected code
bool themeHooked; // restyle on Live's theme changes

QColor themeColour(int id)
{
    void *theme = live<void *(*)()>(kGetTheme)();
    if (liveBuild() == LiveBuild::Live11_3_43) {
        QRgb argb = 0;
        live<void (*)(QRgb *, void *, int)>(kGetColor)(&argb, theme, id);
        return QColor::fromRgb(argb);
    }
    return QColor::fromRgb(live<QRgb (*)(void *, int)>(kGetColor)(theme, id));
}

ThemeColours themeColours()
{
    return {themeColour(kDesktop), themeColour(kSurfaceBackground), themeColour(kControlForeground),
            themeColour(kTextDisabled)};
}

using chrome::extreme;
using chrome::mix;
using chrome::withContrast;

// Text colour of the menu bar, readable on the band.
QColor barTextColour(const ThemeColours &theme)
{
    const QColor text = withContrast(theme.text, theme.surface, extreme(theme.surface), 7.0);
    return withContrast(text, theme.band, extreme(theme.band), 7.0);
}

// The menu bar's style sheet; with `menus`, also the popups' (Live 11, whose
// popups have no style of their own).
QString styleFor(int bandHeight, bool menus = true)
{
    // Live's theme colours. Live's own disabled text is faint in several themes
    // (TextDisabled on SurfaceBackground is about 2:1 in the Light themes), so
    // text gets at least 7:1 and disabled items 3.5:1 against their
    // background, and stay visibly fainter than enabled ones.
    const ThemeColours theme = themeColours();
    const QColor band = theme.band;
    const QColor popup = theme.surface;
    const QColor text = withContrast(theme.text, popup, extreme(popup), 7.0);
    const QColor barText = barTextColour(theme);
    const QColor disabled = withContrast(theme.disabled, popup, text, 3.5);
    const QColor hover = mix(popup, text, 0.16);
    const QColor barHover = mix(band, barText, 0.16);
    const QColor line = mix(popup, text, 0.3);
    if (!menus)
        return QString(R"(
QMenuBar { background: %1; color: %2; border: none; padding: 0 2px; spacing: 0px; }
QMenuBar::item { background: transparent; padding: %4; }
QMenuBar::item:selected, QMenuBar::item:pressed { background: %3; }
)")
            .arg(band.name(), barText.name(), barHover.name(), itemPadding(bandHeight));
    return QString(R"(
QMenuBar { background: %1; color: %2; border: none; padding: 0 2px; spacing: 0px; }
QMenuBar::item { background: transparent; padding: %8; }
QMenuBar::item:selected, QMenuBar::item:pressed { background: %3; }
QMenu { background: %4; color: %9; border: 1px solid %6; padding: 2px 0; font-size: %7px; }
QMenu::item { padding: 2px 24px 2px 22px; }
QMenu::item:selected { background: %10; }
QMenu::item:disabled { color: %5; }
QMenu::separator { height: 1px; background: %6; margin: 2px 6px; }
QMenu::indicator { width: 12px; height: 12px; left: 5px; }
)")
        .arg(band.name(), barText.name(), barHover.name(), popup.name(), disabled.name(), line.name())
        .arg(qRound(bandHeight * 12.0 / 24))
        .arg(itemPadding(bandHeight))
        .arg(text.name(), hover.name());
}

// Height of the band in Qt's logical pixels: the window's AMenuBarView's
// height in Live's units (22 at every zoom) plus kBandMargin, times the
// window's zoom; 0 when the window has none (Live's second
// window starts with the toolbar). The menu bar sits a few levels under the
// root view; the tree is walked level by level, to a depth of four.
int menuBarHeight(void *viewManager)
{
    QVector<uintptr_t> level{uintptr_t(viewManager)};
    for (int depth = 0; depth < 10 && !level.isEmpty(); ++depth) {
        QVector<uintptr_t> next;
        for (const uintptr_t view : level) {
            if (!view)
                continue;
            if (field<uintptr_t>(view, 0) == base + kMenuBarViewVtable) {
                const int height = field<int32_t>(view, kViewRect + 12) - field<int32_t>(view, kViewRect + 4);
                const float zoom = field<float>(field<uintptr_t>(uintptr_t(viewManager), kZoomState), kZoom);
                return qRound((height + kBandMargin) * zoom);
            }
            const uintptr_t head = view + kViewChildren;
            for (uintptr_t node = field<uintptr_t>(head, 0); node && node != head; node = field<uintptr_t>(node, 0))
                next.append(field<uintptr_t>(node, 0x10));
        }
        level = next;
    }
    return 0;
}

QMenuBar *barOf(QWidget *view)
{
    return view ? view->findChild<QMenuBar *>("liveNativeMenuBar", Qt::FindDirectChildrenOnly) : nullptr;
}

QVector<QWidget *> viewsWithBar()
{
    QVector<QWidget *> views;
    for (QWidget *w : QApplication::topLevelWidgets())
        if (auto *main = qobject_cast<QMainWindow *>(w))
            if (barOf(main->centralWidget()))
                views.append(main->centralWidget());
    return views;
}

// Live 12: the bar's style sheet (also the drop-down menus' with
// LIVE_MENU_LOOK=0), the menus' look and the title bar colours unless turned off.
void restyle(QMenuBar *bar)
{
    const int band = bar->property("liveBand").toInt();
    if (band <= 0)
        return;
    const QString style = styleFor(band, !menuLookOn());
    if (bar->property("liveStyle").toString() != style) {
        bar->setProperty("liveStyle", style);
        bar->setStyleSheet(style);
    }
    if (!menuLookOn() && !titleColourOn())
        return;
    const ThemeColours theme = themeColours();
    if (menuLookOn())
        menuStyle()->look = chrome::menuLook(themeColour(kMenuBackground), theme.text, theme.disabled, band);
    if (titleColourOn())
        applyTitleBarColours(theme.band, barTextColour(theme));
}

void placeBar(QWidget *view)
{
    QMenuBar *bar = barOf(view);
    if (!bar)
        return;
    const int band = bar->property("liveBand").toInt();
    if (band <= 0) {
        bar->hide(); // Live has not drawn its band yet
        return;
    }
    restyle(bar);
    // Scale the bar's font with Live's zoom (Live's band is 24 px at 100 %),
    // in Live's menu font when it loads (unless LIVE_MENU_LOOK=0).
    QFont font = bar->font();
    if (menuLookOn() && !menuFontFamily().isEmpty())
        font.setFamily(menuFontFamily());
    font.setPixelSize(barFontSize(band));
    bar->setFont(font);
    if (menuLookOn()) {
        static int barInLive = -1;
        traceInLiveFont("nativemenu: bar in Live's menu font %d\n", barInLive, bar);
    }
    bar->setGeometry(0, 0, view->width(), band);
    bar->raise();
    bar->show();
}

// Runs `fn` once from Qt's event loop however often it is asked for before
// then (a brightness drag recomputes the theme many times per second). Safe
// from any thread.
template <typename Fn> void coalesce(std::atomic<bool> &pending, Fn fn)
{
    if (!qApp || pending.exchange(true))
        return;
    QMetaObject::invokeMethod(qApp, [&pending, fn] {
        pending = false;
        fn();
    }, Qt::QueuedConnection);
}

std::atomic<bool> themePending;

void restyleAll11(); // Live 11.3.43, below

using NotifyFn = void (*)(void *);
NotifyFn liveNotify;

void notify(void *notifier)
{
    liveNotify(notifier);
    uintptr_t theme = field<uintptr_t>(base, kThemeOverride);
    if (!theme)
        theme = field<uintptr_t>(base, kTheme);
    if (!theme || reinterpret_cast<uintptr_t>(notifier) != theme + kThemeNotifier)
        return;
    coalesce(themePending, [] {
        if (liveBuild() == LiveBuild::Live11_3_43)
            return restyleAll11();
        for (QWidget *view : viewsWithBar())
            restyle(barOf(view));
    });
}

QPointer<QWidget> paintingView; // the view whose paint event is being delivered
QPointer<QWidget> paintedWidget; // the widget whose paint event is being delivered

// At a fractional scale Live's frame image can be a pixel narrower or shorter
// than the view, and the uncovered strip showed Qt's light grey window
// background. It gets Live's own edge pixels instead (chrome.h). The display
// keeps the frame image at + 8. Inside the view's paint event only.
void fillEdges(void *display)
{
    QWidget *view = paintedWidget;
    paintedWidget = nullptr;
    if (!view || !display || !view->testAttribute(Qt::WA_WState_InPaintEvent))
        return;
    const QImage &image = *reinterpret_cast<const QImage *>(static_cast<char *>(display) + 8);
    const QSize device = chrome::deviceSize(view);
    if (image.isNull() || (device.width() <= image.width() && device.height() <= image.height()))
        return;
    QPainter painter(view);
    if (!painter.isActive())
        return;
    chrome::fillUncovered(painter, device, image);
    // Menus: the right and bottom frame lines from the left and top ones (chrome.h).
    static const bool edgesOff = qgetenv("LIVE_MENU_EDGES") == "0";
    if (!edgesOff && view->window()->windowType() == Qt::ToolTip)
        chrome::mirrorFrame(painter, device, image);
}

} // namespace

void liveWindowPainted(void *viewManager); // window.cpp


// Called after Live has presented a frame of the view being painted.
void livePainted(void *viewManager, void *display)
{
    fillEdges(display);
    liveWindowPainted(viewManager);
    QWidget *view = paintingView;
    paintingView = nullptr;
    QMenuBar *bar = barOf(view);
    if (!bar || !viewManager)
        return;
    // Read after every paint: a zoom change or a new window size has been laid
    // out by then.
    const int band = menuBarHeight(viewManager);
    if (band <= 0 || band == bar->property("liveBand").toInt())
        return;
    menufixTrace("nativemenu: band %d px\n", band);
    bar->setProperty("liveBand", band);
    // Not from inside the view's paint event.
    QTimer::singleShot(0, bar, [view] { placeBar(view); });
}

namespace {

// Live's paint handler for a window's view (0x1ff7430, called from the
// view's paintEvent; `self` is Live's window object):
//   if (!self->+0x118) OnPaintEvent(viewManager = self->+0xc0)  // render
//   self->+0xc8->display()->present(self->+0x80)                 // to the widget
// with a Push-only early return between the two that AbletonLive12 has
// patched out. paintHandler does the same and then calls livePainted, by
// when Live has laid the window out for the frame. glsurface.cpp's
// diagnostic handler (LIVE_PAINT_HOOK) calls livePainted too.
const uintptr_t kPaintHandler = live12Pick<uintptr_t>(0x1ff7430, 0x205d1d0);
const unsigned char kPaintHandlerPrologue[] = {0x53, 0x48, 0x89, 0xfb, 0x80, 0xbf, 0x18,
                                               0x01, 0x00, 0x00, 0x00, 0x75, 0x0c};
const uintptr_t kOnPaintEvent = live12Pick<uintptr_t>(0x20c59f0, 0x212d880); // (view manager)
bool paintHooked;

void *callVirtual(void *object, size_t offset)
{
    return (*reinterpret_cast<void *(**)(void *)>(field<uintptr_t>(uintptr_t(object), 0) + offset))(object);
}

void paintHandler(void *self)
{
    const auto window = uintptr_t(self);
    if (!field<bool>(window, 0x118))
        live<void (*)(void *)>(kOnPaintEvent)(field<void *>(window, 0xc0));
    void *display = callVirtual(field<void *>(window, 0xc8), 0x28);
    (*reinterpret_cast<void (**)(void *, uint64_t)>(field<uintptr_t>(uintptr_t(display), 0) + 0x10))(
        display, field<uint64_t>(window, 0x80));
    livePainted(field<void *>(window, 0xc0), display);
}

void attachBar(QMainWindow *window)
{
    QWidget *view = window->centralWidget();
    if (!view || barOf(view))
        return;
    auto *bar = new QMenuBar(view);
    bar->setObjectName("liveNativeMenuBar");
    bar->setNativeMenuBar(false);
    bar->hide();
    buildBar(bar);
    menufixTrace("nativemenu: bar attached, %d menus\n", bar->actions().size());
}

bool barsOn; // Live's menu band is replaced by a QMenuBar

class MenuBarAttacher : public QObject
{
public:
    bool eventFilter(QObject *o, QEvent *e) override
    {
        if (e->type() == QEvent::Show && o->isWidgetType() && barsOn) {
            auto *w = static_cast<QWidget *>(o);
            if (w->isWindow() && w->windowType() == Qt::Window)
                if (auto *main = qobject_cast<QMainWindow *>(w))
                    attachBar(main);
        } else if (e->type() == QEvent::Resize && o->isWidgetType()) {
            auto *view = static_cast<QWidget *>(o);
            if (QMenuBar *bar = barOf(view)) {
                bar->setGeometry(0, 0, view->width(), bar->height());
            }
        } else if (e->type() == QEvent::Paint && o->isWidgetType()) {
            paintedWidget = static_cast<QWidget *>(o);
            if (barOf(static_cast<QWidget *>(o)))
                paintingView = static_cast<QWidget *>(o);
        }
        return false;
    }
};

uintptr_t mainBase()
{
    uintptr_t b = 0;
    dl_iterate_phdr(
        [](dl_phdr_info *info, size_t, void *out) {
            *static_cast<uintptr_t *>(out) = info->dlpi_addr; // first entry = main program
            return 1;
        },
        &b);
    return b;
}

} // namespace

void *hookFunction(uintptr_t fn, const unsigned char *prologue, size_t len, void *replacement); // hook.cpp
bool redirectFunction(uintptr_t fn, const unsigned char *prologue, size_t len, void *target);    // hook.cpp
extern bool livePaintHooked; // glsurface.cpp: its diagnostic handler calls livePainted

namespace {

// Live 11.3.43 has a menu bar of its own: LWindow::AMainWindow (a QMainWindow)
// builds a QMenuBar from its menu tree, and its context menus are QMenus too
// (Live 12 draws both itself). Both came in Qt's default look (light grey bar,
// white popups, Qt's font sizes). They get the look this file gives Live 12's
// menus: the same theme colours and style sheet, the band 24 px x Live's zoom
// with the same font sizes, restyled on theme and zoom changes. Live 11's menu
// bar sits above Live's view (the QMainWindow lays it out), so only the band's
// height follows the zoom; Live lays its view out below it.
//
// Live 11's window view (LWindow::AMainView, vtable 0x7b9b3f0) paints in its
// paintEvent (slot 30, 0x1b9abc0): view + 0x30 is Live's window object, whose
// + 0x80 is the view manager (AWindow, OnPaintEvent 0x1c5b580); the manager's
// zoom state at + 0xa0 holds the zoom at + 0xdc (GetZoom 0x1c588d0). The slot
// gets a wrapper that runs Live's paintEvent, then does what livePainted does.
constexpr uintptr_t kMainViewPaintSlot11 = 0x7b9b3f0 + 30 * 8;
constexpr uintptr_t kMainViewPaint11 = 0x1b9abc0;
constexpr size_t kViewWindow11 = 0x30, kWindowViewManager11 = 0x80, kZoomState11 = 0xa0, kZoom11 = 0xdc;
constexpr int kBand11 = 22 + kBandMargin; // Live 12's menu band in Live's units
// Live 11 lays its view out with a margin of 9 units above the toolbar (9 px at
// 100 %, 17 px at 150 % on a 125 % desktop); Live 12's toolbar sits right under
// its menu band. A Live 11 menu bar of Live 12's height left twice Live 12's
// space between the menu titles and the toolbar (toolbar at y 61 instead of 52
// at 100 %). The bar is shorter by that margin instead, with the titles at
// Live 12's height in it, so the toolbar lands where Live 12 has it.
constexpr int kViewTopMargin11 = 9;
constexpr int kBar11 = kBand11 - kViewTopMargin11;
using PaintEventFn = void (*)(void *, void *);
PaintEventFn liveMainViewPaint11;
int band11;      // Live 12's band height at the window's zoom, px: font and colours follow it
int barHeight11; // height of Live 11's menu bars, px

QMenuBar *ownBar11(QWidget *window)
{
    return window ? window->findChild<QMenuBar *>(QString(), Qt::FindDirectChildrenOnly) : nullptr;
}

void styleMenu11(QMenu *menu)
{
    const QString style = styleFor(band11);
    if (menu->property("liveStyle").toString() != style) {
        menu->setProperty("liveStyle", style);
        menu->setStyleSheet(style);
    }
}

void styleBar11(QMenuBar *bar)
{
    if (!bar)
        return;
    bar->setProperty("liveBand", band11);
    QFont font = QApplication::font();
    font.setPixelSize(barFontSize(band11));
    // Titles as high as in Live 12's band (its top padding), the rest of the
    // shorter bar below them.
    const int centred = qMax(0, (itemRowHeight(band11) - QFontMetrics(font).height()) / 2);
    const int step = qMax(1, qRound(band11 / 24.0));
    // QMenuBar hides a title whose item is taller than the bar, so the top
    // padding gives way first.
    const int line = QFontMetrics(font).height();
    const int top = qBound(0, centred - 2 * step, qMax(0, barHeight11 - line));
    const int bottom = qMax(0, barHeight11 - line - top);
    const QString style = styleFor(band11)
        + QStringLiteral("QMenuBar::item { padding: %1px %2px %3px; }\n").arg(top).arg(qRound(band11 * 8.0 / 24)).arg(bottom);
    if (bar->property("liveStyle").toString() != style) {
        bar->setProperty("liveStyle", style);
        bar->setStyleSheet(style);
    }
    QFont barFont = bar->font();
    barFont.setPixelSize(barFontSize(band11));
    bar->setFont(barFont);
    if (bar->height() == barHeight11 && bar->minimumHeight() == barHeight11)
        return;
    bar->setFixedHeight(barHeight11);
    // Live 11 takes its view's size from the main window's resizeEvent
    // (LWindow::AMainWindow, 0x1b9c6a0: window size minus menuWidget()'s
    // height); the view itself has no resize handler. A new band height only
    // changes the view, so Live is told the window's size again once the
    // QMainWindow's layout has placed the view.
    if (QWidget *window = bar->parentWidget()) {
        if (window->layout())
            window->layout()->activate();
        QResizeEvent resize(window->size(), window->size());
        QCoreApplication::sendEvent(window, &resize);
    }
}

void restyleAll11()
{
    if (band11 <= 0)
        return;
    for (QWidget *w : QApplication::topLevelWidgets())
        if (qobject_cast<QMainWindow *>(w))
            styleBar11(ownBar11(w));
    for (QWidget *w : QApplication::allWidgets())
        if (auto *menu = qobject_cast<QMenu *>(w))
            styleMenu11(menu);
}

void mainViewPaint11(void *self, void *event)
{
    liveMainViewPaint11(self, event);
    auto *window = *reinterpret_cast<char **>(static_cast<char *>(self) + kViewWindow11);
    void *viewManager = window ? *reinterpret_cast<void **>(window + kWindowViewManager11) : nullptr;
    if (!viewManager)
        return;
    liveWindowPainted(viewManager);
    const float zoom = field<float>(field<uintptr_t>(uintptr_t(viewManager), kZoomState11), kZoom11);
    const int band = qRound(kBand11 * zoom);
    QMenuBar *bar = ownBar11(static_cast<QWidget *>(self)->window());
    if (band <= 0 || !bar || (band == band11 && bar->property("liveBand").toInt() == band))
        return;
    band11 = band;
    barHeight11 = qRound(kBar11 * zoom);
    menufixTrace("nativemenu: band %d px, bar %d px (Live 11)\n", band, barHeight11);
    QTimer::singleShot(0, bar, [] { restyleAll11(); }); // not from inside the paint event
}

// Popups Live 11 makes later (context menus, menu bar popups) get the style
// before they are first laid out.
class MenuStyler11 : public QObject
{
public:
    bool eventFilter(QObject *o, QEvent *e) override
    {
        if ((e->type() == QEvent::Polish || e->type() == QEvent::Show) && band11 > 0)
            if (auto *menu = qobject_cast<QMenu *>(o))
                styleMenu11(menu);
        return false;
    }
};

void installMenuStyle11()
{
    liveColours = !memcmp(reinterpret_cast<void *>(base + kGetTheme), kGetThemePrologue11, sizeof kGetThemePrologue11)
                  && !memcmp(reinterpret_cast<void *>(base + kGetColor), kGetColorPrologue11, sizeof kGetColorPrologue11);
    auto *slot = reinterpret_cast<uintptr_t *>(base + kMainViewPaintSlot11);
    if (!liveColours || *slot != base + kMainViewPaint11) {
        menufixTrace("nativemenu: Live 11 code not as expected, off\n");
        return;
    }
    liveNotify = reinterpret_cast<NotifyFn>(
        hookFunction(base + kNotify, kNotifyPrologue11, sizeof kNotifyPrologue11, reinterpret_cast<void *>(&notify)));
    themeHooked = liveNotify;
    liveMainViewPaint11 = reinterpret_cast<PaintEventFn>(base + kMainViewPaint11);
    const long page = sysconf(_SC_PAGESIZE);
    auto *start = reinterpret_cast<void *>(uintptr_t(slot) & ~uintptr_t(page - 1));
    paintHooked = mprotect(start, page, PROT_READ | PROT_WRITE) == 0;
    if (paintHooked) {
        *slot = reinterpret_cast<uintptr_t>(&mainViewPaint11);
        mprotect(start, page, PROT_READ);
    }
    menufixTrace("nativemenu: Live 11 theme hook %d, paint hook %d\n", themeHooked, paintHooked);
    if (!paintHooked)
        return;
    qApp->installEventFilter(new MenuStyler11);
    if (!themeHooked) {
        auto *timer = new QTimer(qApp);
        QObject::connect(timer, &QTimer::timeout, [] { restyleAll11(); });
        timer->start(2000);
    }
}

} // namespace

void installNativeMenu()
{
    if (qgetenv("LIVE_NATIVE_MENU") == "0")
        return;
    base = mainBase();
    if (liveBuild() == LiveBuild::Live11_3_43) {
        kGetTheme = 0x1dc47d0;
        kGetColor = 0x1dc4860;
        kTheme = 0x81aeab0;
        kThemeOverride = 0x81aeaa8;
        kThemeNotifier = 0x1560;
        kNotify = 0x1a1b390;
        return installMenuStyle11();
    }
    if (!live12())
        return; // not ported to this Live build
    if (liveBuild() == LiveBuild::Live12_4_16) { // the same code and layouts
        kGetTheme = 0x22cab90;
        kGetColor = 0x22cac80;
        kTheme = 0x9f1bd78;
        kThemeOverride = 0x9f1bd70;
        kNotify = 0x1521280;
    }
    liveColours = !memcmp(reinterpret_cast<void *>(base + kGetTheme), kGetThemePrologue, sizeof kGetThemePrologue)
                  && !memcmp(reinterpret_cast<void *>(base + kGetColor), kGetColorPrologue, sizeof kGetColorPrologue);
    if (liveColours)
        liveNotify = reinterpret_cast<NotifyFn>(
            hookFunction(base + kNotify, kNotifyPrologue, sizeof kNotifyPrologue, reinterpret_cast<void *>(&notify)));
    themeHooked = liveNotify;
    paintHooked = livePaintHooked
                  || redirectFunction(base + kPaintHandler, kPaintHandlerPrologue, sizeof kPaintHandlerPrologue,
                                      reinterpret_cast<void *>(&paintHandler));
    menufixTrace("nativemenu: theme colours %d, theme hook %d, paint hook %d\n", liveColours, themeHooked, paintHooked);
    const bool menuBarView = field<uintptr_t>(base, kMenuBarViewVtable) == base + kMenuBarViewDestructor;
    if (!paintHooked)
        return;
    barsOn = liveColours && menuBarView;
    qApp->installEventFilter(new MenuBarAttacher); // also tracks painted widgets for the edge fill
    if (!barsOn)
        return; // another Live build: Live's own menu band stays
    // Live adds or renames top-level menus at runtime (e.g. after loading a
    // language); check the menu tree regularly (cheap). Without the theme
    // hook, theme changes are found the same way.
    auto *timer = new QTimer(qApp);
    QObject::connect(timer, &QTimer::timeout, [] {
        const QString sig = signature();
        for (QWidget *view : viewsWithBar()) {
            QMenuBar *bar = barOf(view);
            if (bar->property("liveSignature").toString() != sig)
                buildBar(bar);
            if (!themeHooked)
                restyle(bar);
        }
    });
    timer->start(2000);
    menufixTrace("nativemenu: installed\n");
}

void *nextSymbol(const char *name, const char *version); // embedded.cpp

// Live 11 (its paint hook is the main view's paintEvent, for the menu bar, and
// does not reach the edges): Live presents its frame image with
// QPainter::drawImage(QRectF, QImage, QRectF) in the view's paint event, so the
// same edge fill and menu frame repair run right after that call. Live
// references the symbol with version Qt_5 (shim/qt5.map), so the preload's
// definition wins; the real one comes from dlvsym. On Live 12 this only passes
// the call on: fillEdges does the work there.
extern "C" void _ZN8QPainter9drawImageERK6QRectFRK6QImageS2_6QFlagsIN2Qt19ImageConversionFlagEE(
    QPainter *painter, const QRectF &target, const QImage &image, const QRectF &source, Qt::ImageConversionFlags flags)
{
    using Fn = void (*)(QPainter *, const QRectF &, const QImage &, const QRectF &, Qt::ImageConversionFlags);
    static auto real = reinterpret_cast<Fn>(
        nextSymbol("_ZN8QPainter9drawImageERK6QRectFRK6QImageS2_6QFlagsIN2Qt19ImageConversionFlagEE", "Qt_5"));
    real(painter, target, image, source, flags);
    static thread_local bool inside; // the repairs below draw through this function too
    if (inside || !painter || !painter->isActive() || image.isNull() || liveBuild() != LiveBuild::Live11_3_43)
        return;
    QPaintDevice *device = painter->device();
    if (!device || device->devType() != QInternal::Widget)
        return;
    auto *view = static_cast<QWidget *>(device);
    if (!view->testAttribute(Qt::WA_WState_InPaintEvent))
        return;
    const QSize size = chrome::deviceSize(view);
    if (size.width() <= image.width() && size.height() <= image.height())
        return;
    inside = true;
    chrome::fillUncovered(*painter, size, image);
    static const bool edgesOff = qgetenv("LIVE_MENU_EDGES") == "0";
    const Qt::WindowType type = view->window()->windowType(); // Live 11's menus are Qt::Popup
    if (!edgesOff && (type == Qt::ToolTip || type == Qt::Popup))
        chrome::mirrorFrame(*painter, size, image);
    inside = false;
}

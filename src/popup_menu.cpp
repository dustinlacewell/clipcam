#include "popup_menu.h"
#include "capture_chrome.h"
#include "child_process.h"
#include <commctrl.h>
#include <oleacc.h>
#include <shellscalingapi.h>
#include <deque>
#include <string_view>
#include <cwctype>

namespace cc {
namespace {
using MenuHandle = std::unique_ptr<std::remove_pointer_t<HMENU>, decltype(&DestroyMenu)>;

struct Row {
    MSAAMENUINFO accessible{};
    const MenuItem* item{};
    std::wstring_view label, shortcut;
    UINT width{}, height{};
};

struct MenuStyle {
    HWND owner;
    UINT dpi{96};
    HDC dc{};
    HFONT font{};
    HGDIOBJ oldFont{};
    HBRUSH background{};
    bool custom{};
    std::deque<Row> rows;

    MenuStyle(HWND h, POINT point) : owner(h) {
        UINT x{}, y{};
        if (SUCCEEDED(GetDpiForMonitor(MonitorFromPoint(point, MONITOR_DEFAULTTONEAREST), MDT_EFFECTIVE_DPI,
                                       &x, &y)))
            dpi = x;
        HIGHCONTRASTW contrast{sizeof(contrast)};
        if (SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(contrast), &contrast, 0) &&
            (contrast.dwFlags & HCF_HIGHCONTRASTON))
            return;
        dc = CreateCompatibleDC(nullptr);
        font = CreateFontW(-px(13), 0, 0, 0, FW_MEDIUM, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0,
                           L"Segoe UI Variable Text");
        background = CreateSolidBrush(chrome::panel);
        if (dc && font && background) {
            oldFont = SelectObject(dc, font);
            auto id = reinterpret_cast<UINT_PTR>(this);
            custom = SetWindowSubclass(owner, events, id, id) != FALSE;
        }
    }
    ~MenuStyle() {
        if (custom)
            RemoveWindowSubclass(owner, events, reinterpret_cast<UINT_PTR>(this));
        if (oldFont)
            SelectObject(dc, oldFont);
        if (dc)
            DeleteDC(dc);
        if (font)
            DeleteObject(font);
        if (background)
            DeleteObject(background);
    }
    int px(int n) const {
        return MulDiv(n, dpi, 96);
    }
    int text_width(std::wstring_view value) const {
        SIZE size{};
        if (!value.empty())
            GetTextExtentPoint32W(dc, value.data(), int(value.size()), &size);
        return size.cx;
    }
    Row& add_row(const MenuItem& item) {
        auto& row = rows.emplace_back();
        row.item = &item;
        row.accessible = {MSAA_MENU_SIG, DWORD(item.label.size()), const_cast<wchar_t*>(item.label.c_str())};
        std::wstring_view title = item.label;
        auto tab = title.find(L'\t');
        row.label = title.substr(0, tab);
        if (tab != title.npos)
            row.shortcut = title.substr(tab + 1);
        int leading = item.icon == MenuIcon::None ? 15 : 40;
        row.width = std::max(px(136), px(leading + 34) + text_width(row.label) +
                                          (row.shortcut.empty() ? 0 : px(20) + text_width(row.shortcut)));
        row.height = px(title.empty() ? 9 : 35);
        return row;
    }
    MenuHandle build(const std::vector<MenuItem>& items) {
        MenuHandle menu(CreatePopupMenu(), DestroyMenu);
        if (!menu)
            throw Error("Cannot create the menu.");
        if (custom) {
            MENUINFO settings{sizeof(settings)};
            settings.fMask = MIM_BACKGROUND | MIM_STYLE;
            settings.hbrBack = background;
            settings.dwStyle = MNS_NOCHECK;
            SetMenuInfo(menu.get(), &settings);
        }
        for (const auto& item : items) {
            MENUITEMINFOW entry{sizeof(entry)};
            entry.fMask = MIIM_FTYPE | MIIM_ID | MIIM_STATE;
            entry.wID = item.command;
            entry.fType = item.label.empty() ? MFT_SEPARATOR : MFT_STRING;
            entry.fState = (item.enabled ? MFS_ENABLED : MFS_DISABLED) | (item.checked ? MFS_CHECKED : 0);
            if (custom) {
                entry.fType |= MFT_OWNERDRAW;
                entry.fMask |= MIIM_DATA;
                entry.dwItemData = reinterpret_cast<ULONG_PTR>(&add_row(item).accessible);
            } else if (!item.label.empty()) {
                entry.fMask |= MIIM_STRING;
                entry.dwTypeData = const_cast<wchar_t*>(item.label.c_str());
            }
            MenuHandle child(nullptr, DestroyMenu);
            if (!item.children.empty()) {
                child = build(item.children);
                entry.fMask |= MIIM_SUBMENU;
                entry.hSubMenu = child.get();
            }
            if (!InsertMenuItemW(menu.get(), UINT(-1), TRUE, &entry))
                throw Error("Cannot add a menu item.");
            child.release(); // The parent now owns this submenu.
        }
        return menu;
    }
    const Row* find(ULONG_PTR data) const {
        for (const Row& row : rows)
            if (reinterpret_cast<ULONG_PTR>(&row.accessible) == data)
                return &row;
        return nullptr;
    }
    void paint(const DRAWITEMSTRUCT& d, const Row& row) const {
        auto hdc = d.hDC;
        auto r = d.rcItem;
        int saved = SaveDC(hdc);
        FillRect(hdc, &r, background);
        if (row.label.empty()) {
            int y = (r.top + r.bottom) / 2;
            RECT rule{r.left + px(13), y, r.right - px(13), y + px(1)};
            SetDCBrushColor(hdc, chrome::edge);
            FillRect(hdc, &rule, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
        } else {
            const auto& item = *row.item;
            bool enabled = !(d.itemState & (ODS_DISABLED | ODS_GRAYED));
            bool hot = enabled && (d.itemState & (ODS_SELECTED | ODS_HOTLIGHT | ODS_FOCUS));
            bool checked = (d.itemState & ODS_CHECKED) || item.checked;
            COLORREF fg = enabled ? RGB(232, 232, 232) : RGB(145, 145, 145);
            COLORREF muted = enabled ? RGB(185, 185, 185) : fg;
            Box b{r.left + px(4), r.top + px(2), r.right - px(4), r.bottom - px(2)};
            if (hot || checked) {
                COLORREF fill = checked ? (hot ? RGB(72, 72, 72) : RGB(54, 54, 54)) : RGB(52, 52, 52);
                chrome::plate(hdc, b, px(7), fill, fill);
            }
            int size = px(16), top = (r.top + r.bottom - size) / 2;
            int x = r.left + px(14);
            if (item.icon != MenuIcon::None)
                chrome::menu_icon(hdc, {x, top, x + size, top + size}, item.icon, hot ? fg : muted);
            if (checked) {
                x = r.right - px(15) - size;
                chrome::menu_icon(hdc, {x, top, x + size, top + size}, MenuIcon::Check, chrome::accent);
            }
            SelectObject(hdc, font);
            SetBkMode(hdc, TRANSPARENT);
            constexpr UINT format = DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX;
            RECT text = r;
            text.left += px(item.icon == MenuIcon::None ? 15 : 40);
            text.right -= px(checked || !item.children.empty() ? 34 : 15);
            if (!row.shortcut.empty()) {
                SetTextColor(hdc, muted);
                DrawTextW(hdc, row.shortcut.data(), int(row.shortcut.size()), &text, format | DT_RIGHT);
                text.right -= text_width(row.shortcut) + px(12);
            }
            SetTextColor(hdc, enabled && checked ? chrome::accent : fg);
            DrawTextW(hdc, row.label.data(), int(row.label.size()), &text, format | DT_END_ELLIPSIS);
        }
        RestoreDC(hdc, saved);
    }
    static LRESULT CALLBACK events(HWND h, UINT msg, WPARAM w, LPARAM l, UINT_PTR, DWORD_PTR data) {
        auto& style = *reinterpret_cast<MenuStyle*>(data);
        if (msg == WM_MEASUREITEM && w == 0) {
            auto& d = *reinterpret_cast<MEASUREITEMSTRUCT*>(l);
            if (d.CtlType == ODT_MENU)
                if (const Row* row = style.find(d.itemData)) {
                    d.itemWidth = row->width;
                    d.itemHeight = row->height;
                    return TRUE;
                }
        }
        if (msg == WM_DRAWITEM && w == 0) {
            auto& d = *reinterpret_cast<DRAWITEMSTRUCT*>(l);
            if (d.CtlType == ODT_MENU)
                if (const Row* row = style.find(d.itemData)) {
                    style.paint(d, *row);
                    return TRUE;
                }
        }
        if (msg == WM_MENUCHAR) {
            auto menu = reinterpret_cast<HMENU>(l);
            int first = -1, next = -1, count = 0;
            bool pastCurrent = false;
            int n = GetMenuItemCount(menu);
            for (int i = 0; i < n; ++i) {
                MENUITEMINFOW mi{sizeof(mi)};
                mi.fMask = MIIM_DATA | MIIM_STATE;
                if (!GetMenuItemInfoW(menu, i, TRUE, &mi))
                    continue;
                auto row = style.find(mi.dwItemData);
                if (row && !row->label.empty() && !(mi.fState & MFS_DISABLED) &&
                    towlower(row->label.front()) == towlower(LOWORD(w))) {
                    if (first < 0)
                        first = i;
                    if (pastCurrent && next < 0)
                        next = i;
                    ++count;
                }
                pastCurrent |= (mi.fState & MFS_HILITE) != 0;
            }
            if (count)
                return MAKELRESULT(next >= 0 ? next : first, count == 1 ? MNC_EXECUTE : MNC_SELECT);
        }
        return DefSubclassProc(h, msg, w, l);
    }
};
} // namespace
UINT show_menu(HWND owner, const std::vector<MenuItem>& items, POINT anchor, UINT alignment) {
    MenuStyle style(owner, anchor);
    auto menu = style.build(items);
    return TrackPopupMenuEx(menu.get(), TPM_RETURNCMD | TPM_NONOTIFY | alignment, anchor.x, anchor.y, owner,
                            nullptr);
}
} // namespace cc

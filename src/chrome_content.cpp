#include "chrome_content.h"
#include "child_process.h"
#include <ole2.h>
#include <UIAutomation.h>
#include <wrl/client.h>
#include <cwchar>

namespace cc {
using Microsoft::WRL::ComPtr;

static bool is_chrome(HWND window) {
    wchar_t windowClass[32]{};
    if (!GetClassNameW(window, windowClass, ARRAYSIZE(windowClass)) ||
        wcscmp(windowClass, L"Chrome_WidgetWin_1") != 0)
        return false;
    DWORD pid{};
    GetWindowThreadProcessId(window, &pid);
    Handle process(OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid));
    wchar_t path[MAX_PATH]{};
    DWORD length = ARRAYSIZE(path);
    if (!process.get() || !QueryFullProcessImageNameW(process.get(), 0, path, &length))
        return false;
    const auto* filename = wcsrchr(path, L'\\');
    return filename && _wcsicmp(filename + 1, L"chrome.exe") == 0;
}

static ComPtr<IUIAutomationElement> find_class(IUIAutomation* automation, IUIAutomationElement* root,
                                               TreeScope scope, const wchar_t* name) {
    VARIANT value{};
    value.vt = VT_BSTR;
    value.bstrVal = SysAllocString(name);
    ComPtr<IUIAutomationCondition> condition;
    if (value.bstrVal)
        automation->CreatePropertyCondition(UIA_ClassNamePropertyId, value, &condition);
    VariantClear(&value);
    ComPtr<IUIAutomationElement> element;
    if (condition)
        root->FindFirst(scope, condition.Get(), &element);
    return element;
}

Box chrome_content_bounds(HWND window) {
    if (!is_chrome(window))
        return {};
    ComPtr<IUIAutomation2> automation;
    if (FAILED(CoCreateInstance(__uuidof(CUIAutomation8), nullptr, CLSCTX_INPROC_SERVER,
                                IID_PPV_ARGS(&automation))))
        return {};
    automation->put_ConnectionTimeout(200);
    automation->put_TransactionTimeout(200);
    ComPtr<IUIAutomationElement> root;
    if (FAILED(automation->ElementFromHandle(window, &root)) || !root)
        return {};
    // Chrome exposes the page host as a pane directly below MultiContentsView.
    auto contents = find_class(automation.Get(), root.Get(), TreeScope_Descendants, L"MultiContentsView");
    if (!contents)
        return {};
    auto pane = find_class(automation.Get(), contents.Get(), TreeScope_Children, L"Chrome_WidgetWin_1");
    RECT bounds{};
    CONTROLTYPEID type{};
    BOOL offscreen = TRUE;
    if (!pane || FAILED(pane->get_CurrentControlType(&type)) || type != UIA_PaneControlTypeId ||
        FAILED(pane->get_CurrentIsOffscreen(&offscreen)) || offscreen ||
        FAILED(pane->get_CurrentBoundingRectangle(&bounds)))
        return {};
    return {bounds.left, bounds.top, bounds.right, bounds.bottom};
}
} // namespace cc

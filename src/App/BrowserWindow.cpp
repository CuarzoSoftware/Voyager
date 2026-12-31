#include <App/BrowserWindow.h>
#include <App/DrawnIcon.h>
#include <App/ErrorPage.h>
#include <App/Capture.h>
#include <App/Library.h>
#include <App/Notifications.h>
#include <CZ/AK/Web/AKWebPlatform.h>
#include <CZ/AK/AKApp.h>
#include <CZ/AK/AKScene.h>
#include <CZ/AK/AKTheme.h>
#include <CZ/AK/Input/AKPointer.h>
#include <CZ/Core/CZKeymap.h>
#include <CZ/Core/CZTime.h>
#include <CZ/Core/Events/CZCloseEvent.h>
#include <CZ/Core/Events/CZKeyboardKeyEvent.h>
#include <CZ/Core/Events/CZPointerButtonEvent.h>
#include <CZ/Core/Events/CZWindowStateEvent.h>
#include <CZ/Marco/MApp.h>
#include <CZ/Marco/MScreen.h>
#include <CZ/Marco/Nodes/MSidebar.h>
#include <CZ/Marco/Roles/MDialog.h>
#include <CZ/Marco/Roles/MHelpTag.h>
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <utility>

using namespace CZ;
using AKWebPlatform::Callback;
using namespace VY;

static constexpr float ToolbarHeight { MSidebar::HeaderHeight }, FindBarHeight { 36.f };
static constexpr size_t MaxClosedTabs { 20 }, MaxHistoryItems { 20 }, MaxMenuItems { 15 };

/// Of the commands with a key the page has its own use for: only the menu bar runs them.
static bool IsEditing(const std::string &id) noexcept
{
    return id == "undo" || id == "redo" || id == "cut" || id == "copy" || id == "paste" || id == "select-all";
}

BrowserWindow::BrowserWindow() noexcept
{
    setTitle("Start Page");
    setColor(CZAdaptiveColor(0)); // Transparent: the sidebar shows the background blur
    layout().setFlexDirection(YGFlexDirectionRow);
    setMinSize(SkISize::Make(575, 320));
    rememberSize();
    setKeyboardFocusable(true);
    setKeepsKeyboardFocus(true);

    m_main.setColor(AKTheme::WindowBackground);
    m_main.layout().setFlex(1.f);
    m_main.layout().setMinWidth(480.f);
    m_main.layout().setHeightPercent(100.f);
    m_main.enableChildrenClipping(false); // The sidebar's shadow is just outside

    m_pages.layout().setPositionType(YGPositionTypeAbsolute);
    m_pages.layout().setPosition(YGEdgeAll, 0.f);

    buildBars();
    buildToolbar();
    buildPanels();
    setSidebarShown(false);
    updateInsets();

    onBeforeClose.subscribe(this, [this](const CZCloseEvent &){ later([this]{ App::Closed(this); }); });
    onStatesChanged.subscribe(this, [this](const CZWindowStateEvent &e){
        if (e.changes.has(CZWinActivated) && activated())
            App::Activated(this);

        // Left by the compositor: the page also leaves it
        if (m_pageFullscreen && !fullscreen())
        {
            setPageFullscreen(false);

            if (m_current && m_current->webView())
                webkit_web_view_evaluate_javascript(m_current->webView(), "document.exitFullscreen()", -1, nullptr, nullptr, nullptr, nullptr, nullptr);
        }
    });

    // The pages of the window in front go with its screen
    onCallbackDone.subscribe(this, [this](UInt32){
        if (!activated())
            return;

        for (MScreen *screen : screens())
            App::SetScreen(*screen);

        AKWebPlatform::FrameDue();
    });

    m_drop.openElsewhere = [this](const std::string &uri, const AKWebView &view){
        const AKWebView *pinned { pinnedAt(uri) };

        if (!pinned || pinned == &view)
            return false;

        later([this, uri]{ showPinned(uri); });
        return true;
    };
    addCommands();
    downloadsChanged();
    Library::Get()->onPinsChanged.subscribe(this, [this]{ later([this]{ syncPins(); }); });
    syncPins();
}

BrowserWindow::~BrowserWindow() noexcept
{
    showDialog(nullptr);
    m_menu.reset();
    m_current = nullptr;

    for (const auto &tab : m_tabs)
        disconnectView(*tab.view);

    m_tabs.clear();
}

/// Opens it as the last one was, and keeps how it's left.
void BrowserWindow::rememberSize() noexcept
{
    const auto resize { [this](const SkISize &size){
        m_normalSize = size;
        layout().setWidth(float(size.width()));
        layout().setHeight(float(size.height()));
    } };

    const auto keep { [this]{
        if (!fullscreen())
            Library::Get()->setWindow({ m_normalSize, maximized() });
    } };

    const Library::Window last { Library::Get()->window() };
    resize({ std::max(last.size.width(), minSize().width()), std::max(last.size.height(), minSize().height()) });

    if (last.maximized)
        setMaximized(true);

    // Neither maximized nor full screen (anymore)
    const auto follow { [this, resize]{
        const SkISize size { suggestedSize() }, bounds { suggestedBounds() };

        // Up to the window. It may have been left in a larger screen
        if (size.isEmpty())
            resize(bounds.isEmpty() ? m_normalSize : SkISize::Make(std::min(m_normalSize.width(), bounds.width()), std::min(m_normalSize.height(), bounds.height())));

        // Next to others or to the edges of the screen, it's the compositor's
        else if (!(states().get() & (CZWinTiledLeft | CZWinTiledRight | CZWinTiledTop | CZWinTiledBottom)))
            m_normalSize = size;
    } };

    onSuggestedSizeChanged.subscribe(this, [this, follow, keep]{
        if (maximized() || fullscreen())
            return;

        follow();
        keep();
    });

    // Also with the size it had: dragged while maximized, it keeps it
    onStatesChanged.subscribe(this, [this, follow, keep](const auto &){
        const bool enlarged { maximized() || fullscreen() };

        if (enlarged == m_wasEnlarged)
            return;

        m_wasEnlarged = enlarged;

        if (!enlarged)
            follow();

        keep();
    });
}

void BrowserWindow::buildBars() noexcept
{
    // Over the page, blurred below them
    m_bars.layout().setPositionType(YGPositionTypeAbsolute);
    m_bars.layout().setPosition(YGEdgeHorizontal, 0.f);
    m_bars.layout().setPosition(YGEdgeTop, 0.f);
    m_bars.addBackgroundEffect(&m_blur);
    m_blur.setBlurRadius(24.f);
    m_blur.setMaterial(CZColorScheme::Light, { 1.8f, { 0.985f, 0.985f, 0.99f, 0.82f } });
    m_blur.setMaterial(CZColorScheme::Dark, { 1.8f, { 0.16f, 0.16f, 0.17f, 0.82f } });

    // Between the toolbar and the tabs
    m_tabBar.setVisible(false);

    m_findBar.layout().setHeight(FindBarHeight);
    m_findBar.layout().setPadding(YGEdgeHorizontal, 12.f);
    m_findBar.layout().setGap(YGGutterColumn, 4.f);
    m_findBar.layout().setFlexShrink(0.f);
    m_findBar.layout().setAlignItems(YGAlignCenter);
    m_findBar.layout().setJustifyContent(YGJustifyFlexEnd);
    m_findBar.setVisible(false);
    m_findField.layout().setWidth(260.f);
    m_findField.onTextChanged.subscribe(this, [this](const std::string &text){ find(text); });
    m_findField.onSubmit.subscribe(this, [this](const std::string &){ command(CZKeymap::ShiftHeld() ? "find-previous" : "find-next"); });
    m_findPrevious.onClick.subscribe(this, [this](const auto &){ command("find-previous"); });
    m_findNext.onClick.subscribe(this, [this](const auto &){ command("find-next"); });
    m_findClose.onClick.subscribe(this, [this](const auto &){ setFinding(false); });

    m_line.setPassive();
    m_line.setColor(AKTheme::Separator);
    m_line.layout().setPositionType(YGPositionTypeAbsolute);
    m_line.layout().setPosition(YGEdgeHorizontal, 0.f);
    m_line.layout().setPosition(YGEdgeBottom, 0.f);
    m_line.layout().setHeight(1.f);
}

void BrowserWindow::buildToolbar() noexcept
{
    for (AKContainer *part : { &m_toolbar, &m_left, &m_right })
    {
        part->userCaps.add(UCWindowMove);
        part->layout().setAlignItems(YGAlignCenter);
        part->layout().setGap(YGGutterColumn, 6.f);
    }

    m_toolbar.layout().setHeight(ToolbarHeight);
    m_toolbar.layout().setFlexShrink(0.f);
    m_toolbar.layout().setPadding(YGEdgeHorizontal, 12.f);
    m_toolbar.layout().setGap(YGGutterColumn, 12.f);

    // Equal, so the address is centered
    for (AKContainer *side : { &m_left, &m_right })
    {
        side->layout().setFlexGrow(1.f);
        side->layout().setFlexShrink(0.f);
        side->layout().setFlexBasis(0.f);
        side->layout().setHeightPercent(100.f);
    }

    m_right.layout().setJustifyContent(YGJustifyFlexEnd);
    m_windowButtonsBox.layout().setMargin(YGEdgeLeft, MSidebar::HeaderPadding - 12.f);
    m_windowButtonsBox.layout().setMargin(YGEdgeRight, 10.f);
    m_back.layout().setMargin(YGEdgeLeft, 6.f);

    m_address.layout().setFlexShrink(1.f);
    m_address.layout().setWidthPercent(44.f);
    m_address.layout().setMinWidth(160.f);
    m_address.onCapture.subscribe(this, [this](const CZPointerButtonEvent &e){ showCaptureMenu(e); });
    m_address.onReload.subscribe(this, [this]{ command(m_current && m_current->loading() ? "stop" : "reload"); });
    m_address.onEditingChanged.subscribe(this, [this](bool editing){
        if (!editing)
            later([this]{
                if (!m_address.editing())
                    m_suggestions.setText("");
            });
    });
    m_address.input.onTextChanged.subscribe(this, [this](const std::string &text){
        // Not for the address of the page, before it's typed
        if (m_address.editing() && m_address.input.editor.hasKeyboardFocus())
        {
            m_suggestions.setText(text);
            placeSuggestions();
        }
    });
    m_address.input.onSubmit.subscribe(this, [this](const std::string &text){
        const std::string chosen { m_suggestions.selected() };
        later([this, target = chosen.empty() ? text : chosen]{ go(target); });
    });
    m_address.input.onCancel.subscribe(this, [this]{ later([this]{
        if (m_suggestions.visible())
            return m_suggestions.setText("");

        if (m_current)
            m_current->setKeyboardFocus(true);
        m_address.finishEditing();
    }); });
    m_address.input.editor.keyFilter = [this](const CZKeyboardKeyEvent &e){
        if (!m_suggestions.visible() || (e.code != KEY_UP && e.code != KEY_DOWN))
            return false;

        m_suggestions.step(e.code == KEY_DOWN ? 1 : -1);
        return true;
    };

    m_showSidebar.onClick.subscribe(this, [this](const auto &){ command("sidebar"); });
    m_hideSidebar.onClick.subscribe(this, [this](const auto &){ command("sidebar"); });
    m_back.onClick.subscribe(this, [this](const auto &){ command("back"); });
    m_back.onHistory.subscribe(this, [this](const CZPointerButtonEvent &e){ showHistory(m_back, e, true); });
    m_forward.onClick.subscribe(this, [this](const auto &){ command("forward"); });
    m_forward.onHistory.subscribe(this, [this](const CZPointerButtonEvent &e){ showHistory(m_forward, e, false); });
    m_downloads.onClick.subscribe(this, [this](const CZPointerButtonEvent &e){
        m_downloadsPopover.update();
        m_downloadsPopover.popup(m_downloads, &e);
    });
    m_share.onClick.subscribe(this, [this](const CZPointerButtonEvent &e){ showShareMenu(e); });
    m_newTab.onClick.subscribe(this, [this](const auto &){ command("new-tab"); });
    m_showOverview.onClick.subscribe(this, [this](const auto &){ command("overview"); });

    MHelpTag::Set(&m_showSidebar, "Show the sidebar", "⌃⇧L");
    MHelpTag::Set(&m_hideSidebar, "Hide the sidebar", "⌃⇧L");
    MHelpTag::Set(&m_back, "Show the previous page", "⌃[");
    MHelpTag::Set(&m_forward, "Show the next page", "⌃]");
    MHelpTag::Set(&m_downloads, "Show downloads", "⌃⌥L");
    MHelpTag::Set(&m_share, "Share this page");
    MHelpTag::Set(&m_newTab, "Open a new tab", "⌃T");
    MHelpTag::Set(&m_showOverview, "Show the tab overview", "⌃⇧O");
}

void BrowserWindow::buildPanels() noexcept
{
    m_hideSidebar.layout().setMargin(YGEdgeLeft, 16.f);
    m_sidebar.header.layout().setAlignItems(YGAlignCenter);
    m_sideList.onTab.subscribe(this, [this](void *tab){ select(static_cast<AKWebView*>(tab)); });
    m_sideList.onCloseTab.subscribe(this, [this](void *tab){ later([this, tab]{ closeTab(static_cast<AKWebView*>(tab)); }); });
    m_sideList.onOpen.subscribe(this, [this](const std::string &uri){ later([this, uri]{ go(uri); }); });
    m_sideList.onContextMenu.subscribe(this, [this](const std::string &uri, bool favorite, const CZPointerButtonEvent &e){ showSiteMenu(uri, favorite, e); });

    m_start.onOpen.subscribe(this, [this](const std::string &uri){ later([this, uri]{ go(uri); }); });
    m_start.onOpenInTab.subscribe(this, [this](const std::string &uri){ later([this, uri]{ newTab(uri, true); }); });
    m_start.onContextMenu.subscribe(this, [this](const std::string &uri, bool favorite, const CZPointerButtonEvent &e){ showSiteMenu(uri, favorite, e); });

    m_overview.onChosen.subscribe(this, [this](void *tab){ later([this, tab]{
        if (tabOf(static_cast<AKWebView*>(tab)) != m_tabs.end())
            select(static_cast<AKWebView*>(tab));
    }); });
    m_overview.onClose.subscribe(this, [this](void *tab){ later([this, tab]{ closeTab(static_cast<AKWebView*>(tab)); }); });

    // With the press, before the field loses the keyboard focus: that hides it
    m_suggestions.onChosen.subscribe(this, [this](const std::string &uri){ later([this, uri]{ go(uri); }); });
    m_address.onLayoutChanged.subscribe(this, [this](const auto &){ placeSuggestions(); });
}

void BrowserWindow::placeSuggestions() noexcept
{
    if (!m_suggestions.visible())
        return;

    const SkIRect field { m_address.worldRect() }, main { m_main.worldRect() };
    m_suggestions.layout().setPosition(YGEdgeLeft, float(field.x() - main.x()));
    m_suggestions.layout().setPosition(YGEdgeTop, float(field.bottom() - main.y() + 4));
    m_suggestions.layout().setWidth(float(field.width()));
}

/// The pages start below the bars, but they're also drawn under them.
void BrowserWindow::updateInsets() noexcept
{
    m_inset = m_pageFullscreen ? 0 : int(ToolbarHeight + (m_tabBar.visible() ? TabButton::Height : 0.f) + (m_findBar.visible() ? FindBarHeight : 0.f));

    for (const auto &tab : m_tabs)
        tab.view->setObscuredInsets(m_inset);

    m_start.setTopInset(float(m_inset));
    m_overview.setTopInset(float(m_inset));
}

void BrowserWindow::setSidebarShown(bool shown) noexcept
{
    m_sidebar.setVisible(shown);
    m_sidebarShadow.setVisible(shown);
    m_windowButtonsBox.setVisible(!shown);
    m_showSidebar.setVisible(!shown);
}

AKWebView *BrowserWindow::pageAt(const SkPoint &pos) const noexcept
{
    SkIRect page { m_pages.worldRect() };
    page.fTop += m_inset;
    return !m_overview.visible() && page.contains(Int32(std::floor(pos.x())), Int32(std::floor(pos.y()))) ? m_current : nullptr;
}

/* ------------------------------------------- Tabs ------------------------------------------- */

AKWebView *BrowserWindow::current() const noexcept { return m_current; }

std::vector<BrowserWindow::Tab>::iterator BrowserWindow::tabOf(AKWebView *view) noexcept
{
    return std::find_if(m_tabs.begin(), m_tabs.end(), [view](const Tab &tab){ return tab.view.get() == view; });
}

BrowserWindow::Tab BrowserWindow::makeTab(AKWebView *related) noexcept
{
    Tab tab { std::make_unique<AKWebView>(&m_pages, related), std::make_unique<TabButton>(&m_tabBar.tabs), nullptr };
    AKWebView &view { *tab.view };
    view.layout().setFlex(1.f);
    view.layout().setWidthPercent(100.f);
    view.setObscuredInsets(m_inset);
    tab.button->onPress.subscribe(this, [this, view = &view]{ select(view); });
    tab.button->onMiddleClick.subscribe(this, [this, view = &view]{ later([this, view]{
        if (const auto it { tabOf(view) }; it != m_tabs.end() && !it->pin)
            closeTab(view);
    }); });
    tab.button->onContextMenu.subscribe(this, [this, view = &view](const CZPointerButtonEvent &e){ showTabMenu(view, e); });
    tab.button->onDrag.subscribe(this, [this, view = &view](float grab){ dragTab(view, grab); });
    tab.button->onDragEnd.subscribe(this, [this, view = &view]{ endTabDrag(view); });
    tab.button->close.onClick.subscribe(this, [this, view = &view](const auto &){ later([this, view]{ closeTab(view); }); });
    return tab;
}

AKWebView &BrowserWindow::newTab(const std::string &uri, bool background, AKWebView *related) noexcept
{
    if (!related && showPinned(uri))
        return *m_current;

    Tab tab { makeTab(related) };
    AKWebView &view { *tab.view };

    // After the page that opened it and the others it opened, or at the end
    auto opener { related ? tabOf(related) : background ? tabOf(m_current) : m_tabs.end() };

    if (opener != m_tabs.end())
    {
        tab.opener = opener->view.get();

        // Not between the pinned ones
        if (opener->pin)
            opener = m_tabs.begin() + std::ptrdiff_t(pinnedCount()) - 1;

        while (opener + 1 != m_tabs.end() && (opener + 1)->opener == tab.opener)
            opener++;

        m_tabs.insert(opener + 1, std::move(tab));
    }
    else
        m_tabs.emplace_back(std::move(tab));

    connectView(view);

    if (!uri.empty())
        view.load(uri);

    if (background && m_current)
    {
        view.setShown(false);
        update();
    }
    else
    {
        select(&view);

        if (uri.empty() && !related)
            focusAddress();
    }

    return view;
}

void BrowserWindow::select(AKWebView *view) noexcept
{
    const bool overview { m_overview.visible() };

    if (view == m_current && !overview)
        return;

    if (m_current && view != m_current)
    {
        setFinding(false);
        takePicture(m_current);
    }

    m_current = view;
    m_logins.close();
    m_overview.setVisible(false);
    m_address.finishEditing();

    for (const auto &tab : m_tabs)
    {
        tab.view->setShown(tab.view.get() == view);
        tab.button->setSelected(tab.view.get() == view);
    }

    if (const auto it { tabOf(view) }; it != m_tabs.end())
        if (const std::string uri { std::exchange(it->waiting, {}) }; !uri.empty())
            view->load(uri);

    view->setKeyboardFocus(true);
    updateAddress();
    update();
}

void BrowserWindow::closeTab(AKWebView *view) noexcept
{
    const auto it { tabOf(view) };

    if (it == m_tabs.end())
        return;

    // Also in the other windows
    if (it->pin)
    {
        m_changingPins = true;
        Library::Get()->removePin(it->pin);
        m_changingPins = false;
    }

    if (m_tabs.size() == 1)
        return App::Closed(this);

    // The last one besides the pinned ones: a new one takes its place. If it was already new, there's nothing left to close
    if (!it->pin && m_tabs.size() - pinnedCount() == 1)
    {
        if (view->uri().empty())
            return view == m_current ? App::Closed(this) : void();

        newTab({}, true);

        if (view == m_current)
        {
            select(m_tabs.back().view.get());
            focusAddress();
        }

        return closeTab(view);
    }

    if (m_pageFullscreen && view == m_current)
        setPageFullscreen(false);

    if (const std::string uri { view->uri() }; !uri.empty())
    {
        m_closed.emplace_back(ClosedTab { uri, { webkit_web_view_get_session_state(view->webView()), webkit_web_view_session_state_unref } });

        if (m_closed.size() > MaxClosedTabs)
            m_closed.erase(m_closed.begin());
    }

    const bool overview { m_overview.visible() };

    if (view == m_current)
    {
        // The next one, or the previous one if it was the last
        const size_t index { size_t(it - m_tabs.begin()) };
        select(m_tabs[index + 1 < m_tabs.size() ? index + 1 : index - 1].view.get());
    }

    m_tabBar.forget(it->button.get());
    disconnectView(*view);
    std::erase_if(m_tabs, [view](const Tab &tab){ return tab.view.get() == view; });
    update();

    if (overview)
        setOverviewShown(true);
}

void BrowserWindow::reopenTab() noexcept
{
    if (m_closed.empty())
        return;

    const ClosedTab closed { std::move(m_closed.back()) };
    m_closed.pop_back();

    if (showPinned(closed.uri))
        return;

    AKWebView &view { newTab(closed.uri) };

    if (!view.webView() || !closed.state)
        return;

    // Going to its page also brings back where it was scrolled to
    webkit_web_view_restore_session_state(view.webView(), closed.state.get());

    if (WebKitBackForwardListItem *item { webkit_back_forward_list_get_current_item(webkit_web_view_get_back_forward_list(view.webView())) })
        webkit_web_view_go_to_back_forward_list_item(view.webView(), item);
}

size_t BrowserWindow::pinnedCount() const noexcept
{
    return size_t(std::count_if(m_tabs.begin(), m_tabs.end(), [](const Tab &tab){ return tab.pin != 0; }));
}

void BrowserWindow::moveTab(size_t from, size_t to) noexcept
{
    const auto begin { m_tabs.begin() };

    if (from < to)
        std::rotate(begin + std::ptrdiff_t(from), begin + std::ptrdiff_t(from) + 1, begin + std::ptrdiff_t(to) + 1);
    else
        std::rotate(begin + std::ptrdiff_t(to), begin + std::ptrdiff_t(from), begin + std::ptrdiff_t(from) + 1);
}

void BrowserWindow::arrangeTabs() noexcept
{
    std::vector<TabButton*> buttons;

    for (const Tab &tab : m_tabs)
        buttons.emplace_back(tab.button.get());

    m_tabBar.arrange(std::move(buttons), float(m_bars.worldRect().width()));
}

AKWebView *BrowserWindow::pinnedAt(const std::string &uri) const noexcept
{
    const Library::Pin *pin { uri.empty() ? nullptr : Library::Get()->pinAt(uri) };

    if (pin)
        for (const Tab &tab : m_tabs)
            if (tab.pin == pin->id)
                return tab.view.get();

    return nullptr;
}

bool BrowserWindow::showTab(WebKitWebView *web, const std::string &origin) noexcept
{
    const auto it { std::find_if(m_tabs.begin(), m_tabs.end(), [&](const Tab &tab){
        return web ? tab.view->webView() == web : !origin.empty() && (tab.uri() + "/").starts_with(origin + "/");
    }) };

    if (it == m_tabs.end())
        return false;

    if (it->view.get() != m_current)
        select(it->view.get());

    return true;
}

bool BrowserWindow::showPinned(const std::string &uri, const AKWebView *from) noexcept
{
    AKWebView *pinned { pinnedAt(uri) };

    if (!pinned || pinned == from)
        return false;

    // The tab made to go there isn't needed anymore, unless it's the only one besides the pinned ones
    AKWebView *left { m_current };
    const auto it { tabOf(left) };
    const bool unused { it != m_tabs.end() && !it->pin && it->uri().empty() && !left->loading() && m_tabs.size() - pinnedCount() > 1 };
    select(pinned);

    if (unused)
        closeTab(left);

    fillTabs();
    return true;
}

/// There's always a tab that isn't pinned: a new one if there are no others.
void BrowserWindow::fillTabs() noexcept
{
    if (m_current && pinnedCount() == m_tabs.size())
        newTab({}, true);
}

/// The pinned ones are before the others.
void BrowserWindow::pinTab(AKWebView *view, bool pin) noexcept
{
    const auto it { tabOf(view) };

    if (it == m_tabs.end() || bool(it->pin) == pin || (pin && it->uri().empty()))
        return;

    // Already pinned: they'd be the same
    if (pin)
        if (AKWebView *pinned { pinnedAt(it->uri()) })
        {
            if (view == m_current)
                select(pinned);

            return closeTab(view);
        }

    const size_t count { pinnedCount() };
    m_changingPins = true;

    if (pin)
        it->pin = Library::Get()->addPin(it->uri(), tabTitle(*it), count);
    else
    {
        Library::Get()->removePin(std::exchange(it->pin, 0));

        if (const std::string uri { std::exchange(it->waiting, {}) }; !uri.empty())
            view->load(uri);
    }

    m_changingPins = false;
    it->button->setPinned(pin);
    moveTab(size_t(it - m_tabs.begin()), pin ? count : count - 1);

    if (pin)
        findMark(view);

    // While it's dragged, once it's dropped
    if (!m_tabBar.dragging())
        fillTabs();

    update();
}

/// The same pinned tabs as the other windows, each with its own page: loaded once it's shown.
void BrowserWindow::syncPins() noexcept
{
    if (m_changingPins)
        return;

    const auto &pins { Library::Get()->pins() };
    std::vector<AKWebView*> gone;

    for (const Tab &tab : m_tabs)
        if (tab.pin && !Library::Get()->pin(tab.pin))
            gone.emplace_back(tab.view.get());

    for (AKWebView *view : gone)
    {
        const auto it { tabOf(view) };
        it->pin = 0;

        // The one being looked at stays, as a tab like the others
        if (view == m_current)
        {
            it->button->setPinned(false);
            moveTab(size_t(it - m_tabs.begin()), pinnedCount());
        }
        else
            closeTab(view);
    }

    for (size_t i = 0; i < pins.size(); i++)
    {
        auto it { std::find_if(m_tabs.begin(), m_tabs.end(), [&](const Tab &tab){ return tab.pin == pins[i].id; }) };

        if (it == m_tabs.end())
        {
            Tab tab { makeTab(nullptr) };
            tab.pin = pins[i].id;
            tab.waiting = pins[i].uri;
            tab.button->setPinned(true);
            tab.view->setShown(false);
            connectView(*tab.view);
            m_tabs.emplace_back(std::move(tab));
            it = m_tabs.end() - 1;
        }

        moveTab(size_t(it - m_tabs.begin()), i);
    }

    update();
}

/// The left end of the bar pins the tab taken there, and out of the pinned ones it's like the others again.
void BrowserWindow::dragTab(AKWebView *view, float grab) noexcept
{
    static constexpr float Pinned { TabButton::PinnedWidth }, Push { 12.f };
    auto it { tabOf(view) };

    if (it == m_tabs.end())
        return;

    const float x { AKApp::Get()->pointer().pos().x() - float(m_tabBar.worldRect().x()) };
    const float end { float(pinnedCount() - (it->pin ? 1 : 0)) * Pinned }; // Of the other pinned ones

    if (it->pin && x > end + 1.5f * Pinned)
        pinTab(view, false);
    const bool pinning { !it->pin && x < end + Pinned && x - grab * m_tabBar.wideWidth() < end - Push };
    m_dropOnPinned = pinning && pinnedAt(it->uri());

    if (pinning && !m_dropOnPinned)
        pinTab(view, true);

    it = tabOf(view);
    const bool pinned { it->pin != 0 };
    const int count { int(pinnedCount()) }, first { pinned ? 0 : count }, last { pinned ? count - 1 : int(m_tabs.size()) - 1 };
    const float width { pinned ? Pinned : m_tabBar.wideWidth() }, start { pinned ? 0.f : float(count) * Pinned };
    const int slot { std::clamp(first + int(std::lround((x - grab * width - start) / width)), first, last) };
    moveTab(size_t(it - m_tabs.begin()), size_t(slot));
    m_tabBar.drag(m_tabs[size_t(slot)].button.get(), x, grab);
    arrangeTabs();
}

void BrowserWindow::endTabDrag(AKWebView *view) noexcept
{
    m_tabBar.drop();

    if (const auto it { tabOf(view) }; it != m_tabs.end())
    {
        if (it->pin)
        {
            m_changingPins = true;
            Library::Get()->movePin(it->pin, size_t(it - m_tabs.begin()));
            m_changingPins = false;
        }
        else if (std::exchange(m_dropOnPinned, false))
            later([this, view]{ pinTab(view, true); });
    }

    fillTabs();
    update();
}

/// Opens a page of another site in a tab after the pinned ones, so they stay in theirs.
void BrowserWindow::leavePinned(const std::string &uri, bool behind) noexcept
{
    AKWebView &page { newTab(uri, true) };

    if (!behind)
        select(&page);
}

/// Gets what the site has for its pinned tab. The page's process draws the shape: here come only its pixels.
void BrowserWindow::findMark(AKWebView *view) noexcept
{
    static constexpr const char *Script { R"JS(
const link = document.querySelector('link[rel~="mask-icon"]');
const theme = document.querySelector('meta[name="theme-color"]');
const canvas = document.createElement('canvas');
canvas.width = canvas.height = 32;
const brush = canvas.getContext('2d', { willReadFrequently: true });
const colorOf = text => {
    if (!text || !CSS.supports('color', text)) return 0;
    brush.clearRect(0, 0, 32, 32);
    brush.fillStyle = text;
    brush.fillRect(0, 0, 1, 1);
    const [r, g, b, a] = brush.getImageData(0, 0, 1, 1).data;
    return a ? r * 65536 + g * 256 + b + 1 : 0;
};
const color = colorOf(link?.getAttribute('color')) || colorOf(theme?.content);
let shape = '';
try {
    if (link?.href) {
        const answer = await fetch(link.href);
        const data = answer.ok ? await answer.blob() : null;
        if (data && data.size < 262144) {
            const address = URL.createObjectURL(new Blob([data], { type: 'image/svg+xml' }));
            const image = new Image(32, 32);
            image.src = address;
            await image.decode();
            brush.clearRect(0, 0, 32, 32);
            brush.drawImage(image, 0, 0, 32, 32);
            URL.revokeObjectURL(address);
            const alpha = brush.getImageData(0, 0, 32, 32).data.filter((_, i) => i % 4 === 3);
            // Not if it's empty, or a whole square
            if (alpha.some(a => a > 128) && alpha.some(a => a < 128))
                shape = btoa(String.fromCharCode(...alpha));
        }
    }
} catch {}
return color + ' ' + shape;
)JS" };

    if (!view->webView() || view->uri().empty())
        return;

    struct Request { std::string uri; };

    webkit_web_view_call_async_javascript_function(view->webView(), Script, -1, nullptr, "voyager", nullptr, nullptr, [](GObject *web, GAsyncResult *result, gpointer data){
        const std::unique_ptr<Request> request { static_cast<Request*>(data) };
        JSCValue *value { webkit_web_view_call_async_javascript_function_finish(WEBKIT_WEB_VIEW(web), result, nullptr) };

        if (!value)
            return;

        char *text { jsc_value_to_string(value) };
        const std::string answer { text ? text : "" };
        g_free(text);
        g_object_unref(value);
        const size_t space { answer.find(' ') };

        if (space == std::string::npos || !Library::Get())
            return;

        const unsigned long number { std::strtoul(answer.c_str(), nullptr, 10) };
        SkColor color { number ? SkColorSetA(SkColor(number - 1), 0xFF) : 0 };
        const auto light { [](SkColor c){ return 0.299f * float(SkColorGetR(c)) + 0.587f * float(SkColorGetG(c)) + 0.114f * float(SkColorGetB(c)); } };

        // It wouldn't be seen over the bar, or its letter over it
        if (color && light(color) > 200.f)
            color = 0;

        std::string alpha;

        if (space + 1 < answer.size())
        {
            gsize size { 0 };
            guchar *bytes { g_base64_decode(answer.c_str() + space + 1, &size) };
            alpha.assign(reinterpret_cast<const char*>(bytes), size);
            g_free(bytes);
        }

        Library::Get()->setMark(request->uri, alpha.size() == size_t(Library::MarkSize * Library::MarkSize) ? alpha : std::string(), color);
    }, new Request { view->uri() });
}

void BrowserWindow::takePicture(AKWebView *view) noexcept
{
    if (view->uri().empty())
        return;

    view->snapshot([this, view](std::shared_ptr<RImage> picture){
        const auto it { tabOf(view) };

        if (!picture || it == m_tabs.end())
            return;

        it->picture = picture;
        m_overview.setPicture(view, picture);
    }, TabOverview::PictureWidth);
}

void BrowserWindow::setOverviewShown(bool shown) noexcept
{
    if (shown && !m_pageFullscreen)
    {
        std::vector<TabOverview::Item> items;

        for (const Tab &tab : m_tabs)
            items.emplace_back(TabOverview::Item { tab.view.get(), tab.uri(), tabTitle(tab), tab.picture, tab.view.get() == m_current });

        setFinding(false);
        m_logins.close();
        m_address.finishEditing();
        setKeyboardFocus(true); // Not the page: Escape leaves the overview
        m_overview.setItems(items);

        // The others don't change much while they aren't shown
        for (const Tab &tab : m_tabs)
            if (tab.view.get() == m_current || !tab.picture)
                takePicture(tab.view.get());
    }

    m_overview.setVisible(shown && !m_pageFullscreen);
    update();
}

static std::string SiteOf(const std::string &uri) noexcept
{
    const std::string host { App::HostOf(uri) };
    return host.empty() ? "This page" : host;
}

/// "example.org" for mail.example.org, "example.co.uk" for www.example.co.uk.
static std::string BaseOf(const std::string &host) noexcept
{
    const size_t last { host.rfind('.') };

    if (last == std::string::npos || last == 0 || std::isdigit(static_cast<unsigned char>(host.back())))
        return host;

    size_t from { host.rfind('.', last - 1) };

    if (from != std::string::npos && from > 0 && host.size() - last == 3 && last - from <= 4)
        from = host.rfind('.', from - 1);

    return from == std::string::npos ? host : host.substr(from + 1);
}

void BrowserWindow::connectView(AKWebView &view) noexcept
{
    view.onTitleChanged.subscribe(this, [this, view = &view]{
        if (const auto tab { tabOf(view) }; tab == m_tabs.end() || !tab->failed)
            Library::Get()->setTitle(view->uri(), view->title());

        update();
    });
    view.onIconChanged.subscribe(this, [view = &view]{
        Library::Get()->setIcon(view->uri(), view->icon());

        // Some are known after the page is loaded
        if (view->webView() && !webkit_web_view_is_loading(view->webView()) && Notifications::MayShow(view->uri().c_str()))
            Notifications::KeepIcon(view->webView());
    });
    view.onLoadingChanged.subscribe(this, [this]{ update(); });
    view.onURIChanged.subscribe(this, [this, view = &view]{
        if (view == m_current)
            updateAddress();
        update();
    });
    view.onMenu.subscribe(this, [this, view = &view](const AKWebMenu &menu){ showPageMenu(*view, menu); });
    view.onFullscreenRequest.subscribe(this, [this, view = &view](bool fullscreen){
        if (view == m_current)
            setPageFullscreen(fullscreen);
    });
    view.onCloseRequest.subscribe(this, [this, view = &view]{
        m_loginSaver.pageClosed(view->webView(), true);
        later([this, view]{ closeTab(view); });
    });
    view.createView = [this](AKWebView &related){ return &newTab({}, false, &related); };

    view.startDrag = [this, view = &view](const AKWebDrag &drag){ return m_drag.start(*view, drag); };
    view.onDragOperationChanged.subscribe(this, [this]{ m_drop.reply(); });

    // The window's shortcuts: it runs them when it gets the key, after the page
    view.keyFilter = [this](const CZKeyboardKeyEvent &e){
        if (m_logins.key(e))
            return true;

        const std::string id { m_commands.match(e) };
        return !id.empty() && !IsEditing(id);
    };

    WebKitWebView *web { view.webView() };

    if (!web)
    {
        later([this]{ tell("WebKit can't be used", "The web engine couldn't be started with this graphics card."); });
        return;
    }

    App::Configure(webkit_web_view_get_settings(web));

    // From the extension, see PasswordMessages.h
    g_signal_connect(web, "user-message-received", Callback(+[](WebKitWebView *web, WebKitUserMessage *message, BrowserWindow *self) -> gboolean {
        if (self->m_loginSaver.messageReceived(web, message))
            return TRUE;

        if (self->m_current && self->m_current->webView() == web && !self->m_overview.visible())
            return self->m_logins.messageReceived(*self->m_current, message, self->m_inset);

        return FALSE;
    }), this);

    // See disconnectView()
    g_signal_connect(web, "load-changed", Callback(+[](WebKitWebView *web, WebKitLoadEvent event, BrowserWindow *self){
        const char *uri { webkit_web_view_get_uri(web) }, *title { webkit_web_view_get_title(web) };

        bool failed { false }; // It isn't the site's page

        for (Tab &tab : self->m_tabs)
            if (tab.view->webView() == web)
            {
                tab.crashed = false;

                if (event == WEBKIT_LOAD_COMMITTED)
                    tab.failed = std::exchange(tab.failing, false);

                if (event == WEBKIT_LOAD_COMMITTED && uri)
                    tab.shown = uri;

                failed = tab.failing || tab.failed;
            }

        // The address may be the same as before
        if (event == WEBKIT_LOAD_COMMITTED)
            self->updateAddress();

        self->m_loginSaver.loadChanged(web, event);

        if (event == WEBKIT_LOAD_COMMITTED)
            self->m_logins.pageChanged(web);

        if (event == WEBKIT_LOAD_COMMITTED && uri && !failed)
            Library::Get()->visited(uri, title ? title : "");

        if (failed)
            return;

        if (event == WEBKIT_LOAD_FINISHED && Notifications::MayShow(uri))
            Notifications::KeepIcon(web);

        if (event == WEBKIT_LOAD_FINISHED)
            DrawnIcon::Find(web);

        if (event == WEBKIT_LOAD_FINISHED)
            for (const Tab &tab : self->m_tabs)
                if (tab.pin && tab.view->webView() == web)
                    self->findMark(tab.view.get());
    }), this);
    g_signal_connect(web, "load-failed", Callback(+[](WebKitWebView *web, WebKitLoadEvent, const char *uri, GError *error, BrowserWindow *self) -> gboolean {
        if (!ErrorPage::Show(web, uri ? uri : "", error))
            return FALSE;

        self->pageFailed(web);
        return TRUE;
    }), this);
    g_signal_connect(web, "load-failed-with-tls-errors", Callback(+[](WebKitWebView *web, const char *uri, GTlsCertificate*, GTlsCertificateFlags errors, BrowserWindow *self) -> gboolean {
        ErrorPage::ShowCertificate(web, uri ? uri : "", errors);
        self->pageFailed(web);
        return TRUE;
    }), this);
    g_signal_connect(web, "notify::is-playing-audio", Callback(+[](GObject*, GParamSpec*, BrowserWindow *self){ self->update(); }), this);
    g_signal_connect(web, "notify::is-muted", Callback(+[](GObject*, GParamSpec*, BrowserWindow *self){ self->update(); }), this);

    Capture::Watch(web, Callback(+[](GObject*, GParamSpec*, BrowserWindow *self){ self->update(); }), this);

    g_signal_connect(web, "script-dialog", Callback(+[](WebKitWebView *web, WebKitScriptDialog *dialog, BrowserWindow *self) -> gboolean {
        const char *uri { webkit_web_view_get_uri(web) };
        self->scriptDialog(dialog, SiteOf(uri ? uri : ""));
        return TRUE;
    }), this);

    g_signal_connect(web, "permission-request", Callback(+[](WebKitWebView *web, WebKitPermissionRequest *request, BrowserWindow *self) -> gboolean {
        if (!WEBKIT_IS_NOTIFICATION_PERMISSION_REQUEST(request) || !Notifications::Get()->answer(request, web))
            self->permission(request, web);

        return TRUE;
    }), this);

    g_signal_connect(web, "query-permission-state", Callback(+[](WebKitWebView*, WebKitPermissionStateQuery *query, BrowserWindow*) -> gboolean {
        return Notifications::Get()->query(query);
    }), this);

    g_signal_connect(web, "show-notification", Callback(+[](WebKitWebView *web, WebKitNotification *notification, BrowserWindow*) -> gboolean {
        return Notifications::Get()->show(notification, web);
    }), this);

    g_signal_connect(web, "run-file-chooser", Callback(+[](WebKitWebView*, WebKitFileChooserRequest *request, BrowserWindow *self) -> gboolean {
        self->chooseFiles(request);
        return TRUE;
    }), this);

    g_signal_connect(web, "decide-policy", Callback(+[](WebKitWebView *web, WebKitPolicyDecision *decision, WebKitPolicyDecisionType type, BrowserWindow *self) -> gboolean {
        if (type == WEBKIT_POLICY_DECISION_TYPE_RESPONSE)
        {
            // What can't be shown is downloaded
            if (webkit_response_policy_decision_is_mime_type_supported(WEBKIT_RESPONSE_POLICY_DECISION(decision)))
                return FALSE;

            webkit_policy_decision_download(decision);
            return TRUE;
        }

        // A link clicked with the middle button or Ctrl: in a tab behind this one
        WebKitNavigationAction *action { webkit_navigation_policy_decision_get_navigation_action(WEBKIT_NAVIGATION_POLICY_DECISION(decision)) };
        const bool link { webkit_navigation_action_get_navigation_type(action) == WEBKIT_NAVIGATION_TYPE_LINK_CLICKED };
        const guint button { webkit_navigation_action_get_mouse_button(action) }, modifiers { webkit_navigation_action_get_modifiers(action) };

        const bool clicked { link && (button != 0 || webkit_navigation_action_is_user_gesture(action)) };
        const std::string to { webkit_uri_request_get_uri(webkit_navigation_action_get_request(action)) };

        // Other pages can't use it
        if (to == ErrorPage::Retry)
        {
            webkit_policy_decision_ignore(decision);

            for (const Tab &tab : self->m_tabs)
                if (tab.failed && tab.view->webView() == web)
                    self->later([self, view = tab.view.get()]{
                        if (self->tabOf(view) != self->m_tabs.end())
                            webkit_web_view_reload(view->webView());
                    });

            return TRUE;
        }

        // To a page that's pinned
        if (const AKWebView *pinned { clicked ? self->pinnedAt(to) : nullptr }; pinned && pinned->webView() != web)
        {
            webkit_policy_decision_ignore(decision);
            self->later([self, to]{ self->showPinned(to); });
            return TRUE;
        }

        if (type != WEBKIT_POLICY_DECISION_TYPE_NAVIGATION_ACTION)
            return FALSE;

        // From a pinned tab, to another site: in a tab of its own, so the pinned one stays in its site
        // (the page's scripts may do the click, then there's no button)
        if (clicked && button <= 1)
            for (const Tab &tab : self->m_tabs)
                if (tab.pin && tab.view->webView() == web)
                {
                    if (App::HostOf(to).empty() || BaseOf(App::HostOf(to)) == BaseOf(App::HostOf(tab.view->uri())))
                        break;

                    webkit_policy_decision_ignore(decision);
                    self->later([self, to, behind = bool(modifiers & WPE_MODIFIER_KEYBOARD_CONTROL)]{ self->leavePinned(to, behind); });
                    return TRUE;
                }

        if (!link || !(button == 2 || (button == 1 && (modifiers & WPE_MODIFIER_KEYBOARD_CONTROL))))
            return FALSE;

        webkit_policy_decision_ignore(decision);
        self->later([self, to]{ self->newTab(to, true); });
        return TRUE;
    }), this);

    g_signal_connect(web, "web-process-terminated", Callback(+[](WebKitWebView *web, WebKitWebProcessTerminationReason, BrowserWindow *self){
        const auto tab { std::find_if(self->m_tabs.begin(), self->m_tabs.end(), [web](const Tab &tab){ return tab.view->webView() == web; }) };

        if (tab == self->m_tabs.end())
            return;

        // Like Safari: it's loaded again, unless it has just happened too
        static constexpr UInt64 Again { 30'000'000 };
        const UInt64 now { CZTime::Us() };
        const bool repeated { tab->crashTime && now - *tab->crashTime < Again };
        tab->crashTime = now;
        tab->crashed = true;
        self->later([self, view = tab->view.get(), repeated]{
            const auto it { self->tabOf(view) };

            if (it == self->m_tabs.end())
                return;

            if (!repeated)
                return webkit_web_view_reload(view->webView());

            self->updateAddress();
            self->update();
            const std::string host { App::HostOf(it->uri()) };
            self->tell(host.empty() ? "A problem repeatedly occurred with a page" : "A problem repeatedly occurred on “" + host + "”", "Reload it to try again.");
        });
    }), this);
}

void BrowserWindow::pageFailed(const WebKitWebView *web) noexcept
{
    for (Tab &tab : m_tabs)
        if (tab.view->webView() == web)
            tab.failing = true;
}

void BrowserWindow::disconnectView(AKWebView &view) noexcept
{
    m_logins.pageChanged(view.webView());
    m_loginSaver.pageClosed(view.webView(), false);

    // Something else may still hold WebKit's view
    if (view.webView())
        g_signal_handlers_disconnect_by_data(view.webView(), this);
}

/* ------------------------------------------ State ------------------------------------------ */

std::string BrowserWindow::tabTitle(const Tab &tab) noexcept
{
    const Library::Pin *pin { tab.waiting.empty() ? nullptr : Library::Get()->pin(tab.pin) };
    const std::string title { pin ? pin->title : tab.view->title() }, uri { tab.uri() };
    return !title.empty() ? title : uri.empty() ? "Start Page" : App::HostOf(uri).empty() ? uri : App::HostOf(uri);
}

void BrowserWindow::update() noexcept
{
    const bool overview { m_overview.visible() };
    const int inset { m_inset };
    m_bars.setVisible(!m_pageFullscreen);
    arrangeTabs();
    m_tabBar.setVisible((m_tabs.size() > 1 || pinnedCount() > 0) && !overview);
    updateInsets();

    if (m_inset != inset && m_suggestions.visible())
        placeSuggestions();

    std::vector<SideList::Tab> tabs;

    for (const auto &tab : m_tabs)
    {
        const std::string title { tabTitle(tab) }, uri { tab.uri() };
        tab.button->setPage(uri, title);
        tabs.emplace_back(SideList::Tab { tab.view.get(), uri, title, tab.view.get() == m_current });

        if (WebKitWebView *web { tab.view->webView() })
        {
            tab.button->setAudible(webkit_web_view_is_playing_audio(web), webkit_web_view_get_is_muted(web));
            tab.button->setCapture(Capture::Of(web));
        }
    }

    m_sideList.setTabs(tabs);
    m_showOverview.setChecked(overview);

    if (!m_current || !m_current->webView())
        return;

    WebKitWebView *web { m_current->webView() };
    const bool loading { m_current->loading() }, blank { m_current->uri().empty() };
    const auto current { tabOf(m_current) };
    setTitle(current == m_tabs.end() ? "" : tabTitle(*current));
    m_start.setVisible(blank && !loading && !overview);
    m_back.setEnabled(webkit_web_view_can_go_back(web));
    m_forward.setEnabled(webkit_web_view_can_go_forward(web));
    m_share.setEnabled(!blank);
    m_address.setCapture(Capture::Of(web));
    m_address.setProgress(loading ? webkit_web_view_get_estimated_load_progress(web) : -1.);
    m_commands.update();
}

void BrowserWindow::updateAddress() noexcept
{
    if (const auto it { tabOf(m_current) }; it != m_tabs.end())
        m_address.setPage(it->uri(), it->failed);
}

void BrowserWindow::go(const std::string &text) noexcept
{
    const std::string uri { App::AddressFor(text) };

    if (uri.empty() || !m_current)
        return;

    m_suggestions.setText("");

    if (showPinned(uri, m_current))
        return;

    m_overview.setVisible(false);
    m_current->setKeyboardFocus(true);
    m_address.finishEditing();
    m_current->load(uri);
    updateAddress();
    update();
}

void BrowserWindow::focusAddress() noexcept { m_address.edit(); }

void BrowserWindow::setPageFullscreen(bool fullscreen) noexcept
{
    if (m_pageFullscreen == fullscreen)
        return;

    m_pageFullscreen = fullscreen;

    // Neither is there when it comes back
    if (fullscreen)
    {
        m_findBar.setVisible(false);
        m_overview.setVisible(false);
        m_sidebarBefore = m_sidebar.visible();
        setSidebarShown(false);
    }
    else
        setSidebarShown(m_sidebarBefore);

    setFullscreen(fullscreen);
    update();
}

void BrowserWindow::zoom(double factor) noexcept
{
    if (!m_current || !m_current->webView())
        return;

    WebKitWebView *web { m_current->webView() };

    // Also what was zoomed by pinching
    if (factor == 0.)
        webkit_web_view_set_magnification(web, 1.);

    webkit_web_view_set_zoom_level(web, factor == 0. ? 1. : std::clamp(webkit_web_view_get_zoom_level(web) * factor, 0.3, 5.));
}

/* ------------------------------------------- Find ------------------------------------------- */

void BrowserWindow::setFinding(bool finding) noexcept
{
    if (finding)
    {
        m_findBar.setVisible(true);
        updateInsets();
        m_findField.editor.setKeyboardFocus(true);
        m_findField.editor.selectAll();
        find(m_findField.text());
        return;
    }

    if (!m_findBar.visible())
        return;

    m_findBar.setVisible(false);
    updateInsets();

    if (m_current && m_current->webView())
    {
        webkit_find_controller_search_finish(webkit_web_view_get_find_controller(m_current->webView()));
        m_current->setKeyboardFocus(true);
    }
}

void BrowserWindow::find(const std::string &text) noexcept
{
    if (!m_current || !m_current->webView())
        return;

    WebKitFindController *controller { webkit_web_view_get_find_controller(m_current->webView()) };

    if (text.empty())
        webkit_find_controller_search_finish(controller);
    else
        webkit_find_controller_search(controller, text.c_str(), WEBKIT_FIND_OPTIONS_CASE_INSENSITIVE | WEBKIT_FIND_OPTIONS_WRAP_AROUND, 1000);
}

/* ------------------------------------------ Menus ------------------------------------------ */

static void Fill(MMenu &menu, const std::vector<AKWebMenuItem> &items, const std::shared_ptr<bool> &chosen) noexcept
{
    for (const AKWebMenuItem &item : items)
    {
        if (item.kind == AKWebMenuItem::Divider)
            menu.addDivider();
        else if (item.kind == AKWebMenuItem::Header)
            menu.addDivider(item.text);
        else if (!item.children.empty())
            Fill(menu.addMenu(item.text, item.enabled), item.children, chosen);
        else
            menu.addAction(item.text, [run = item.run, chosen]{ *chosen = true; if (run) run(); }, item.enabled).setChecked(item.checked);
    }
}

std::vector<AKWebMenuItem> BrowserWindow::pageMenuItems(const AKWebView &view, const AKWebMenu &menu) noexcept
{
    std::vector<AKWebMenuItem> items;

    // Others (e.g. blob:) can only be opened by the page
    const auto canOpen { [&view](const std::string &uri, bool image){
        return uri.starts_with("http://") || uri.starts_with("https://") || (image && uri.starts_with("data:image/")) ||
               (uri.starts_with("file:") && view.uri().starts_with("file:"));
    } };

    // WebKit only has "in New Window", and what a page opens goes to a tab
    const auto addOpen { [&](const AKWebMenuItem &item, const std::string &what, const std::string &uri, bool image){
        AKWebMenuItem tab { item };
        tab.text = "Open " + what + " in New Tab";

        if (!canOpen(uri, image))
            return void(items.emplace_back(std::move(tab)));

        tab.run = [this, uri]{ later([this, uri]{ newTab(uri, true); }); };
        items.emplace_back(std::move(tab));

        AKWebMenuItem window { item };
        window.text = "Open " + what + " in New Window";
        window.run = [uri]{ App::NewWindow(uri); };
        items.emplace_back(std::move(window));
    } };

    std::size_t imageEnd { 0 };

    for (const AKWebMenuItem &item : menu.items)
    {
        switch (item.action)
        {
        case WEBKIT_CONTEXT_MENU_ACTION_OPEN_LINK_IN_NEW_WINDOW:
            addOpen(item, "Link", menu.linkURI, false);
            break;
        case WEBKIT_CONTEXT_MENU_ACTION_OPEN_IMAGE_IN_NEW_WINDOW:
            addOpen(item, "Image", menu.imageURI, true);
            imageEnd = items.size();
            break;
        case WEBKIT_CONTEXT_MENU_ACTION_OPEN_FRAME_IN_NEW_WINDOW:
            addOpen(item, "Frame", {}, false);
            break;
        case WEBKIT_CONTEXT_MENU_ACTION_OPEN_VIDEO_IN_NEW_WINDOW:
            addOpen(item, "Video", {}, false);
            break;
        case WEBKIT_CONTEXT_MENU_ACTION_OPEN_AUDIO_IN_NEW_WINDOW:
            addOpen(item, "Audio", {}, false);
            break;
        case WEBKIT_CONTEXT_MENU_ACTION_DOWNLOAD_IMAGE_TO_DISK:
        case WEBKIT_CONTEXT_MENU_ACTION_COPY_IMAGE_TO_CLIPBOARD:
            items.emplace_back(item);
            imageEnd = items.size();
            break;
        default:
            items.emplace_back(item);
        }
    }

    // WebKit only has it in GTK
    if (imageEnd && !menu.imageURI.empty())
    {
        AKWebMenuItem copy;
        copy.text = "Copy Image Address";
        copy.run = [uri = menu.imageURI]{ App::CopyText(uri); };
        items.insert(items.begin() + std::ptrdiff_t(imageEnd), std::move(copy));
    }

    return items;
}

void BrowserWindow::showPageMenu(AKWebView &view, const AKWebMenu &menu) noexcept
{
    const SkIRect page { view.worldRect() };
    const std::vector<AKWebMenuItem> items { pageMenuItems(view, menu) };

    // After the press that asked for it is handled
    later([this, menu, items, page]{
        m_menu = std::make_unique<MMenu>();
        const auto chosen { std::make_shared<bool>(false) };
        Fill(*m_menu, items, chosen);

        m_menu->onMappedChanged.subscribe(this, [this, chosen, closed = menu.closed]{
            if (m_menu && !m_menu->mapped() && closed)
                later([chosen, closed]{ if (!*chosen) closed(); }); // Once the action, if any, has run
        });

        const float x { float(page.x() + menu.anchor.x()) }, y { float(page.y() + (menu.options ? menu.anchor.bottom() + 2 : menu.anchor.y())) };
        m_menu->popupAt(*this, { x, y }, &AKApp::Get()->latestInput());
    });
}

void BrowserWindow::downloadsChanged() noexcept
{
    m_downloads.setVisible(!App::Downloads().empty());
    m_downloads.setRunning(App::Downloading(), App::DownloadsProgress());

    if (App::Downloads().empty())
        m_downloadsPopover.setMapped(false);
    else if (m_downloadsPopover.mapped())
        m_downloadsPopover.update();
}

void BrowserWindow::showHistory(HistoryButton &button, const CZPointerButtonEvent &e, bool back) noexcept
{
    if (!m_current || !m_current->webView() || !button.enabled())
        return;

    showMenu(e, [this, back](MMenu &menu){
        WebKitWebView *web { m_current->webView() };
        WebKitBackForwardList *history { webkit_web_view_get_back_forward_list(web) };
        GList *items { back ? webkit_back_forward_list_get_back_list_with_limit(history, MaxHistoryItems)
                            : webkit_back_forward_list_get_forward_list_with_limit(history, MaxHistoryItems) };

        for (GList *i = items; i; i = i->next)
        {
            auto *item { WEBKIT_BACK_FORWARD_LIST_ITEM(i->data) };
            const char *title { webkit_back_forward_list_item_get_title(item) }, *uri { webkit_back_forward_list_item_get_uri(item) };
            const std::shared_ptr<WebKitBackForwardListItem> held { WEBKIT_BACK_FORWARD_LIST_ITEM(g_object_ref(item)), g_object_unref };
            menu.addAction(title && *title ? title : uri ? uri : "", [this, held]{
                if (m_current && m_current->webView())
                    webkit_web_view_go_to_back_forward_list_item(m_current->webView(), held.get());
            });
        }

        g_list_free(items);
    });
}

void BrowserWindow::showShareMenu(const CZPointerButtonEvent &e) noexcept
{
    if (!m_current || m_current->uri().empty())
        return;

    showMenu(e, [this, uri = m_current->uri(), title = tabTitle(*tabOf(m_current))](MMenu &menu){
        menu.addAction("Copy Link", [uri]{ App::CopyText(uri); });
        menu.addAction("Email This Page", [uri, title]{
            char *subject { g_uri_escape_string(title.c_str(), nullptr, FALSE) }, *body { g_uri_escape_string(uri.c_str(), nullptr, FALSE) };
            App::OpenPath(std::string("mailto:?subject=") + subject + "&body=" + body);
            g_free(subject);
            g_free(body);
        });
        menu.addDivider();
        menu.addAction("Add Bookmark…", [this]{ addBookmark(); });
    });
}

void BrowserWindow::showTabMenu(AKWebView *view, const CZPointerButtonEvent &e) noexcept
{
    showMenu(e, [this, view](MMenu &menu){
        if (tabOf(view) == m_tabs.end() || !view->webView())
            return;

        const bool pinned { tabOf(view)->pin != 0 };
        const std::string uri { tabOf(view)->uri() };
        const bool muted { bool(webkit_web_view_get_is_muted(view->webView())) };
        menu.addAction(pinned ? "Unpin Tab" : "Pin Tab", [this, view, pinned]{ later([this, view, pinned]{ pinTab(view, !pinned); }); }, !uri.empty());
        menu.addDivider();
        menu.addAction("Close Tab", [this, view]{ later([this, view]{ closeTab(view); }); });
        menu.addAction("Close Other Tabs", [this, view]{ later([this, view]{
            select(view);
            std::vector<AKWebView*> others;

            for (const Tab &tab : m_tabs)
                if (tab.view.get() != view && !tab.pin)
                    others.emplace_back(tab.view.get());

            for (AKWebView *other : others)
                closeTab(other);
        }); }, m_tabs.size() - pinnedCount() > (pinned ? 0 : 1));
        menu.addDivider();
        menu.addAction("Duplicate Tab", [this, uri]{ later([this, uri]{ newTab(uri); }); }, !uri.empty() && !pinnedAt(uri));
        menu.addAction("Move Tab to New Window", [this, view, uri]{ later([this, view, uri]{
            App::NewWindow(uri);
            closeTab(view);
        }); }, m_tabs.size() > 1 && !uri.empty() && !pinned);
        menu.addAction(muted ? "Unmute Tab" : "Mute Tab", [this, view, muted]{
            if (tabOf(view) != m_tabs.end())
                webkit_web_view_set_is_muted(view->webView(), !muted);
        });
        menu.addDivider();
        menu.addAction("Reload Tab", [this, view]{
            if (tabOf(view) != m_tabs.end())
                webkit_web_view_reload(view->webView());
        }, !uri.empty());
        menu.addAction("Show Tab Overview", [this]{ command("overview"); });
    });
}

void BrowserWindow::showCaptureMenu(const CZPointerButtonEvent &e) noexcept
{
    if (!m_current)
        return;

    showMenu(e, [this, view = m_current](MMenu &menu){
        const auto web { [this, view]{ return tabOf(view) == m_tabs.end() ? nullptr : view->webView(); } };
        Capture::Of(web()).fill(menu, web);
    });
}

void BrowserWindow::showSiteMenu(const std::string &uri, bool favorite, const CZPointerButtonEvent &e) noexcept
{
    showMenu(e, [this, uri, favorite](MMenu &menu){
        menu.addAction("Open", [this, uri]{ later([this, uri]{ go(uri); }); });
        menu.addAction("Open in New Tab", [this, uri]{ later([this, uri]{ newTab(uri, true); }); });
        menu.addAction("Open in New Window", [uri]{ App::NewWindow(uri); });
        menu.addDivider();
        menu.addAction("Copy Link", [uri]{ App::CopyText(uri); });
        menu.addDivider();

        if (!favorite)
            return void(menu.addAction("Delete from History", [uri]{ Library::Get()->forget(uri); }));

        menu.addAction("Rename…", [this, uri]{ later([this, uri]{
            for (const Site &site : Library::Get()->bookmarks())
                if (site.uri == uri)
                {
                    prompt("Rename Bookmark", "", "Name", site.title, "Rename", [uri](const std::string &name){ Library::Get()->addBookmark(uri, name); });
                    return;
                }
        }); });
        menu.addAction("Delete", [uri]{ Library::Get()->removeBookmark(uri); });
    });
}

void BrowserWindow::addBookmark() noexcept
{
    if (!m_current || m_current->uri().empty())
        return;

    later([this, uri = m_current->uri(), title = tabTitle(*tabOf(m_current))]{
        prompt("Add Bookmark", "It's added to the favorites of the start page.", "Name", title, "Add", [uri](const std::string &name){
            Library::Get()->addBookmark(uri, name);
        });
    });
}

/* ----------------------------------- Asked for by the page ----------------------------------- */

void BrowserWindow::scriptDialog(WebKitScriptDialog *dialog, const std::string &site) noexcept
{
    // The page waits until the last reference is gone
    const std::shared_ptr<WebKitScriptDialog> held { webkit_script_dialog_ref(dialog), webkit_script_dialog_unref };
    const std::string message { webkit_script_dialog_get_message(dialog) ? webkit_script_dialog_get_message(dialog) : "" };
    const std::string title { site + " says" };

    switch (webkit_script_dialog_get_dialog_type(dialog))
    {
    case WEBKIT_SCRIPT_DIALOG_ALERT:
        later([this, held, title, message]{ ask(title, message, { "OK" }, [held](size_t){ webkit_script_dialog_close(held.get()); }); });
        break;
    case WEBKIT_SCRIPT_DIALOG_CONFIRM:
    case WEBKIT_SCRIPT_DIALOG_BEFORE_UNLOAD_CONFIRM:
    {
        const bool leaving { webkit_script_dialog_get_dialog_type(dialog) == WEBKIT_SCRIPT_DIALOG_BEFORE_UNLOAD_CONFIRM };
        later([this, held, title, message, leaving]{
            ask(leaving ? "Leave this page?" : title, leaving ? "What you typed in it may be lost." : message,
                { "Cancel", leaving ? "Leave" : "OK" }, [held](size_t button){
                webkit_script_dialog_confirm_set_confirmed(held.get(), button == 1);
                webkit_script_dialog_close(held.get());
            });
        });
        break;
    }
    case WEBKIT_SCRIPT_DIALOG_PROMPT:
    {
        const char *text { webkit_script_dialog_prompt_get_default_text(dialog) };
        later([this, held, title, message, text = std::string(text ? text : "")]{
            prompt(title, message, "", text, "OK", [held](const std::string &answer){
                webkit_script_dialog_prompt_set_text(held.get(), answer.c_str());
                webkit_script_dialog_close(held.get());
            });

            // Cancelled: the window keeps the dialog until the next one, and the page would wait. After an answer it does nothing
            this->dialog()->onMappedChanged.subscribe(this, [this, held, d = this->dialog()]{
                if (!d->mapped())
                    later([held]{ webkit_script_dialog_close(held.get()); });
            });
        });
        break;
    }
    }
}

void BrowserWindow::permission(WebKitPermissionRequest *request, WebKitWebView *web) noexcept
{
    const char *address { webkit_web_view_get_uri(web) };
    const std::string uri { address ? address : "" };
    const std::string site { SiteOf(uri) };
    const bool notifications { WEBKIT_IS_NOTIFICATION_PERMISSION_REQUEST(request) != 0 };
    const bool media { WEBKIT_IS_USER_MEDIA_PERMISSION_REQUEST(request) != 0 };
    bool devicesUsed { media }; // Not the screen
    std::string what, more, icon;
    CZAdaptiveColor tile { AKTheme::SystemBlue };

    // The names of its cameras and microphones, to choose one
    if (WEBKIT_IS_DEVICE_INFO_PERMISSION_REQUEST(request))
    {
        if (Capture::Allowed(web))
            webkit_permission_request_allow(request);
        else
            webkit_permission_request_deny(request);

        return;
    }

    if (WEBKIT_IS_GEOLOCATION_PERMISSION_REQUEST(request))
    {
        what = "know your location";
        icon = "location_on";
    }
    else if (notifications)
    {
        what = "send you notifications";
        icon = "notifications";
        tile = AKTheme::SystemRed; // Like in Settings
    }
    else if (media)
    {
        auto *devices { WEBKIT_USER_MEDIA_PERMISSION_REQUEST(request) };
        const bool camera { webkit_user_media_permission_is_for_video_device(devices) != 0 };
        const bool microphone { webkit_user_media_permission_is_for_audio_device(devices) != 0 };

        if (webkit_user_media_permission_is_for_display_device(devices))
        {
            devicesUsed = false;
            what = "share your screen";
            icon = "screen_share";
            more = "What's on it can be seen by the page until you stop sharing it.";
        }
        else
        {
            what = camera && microphone ? "use your camera and microphone" : camera ? "use your camera" : "use your microphone";
            icon = camera ? "videocam" : "mic";
            tile = camera ? AKTheme::SystemGreen : AKTheme::SystemOrange;
        }
    }
    else if (WEBKIT_IS_POINTER_LOCK_PERMISSION_REQUEST(request))
    {
        what = "hide the pointer";
        icon = "mouse";
        tile = AKTheme::SystemGray;
    }
    else
    {
        // Something I don't know how to ask about: no
        webkit_permission_request_deny(request);
        return;
    }

    const std::shared_ptr<WebKitPermissionRequest> held { WEBKIT_PERMISSION_REQUEST(g_object_ref(request)), g_object_unref };

    // Weak: the window keeps the dialog until the next one, and a closed tab must release its camera
    const std::shared_ptr<GWeakRef> page { new GWeakRef, [](GWeakRef *ref){ g_weak_ref_clear(ref); delete ref; } };
    g_weak_ref_init(page.get(), web);

    // Already: it may send the first one as soon as it's allowed
    if (notifications)
        Notifications::KeepIcon(web);

    later([this, held, page, site, what, more, icon, tile, uri, notifications, devicesUsed]{
        ask(site + " wants to " + what, more, { "Don't Allow", "Allow" }, [held, page, uri, notifications, devicesUsed](size_t button){
            // Not asked again, see the settings
            if (notifications && Notifications::Get())
                Notifications::Get()->allow(uri, button == 1);

            if (gpointer web { devicesUsed && button == 1 ? g_weak_ref_get(page.get()) : nullptr })
            {
                Capture::Allow(WEBKIT_WEB_VIEW(web));
                g_object_unref(web);
            }

            if (button == 1)
                webkit_permission_request_allow(held.get());
            else
                webkit_permission_request_deny(held.get());
        });
        dialog()->setIcon(icon, tile);
    });
}

void BrowserWindow::chooseFiles(WebKitFileChooserRequest *request) noexcept
{
    const std::shared_ptr<WebKitFileChooserRequest> held { WEBKIT_FILE_CHOOSER_REQUEST(g_object_ref(request)), g_object_unref };
    MFileChooser::Options options;
    options.title = "Choose a File";
    options.multiple = webkit_file_chooser_request_get_select_multiple(request);

    if (const char * const *types { webkit_file_chooser_request_get_mime_types(request) }; types && *types)
    {
        MFileChooser::Filter filter { "Accepted Files", {}, {} };

        for (; *types; types++)
            filter.mimeTypes.emplace_back(*types);

        options.filters = { filter, { "All Files", { "*" }, {} } };
    }

    const bool shown { m_fileChooser.open(this, options, [held](const std::vector<std::filesystem::path> &files, size_t){
        std::vector<const char*> paths;

        for (const auto &file : files)
            paths.emplace_back(file.c_str());

        paths.emplace_back(nullptr);

        if (files.empty())
            webkit_file_chooser_request_cancel(held.get());
        else
            webkit_file_chooser_request_select_files(held.get(), paths.data());
    }) };

    if (!shown)
        webkit_file_chooser_request_cancel(request);
}

/* ----------------------------------------- Commands ----------------------------------------- */

void BrowserWindow::addCommands() noexcept
{
    const auto web { [this]{ return m_current ? m_current->webView() : nullptr; } };
    const auto edit { [this, web](const char *command){
        // In a text field of the window, or in the page
        if (auto *editor { dynamic_cast<AKCoreTextEditor*>(scene().keyboardFocus()) })
        {
            const CZInputEvent &e { AKApp::Get()->latestInput() };
            const std::string name { command };
            if (name == WEBKIT_EDITING_COMMAND_COPY) editor->copy(e);
            else if (name == WEBKIT_EDITING_COMMAND_CUT) editor->cut(e);
            else if (name == WEBKIT_EDITING_COMMAND_PASTE) editor->paste();
            else if (name == WEBKIT_EDITING_COMMAND_SELECT_ALL) editor->selectAll();
            else if (name == WEBKIT_EDITING_COMMAND_UNDO) editor->undo();
            else if (name == WEBKIT_EDITING_COMMAND_REDO) editor->redo();
        }
        else if (web())
        {
            if (std::string(command) == WEBKIT_EDITING_COMMAND_PASTE)
                AKWebPlatform::FetchClipboard([held = std::shared_ptr<WebKitWebView>(WEBKIT_WEB_VIEW(g_object_ref(web())), g_object_unref), command]{
                    webkit_web_view_execute_editing_command(held.get(), command);
                });
            else
                webkit_web_view_execute_editing_command(web(), command);
        }
    } };

    m_commands.add("new-tab", "New Tab", "⌃T", [this]{
        // The homepage may already have its tab
        const Library::Settings &settings { Library::Get()->settings() };
        newTab(settings.tabsHomepage && !pinnedAt(settings.homepage) ? settings.homepage : std::string());
    });
    m_commands.add("new-window", "New Window", "⌃N", []{ App::NewWindow(); });
    m_commands.add("open-location", "Open Location…", "⌃L", [this]{ focusAddress(); });
    m_commands.add("close-tab", "Close Tab", "⌃W", [this]{ later([this]{
        const auto it { tabOf(m_current) };

        if (it == m_tabs.end() || !it->pin)
            return closeTab(m_current);

        // The pinned ones stay: it goes to the others
        if (const size_t count { pinnedCount() }; count < m_tabs.size())
            select(m_tabs[count].view.get());
    }); });
    m_commands.add("reopen-tab", "Reopen Last Closed Tab", "⌃⇧T", [this]{ later([this]{ reopenTab(); }); }, [this]{ return !m_closed.empty(); });
    m_commands.add("close-window", "Close Window", "⌃⇧W", [this]{ later([this]{ App::Closed(this); }); });

    m_commands.add("undo", "Undo", "⌃Z", [edit]{ edit(WEBKIT_EDITING_COMMAND_UNDO); });
    m_commands.add("redo", "Redo", "⌃⇧Z", [edit]{ edit(WEBKIT_EDITING_COMMAND_REDO); });
    m_commands.add("cut", "Cut", "⌃X", [edit]{ edit(WEBKIT_EDITING_COMMAND_CUT); });
    m_commands.add("copy", "Copy", "⌃C", [edit]{ edit(WEBKIT_EDITING_COMMAND_COPY); });
    m_commands.add("paste", "Paste", "⌃V", [edit]{ edit(WEBKIT_EDITING_COMMAND_PASTE); });
    m_commands.add("select-all", "Select All", "⌃A", [edit]{ edit(WEBKIT_EDITING_COMMAND_SELECT_ALL); });
    m_commands.add("find", "Find…", "⌃F", [this]{ setFinding(true); });
    m_commands.add("find-next", "Find Next", "⌃G", [this, web]{
        if (web() && !m_findField.text().empty())
            webkit_find_controller_search_next(webkit_web_view_get_find_controller(web()));
    });
    m_commands.add("find-previous", "Find Previous", "⌃⇧G", [this, web]{
        if (web() && !m_findField.text().empty())
            webkit_find_controller_search_previous(webkit_web_view_get_find_controller(web()));
    });

    m_commands.add("sidebar", "Show Sidebar", "⌃⇧L", [this]{ setSidebarShown(!m_sidebar.visible()); });
    m_commands.find("sidebar")->dynamicTitle = [this]{ return m_sidebar.visible() ? "Hide Sidebar" : "Show Sidebar"; };
    m_commands.add("overview", "Show Tab Overview", "⌃⇧O", [this]{ later([this]{ setOverviewShown(!m_overview.visible()); }); });
    m_commands.find("overview")->dynamicTitle = [this]{ return m_overview.visible() ? "Exit Tab Overview" : "Show Tab Overview"; };
    m_commands.add("downloads", "Show Downloads", "⌃⌥L", [this]{
        m_downloadsPopover.update();
        m_downloadsPopover.popup(m_downloads, &AKApp::Get()->latestInput());
    }, []{ return !App::Downloads().empty(); });

    m_commands.add("reload", "Reload Page", "⌃R", [web]{ if (web()) webkit_web_view_reload(web()); });
    m_commands.add("stop", "Stop", "", [web]{ if (web()) webkit_web_view_stop_loading(web()); });
    m_commands.add("actual-size", "Actual Size", "⌃0", [this]{ zoom(0.); });
    m_commands.add("zoom-in", "Zoom In", "⌃+", [this]{ zoom(1.1); });
    m_commands.add("zoom-out", "Zoom Out", "⌃−", [this]{ zoom(1. / 1.1); });
    m_commands.add("fullscreen", "Enter Full Screen", "", [this]{ setFullscreen(!fullscreen()); });
    m_commands.find("fullscreen")->dynamicTitle = [this]{ return fullscreen() ? "Exit Full Screen" : "Enter Full Screen"; };

    m_commands.add("back", "Back", "⌃[", [web]{ if (web()) webkit_web_view_go_back(web()); },
                   [web]{ return web() && webkit_web_view_can_go_back(web()); });
    m_commands.add("forward", "Forward", "⌃]", [web]{ if (web()) webkit_web_view_go_forward(web()); },
                   [web]{ return web() && webkit_web_view_can_go_forward(web()); });

    m_commands.add("show-history", "Show All History", "⌃Y", [this]{
        setSidebarShown(true);
        m_sideList.setMode(SideList::History);
    });
    m_commands.add("clear-history", "Clear History…", "", [this]{ later([this]{
        ask("Clear the history?", "The list of the pages you visited is deleted. The cookies and the bookmarks are kept.", { "Cancel", "Clear History" }, [](size_t button){
            if (button == 1)
                Library::Get()->clearHistory();
        });
    }); });
    m_commands.addList("recent", [this]{
        std::vector<MCommands::Item> items;

        for (const Site &site : Library::Get()->recent(MaxMenuItems))
            items.emplace_back(MCommands::Item { site.name(), [this, uri = site.uri]{ later([this, uri]{ go(uri); }); } });

        return items;
    });

    m_commands.add("add-bookmark", "Add Bookmark…", "⌃D", [this]{ addBookmark(); }, [this]{ return m_current && !m_current->uri().empty(); });
    m_commands.add("show-bookmarks", "Show Bookmarks", "⌃⌥B", [this]{
        setSidebarShown(true);
        m_sideList.setMode(SideList::Bookmarks);
    });
    m_commands.addList("bookmarks", [this]{
        std::vector<MCommands::Item> items;

        for (const Site &site : Library::Get()->bookmarks())
            items.emplace_back(MCommands::Item { site.name(), [this, uri = site.uri]{ later([this, uri]{ go(uri); }); } });

        return items;
    });

    // The ninth is the last one, as in Safari
    for (int i = 1; i <= 9; i++)
        m_commands.add("tab-" + std::to_string(i), "Show Tab " + std::to_string(i), "⌃" + std::to_string(i), [this, i]{
            if (i == 9)
                select(m_tabs.back().view.get());
            else if (size_t(i) <= m_tabs.size())
                select(m_tabs[size_t(i) - 1].view.get());
        });

    const auto step { [this](int by){
        const auto it { std::find_if(m_tabs.begin(), m_tabs.end(), [this](const Tab &tab){ return tab.view.get() == m_current; }) };
        const int count { int(m_tabs.size()) }, index { int(it - m_tabs.begin()) };
        if (count > 1)
            select(m_tabs[(index + by + count) % count].view.get());
    } };

    m_commands.add("next-tab", "Show Next Tab", "⌃⇥", [step]{ step(1); }, [this]{ return m_tabs.size() > 1; });
    m_commands.add("previous-tab", "Show Previous Tab", "⌃⇧⇥", [step]{ step(-1); }, [this]{ return m_tabs.size() > 1; });
    m_commands.add("pin-tab", "Pin Tab", "", [this]{ later([this]{
        if (const auto it { tabOf(m_current) }; it != m_tabs.end())
            pinTab(m_current, !it->pin);
    }); }, [this]{ return m_current && !m_current->uri().empty(); });
    m_commands.find("pin-tab")->dynamicTitle = [this]{
        const auto it { tabOf(m_current) };
        return it != m_tabs.end() && it->pin ? "Unpin Tab" : "Pin Tab";
    };
    m_commands.add("settings", "Settings…", "⌃,", []{ App::OpenSettings(); }); // Not in the menus: the bar has it in the app's
    m_commands.add("minimize", "Minimize", "⌃M", [this]{ setMinimized(); });

    m_commands.setMenuBar({
        { "File", { "new-tab", "new-window", "open-location", "reopen-tab", "-", "close-tab", "close-window" } },
        { "Edit", { "undo", "redo", "-", "cut", "copy", "paste", "select-all", "-", "find", "find-next", "find-previous" } },
        { "View", { "sidebar", "overview", "downloads", "-", "reload", "stop", "-", "actual-size", "zoom-in", "zoom-out", "-", "fullscreen" } },
        { "History", { "back", "forward", "-", "show-history", "clear-history", "-", "@recent" } },
        { "Bookmarks", { "add-bookmark", "show-bookmarks", "-", "@bookmarks" } },
        { "Window", { "minimize", "-", "previous-tab", "next-tab", "pin-tab" } } });
}

void BrowserWindow::keyboardKeyEvent(const CZKeyboardKeyEvent &e)
{
    MToplevel::keyboardKeyEvent(e);

    if (!e.isPressed)
        return;

    // The focused text field or page has already handled the ones for editing
    if (const std::string id { m_commands.match(e) }; !id.empty() && !IsEditing(id))
    {
        e.accept();
        return command(id);
    }

    if (e.code != KEY_ESC)
        return;

    // Some compositors leave the keyboard in the window while a popover is open
    if (m_downloadsPopover.mapped())
        m_downloadsPopover.setMapped(false);
    else if (m_overview.visible())
        setOverviewShown(false);
    else if (m_findBar.visible())
        setFinding(false);
}

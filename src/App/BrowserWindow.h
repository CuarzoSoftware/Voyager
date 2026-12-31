#ifndef VY_BROWSERWINDOW_H
#define VY_BROWSERWINDOW_H

#include <App/App.h>
#include <App/DownloadsButton.h>
#include <App/DownloadsPopover.h>
#include <App/HistoryButton.h>
#include <App/LoginPanel.h>
#include <App/LoginSaver.h>
#include <App/PageDrag.h>
#include <App/SidebarButton.h>
#include <App/SideList.h>
#include <App/SmartField.h>
#include <App/StartPage.h>
#include <App/Suggestions.h>
#include <App/TabBar.h>
#include <App/TabOverview.h>
#include <CZ/AK/Web/AKWebView.h>
#include <CZ/AK/Effects/AKBackgroundBlurEffect.h>
#include <CZ/AK/Effects/AKEdgeShadow.h>
#include <CZ/AK/Nodes/AKSearchField.h>
#include <CZ/AK/Nodes/AKSolidColor.h>
#include <CZ/AK/Nodes/AKToolbarButton.h>
#include <CZ/AK/Nodes/AKWindowButtonGroup.h>
#include <CZ/Marco/MCommands.h>
#include <CZ/Marco/MFileChooser.h>
#include <CZ/Marco/Nodes/MSidebar.h>
#include <CZ/Marco/Roles/MMenu.h>
#include <CZ/Marco/Roles/MToplevel.h>
#include <memory>
#include <optional>
#include <string>
#include <vector>

/// A window, with its tabs. Like Safari's: the page goes below the toolbar, which shows it blurred, when it's scrolled.
class VY::BrowserWindow final : public CZ::MToplevel
{
public:
    BrowserWindow() noexcept;
    ~BrowserWindow() noexcept;

    /// Opens a tab. Empty: the start page, with the address field ready to type.
    CZ::AKWebView &newTab(const std::string &uri, bool background = false, CZ::AKWebView *related = nullptr) noexcept;
    CZ::AKWebView *current() const noexcept;
    /// Goes to the pinned tab of an address, so it isn't opened twice.
    /// @param from The tab that would open it, if any: the pinned one itself opens it as usual.
    /// @return false if it isn't pinned.
    bool showPinned(const std::string &uri, const CZ::AKWebView *from = nullptr) noexcept;

    /// Selects the tab of @p web, or one of the site @p origin if it isn't empty.
    /// @return false if it has none.
    bool showTab(WebKitWebView *web, const std::string &origin) noexcept;
    void command(const std::string &id) noexcept { m_commands.run(id); }
    void downloadsChanged() noexcept;

protected:
    void keyboardKeyEvent(const CZ::CZKeyboardKeyEvent &e) override;

private:
    struct Tab
    {
        std::unique_ptr<CZ::AKWebView> view;
        std::unique_ptr<TabButton> button;
        std::shared_ptr<CZ::RImage> picture; // The last one, for the overview
        const CZ::AKWebView *opener { nullptr }; ///< The page it was opened from. Only to compare it
        CZ::UInt64 pin { 0 };                    ///< See Library::Pin. 0: it isn't pinned
        std::string waiting {};                  ///< Pinned and not shown yet: the page to load then
        std::string shown {};                    ///< The last page it showed
        bool crashed { false };                  ///< It stopped working and isn't being loaded again
        std::optional<CZ::UInt64> crashTime {};  ///< The last time, in us
        bool failing { false };                  ///< Its page couldn't be loaded: the next one is the ErrorPage
        bool failed { false };                   ///< It's showing the ErrorPage

        /// The page's, or the one it'll have.
        std::string uri() const noexcept { return !waiting.empty() ? waiting : crashed ? shown : view->uri(); }
    };

    /// To open it again, with its history.
    struct ClosedTab
    {
        std::string uri;
        std::shared_ptr<WebKitWebViewSessionState> state;
    };

    void buildToolbar() noexcept;
    void buildBars() noexcept;
    void buildPanels() noexcept;
    void addCommands() noexcept;
    void connectView(CZ::AKWebView &view) noexcept;
    void disconnectView(CZ::AKWebView &view) noexcept;
    void pageFailed(const WebKitWebView *web) noexcept;
    void select(CZ::AKWebView *view) noexcept;
    void closeTab(CZ::AKWebView *view) noexcept;
    static std::string tabTitle(const Tab &tab) noexcept;
    Tab makeTab(CZ::AKWebView *related) noexcept;
    size_t pinnedCount() const noexcept;
    void moveTab(size_t from, size_t to) noexcept;
    void pinTab(CZ::AKWebView *view, bool pin) noexcept;
    void syncPins() noexcept;
    CZ::AKWebView *pinnedAt(const std::string &uri) const noexcept;
    void fillTabs() noexcept;
    void rememberSize() noexcept;
    void leavePinned(const std::string &uri, bool behind) noexcept;
    void findMark(CZ::AKWebView *view) noexcept;
    void update() noexcept;
    void updateAddress() noexcept;
    void go(const std::string &text) noexcept;
    void focusAddress() noexcept;
    void setPageFullscreen(bool fullscreen) noexcept;
    void setFinding(bool finding) noexcept;
    void find(const std::string &text) noexcept;
    std::vector<CZ::AKWebMenuItem> pageMenuItems(const CZ::AKWebView &view, const CZ::AKWebMenu &menu) noexcept;
    void showPageMenu(CZ::AKWebView &view, const CZ::AKWebMenu &menu) noexcept;
    void showHistory(HistoryButton &button, const CZ::CZPointerButtonEvent &e, bool back) noexcept;
    void showShareMenu(const CZ::CZPointerButtonEvent &e) noexcept;
    void showCaptureMenu(const CZ::CZPointerButtonEvent &e) noexcept;
    void showTabMenu(CZ::AKWebView *view, const CZ::CZPointerButtonEvent &e) noexcept;
    void showSiteMenu(const std::string &uri, bool favorite, const CZ::CZPointerButtonEvent &e) noexcept;
    void addBookmark() noexcept;
    void dragTab(CZ::AKWebView *view, float grab) noexcept;
    void arrangeTabs() noexcept;
    void endTabDrag(CZ::AKWebView *view) noexcept;
    void takePicture(CZ::AKWebView *view) noexcept;
    void reopenTab() noexcept;
    void setSidebarShown(bool shown) noexcept;
    void setOverviewShown(bool shown) noexcept;
    void updateInsets() noexcept;
    void placeSuggestions() noexcept;
    CZ::AKWebView *pageAt(const SkPoint &pos) const noexcept;
    std::vector<Tab>::iterator tabOf(CZ::AKWebView *view) noexcept;
    void zoom(double factor) noexcept;
    void scriptDialog(WebKitScriptDialog *dialog, const std::string &site) noexcept;
    void permission(WebKitPermissionRequest *request, WebKitWebView *web) noexcept;
    void chooseFiles(WebKitFileChooserRequest *request) noexcept;

    CZ::MSidebar m_sidebar { this };
    SidebarButton m_hideSidebar { &m_sidebar.header };
    SideList m_sideList { &m_sidebar.content };

    /* What's over is after what's below */

    CZ::AKSolidColor m_main { CZ::CZAdaptiveColor(0), this };
    CZ::AKContainer m_pages { YGFlexDirectionColumn, true, &m_main }; // The whole area, also below the bars
    StartPage m_start { &m_main };
    TabOverview m_overview { &m_main };

    CZ::AKContainer m_bars { YGFlexDirectionColumn, false, &m_main };
    CZ::AKBackgroundBlurEffect m_blur;
    CZ::AKContainer m_toolbar { YGFlexDirectionRow, false, &m_bars };
    CZ::AKContainer m_left { YGFlexDirectionRow, false, &m_toolbar };
    CZ::AKContainer m_windowButtonsBox { YGFlexDirectionRow, false, &m_left }; // With the sidebar hidden (Marco shows every group)
    CZ::AKWindowButtonGroup m_windowButtons { &m_windowButtonsBox };
    SidebarButton m_showSidebar { &m_left };
    HistoryButton m_back { "chevron_left", &m_left };
    HistoryButton m_forward { "chevron_right", &m_left };
    SmartField m_address { &m_toolbar };
    CZ::AKContainer m_right { YGFlexDirectionRow, false, &m_toolbar };
    DownloadsButton m_downloads { &m_right };
    CZ::AKToolbarButton m_share { "ios_share", &m_right };
    CZ::AKToolbarButton m_newTab { "add", &m_right };
    CZ::AKToolbarButton m_showOverview { "filter_none", &m_right };

    TabBar m_tabBar { &m_bars };

    CZ::AKContainer m_findBar { YGFlexDirectionRow, false, &m_bars };
    CZ::AKSearchField m_findField { "Find on page", &m_findBar };
    CZ::AKToolbarButton m_findPrevious { "expand_less", &m_findBar };
    CZ::AKToolbarButton m_findNext { "expand_more", &m_findBar };
    CZ::AKToolbarButton m_findClose { "close", &m_findBar };

    CZ::AKSolidColor m_line { CZ::CZAdaptiveColor(0), &m_bars };
    Suggestions m_suggestions { &m_main };
    LoginPanel m_logins { &m_main };
    LoginSaver m_loginSaver { *this };
    CZ::AKEdgeShadow m_sidebarShadow { CZ::CZEdgeLeft, &m_main };

    std::vector<Tab> m_tabs;
    CZ::AKWebView *m_current { nullptr };
    CZ::MCommands m_commands { this };
    CZ::MFileChooser m_fileChooser;
    std::unique_ptr<CZ::MMenu> m_menu;
    std::function<void()> m_menuClosed;
    PageDrag m_drag { *this };
    PageDrop m_drop { *this, [this](const SkPoint &pos){ return pageAt(pos); } };
    DownloadsPopover m_downloadsPopover;
    std::vector<ClosedTab> m_closed; // The last one at the end
    int m_inset { 0 };               // Of the pages: the height of the bars
    bool m_changingPins { false };   // This window: it already did what the others have to
    bool m_dropOnPinned { false };   // The tab dragged is of a page already pinned: it joins it once dropped
    bool m_pageFullscreen { false }, m_sidebarBefore { false };
    SkISize m_normalSize; // Neither maximized nor full screen
    bool m_wasEnlarged { false };
};

#endif // VY_BROWSERWINDOW_H

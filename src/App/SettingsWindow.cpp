#include <App/SettingsWindow.h>
#include <App/App.h>
#include <App/BrowserWindow.h>
#include <App/Library.h>
#include <App/Notifications.h>
#include <App/SiteIcon.h>
#include <CZ/AK/AKTheme.h>
#include <CZ/AK/Nodes/AKFontIcon.h>
#include <CZ/AK/Nodes/AKIconButton.h>
#include <CZ/AK/Nodes/AKPressable.h>
#include <CZ/Core/CZKeymap.h>
#include <CZ/Core/CZWeak.h>
#include <CZ/Core/Events/CZCloseEvent.h>
#include <CZ/Core/Events/CZKeyboardKeyEvent.h>
#include <CZ/Marco/Roles/MDialog.h>
#include <filesystem>
#include <linux/input-event-codes.h>

using namespace CZ;
using namespace VY;

using Settings = Library::Settings;

static constexpr float MaxSites { 7.5f }; // Shown without scrolling

/// An icon over its name.
class SettingsWindow::Tab final : public AKPressable
{
public:
    Tab(const std::string &name, const std::string &icon, AKNode *parent) noexcept :
        AKPressable(CZBorderRadius::Make(6), parent), m_icon(icon, 24, this), m_name(name, this)
    {
        layout().setFlexDirection(YGFlexDirectionColumn);
        layout().setAlignItems(YGAlignCenter);
        layout().setJustifyContent(YGJustifyCenter);
        layout().setGap(YGGutterRow, 2.f);
        layout().setPadding(YGEdgeHorizontal, 8.f);
        layout().setMinWidth(64.f);
        layout().setHeight(48.f);
        m_icon.setPassive();
        m_name.setPassive();
        m_name.setFontSize(11.f);
        setSelected(false);
    }

    void setSelected(bool selected) noexcept
    {
        m_selected = selected;
        // Lighter with dark mode: the accent color can't be read there in a small text
        const CZAdaptiveColor color { selected ? CZAdaptiveColor(0xFF007AFF, 0xFF6CB4FF) : CZAdaptiveColor(AKTheme::SecondaryLabel) };
        m_icon.setColor(color);
        m_name.setTextColor(color);
        updateState();
    }

protected:
    void updateState() noexcept override
    {
        setBackgroundColor(m_selected ? CZAdaptiveColor(0x12000000, 0x1AFFFFFF) : pressed() ? CZAdaptiveColor(0x0D000000, 0x12FFFFFF) : CZAdaptiveColor(0));
    }

private:
    AKFontIcon m_icon;
    AKText m_name;
    bool m_selected { false };
};

/// A site, and whether it can send notifications.
class SettingsWindow::SiteRow final : public AKFormRow
{
public:
    SiteRow(AKNode *parent) noexcept : AKFormRow("", parent)
    {
        layout().setHeight(MinHeight);
        layout().setFlexShrink(0.f);
        trailing.layout().setGap(YGGutterColumn, 8.f);
        title.setTruncates(true);

        // Later: the row may be another one's by then, or be destroyed
        m_allowed.onSelected.subscribe(this, [this](size_t index){
            CZTimer::OneShot(0, [origin = m_origin, index](CZTimer*){ Notifications::Get()->allow(origin, index == 0); });
        });
        m_remove.onClick.subscribe(this, [this](const auto&){
            CZTimer::OneShot(0, [origin = m_origin](CZTimer*){ Notifications::Get()->forget(origin); });
        });
    }

    void show(const std::string &origin, bool allowed, bool separated) noexcept
    {
        m_origin = origin;
        m_icon.setURI(origin);
        title.setText(App::HostOf(origin));
        m_allowed.setSelectedIndex(allowed ? 0 : 1);
        separator.setVisible(separated);
    }

private:
    std::string m_origin;
    SiteIcon m_icon { 20, &leading };
    MPopUpButton m_allowed { { "Allow", "Deny" }, &trailing };
    AKIconButton m_remove { "cancel", 18, &trailing };
};

SettingsWindow::SettingsWindow() noexcept : MPanelWindow("Settings")
{
    setClosesOnEscape(true);
    layout().setWidth(Width);
    m_content.layout().setPadding(YGEdgeAll, 20.f);
    m_content.layout().setPadding(YGEdgeTop, 12.f);
    m_content.layout().setGap(YGGutterRow, 16.f);

    for (AKFormRow *row : { &m_homepageRow, &m_passwordsRow, &m_historyRow, &m_cacheRow, &m_dataRow })
        row->trailing.layout().setGap(YGGutterColumn, 8.f);

    for (AKButton *button : { &m_useCurrent, &m_removeAll, &m_forgetNever, &m_clearHistory, &m_clearCache, &m_clearData })
        button->setStyle(AKButton::Style::Secondary);

    /* Tabs */

    m_tabBar.layout().setJustifyContent(YGJustifyCenter);
    m_tabBar.layout().setGap(YGGutterColumn, 6.f);

    for (const auto &[name, icon] : { std::pair("General", "settings"), std::pair("Privacy", "back_hand"), std::pair("Notifications", "notifications") })
    {
        Tab &tab { *m_tabButtons.emplace_back(std::make_unique<Tab>(name, icon, &m_tabBar)) };
        tab.onClick.subscribe(this, [this, index = m_tabButtons.size() - 1](const auto&){
            keepHomepage();
            select(index);
        });
    }

    for (AKContainer &pane : m_panes)
        pane.layout().setGap(YGGutterRow, 16.f);

    m_homepage.layout().setWidth(220.f);
    m_engineRow.setSubtitle("For what’s typed in the address field that isn’t an address.");
    m_trackingRow.setSubtitle("Sites can’t follow you through others with their cookies.");
    m_historyRow.setSubtitle("The pages you visited. The bookmarks are kept.");
    m_cacheRow.setSubtitle("Calculating…");
    m_dataRow.setSubtitle("You’ll be signed out of the sites.");

    std::vector<std::string> names;

    for (const App::SearchEngine &engine : App::SearchEngines())
        names.emplace_back(engine.name);

    m_engine.setItems(names);

    /* General */

    m_windows.onSelected.subscribe(this, [](size_t index){ Library::Get()->edit([index](Settings &s){ s.windowsHomepage = index == 0; }); });
    m_tabs.onSelected.subscribe(this, [](size_t index){ Library::Get()->edit([index](Settings &s){ s.tabsHomepage = index == 0; }); });
    m_homepage.onSubmit.subscribe(this, [this](const std::string&){ keepHomepage(); });
    m_homepage.onCancel.subscribe(this, [this]{ m_homepage.setText(Library::Get()->settings().homepage); });
    m_homepage.editor.onEditingFinished.subscribe(this, [this]{ keepHomepage(); });
    onBeforeClose.subscribe(this, [this](const CZCloseEvent&){ keepHomepage(); });
    m_useCurrent.onClick.subscribe(this, [this](const auto&){
        const BrowserWindow *window { App::Active() };

        if (!window || !window->current() || window->current()->uri().empty())
            return;

        m_homepage.setText(window->current()->uri());
        keepHomepage();
    });
    m_downloads.onSelected.subscribe(this, [this](size_t index){ later([this, index]{ chooseDownloads(index); }); });

    /* Search */

    m_engine.onSelected.subscribe(this, [](size_t index){ Library::Get()->edit([index](Settings &s){ s.searchEngine = App::SearchEngines()[index].id; }); });

    /* Privacy */

    m_tracking.onToggled.subscribe(this, [](bool on){
        Library::Get()->edit([on](Settings &s){ s.preventTracking = on; });
        App::ApplySettings();
    });
    m_savePasswords.onToggled.subscribe(this, [](bool on){ Library::Get()->edit([on](Settings &s){ s.savePasswords = on; }); });
    m_forgetNever.onClick.subscribe(this, [](const auto&){ CZTimer::OneShot(0, [](CZTimer*){ Library::Get()->forgetNeverPasswordSites(); }); });
    Library::Get()->onNeverPasswordSitesChanged.subscribe(this, [this]{ updatePasswords(); });
    m_clearHistory.onClick.subscribe(this, [this](const auto&){
        confirm("Clear the history?", "The list of the pages you visited is deleted. The cookies and the bookmarks are kept.", "Clear History", []{ Library::Get()->clearHistory(); });
    });
    m_clearCache.onClick.subscribe(this, [this](const auto&){
        // Nothing is lost: it's downloaded again
        m_clearCache.setEnabled(false);
        App::ClearData(App::Cache, [weak = CZWeak<SettingsWindow>(this)]{
            if (weak)
            {
                weak->m_clearCache.setEnabled(true);
                weak->updateCache();
            }
        });
    });
    m_clearData.onClick.subscribe(this, [this](const auto&){
        confirm("Remove the cookies and data of all the sites?", "You’ll be signed out of them, and what they keep in this computer is deleted.", "Remove", [this]{
            m_clearData.setEnabled(false);
            App::ClearData(App::SiteData, [weak = CZWeak<SettingsWindow>(this)]{
                if (weak)
                    weak->m_clearData.setEnabled(true);
            });
        });
    });

    /* Notifications */

    m_askRow.setSubtitle("Otherwise they can’t, without telling you.");
    m_ask.onToggled.subscribe(this, [](bool on){ Library::Get()->edit([on](Settings &s){ s.askNotifications = on; }); });
    m_sitesScroll.layout().setWidthPercent(100.f);
    m_sitesList.layout().setWidthPercent(100.f);
    m_sitesList.layout().setFlexShrink(0.f);
    m_noSites.setText("The websites that ask to send you notifications appear here.");
    m_noSites.setFontSize(12.f);
    m_noSites.setTextColor(AKTheme::SecondaryLabel);
    m_noSites.layout().setAlignSelf(YGAlignCenter);
    m_noSites.layout().setMargin(YGEdgeVertical, 22.f);
    m_sitesFooter.layout().setJustifyContent(YGJustifyFlexEnd);
    Library::Get()->onNotificationSitesChanged.subscribe(this, [this]{ updateNotifications(); });
    m_removeAll.onClick.subscribe(this, [this](const auto&){
        confirm("Remove all the websites?", "None of them will send you notifications until you allow it again.", "Remove All", []{ Notifications::Get()->reset(); });
    });

    select(0);
}

SettingsWindow::~SettingsWindow() noexcept { showDialog(nullptr); }

void SettingsWindow::select(size_t tab) noexcept
{
    for (size_t i = 0; i < m_panes.size(); i++)
    {
        m_panes[i].setVisible(i == tab);
        m_tabButtons[i]->setSelected(i == tab);
    }

    if (mapped())
        fit();
}

void SettingsWindow::fit() noexcept
{
    // Without the height of the previous tab, that would be part of it
    setMinSize(SkISize::Make(Int32(Width), 0));
    setMaxSize(SkISize::Make(Int32(Width), 0));
    layout().setHeightAuto();
    const Int32 height { minContentSize().height() };
    layout().setHeight(float(height));
    const SkISize size { SkISize::Make(Int32(Width), height) };
    setMinSize(size);
    setMaxSize(size);
}

void SettingsWindow::open(const std::string &activationToken) noexcept
{
    if (!mapped())
    {
        update();
        fit();
        setKeyboardFocus(true);
        setMapped(true);
    }

    updateCache();
    activate(activationToken);
}

void SettingsWindow::update() noexcept
{
    const Settings &settings { Library::Get()->settings() };
    m_windows.setSelectedIndex(settings.windowsHomepage ? 0 : 1);
    m_tabs.setSelectedIndex(settings.tabsHomepage ? 0 : 1);
    m_homepage.setText(settings.homepage);
    m_engine.setSelectedIndex(size_t(&App::CurrentEngine() - App::SearchEngines().data()));
    m_tracking.setOn(settings.preventTracking);
    m_ask.setOn(settings.askNotifications);
    m_savePasswords.setOn(settings.savePasswords);
    updatePasswords();
    updateNotifications();

    // The usual folder, the one chosen (if it's another one) and to choose it
    std::vector<std::string> folders { "Downloads" };

    if (!settings.downloads.empty())
        folders.emplace_back(std::filesystem::path(settings.downloads).filename());

    folders.emplace_back("Other…");
    m_downloads.setItems(folders, folders.size() - 2);
    m_downloads.startGroup(folders.size() - 1);
}

void SettingsWindow::updatePasswords() noexcept
{
    const size_t never { Library::Get()->neverPasswordSites().size() };
    m_passwordsRow.setSubtitle(!never ? "They’re kept encrypted, in your keyring." : never == 1 ? "Except for 1 website." : "Except for " + std::to_string(never) + " websites.");
    m_forgetNever.setVisible(never > 0);

    if (mapped())
        fit();
}

void SettingsWindow::updateNotifications() noexcept
{
    const auto &sites { Library::Get()->notificationSites() };
    size_t i { 0 };

    while (m_siteRows.size() > sites.size())
        m_siteRows.pop_back();

    for (const auto &[origin, allowed] : sites)
    {
        if (i == m_siteRows.size())
            m_siteRows.emplace_back(std::make_unique<SiteRow>(&m_sitesList));

        m_siteRows[i]->show(origin, allowed, i > 0);
        i++;
    }

    m_sitesScroll.setVisible(!sites.empty());
    m_sitesScroll.layout().setHeight(std::min(float(sites.size()), MaxSites) * AKFormRow::MinHeight);
    m_noSites.setVisible(sites.empty());
    m_removeAll.setEnabled(!sites.empty());

    if (mapped())
        fit();
}

void SettingsWindow::updateCache() noexcept
{
    App::CacheSize([weak = CZWeak<SettingsWindow>(this)](UInt64 bytes){
        if (!weak)
            return;

        char *size { g_format_size(bytes) };
        weak->m_cacheRow.setSubtitle("Parts of the pages kept to load them faster: " + std::string(size) + ".");
        g_free(size);
    });
}

void SettingsWindow::keepHomepage() noexcept
{
    const std::string &homepage { Library::Get()->settings().homepage };

    // Not a search, nor empty
    if (const std::string uri { App::AddressFor(m_homepage.text()) }; !uri.empty() && uri != homepage && App::SearchOf(uri).empty())
        Library::Get()->edit([&uri](Settings &s){ s.homepage = uri; });

    if (m_homepage.text() != homepage)
        m_homepage.setText(homepage);
}

void SettingsWindow::chooseDownloads(size_t index) noexcept
{
    if (index == 0)
        Library::Get()->edit([](Settings &s){ s.downloads.clear(); });
    else if (index + 1 == m_downloads.items().size())
    {
        MFileChooser::Options options;
        options.title = "Choose Where to Save the Downloads";
        options.acceptLabel = "Choose";
        options.directory = true;
        options.folder = App::DownloadsFolder();
        m_fileChooser.open(this, options, [this](const std::vector<std::filesystem::path> &files, size_t){
            if (!files.empty())
                Library::Get()->edit([&files](Settings &s){ s.downloads = files[0]; });
            update();
        });
    }

    update();
}

void SettingsWindow::confirm(const std::string &question, const std::string &message, const std::string &accept, std::function<void()> then) noexcept
{
    later([this, question, message, accept, then = std::move(then)]{
        ask(question, message, { "Cancel", accept }, [then](size_t button){
            if (button == 1)
                then();
        });
    });
}

void SettingsWindow::keyboardKeyEvent(const CZKeyboardKeyEvent &e)
{
    MPanelWindow::keyboardKeyEvent(e);

    if (e.isPressed && e.code == KEY_W && CZKeymap::CtrlHeld())
    {
        keepHomepage();
        setMapped(false);
    }
}

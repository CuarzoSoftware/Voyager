#include <App/SettingsWindow.h>
#include <App/App.h>
#include <App/BrowserWindow.h>
#include <App/Library.h>
#include <App/Notifications.h>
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

SettingsWindow::SettingsWindow() noexcept : MPanelWindow("Settings")
{
    setClosesOnEscape(true);
    layout().setWidth(Width);
    m_content.layout().setPadding(YGEdgeAll, 20.f);
    m_content.layout().setPadding(YGEdgeTop, 12.f);
    m_content.layout().setGap(YGGutterRow, 16.f);

    for (AKFormRow *row : { &m_homepageRow, &m_notificationsRow, &m_historyRow, &m_cacheRow, &m_dataRow })
        row->trailing.layout().setGap(YGGutterColumn, 8.f);

    for (AKButton *button : { &m_useCurrent, &m_resetNotifications, &m_clearHistory, &m_clearCache, &m_clearData })
        button->setStyle(AKButton::Style::Secondary);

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
    Library::Get()->onNotificationSitesChanged.subscribe(this, [this]{ updateNotifications(); });
    m_resetNotifications.onClick.subscribe(this, [this](const auto&){
        confirm("Forget which sites can send notifications?", "They’ll ask you again.", "Reset", []{ Notifications::Get()->reset(); });
    });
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
}

SettingsWindow::~SettingsWindow() noexcept { showDialog(nullptr); }

void SettingsWindow::open(const std::string &activationToken) noexcept
{
    if (!mapped())
    {
        update();

        // Always the size of its content
        layout().setHeight(float(minContentSize().height()));
        const SkISize size { SkISize::Make(Int32(Width), minContentSize().height()) };
        setMinSize(size);
        setMaxSize(size);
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
    updateNotifications();

    // The usual folder, the one chosen (if it's another one) and to choose it
    std::vector<std::string> folders { "Downloads" };

    if (!settings.downloads.empty())
        folders.emplace_back(std::filesystem::path(settings.downloads).filename());

    folders.emplace_back("Other…");
    m_downloads.setItems(folders, folders.size() - 2);
    m_downloads.startGroup(folders.size() - 1);
}

void SettingsWindow::updateNotifications() noexcept
{
    constexpr size_t MaxShown { 2 };
    const auto &sites { Library::Get()->notificationSites() };
    std::string names;
    size_t allowed { 0 };

    for (const auto &[origin, may] : sites)
        if (may && ++allowed <= MaxShown)
            names += (names.empty() ? "" : ", ") + App::HostOf(origin);

    if (allowed > MaxShown)
        names += " and " + std::to_string(allowed - MaxShown) + " more";

    m_notificationsRow.setSubtitle(names.empty() ? "No site can send them." : names + " can send them.");
    m_resetNotifications.setEnabled(!sites.empty());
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

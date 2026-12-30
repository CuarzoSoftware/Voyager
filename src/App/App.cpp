#include <App/App.h>
#include <App/BrowserWindow.h>
#include <App/Library.h>
#include <App/Notifications.h>
#include <App/Push.h>
#include <App/SettingsWindow.h>
#include <CZ/AK/AKApp.h>
#include <CZ/AK/AKClipboard.h>
#include <CZ/AK/Web/AKGLibLoop.h>
#include <CZ/AK/Web/AKWebPlatform.h>
#include <CZ/Heaven/Client/HNClient.h>
#include <CZ/Marco/MApp.h>
#include <CZ/Marco/MScreen.h>
#include <algorithm>
#include <cstring>
#include <filesystem>
#include <memory>

using namespace CZ;
using AKWebPlatform::Callback;
using namespace VY;
namespace fs = std::filesystem;

static std::vector<std::unique_ptr<BrowserWindow>> s_windows;
static std::vector<App::Download> s_downloads;
static WebKitNetworkSession *s_session { nullptr };
static std::unique_ptr<Library> s_library;
static std::unique_ptr<Notifications> s_notifications;
static std::unique_ptr<Push> s_push;
static std::unique_ptr<SettingsWindow> s_settings;

/// Set in the downloads that aren't the user's (see Fetch()).
static constexpr const char *QuietKey { "voyager-quiet" };

/// The ones of Safari. The first one is the default.
static const std::vector<App::SearchEngine> s_engines {
    { "google", "Google", "https://www.google.com/search", "q" },
    { "yahoo", "Yahoo", "https://search.yahoo.com/search", "p" },
    { "bing", "Bing", "https://www.bing.com/search", "q" },
    { "duckduckgo", "DuckDuckGo", "https://duckduckgo.com/", "q" },
    { "ecosia", "Ecosia", "https://www.ecosia.org/search", "q" } };

static void DownloadsChanged() noexcept
{
    for (const auto &window : s_windows)
        window->downloadsChanged();
}

static App::Download *Find(WebKitDownload *handle) noexcept
{
    const auto it { std::find_if(s_downloads.begin(), s_downloads.end(), [handle](const auto &d){ return d.handle == handle; }) };
    return it == s_downloads.end() ? nullptr : &*it;
}

/// "name.ext", "name 2.ext"... The first one that's free.
static fs::path FreePath(const fs::path &folder, std::string name) noexcept
{
    // Suggested by the site: only a name
    std::replace(name.begin(), name.end(), '/', '_');

    while (!name.empty() && name.front() == '.')
        name.erase(0, 1);

    if (name.empty())
        name = "download";

    std::error_code error;
    fs::path path { folder / name };
    const fs::path original { path };

    for (int i = 2; fs::exists(path, error); i++)
        path = folder / (original.stem().string() + " " + std::to_string(i) + original.extension().string());

    return path;
}

static void DownloadStarted(WebKitNetworkSession*, WebKitDownload *download, gpointer) noexcept
{
    if (g_object_get_data(G_OBJECT(download), QuietKey))
        return;

    // The ones that finished before don't count for the progress of these
    if (!App::Downloading())
        for (App::Download &d : s_downloads)
            d.current = false;

    App::Download added;
    added.name = "Download";
    added.handle = download;
    s_downloads.emplace_back(added);

    g_signal_connect(download, "decide-destination", Callback(+[](WebKitDownload *download, const char *suggested, gpointer) -> gboolean {
        const fs::path target { App::DownloadsFolder() };
        std::error_code error;
        fs::create_directories(target, error);
        const fs::path path { FreePath(target, suggested ? suggested : "") };

        if (App::Download *d { Find(download) })
        {
            d->path = path;
            d->name = path.filename();

            if (WebKitURIResponse *response { webkit_download_get_response(download) })
                d->total = webkit_uri_response_get_content_length(response);
        }

        webkit_download_set_destination(download, path.c_str());
        DownloadsChanged();
        return TRUE;
    }), nullptr);

    g_signal_connect(download, "notify::estimated-progress", Callback(+[](WebKitDownload *download, GParamSpec*, gpointer){
        App::Download *d { Find(download) };
        const double progress { webkit_download_get_estimated_progress(download) };

        // Not for each packet
        if (!d || (progress < 1. && progress - d->progress < 0.01))
            return;

        d->progress = progress;
        DownloadsChanged();
    }), nullptr);

    g_signal_connect(download, "failed", Callback(+[](WebKitDownload *download, GError*, gpointer){
        if (App::Download *d { Find(download) })
            d->state = App::Download::Failed;
    }), nullptr);

    // Also after it failed
    g_signal_connect(download, "finished", Callback(+[](WebKitDownload *download, gpointer){
        if (App::Download *d { Find(download) })
        {
            if (d->state == App::Download::Running)
                d->state = App::Download::Done;

            d->handle = nullptr;
        }
        DownloadsChanged();
    }), nullptr);

    DownloadsChanged();
}

/// WebKit loads it in the process of each page: before there's any.
static void LoadExtension() noexcept
{
    std::error_code error;
    fs::path dir { fs::read_symlink("/proc/self/exe", error).parent_path() / "src/Extension" }; // Not installed

    if (!fs::exists(dir / "cz-voyager-extension.so", error))
        dir = EXTENSIONS_PATH;

    if (!fs::exists(dir / "cz-voyager-extension.so", error))
        return g_warning("Voyager's extension isn't installed: logins can't be filled");

    WebKitWebContext *context { webkit_web_context_get_default() };
    webkit_web_context_add_path_to_sandbox(context, dir.c_str(), TRUE);
    webkit_web_context_set_web_process_extensions_directory(context, dir.c_str());
}

void App::Init() noexcept
{
    const fs::path data { fs::path(g_get_user_data_dir()) / "cz-voyager" }, cache { fs::path(g_get_user_cache_dir()) / "cz-voyager" };
    std::error_code error;
    fs::create_directories(data, error);
    s_session = webkit_network_session_new(data.c_str(), cache.c_str());
    webkit_cookie_manager_set_persistent_storage(webkit_network_session_get_cookie_manager(s_session), (data / "cookies.sqlite").c_str(),
                                                 WEBKIT_COOKIE_PERSISTENT_STORAGE_SQLITE);
    g_signal_connect(s_session, "download-started", Callback(DownloadStarted), nullptr);
    webkit_website_data_manager_set_favicons_enabled(webkit_network_session_get_website_data_manager(s_session), TRUE);
    AKWebView::SetSession(s_session);
    s_library = std::make_unique<Library>(data);
    s_notifications = std::make_unique<Notifications>(s_session);
    s_push = std::make_unique<Push>(s_session);
    ApplySettings();
    AKGLibLoop::Get();

    // Until a window is shown in one, so the first page also sees a real one
    if (!MApp::Get()->screens().empty())
        SetScreen(*MApp::Get()->screens().front());

    LoadExtension();

    // Service workers have the settings of the first page made, when it's made. They also run without any
    if (WPEDisplay *display { AKWebPlatform::Display() })
    {
        WebKitSettings *settings { webkit_settings_new() };
        Configure(settings);
        g_object_unref(g_object_new(WEBKIT_TYPE_WEB_VIEW, "display", display, "network-session", s_session, "settings", settings, nullptr));
        g_object_unref(settings);
    }

    s_push->deliver(); // What arrived while it was closed
}

void App::Configure(WebKitSettings *settings) noexcept
{
    webkit_settings_set_enable_developer_extras(settings, TRUE);
    webkit_settings_set_enable_smooth_scrolling(settings, TRUE);
    webkit_settings_set_enable_webrtc(settings, TRUE); // Video calls

    // To test it without the real camera and microphone
    if (std::getenv("CZ_VOYAGER_MOCK_CAPTURE"))
        webkit_settings_set_enable_mock_capture_devices(settings, TRUE);

    if (WebKitFeatureList *features { webkit_settings_get_all_features() })
    {
        // FileSystem: only files private to each site, not the user's. Off in WebKit for Linux, but sites expect it as Safari
        // has it (e.g. file.io can't take the files dropped on it otherwise)
        for (const char *name : { "PushAPI", "FileSystem" })
            if (WebKitFeature *feature { webkit_feature_list_find(features, name) })
                webkit_settings_set_feature_enabled(settings, feature, TRUE);

        webkit_feature_list_unref(features);
    }
}

void App::Unload() noexcept
{
    s_settings.reset();
    s_windows.clear();
    s_notifications.reset();
    s_push.reset();
    s_library.reset();
    AKWebView::SetSession(nullptr);

    if (s_session)
        g_signal_handlers_disconnect_by_func(s_session, reinterpret_cast<gpointer>(DownloadStarted), nullptr);

    g_clear_object(&s_session);
}

BrowserWindow &App::NewWindow(std::string uri) noexcept
{
    if (uri.empty() && s_library->settings().windowsHomepage)
        uri = s_library->settings().homepage;

    auto &window { *s_windows.emplace_back(std::make_unique<BrowserWindow>()) };
    window.newTab(uri);
    window.setMapped(true);
    return window;
}

void App::Activated(BrowserWindow *window) noexcept
{
    const auto it { std::find_if(s_windows.begin(), s_windows.end(), [window](const auto &w){ return w.get() == window; }) };

    if (it != s_windows.end())
        std::rotate(it, it + 1, s_windows.end());
}

void App::ShowPage(WebKitWebView *web, const std::string &origin, const std::string &activationToken) noexcept
{
    // The last windows used first
    for (const bool exact : { true, false })
        for (auto it = s_windows.rbegin(); it != s_windows.rend(); it++)
            if ((*it)->showTab(exact ? web : nullptr, exact ? "" : origin))
                return void((*it)->activate(activationToken));
}

void App::Closed(BrowserWindow *window) noexcept
{
    std::erase_if(s_windows, [window](const auto &w){ return w.get() == window; });

    if (s_windows.empty())
        MApp::Get()->exit();
}

BrowserWindow *App::Active() noexcept
{
    for (const auto &window : s_windows)
        if (window->activated())
            return window.get();

    return s_windows.empty() ? nullptr : s_windows.back().get();
}

void App::InitMenuBar() noexcept
{
    MApp::Get()->setAbout(MAboutWindow::Info {
        .name = "Voyager",
        .version = APP_VERSION,
        .description = "Browse the web with WebKit, drawn by Kay.",
        .details = {
            { "Developer", "Eduardo Hopperdietzel" },
            { "License", "GNU LGPL 2.1" },
            { "Part of", "Cuarzo Desktop", "https://github.com/CuarzoSoftware/Cuarzo" } },
        .copyright = "Copyright © 2026 Eduardo Hopperdietzel",
        .icon = "org.cuarzo.Voyager" });

    // The bar's own "Settings…" item, in the menu with the app's name ("About" is MApp's)
    if (auto heaven { MApp::Get()->heaven() })
        heaven->onSettings.subscribe(MApp::Get().get(), [heaven = heaven.get()]{ OpenSettings(heaven->activationToken()); }); // Not its owner: the listener would outlive it
}

void App::SetScreen(const MScreen &screen) noexcept
{
    const auto &props { screen.props() };

    for (const auto &mode : props.modes)
        if (mode.isCurrent)
            AKWebPlatform::SetRefreshRate(mode.refresh);

    const SkIPoint pos { props.logicalPos.value_or(props.pos) };
    const SkISize size { screen.logicalSize() };
    AKWebPlatform::SetScreen(SkIRect::MakeXYWH(pos.x(), pos.y(), size.width(), size.height()), props.physicalSize, props.scale);
}

void App::ApplySettings() noexcept { webkit_network_session_set_itp_enabled(s_session, s_library->settings().preventTracking); }

std::string App::DownloadsFolder() noexcept
{
    if (Library::Get() && !Library::Get()->settings().downloads.empty())
        return Library::Get()->settings().downloads;

    const char *folder { g_get_user_special_dir(G_USER_DIRECTORY_DOWNLOAD) };
    return folder ? folder : g_get_home_dir();
}

void App::ClearData(Data data, std::function<void()> done) noexcept
{
    // The service workers that get them are deleted too
    if (data == SiteData)
        s_push->forget({});

    const int types { data == Cache ? WEBKIT_WEBSITE_DATA_MEMORY_CACHE | WEBKIT_WEBSITE_DATA_DISK_CACHE :
                                      WEBKIT_WEBSITE_DATA_ALL & ~(WEBKIT_WEBSITE_DATA_MEMORY_CACHE | WEBKIT_WEBSITE_DATA_DISK_CACHE) };
    webkit_website_data_manager_clear(webkit_network_session_get_website_data_manager(s_session), WebKitWebsiteDataTypes(types), 0, nullptr,
        [](GObject *manager, GAsyncResult *result, gpointer data){
            const std::unique_ptr<std::function<void()>> done { static_cast<std::function<void()>*>(data) };
            webkit_website_data_manager_clear_finish(WEBKIT_WEBSITE_DATA_MANAGER(manager), result, nullptr);
            (*done)();
        }, new std::function<void()>(std::move(done)));
}

void App::CacheSize(std::function<void(UInt64)> done) noexcept
{
    webkit_website_data_manager_fetch(webkit_network_session_get_website_data_manager(s_session), WEBKIT_WEBSITE_DATA_DISK_CACHE, nullptr,
        [](GObject *manager, GAsyncResult *result, gpointer data){
            const std::unique_ptr<std::function<void(UInt64)>> done { static_cast<std::function<void(UInt64)>*>(data) };
            GList *sites { webkit_website_data_manager_fetch_finish(WEBKIT_WEBSITE_DATA_MANAGER(manager), result, nullptr) };
            UInt64 size { 0 };

            for (GList *site = sites; site; site = site->next)
                size += webkit_website_data_get_size(static_cast<WebKitWebsiteData*>(site->data), WEBKIT_WEBSITE_DATA_DISK_CACHE);

            g_list_free_full(sites, [](gpointer site){ webkit_website_data_unref(static_cast<WebKitWebsiteData*>(site)); });
            (*done)(size);
        }, new std::function<void(UInt64)>(std::move(done)));
}

void App::OpenSettings(const std::string &activationToken) noexcept
{
    if (!s_settings)
        s_settings = std::make_unique<SettingsWindow>();

    s_settings->open(activationToken);
}

const std::vector<App::SearchEngine> &App::SearchEngines() noexcept { return s_engines; }

const App::SearchEngine &App::CurrentEngine() noexcept
{
    const auto it { std::find_if(s_engines.begin(), s_engines.end(), [](const SearchEngine &engine){ return engine.id == Library::Get()->settings().searchEngine; }) };
    return it == s_engines.end() ? s_engines.front() : *it;
}

const std::vector<App::Download> &App::Downloads() noexcept { return s_downloads; }

bool App::Downloading() noexcept
{
    return std::any_of(s_downloads.begin(), s_downloads.end(), [](const Download &d){ return d.state == Download::Running; });
}

std::optional<double> App::DownloadsProgress() noexcept
{
    double done { 0. }, total { 0. };
    bool known { false };

    for (const Download &d : s_downloads)
        if (d.current && d.state != Download::Failed && d.total > 0)
        {
            known |= d.state == Download::Running;
            done += d.progress * double(d.total);
            total += double(d.total);
        }

    return known ? std::optional(done / total) : std::nullopt;
}

void App::CancelDownload(const std::string &path) noexcept
{
    for (const auto &d : s_downloads)
        if (d.path == path && d.handle)
            return webkit_download_cancel(static_cast<WebKitDownload*>(d.handle));
}

void App::ClearDownloads() noexcept
{
    std::erase_if(s_downloads, [](const auto &d){ return !d.handle; });
    DownloadsChanged();
}

std::string App::AddressFor(const std::string &typed) noexcept
{
    const size_t first { typed.find_first_not_of(" \t\r\n") };

    if (first == std::string::npos)
        return {};

    std::string text { typed.substr(first, typed.find_last_not_of(" \t\r\n") - first + 1) };
    const bool spaces { text.find_first_of(" \t") != std::string::npos };

    // "? something" is always a search
    if (text.starts_with("? "))
        text.erase(0, 2);
    else if (!spaces)
    {
        // Has a scheme. Not "localhost:8080", which is a host and a port
        if (text.find("://") != std::string::npos || text.starts_with("about:") || text.starts_with("data:"))
            return text;

        if (text.front() == '/')
            return "file://" + text;

        const std::string host { text.substr(0, text.find_first_of("/?#")) };
        const std::string name { host.substr(0, host.find(':')) };

        if (name == "localhost" || name == "127.0.0.1" || name == "[")
            return "http://" + text;

        const size_t dot { name.rfind('.') };

        if (dot != std::string::npos && dot != 0 && dot + 1 < name.size())
            return "https://" + text;
    }

    char *escaped { g_uri_escape_string(text.c_str(), nullptr, FALSE) };
    const SearchEngine &engine { CurrentEngine() };
    const std::string search { engine.address + "?" + engine.parameter + "=" + escaped };
    g_free(escaped);
    return search;
}

void App::OpenPath(const std::string &path) noexcept
{
    const char *argv[] { "xdg-open", path.c_str(), nullptr };
    g_spawn_async(nullptr, const_cast<char**>(argv), nullptr, G_SPAWN_SEARCH_PATH, nullptr, nullptr, nullptr, nullptr);
}

void App::OpenDownload(const std::string &path) noexcept { OpenPath(path); }

void App::ShowDownload(const std::string &path) noexcept
{
    // Asks the file manager to select it
    GDBusConnection *bus { g_bus_get_sync(G_BUS_TYPE_SESSION, nullptr, nullptr) };
    char *uri { g_filename_to_uri(path.c_str(), nullptr, nullptr) };

    if (bus && uri)
    {
        const char *uris[] { uri, nullptr };
        g_dbus_connection_call(bus, "org.freedesktop.FileManager1", "/org/freedesktop/FileManager1", "org.freedesktop.FileManager1", "ShowItems",
                               g_variant_new("(^ass)", uris, ""), nullptr, G_DBUS_CALL_FLAGS_NONE, -1, nullptr, [](GObject *bus, GAsyncResult *result, gpointer data){
            const std::unique_ptr<std::string> folder { static_cast<std::string*>(data) };
            GVariant *reply { g_dbus_connection_call_finish(G_DBUS_CONNECTION(bus), result, nullptr) };

            if (reply)
                g_variant_unref(reply);
            else
                App::OpenPath(*folder);
        }, new std::string(fs::path(path).parent_path().string()));
    }
    else
        OpenPath(fs::path(path).parent_path());

    g_free(uri);
    g_clear_object(&bus);
}

void App::Fetch(WebKitWebView *web, const std::string &uri, std::function<void(const std::string&)> done) noexcept
{
    struct Request
    {
        std::string path;
        std::function<void(const std::string&)> done;
        bool failed { false };
    };

    // A folder of its own: WebKit makes the file
    char *folder { g_dir_make_tmp("cz-voyager-XXXXXX", nullptr) };
    WebKitDownload *download { folder ? webkit_web_view_download_uri(web, uri.c_str()) : nullptr };

    if (!download)
    {
        g_free(folder);
        return done({});
    }

    auto *request { new Request { std::string(folder) + "/file", std::move(done) } };
    g_free(folder);
    g_object_set_data(G_OBJECT(download), QuietKey, GINT_TO_POINTER(1));

    g_signal_connect(download, "decide-destination", Callback(+[](WebKitDownload *download, const char*, Request *request) -> gboolean {
        webkit_download_set_destination(download, request->path.c_str());
        return TRUE;
    }), request);
    g_signal_connect(download, "failed", Callback(+[](WebKitDownload*, GError*, Request *request){ request->failed = true; }), request);
    g_signal_connect(download, "finished", Callback(+[](WebKitDownload *download, Request *request){
        const std::unique_ptr<Request> owned { request };
        WebKitURIResponse *response { webkit_download_get_response(download) };
        const guint status { response ? webkit_uri_response_get_status_code(response) : 0 };
        g_signal_handlers_disconnect_by_data(download, request);

        // An error page isn't what was asked for
        if (request->failed || status >= 400)
        {
            std::error_code error;
            fs::remove_all(fs::path(request->path).parent_path(), error);
            request->path.clear();
        }

        request->done(request->path);
        g_object_unref(download);
    }), request);
}

WebKitFaviconDatabase *App::Icons() noexcept
{
    return s_session ? webkit_website_data_manager_get_favicon_database(webkit_network_session_get_website_data_manager(s_session)) : nullptr;
}

std::string App::HostOf(const std::string &uri) noexcept
{
    std::string host;

    if (GUri *parsed { g_uri_parse(uri.c_str(), GUriFlags(G_URI_FLAGS_PARSE_RELAXED | G_URI_FLAGS_NON_DNS), nullptr) })
    {
        host = g_uri_get_host(parsed) ? g_uri_get_host(parsed) : "";
        g_uri_unref(parsed);
    }

    return host.starts_with("www.") ? host.substr(4) : host;
}

std::string App::SearchOf(const std::string &uri) noexcept
{
    const size_t question { uri.find('?') };

    if (question == std::string::npos)
        return {};

    // Of any of them: there may be pages from before it was changed
    const auto engine { std::find_if(s_engines.begin(), s_engines.end(), [&](const SearchEngine &e){ return uri.compare(0, question, e.address) == 0; }) };

    if (engine == s_engines.end())
        return {};

    const std::string query { uri.substr(question + 1, uri.find('#', question) - question - 1) };
    const std::string name { engine->parameter + "=" };

    // They add others, also before it
    for (size_t at = 0; at < query.size();)
    {
        const size_t end { std::min(query.find('&', at), query.size()) };

        if (query.compare(at, name.size(), name) == 0)
        {
            std::string value { query.substr(at + name.size(), end - at - name.size()) };
            std::replace(value.begin(), value.end(), '+', ' ');
            char *text { g_uri_unescape_string(value.c_str(), nullptr) };
            const std::string result { text ? text : "" };
            g_free(text);
            return result;
        }

        at = end + 1;
    }

    return {};
}

void App::CopyText(const std::string &text) noexcept
{
    if (auto clipboard { AKApp::Get()->clipboard() })
        clipboard->setText(text, AKApp::Get()->latestInput());
}

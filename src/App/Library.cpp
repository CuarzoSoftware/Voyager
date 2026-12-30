#include <App/Library.h>
#include <App/App.h>
#include <CZ/Ream/RImage.h>
#include <CZ/skia/core/SkStream.h>
#include <CZ/skia/encode/SkPngEncoder.h>
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <ctime>
#include <drm_fourcc.h>
#include <fstream>
#include <iterator>

using namespace CZ;
using namespace VY;
namespace fs = std::filesystem;

static constexpr size_t MaxHistory { 5000 };
static constexpr UInt32 SaveDelayMs { 2000 };
static constexpr Int64 Day { 24 * 60 * 60 };

static Library *s_library { nullptr };

Library *Library::Get() noexcept { return s_library; }

/// Not the pages that are only of this computer or of a moment.
static bool IsKept(const std::string &uri) noexcept
{
    return uri.starts_with("http://") || uri.starts_with("https://");
}

/* A line for each page: time, visits, address and title, separated by tabs */

static std::vector<Site> Load(const fs::path &file) noexcept
{
    std::vector<Site> sites;
    std::ifstream in { file };

    for (std::string line; std::getline(in, line);)
    {
        const size_t a { line.find('\t') }, b { a == std::string::npos ? a : line.find('\t', a + 1) }, c { b == std::string::npos ? b : line.find('\t', b + 1) };

        if (c == std::string::npos)
            continue;

        Site site;
        site.time = std::atoll(line.c_str());
        site.visits = UInt32(std::atol(line.c_str() + a + 1));
        site.uri = line.substr(b + 1, c - b - 1);
        site.title = line.substr(c + 1);

        if (!site.uri.empty())
            sites.emplace_back(std::move(site));
    }

    return sites;
}

static void Write(const fs::path &file, const std::vector<const Site*> &sites) noexcept
{
    const fs::path temporary { file.string() + ".new" };

    {
        std::ofstream out { temporary };

        for (const Site *site : sites)
            out << site->time << '\t' << site->visits << '\t' << site->uri << '\t' << site->title << '\n';

        if (!out.flush())
            return;
    }

    std::error_code error;
    fs::permissions(temporary, fs::perms::owner_read | fs::perms::owner_write, error);
    fs::rename(temporary, file, error);
}

static std::string OneLine(std::string text) noexcept
{
    std::replace_if(text.begin(), text.end(), [](char c){ return c == '\n' || c == '\r' || c == '\t'; }, ' ');
    return text;
}

static std::shared_ptr<RImage> ShapeOf(const std::string &alpha) noexcept
{
    constexpr int Size { Library::MarkSize };

    if (alpha.size() != size_t(Size * Size))
        return nullptr;

    std::vector<UInt32> pixels(alpha.size());

    for (size_t i = 0; i < alpha.size(); i++)
        pixels[i] = UInt32(UInt8(alpha[i])) * 0x01010101u; // Premultiplied white

    const RPixelBufferInfo info { { Size, Size }, UInt32(Size * 4), DRM_FORMAT_ARGB8888, reinterpret_cast<UInt8*>(pixels.data()), kPremul_SkAlphaType };
    return RImage::MakeFromPixels(info, { DRM_FORMAT_ARGB8888, { DRM_FORMAT_MOD_LINEAR } });
}

/* In "marks", a file for each site: the color (in hexadecimal), a line break and the shape. So they're known before the pages are loaded */

static fs::path MarkFile(const fs::path &dir, std::string host) noexcept
{
    std::replace(host.begin(), host.end(), '/', '_');
    return dir / "marks" / ("_" + host);
}

static fs::path DrawnIconFile(const fs::path &dir, std::string host) noexcept
{
    std::replace(host.begin(), host.end(), '/', '_');
    return dir / "drawn-icons" / ("_" + host + ".png");
}

Library::Library(const fs::path &dir) noexcept : m_dir(dir), m_bookmarks(Load(dir / "bookmarks"))
{
    s_library = this;

    for (auto &site : Load(dir / "history"))
        m_history[site.uri] = std::move(site);

    for (auto &site : Load(dir / "pinned"))
        if (!pinAt(site.uri))
            m_pins.emplace_back(Pin { ++m_lastPin, std::move(site.uri), std::move(site.title) });

    // A name and a value in each line
    if (std::ifstream in { dir / "settings" }; in)
        for (std::string line; std::getline(in, line);)
        {
            const size_t space { std::min(line.find(' '), line.size()) };
            const std::string name { line.substr(0, space) }, value { line.substr(std::min(space + 1, line.size())) };

            if (name == "search-engine") m_settings.searchEngine = value;
            else if (name == "homepage" && !value.empty()) m_settings.homepage = value;
            else if (name == "downloads") m_settings.downloads = value;
            else if (name == "windows-homepage") m_settings.windowsHomepage = value == "1";
            else if (name == "tabs-homepage") m_settings.tabsHomepage = value == "1";
            else if (name == "prevent-tracking") m_settings.preventTracking = value == "1";
            else if (name == "save-passwords") m_settings.savePasswords = value == "1";
            else if (name == "ask-notifications") m_settings.askNotifications = value == "1";
        }

    if (std::ifstream in { dir / "notifications" }; in)
        for (auto [allowed, origin] = std::pair<bool, std::string>(); in >> allowed >> origin;)
            m_notificationSites[origin] = allowed;

    if (std::ifstream in { dir / "never-passwords" }; in)
        for (std::string origin; in >> origin;)
            m_neverPasswordSites.emplace(origin);

    if (std::ifstream in { dir / "window" }; in)
        if (Window window; in >> window.size.fWidth >> window.size.fHeight >> window.maximized && !window.size.isEmpty())
            m_window = window;

    for (const Pin &pin : m_pins)
    {
        const std::string host { App::HostOf(pin.uri) };
        std::ifstream in { MarkFile(dir, host), std::ios::binary };

        if (std::string line; !host.empty() && std::getline(in, line))
            m_marks[host] = { ShapeOf(std::string(std::istreambuf_iterator<char>(in), {})), SkColor(std::strtoul(line.c_str(), nullptr, 16)) };
    }

    m_saveTimer.setCallback([this](CZTimer*){ save(); });
}

Library::~Library() noexcept
{
    save();
    s_library = nullptr;
}

void Library::save() noexcept
{
    if (std::exchange(m_saveWindow, false))
        std::ofstream(m_dir / "window") << m_window.size.width() << ' ' << m_window.size.height() << ' ' << m_window.maximized << '\n';

    if (std::exchange(m_saveBookmarks, false))
    {
        std::vector<const Site*> sites;

        for (const Site &site : m_bookmarks)
            sites.emplace_back(&site);

        Write(m_dir / "bookmarks", sites);
    }

    if (std::exchange(m_saveHistory, false))
    {
        std::vector<const Site*> sites;

        for (const auto &[uri, site] : m_history)
            sites.emplace_back(&site);

        std::sort(sites.begin(), sites.end(), [](const Site *a, const Site *b){ return a->time > b->time; });

        if (sites.size() > MaxHistory)
            sites.resize(MaxHistory);

        Write(m_dir / "history", sites);
    }
}

void Library::edit(const std::function<void(Settings&)> &change) noexcept
{
    change(m_settings);
    std::ofstream out { m_dir / "settings" };

    if (!m_settings.searchEngine.empty())
        out << "search-engine " << m_settings.searchEngine << '\n';

    out << "homepage " << OneLine(m_settings.homepage) << '\n'
        << "downloads " << m_settings.downloads << '\n'
        << "windows-homepage " << m_settings.windowsHomepage << '\n'
        << "tabs-homepage " << m_settings.tabsHomepage << '\n'
        << "prevent-tracking " << m_settings.preventTracking << '\n'
        << "save-passwords " << m_settings.savePasswords << '\n'
        << "ask-notifications " << m_settings.askNotifications << '\n';
}

void Library::setNeverSavesPasswords(const std::string &origin) noexcept
{
    m_neverPasswordSites.emplace(origin);
    std::ofstream out { m_dir / "never-passwords" };

    for (const std::string &site : m_neverPasswordSites)
        out << site << '\n';

    out.close();
    onNeverPasswordSitesChanged.notify();
}

void Library::forgetNeverPasswordSites() noexcept
{
    m_neverPasswordSites.clear();
    std::error_code error;
    fs::remove(m_dir / "never-passwords", error);
    onNeverPasswordSitesChanged.notify();
}

void Library::setNotificationSite(const std::string &origin, bool allowed) noexcept
{
    m_notificationSites[origin] = allowed;

    if (std::error_code error; !allowed)
        fs::remove(notificationIcon(origin), error);

    saveNotificationSites();
}

void Library::forgetNotificationSite(const std::string &origin) noexcept
{
    m_notificationSites.erase(origin);
    std::error_code error;
    fs::remove(notificationIcon(origin), error);
    saveNotificationSites();
}

void Library::forgetNotificationSites() noexcept
{
    m_notificationSites.clear();
    std::error_code error;
    fs::remove_all(m_dir / "notification-icons", error);
    saveNotificationSites();
}

fs::path Library::notificationIcon(const std::string &origin) const noexcept
{
    std::string name { origin };
    std::replace(name.begin(), name.end(), '/', '_');
    return m_dir / "notification-icons" / (name + ".png");
}

void Library::saveNotificationSites() noexcept
{
    std::ofstream out { m_dir / "notifications" };

    for (const auto &[origin, allowed] : m_notificationSites)
        out << allowed << ' ' << origin << '\n';

    out.close();
    onNotificationSitesChanged.notify();
}

void Library::setWindow(const Window &window) noexcept
{
    if (window == m_window)
        return;

    m_window = window;
    m_saveWindow = true;

    if (!m_saveTimer.running())
        m_saveTimer.start(SaveDelayMs);
}

void Library::changed(bool bookmarks) noexcept
{
    (bookmarks ? m_saveBookmarks : m_saveHistory) = true;

    if (!m_saveTimer.running())
        m_saveTimer.start(SaveDelayMs);

    (bookmarks ? onBookmarksChanged : onHistoryChanged).notify();
}

/* ------------------------------------------ History ------------------------------------------ */

void Library::visited(const std::string &uri, const std::string &title) noexcept
{
    if (!IsKept(uri))
        return;

    Site &site { m_history[uri] };
    site.uri = uri;
    site.time = std::time(nullptr);
    site.visits++;

    if (!title.empty())
        site.title = OneLine(title);

    changed(false);
}

void Library::setTitle(const std::string &uri, const std::string &title) noexcept
{
    const auto it { m_history.find(uri) };
    const std::string line { OneLine(title) };

    if (it == m_history.end() || line.empty() || it->second.title == line)
        return;

    it->second.title = line;
    changed(false);
}

static std::string Lower(std::string text) noexcept
{
    for (char &c : text)
        if (c >= 'A' && c <= 'Z')
            c += 'a' - 'A';
    return text;
}

static bool Matches(const Site &site, const std::string &lowerQuery) noexcept
{
    return lowerQuery.empty() || Lower(site.title).find(lowerQuery) != std::string::npos || Lower(site.uri).find(lowerQuery) != std::string::npos;
}

std::vector<Site> Library::recent(size_t max, const std::string &query) const noexcept
{
    const std::string lower { Lower(query) };
    std::vector<Site> sites;

    for (const auto &[uri, site] : m_history)
        if (Matches(site, lower))
            sites.emplace_back(site);

    const size_t count { std::min(max, sites.size()) };
    std::partial_sort(sites.begin(), sites.begin() + count, sites.end(), [](const Site &a, const Site &b){ return a.time > b.time; });
    sites.resize(count);
    return sites;
}

/// Visits, worth less the older the last one is.
static double Score(const Site &site) noexcept
{
    const double days { double(std::max<Int64>(std::time(nullptr) - site.time, 0)) / double(Day) };
    return double(site.visits) / (1. + days / 7.);
}

std::vector<Site> Library::frequent(size_t max) const noexcept
{
    std::unordered_map<std::string, const Site*> best;

    for (const auto &[uri, site] : m_history)
    {
        const Site *&other { best[App::HostOf(uri)] };

        if (site.visits > 1 && !bookmarked(uri) && (!other || Score(site) > Score(*other)))
            other = &site;
    }

    std::vector<Site> sites;

    for (const auto &[host, site] : best)
        if (site)
            sites.emplace_back(*site);

    const size_t count { std::min(max, sites.size()) };
    std::partial_sort(sites.begin(), sites.begin() + count, sites.end(), [](const Site &a, const Site &b){ return Score(a) > Score(b); });
    sites.resize(count);
    return sites;
}

void Library::forget(const std::string &uri) noexcept
{
    if (m_history.erase(uri))
        changed(false);
}

void Library::clearHistory() noexcept
{
    m_history.clear();
    changed(false);

    // They tell which sites were visited. The pinned ones still need theirs
    std::unordered_set<std::string> kept;

    for (const Pin &pin : m_pins)
        kept.insert(DrawnIconFile(m_dir, App::HostOf(pin.uri)).filename());

    std::error_code error;
    std::vector<fs::path> gone;

    for (fs::directory_iterator it { m_dir / "drawn-icons", error }, end; !error && it != end; it.increment(error))
        if (!kept.contains(it->path().filename()))
            gone.emplace_back(it->path());

    for (const fs::path &file : gone)
        fs::remove(file, error);
}

/* ----------------------------------------- Bookmarks ----------------------------------------- */

bool Library::bookmarked(const std::string &uri) const noexcept
{
    return std::any_of(m_bookmarks.begin(), m_bookmarks.end(), [&uri](const Site &site){ return site.uri == uri; });
}

void Library::addBookmark(const std::string &uri, const std::string &title) noexcept
{
    if (uri.empty() || uri.find_first_of("\t\r\n") != std::string::npos)
        return;

    const auto it { std::find_if(m_bookmarks.begin(), m_bookmarks.end(), [&uri](const Site &site){ return site.uri == uri; }) };

    if (it == m_bookmarks.end())
        m_bookmarks.emplace_back(Site { uri, OneLine(title), std::time(nullptr), 0 });
    else
        it->title = OneLine(title);

    changed(true);
}

void Library::removeBookmark(const std::string &uri) noexcept
{
    if (std::erase_if(m_bookmarks, [&uri](const Site &site){ return site.uri == uri; }))
        changed(true);
}

std::vector<Site> Library::matches(const std::string &text, size_t max) const noexcept
{
    const std::string lower { Lower(text) };

    if (lower.empty())
        return {};

    std::vector<std::pair<double, const Site*>> found;

    const auto add { [&](const Site &site, double score){
        if (!Matches(site, lower))
            return;

        // What the address or a word of the title starts with
        const std::string host { App::HostOf(site.uri) }, title { Lower(site.title) };

        if (host.starts_with(lower) || Lower(site.uri).starts_with(lower))
            score += 1000.;
        else if (title.starts_with(lower) || title.find(" " + lower) != std::string::npos)
            score += 100.;

        // The site itself before its pages
        if (site.uri.size() <= host.size() + 13)
            score += 20.;

        found.emplace_back(score, &site);
    } };

    for (const Site &site : m_bookmarks)
        add(site, 50.);

    for (const auto &[uri, site] : m_history)
        if (!bookmarked(uri))
            add(site, Score(site));

    const size_t count { std::min(max, found.size()) };
    std::partial_sort(found.begin(), found.begin() + count, found.end(), [](const auto &a, const auto &b){ return a.first > b.first; });
    std::vector<Site> sites;

    for (size_t i = 0; i < count; i++)
        sites.emplace_back(*found[i].second);

    return sites;
}

/* --------------------------------------- Pinned tabs --------------------------------------- */

void Library::savePins() noexcept
{
    std::vector<Site> sites;
    std::vector<const Site*> pointers;

    for (const Pin &pin : m_pins)
        sites.emplace_back(Site { pin.uri, pin.title });

    for (const Site &site : sites)
        pointers.emplace_back(&site);

    Write(m_dir / "pinned", pointers);
    onPinsChanged.notify();
}

const Library::Pin *Library::pin(UInt64 id) const noexcept
{
    const auto it { std::find_if(m_pins.begin(), m_pins.end(), [id](const Pin &pin){ return pin.id == id; }) };
    return it == m_pins.end() ? nullptr : &*it;
}

/// Without what's the same page anyway: the scheme, "www." and the slash of a site's main page.
static std::string PageOf(const std::string &uri) noexcept
{
    if (!IsKept(uri))
        return uri;

    std::string page { uri.substr(uri.find("://") + 3) };
    const size_t host { std::min(page.find_first_of("/?#"), page.size()) };
    std::transform(page.begin(), page.begin() + std::ptrdiff_t(host), page.begin(), [](unsigned char c){ return char(std::tolower(c)); });

    if (page.size() == host + 1 && page.back() == '/')
        page.pop_back();

    return page.starts_with("www.") ? page.substr(4) : page;
}

const Library::Pin *Library::pinAt(const std::string &uri) const noexcept
{
    const std::string page { PageOf(uri) };
    const auto it { std::find_if(m_pins.begin(), m_pins.end(), [&](const Pin &pin){ return PageOf(pin.uri) == page; }) };
    return it == m_pins.end() ? nullptr : &*it;
}

UInt64 Library::addPin(const std::string &uri, const std::string &title, size_t index) noexcept
{
    const UInt64 id { ++m_lastPin };
    m_pins.insert(m_pins.begin() + std::ptrdiff_t(std::min(index, m_pins.size())), Pin { id, OneLine(uri), OneLine(title) });
    savePins();
    return id;
}

void Library::movePin(UInt64 id, size_t index) noexcept
{
    const auto it { std::find_if(m_pins.begin(), m_pins.end(), [id](const Pin &pin){ return pin.id == id; }) };

    if (it == m_pins.end() || size_t(it - m_pins.begin()) == index)
        return;

    Pin pin { std::move(*it) };
    m_pins.erase(it);
    m_pins.insert(m_pins.begin() + std::ptrdiff_t(std::min(index, m_pins.size())), std::move(pin));
    savePins();
}

void Library::removePin(UInt64 id) noexcept
{
    if (std::erase_if(m_pins, [id](const Pin &pin){ return pin.id == id; }))
        savePins();
}

Library::Mark Library::mark(const std::string &uri) const noexcept
{
    const auto it { m_marks.find(App::HostOf(uri)) };
    return it == m_marks.end() ? Mark {} : it->second;
}

void Library::setMark(const std::string &uri, const std::string &alpha, SkColor color) noexcept
{
    const std::string host { App::HostOf(uri) };

    if (host.empty())
        return;

    const std::shared_ptr<RImage> shape { ShapeOf(alpha) };

    // Not all the pages of a site have it
    if (const auto it { m_marks.find(host) }; !shape && it != m_marks.end() && (it->second.shape || !color))
        return;

    m_marks[host] = { shape, color };
    onIconsChanged.notify();

    std::error_code error;
    fs::create_directories(m_dir / "marks", error);
    std::ofstream out { MarkFile(m_dir, host), std::ios::binary };
    char line[16];
    snprintf(line, sizeof(line), "%08x\n", unsigned(color));
    out << line << alpha;
}

/* ------------------------------------------- Icons ------------------------------------------- */

void Library::setIcon(const std::string &uri, std::shared_ptr<RImage> icon) noexcept
{
    const std::string host { App::HostOf(uri) };

    if (!icon || host.empty() || m_icons[host] == icon)
        return;

    m_icons[host] = std::move(icon);
    onIconsChanged.notify();
}

bool Library::needsDrawnIcon(const std::string &uri) const noexcept
{
    const std::string host { App::HostOf(uri) };

    if (host.empty() || !IsKept(uri))
        return false;

    std::error_code error;
    const auto written { fs::last_write_time(DrawnIconFile(m_dir, host), error) };
    return error || fs::file_time_type::clock::now() - written > std::chrono::days(7);
}

void Library::setDrawnIcon(const std::string &uri, const SkPixmap &pixels) noexcept
{
    const std::string host { App::HostOf(uri) };

    if (host.empty())
        return;

    const fs::path file { DrawnIconFile(m_dir, host) };
    std::error_code error;
    fs::create_directories(file.parent_path(), error);

    if (SkFILEWStream out { file.c_str() }; !out.isValid() || !SkPngEncoder::Encode(&out, pixels, {}))
    {
        fs::remove(file, error);
        return;
    }

    // The one shown may be an older one, or WebKit's from another page of the site
    if (!m_icons[host] || m_drawnIcons.contains(host))
        setIcon(uri, RImage::LoadFile(file, { DRM_FORMAT_ARGB8888, { DRM_FORMAT_MOD_LINEAR } }));

    m_drawnIcons.insert(host);
}

std::shared_ptr<RImage> Library::icon(const std::string &uri) noexcept
{
    const auto it { m_icons.find(App::HostOf(uri)) };

    if (it != m_icons.end() && it->second)
        return it->second;

    WebKitFaviconDatabase *database { App::Icons() };

    if (!database || !IsKept(uri) || !m_asked.emplace(uri).second)
        return nullptr;

    // Kept by WebKit since it was visited
    webkit_favicon_database_get_page_icons(database, uri.c_str(), nullptr, [](GObject *database, GAsyncResult *result, gpointer data){
        const std::unique_ptr<std::string> uri { static_cast<std::string*>(data) };
        WebKitImageList *icons { webkit_favicon_database_get_page_icons_finish(WEBKIT_FAVICON_DATABASE(database), result, nullptr) };

        if (icons && s_library)
            s_library->setIcon(*uri, AKWebView::ImageFrom(icons));

        // One that WebKit doesn't keep
        if (const std::string host { App::HostOf(*uri) }; s_library && !s_library->m_icons[host])
        {
            const fs::path file { DrawnIconFile(s_library->m_dir, host) };

            if (std::error_code error; fs::exists(file, error))
            {
                s_library->m_drawnIcons.insert(host);
                s_library->setIcon(*uri, RImage::LoadFile(file, { DRM_FORMAT_ARGB8888, { DRM_FORMAT_MOD_LINEAR } }));
            }
        }

        if (icons)
            webkit_image_list_unref(icons);
    }, new std::string(uri));

    return nullptr;
}

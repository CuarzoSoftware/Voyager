#ifndef VY_LIBRARY_H
#define VY_LIBRARY_H

#include <CZ/AK/Web/AKWebView.h>
#include <CZ/Core/CZObject.h>
#include <CZ/Core/CZSignal.h>
#include <CZ/Core/CZTimer.h>
#include <CZ/skia/core/SkPixmap.h>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace VY
{
    class Library;

    /// A page visited, or in the bookmarks.
    struct Site
    {
        std::string uri, title;
        CZ::Int64 time { 0 };    // The last visit, in seconds
        CZ::UInt32 visits { 0 };

        /// Its title, or its address if it has none.
        const std::string &name() const noexcept { return title.empty() ? uri : title; }
    };
}

/// What Voyager remembers: the bookmarks, the history and the icons of the sites. Shared by the windows.
class VY::Library final : public CZ::CZObject
{
public:
    /// @param dir Where they're kept.
    Library(const std::filesystem::path &dir) noexcept;
    ~Library() noexcept; // Saves

    static Library *Get() noexcept;

    /* History */

    void visited(const std::string &uri, const std::string &title) noexcept;
    void setTitle(const std::string &uri, const std::string &title) noexcept; ///< Pages tell it once they're loading
    std::vector<Site> recent(size_t max, const std::string &query = {}) const noexcept;
    std::vector<Site> frequent(size_t max) const noexcept; ///< The most visited, one of each site
    void forget(const std::string &uri) noexcept;
    void clearHistory() noexcept;

    /* Bookmarks */

    const std::vector<Site> &bookmarks() const noexcept { return m_bookmarks; }
    bool bookmarked(const std::string &uri) const noexcept;
    void addBookmark(const std::string &uri, const std::string &title) noexcept; ///< Renames it if it's there
    void removeBookmark(const std::string &uri) noexcept;

    /// The bookmarks and visited pages that match what's typed, the best ones first.
    std::vector<Site> matches(const std::string &text, size_t max) const noexcept;

    /* Pinned tabs: the same ones in all the windows */

    struct Pin
    {
        CZ::UInt64 id { 0 };
        std::string uri, title;
    };

    const std::vector<Pin> &pins() const noexcept { return m_pins; }
    const Pin *pin(CZ::UInt64 id) const noexcept;
    const Pin *pinAt(const std::string &uri) const noexcept; ///< The one of that page: example.org is https://www.example.org/
    CZ::UInt64 addPin(const std::string &uri, const std::string &title, size_t index) noexcept; ///< Returns its id
    void movePin(CZ::UInt64 id, size_t index) noexcept;
    void removePin(CZ::UInt64 id) noexcept;

    /// What stands for a site in a pinned tab, see SiteMark.
    struct Mark
    {
        std::shared_ptr<CZ::RImage> shape; ///< White, nullptr if the site has none
        SkColor color { 0 };               ///< 0 if it isn't known
    };

    /// In pixels, for 2x screens.
    static constexpr int MarkSize { 32 };

    Mark mark(const std::string &uri) const noexcept;

    /// @param alpha The opacity of each pixel (MarkSize × MarkSize), empty if the site has no shape.
    void setMark(const std::string &uri, const std::string &alpha, SkColor color) noexcept;

    /* Settings */

    struct Settings
    {
        std::string searchEngine;                         ///< See App::CurrentEngine()
        std::string homepage { "https://www.google.com/" };
        bool askNotifications { true };                   ///< Sites can ask for permission to send notifications
        std::string downloads;                            ///< The folder, empty: the user's one. See App::DownloadsFolder()
        bool windowsHomepage { true }, tabsHomepage { false }; ///< What new ones open: the homepage or the start page
        bool preventTracking { true };
        bool savePasswords { true };                      ///< Offer to save the ones typed
    };

    const Settings &settings() const noexcept { return m_settings; }
    void edit(const std::function<void(Settings &settings)> &change) noexcept; ///< And saves them

    /* Sites asked about sending notifications, and whether they may ("https://example.org") */

    const std::map<std::string, bool> &notificationSites() const noexcept { return m_notificationSites; }
    void setNotificationSite(const std::string &origin, bool allowed) noexcept;
    void forgetNotificationSite(const std::string &origin) noexcept; ///< It asks again
    void forgetNotificationSites() noexcept;
    std::filesystem::path notificationIcon(const std::string &origin) const noexcept; ///< The file of the logo shown in its notifications (it may not exist)
    CZ::CZSignal<> onNotificationSitesChanged;

    /* Sites whose passwords the user never wants to save ("https://example.org") */

    const std::unordered_set<std::string> &neverPasswordSites() const noexcept { return m_neverPasswordSites; }
    bool neverSavesPasswords(const std::string &origin) const noexcept { return m_neverPasswordSites.contains(origin); }
    void setNeverSavesPasswords(const std::string &origin) noexcept;
    void forgetNeverPasswordSites() noexcept; ///< It offers it again
    CZ::CZSignal<> onNeverPasswordSitesChanged;

    /* The window: new ones are like the last one resized */

    struct Window
    {
        SkISize size { 1180, 780 }; ///< When it isn't maximized
        bool maximized { false };
        bool operator==(const Window&) const noexcept = default;
    };

    const Window &window() const noexcept { return m_window; }
    void setWindow(const Window &window) noexcept;

    /* Icons */

    /// The one of a page's site, nullptr if there isn't any or it isn't known yet: onIconsChanged is emitted once it is.
    std::shared_ptr<CZ::RImage> icon(const std::string &uri) noexcept;
    void setIcon(const std::string &uri, std::shared_ptr<CZ::RImage> icon) noexcept;

    /* The ones WebKit doesn't keep, see DrawnIcon. In "drawn-icons", a file for each site */

    static constexpr int DrawnIconSize { 64 };

    bool needsDrawnIcon(const std::string &uri) const noexcept; ///< There isn't a recent one
    void setDrawnIcon(const std::string &uri, const SkPixmap &pixels) noexcept; ///< Not used if WebKit has one of the site

    CZ::CZSignal<> onBookmarksChanged, onHistoryChanged, onIconsChanged, onPinsChanged;

private:
    void save() noexcept;
    void savePins() noexcept;
    void changed(bool bookmarks) noexcept;

    std::filesystem::path m_dir;
    std::vector<Site> m_bookmarks;
    std::vector<Pin> m_pins;
    std::unordered_map<std::string, Mark> m_marks; // By site
    CZ::UInt64 m_lastPin { 0 };
    std::unordered_map<std::string, Site> m_history; // By address
    std::unordered_map<std::string, std::shared_ptr<CZ::RImage>> m_icons; // By site
    std::unordered_set<std::string> m_drawnIcons;                         // Sites whose icon is a drawn one
    std::unordered_set<std::string> m_asked;                              // Addresses
    CZ::CZTimer m_saveTimer;
    Settings m_settings;
    std::unordered_set<std::string> m_neverPasswordSites;
    Window m_window;
    void saveNotificationSites() noexcept;
    std::map<std::string, bool> m_notificationSites;
    bool m_saveBookmarks { false }, m_saveHistory { false }, m_saveWindow { false };
};

#endif // VY_LIBRARY_H

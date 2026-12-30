#ifndef VY_APP_H
#define VY_APP_H

#include <CZ/Core/Cuarzo.h>
#include <CZ/Marco/Marco.h>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>
#include <wpe/webkit.h>

namespace VY
{
    class BrowserWindow;

    /// What's shared by the windows: the session (cookies, cache, storage) and the downloads.
    namespace App
    {
        struct Download
        {
            std::string name, path;
            double progress { 0. };
            CZ::UInt64 total { 0 };     ///< Its size in bytes, 0 if the site doesn't say it
            bool current { true };      ///< Started since the last time that nothing was being downloaded
            enum State { Running, Done, Failed } state { Running };
            void *handle { nullptr }; // The WebKitDownload, while it's running
        };

        void Init() noexcept;
        void Unload() noexcept;

        void Configure(WebKitSettings *settings) noexcept; ///< The settings of all the pages

        BrowserWindow &NewWindow(std::string uri = {}) noexcept; ///< Empty: what's chosen in the settings
        void Activated(BrowserWindow *window) noexcept;
        /// Brings a page to the front: @p web, or one of the site @p origin if it's gone. Nothing if there isn't any.
        void ShowPage(WebKitWebView *web, const std::string &origin, const std::string &activationToken) noexcept;
        void Closed(BrowserWindow *window) noexcept; ///< Destroys it. The app exits with the last one
        BrowserWindow *Active() noexcept; ///< The last one used if none is
        void InitMenuBar() noexcept;

        const std::vector<Download> &Downloads() noexcept;
        bool Downloading() noexcept;
        std::optional<double> DownloadsProgress() noexcept; ///< Of all the current ones together. Unset if it isn't known
        void CancelDownload(const std::string &path) noexcept;
        void ClearDownloads() noexcept;

        void OpenDownload(const std::string &path) noexcept;
        void ShowDownload(const std::string &path) noexcept; ///< In its folder

        /// Gets the contents of an address with the session of a page, without listing it in the downloads.
        /// @param done Called with a temporary file, to be deleted by it. An empty path if it couldn't be got.
        void Fetch(WebKitWebView *web, const std::string &uri, std::function<void(const std::string &path)> done) noexcept;

        /// The icons of the sites, kept by WebKit. nullptr if they aren't.
        WebKitFaviconDatabase *Icons() noexcept;

        /// "example.org" for https://www.example.org/page, empty if it has none.
        std::string HostOf(const std::string &uri) noexcept;

        /* Searches */

        struct SearchEngine
        {
            std::string id, name;
            std::string address, parameter; ///< Of its results, and the one that has what's searched
        };

        const std::vector<SearchEngine> &SearchEngines() noexcept;
        const SearchEngine &CurrentEngine() noexcept; ///< The one chosen in the settings

        /* Settings */

        void ApplySettings() noexcept; ///< The ones of the session

        /// The screen pages see and go in step with.
        void SetScreen(const CZ::MScreen &screen) noexcept;
        std::string DownloadsFolder() noexcept;

        enum Data { Cache, SiteData }; ///< SiteData: cookies and what the sites keep
        void ClearData(Data data, std::function<void()> done) noexcept;
        void CacheSize(std::function<void(CZ::UInt64 bytes)> done) noexcept;

        /// @param activationToken See SettingsWindow::open()
        void OpenSettings(const std::string &activationToken = {}) noexcept;

        /// What was searched, if it's the results of a search engine. Empty otherwise.
        std::string SearchOf(const std::string &uri) noexcept;

        /// What was typed in the address field, as an address: itself, with https://, or a search
        /// (always if it starts with "? ").
        std::string AddressFor(const std::string &text) noexcept;

        void CopyText(const std::string &text) noexcept;

        /// Opens a file or folder with its app.
        void OpenPath(const std::string &path) noexcept;
    }
}

#endif // VY_APP_H

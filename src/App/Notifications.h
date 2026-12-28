#ifndef VY_NOTIFICATIONS_H
#define VY_NOTIFICATIONS_H

#include <CZ/Core/CZObject.h>
#include <CZ/Services/SVNotificationsClient.h>
#include <map>
#include <memory>
#include <string>
#include <vector>
#include <wpe/webkit.h>

namespace VY
{
    /// The notifications of the sites, sent as Voyager's to the desktop's notification center, and which sites may
    /// send them (kept in Library, see Library::notificationSites()).
    class Notifications final : public CZ::CZObject
    {
    public:
        Notifications(WebKitNetworkSession *session) noexcept;
        ~Notifications() noexcept;

        static Notifications *Get() noexcept;

        static std::string OriginOf(const char *uri) noexcept; ///< "https://example.org", empty if it has none
        static bool MayShow(const char *uri) noexcept;         ///< The user allowed its site

        bool anyShown() const noexcept { return !m_shown.empty(); }

        /// @param web The page that sends it, nullptr if it's a service worker.
        /// @return false if there's no way to show it.
        bool show(WebKitNotification *notification, WebKitWebView *web) noexcept;

        /// The page of @p web asks to send them: replies if the user already chose.
        bool answer(WebKitPermissionRequest *request, WebKitWebView *web) noexcept;

        /// Remembers what the user chose for the site of @p uri.
        void allow(const std::string &uri, bool allowed) noexcept;

        void forget(const std::string &origin) noexcept; ///< Its site asks again

        void reset() noexcept; ///< Forgets all of them

        /// Keeps the logo of the site of @p web, for its notifications: they also come without any page of it open. Got again
        /// once it's a week old.
        static void KeepIcon(WebKitWebView *web) noexcept;

        /// Whether the site may send them, asked by its page.
        bool query(WebKitPermissionStateQuery *query) noexcept;

    private:
        struct Shown
        {
            WebKitNotification *handle;
            WebKitWebView *web; // nullptr once it's gone
            std::string origin, token;
            CZ::UInt32 id { 0 }; // 0 until the notification center replies
        };

        void tellPermissions() noexcept;
        void clicked(CZ::UInt32 id) noexcept;
        void forget(WebKitNotification *handle) noexcept;
        Shown *find(CZ::UInt32 id) noexcept;

        WebKitNetworkSession *m_session;
        std::shared_ptr<CZ::SVNotificationsClient> m_center;
        std::vector<std::unique_ptr<Shown>> m_shown;
        std::string m_openToken; // Of the last one clicked, for the window its service worker opens
    };
}

#endif // VY_NOTIFICATIONS_H

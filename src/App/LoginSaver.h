#ifndef VY_LOGINSAVER_H
#define VY_LOGINSAVER_H

#include <CZ/Services/SVPasswords.h>
#include <memory>
#include <string>
#include <wpe/webkit.h>

namespace VY
{
    class BrowserWindow;

    /// Offers to save what the user types in the logins of a window's pages, once it seems that it worked: the page doesn't
    /// ask for the password anymore. Until the user accepts it's only in memory.
    class LoginSaver final
    {
    public:
        LoginSaver(BrowserWindow &window) noexcept : m_window(window) {}
        ~LoginSaver() noexcept { forget(); }

        /// From the extension in the page's process.
        /// @return false if it isn't about saving logins.
        bool messageReceived(WebKitWebView *web, WebKitUserMessage *message) noexcept;

        void loadChanged(WebKitWebView *web, WebKitLoadEvent event) noexcept;
        void pageClosed(WebKitWebView *web, bool byItself) noexcept; ///< byItself: like the windows to log in do when they're done

    private:
        void forget() noexcept;
        void worked() noexcept;
        void offer(bool update) noexcept;
        void save(const std::string &origin, const std::string &username, const std::string &password) noexcept;

        BrowserWindow &m_window;

        // The last login sent. The page is only compared, it may be gone
        WebKitWebView *m_web { nullptr };
        std::string m_origin, m_username, m_password, m_field;
        CZ::UInt64 m_number { 0 };                              // Changes with each one, and with each document it goes through
        gint64 m_time { 0 };
        bool m_moved { false };                                 // The page shows another document since

        // The sites that ask for the name first
        std::string m_nameOrigin, m_name;
        gint64 m_nameTime { 0 };

        std::shared_ptr<CZ::SVPasswords> m_passwords;
        std::shared_ptr<int> m_alive { std::make_shared<int>() };
    };
}

#endif // VY_LOGINSAVER_H

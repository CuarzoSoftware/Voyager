#ifndef VY_LOGINPANEL_H
#define VY_LOGINPANEL_H

#include <CZ/AK/Effects/AKBackgroundBlurEffect.h>
#include <CZ/AK/Nodes/AKRoundSolidColor.h>
#include <CZ/AK/Nodes/AKText.h>
#include <CZ/Services/SVPasswords.h>
#include <memory>
#include <string>
#include <vector>
#include <wpe/webkit.h>

namespace CZ { class AKWebView; }

namespace VY
{
    /// The logins saved for the site, under the field of the page that asks for one. The page gets the one chosen, and
    /// nothing until then: neither the others nor whether there are any.
    class LoginPanel final : public CZ::AKRoundSolidColor
    {
    public:
        LoginPanel(CZ::AKNode *parent) noexcept;
        ~LoginPanel() noexcept;

        /// From the extension in the page's process.
        /// @param inset What's covered at the top of the page
        /// @return false if it isn't about logins.
        bool messageReceived(CZ::AKWebView &view, WebKitUserMessage *message, int inset) noexcept;

        void pageChanged(WebKitWebView *web) noexcept;          ///< It shows another document, or is being closed
        void close() noexcept;
        bool key(const CZ::CZKeyboardKeyEvent &e) noexcept;     ///< Whether it uses a key pressed in the page

        /// The site that a page's logins are of: the one it shows now, as WebKit says. Empty if it can't have any, as anyone
        /// in the network could see or change the page.
        static std::string OriginOf(WebKitWebView *web) noexcept;

    private:
        class Row;
        void show(CZ::SVPasswords::Status status, const std::vector<CZ::SVLogin> &logins) noexcept;
        void addRow(const std::string &icon, const std::string &name, const std::string &detail) noexcept;
        void find() noexcept;
        void choose(size_t index) noexcept;
        void fill(const CZ::SVLogin &login) noexcept;
        void send(const std::string &username, const std::string &password) noexcept;
        void select(int index) noexcept;
        bool current(CZ::UInt64 field) const noexcept;          ///< It's still the last field clicked, in the same site

        CZ::AKBackgroundBlurEffect m_blur;
        CZ::AKText m_title { "", this };
        std::vector<std::unique_ptr<Row>> m_rows;
        std::vector<CZ::SVLogin> m_logins;                      // Empty: locked
        int m_selected { -1 };

        CZ::AKWebView *m_view { nullptr };                      // The page with the field, until it changes
        CZ::UInt64 m_field { 0 };
        std::string m_origin;
        bool m_wanted { false };                                // The field is still in use: to show them once they are found
        bool m_password { false };                              // The field has a password with it
        std::shared_ptr<CZ::SVPasswords> m_passwords;
        std::shared_ptr<int> m_alive { std::make_shared<int>() };
    };
}

#endif // VY_LOGINPANEL_H

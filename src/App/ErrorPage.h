#ifndef VY_ERRORPAGE_H
#define VY_ERRORPAGE_H

#include <wpe/webkit.h>
#include <string>

namespace VY
{
    /// What's shown instead of a page that couldn't be loaded: what happened and what can be done about it. If it's a
    /// problem of the connection, with the probe and the Earth calling each other, and signals that never arrive.
    namespace ErrorPage
    {
        /// Where its Try Again button goes to: the page has to be loaded again instead (see BrowserWindow::connectView()).
        inline constexpr const char *Retry { "voyager:retry" };

        /// Shows it in @p web. The address is kept, so loading it again tries the page again.
        /// @return false if there's nothing to tell, e.g. the user stopped it or it was a download.
        bool Show(WebKitWebView *web, const std::string &uri, const GError *error) noexcept;

        /// Like Show(), when the site's certificate isn't valid.
        void ShowCertificate(WebKitWebView *web, const std::string &uri, GTlsCertificateFlags errors) noexcept;
    }
}

#endif // VY_ERRORPAGE_H

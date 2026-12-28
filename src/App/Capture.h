#ifndef VY_CAPTURE_H
#define VY_CAPTURE_H

#include <wpe/webkit.h>
#include <CZ/Marco/Marco.h>
#include <functional>

namespace VY
{
    /// What a page is recording: the camera, the microphone and the screen.
    struct Capture
    {
        /// @param web It can be nullptr: nothing.
        static Capture Of(WebKitWebView *web) noexcept;

        /// Calls @p changed when what the page records changes. Until disconnected by @p data.
        static void Watch(WebKitWebView *web, GCallback changed, gpointer data) noexcept;

        WebKitMediaCaptureState camera { WEBKIT_MEDIA_CAPTURE_STATE_NONE };
        WebKitMediaCaptureState microphone { WEBKIT_MEDIA_CAPTURE_STATE_NONE };
        WebKitMediaCaptureState screen { WEBKIT_MEDIA_CAPTURE_STATE_NONE };

        bool any() const noexcept;    ///< Also if all of it is paused
        bool active() const noexcept; ///< Something isn't paused
        const char *icon() const noexcept;

        /// To pause, resume and stop each. The page is in @p web when the menu's used, or nullptr if it's gone.
        void fill(CZ::MMenu &menu, const std::function<WebKitWebView*()> &web) const noexcept;

        /// The names of the devices are only for the pages already allowed to use one.
        static void Allow(WebKitWebView *web) noexcept;
        static bool Allowed(WebKitWebView *web) noexcept;
    };
}

#endif // VY_CAPTURE_H

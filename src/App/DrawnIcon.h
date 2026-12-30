#ifndef VY_DRAWNICON_H
#define VY_DRAWNICON_H

#include <wpe/webkit.h>

namespace VY
{
    /// The icons WebKit doesn't read: it only keeps pictures made of pixels from the web, not drawings (SVG) or the ones
    /// written in the page itself (data:).
    namespace DrawnIcon
    {
        /// If the page of @p web only has one of those, gives it to the Library. Got again once it's a week old.
        void Find(WebKitWebView *web) noexcept;
    }
}

#endif // VY_DRAWNICON_H

#include <App/DrawnIcon.h>
#include <App/Library.h>
#include <CZ/skia/core/SkPixmap.h>
#include <memory>
#include <string>

using namespace VY;

void DrawnIcon::Find(WebKitWebView *web) noexcept
{
    // The page's process draws it: here come only its pixels
    static constexpr const char *Script { R"JS(
const canvas = document.createElement('canvas');
canvas.width = canvas.height = size;
const brush = canvas.getContext('2d', { willReadFrequently: true });
brush.imageSmoothingQuality = 'high';
// The last one is preferred, as browsers do
const links = [...document.querySelectorAll('link[rel~="icon" i]')].reverse();
for (const link of links.filter(l => /svg/i.test(l.type) || /^data:image\//i.test(l.href) || /\.svg([?#]|$)/i.test(l.href)).slice(0, 4)) {
    if (link.media && !matchMedia(link.media).matches) continue;
    let address;
    try {
        const answer = await fetch(link.href, { signal: AbortSignal.timeout(5000) });
        const data = answer.ok ? await answer.blob() : null;
        if (!data || data.size > 1048576) continue;
        address = URL.createObjectURL(data);
        const image = new Image();
        image.src = address;
        await image.decode();
        const w = image.naturalWidth || size, h = image.naturalHeight || size, scale = size / Math.max(w, h);
        brush.clearRect(0, 0, size, size);
        brush.drawImage(image, (size - w * scale) / 2, (size - h * scale) / 2, w * scale, h * scale);
        const pixels = brush.getImageData(0, 0, size, size).data;
        if (!pixels.some((value, i) => i % 4 === 3 && value > 128)) continue;
        let text = '';
        for (let i = 0; i < pixels.length; i += 4096)
            text += String.fromCharCode(...pixels.subarray(i, i + 4096));
        return btoa(text);
    } catch {} finally {
        if (address) URL.revokeObjectURL(address);
    }
}
return '';
)JS" };

    const char *uri { webkit_web_view_get_uri(web) };

    if (!uri || !Library::Get() || !Library::Get()->needsDrawnIcon(uri))
        return;

    const auto hasIcon { [](WebKitWebView *web){
        WebKitImageList *icons { webkit_web_view_get_page_icons(web) };
        return icons && webkit_image_list_get_length(icons) > 0;
    } };

    if (hasIcon(web))
        return;

    GVariantDict arguments;
    g_variant_dict_init(&arguments, nullptr);
    g_variant_dict_insert(&arguments, "size", "d", double(Library::DrawnIconSize));

    webkit_web_view_call_async_javascript_function(web, Script, -1, g_variant_dict_end(&arguments), "voyager", nullptr, nullptr, [](GObject *web, GAsyncResult *result, gpointer data){
        const std::unique_ptr<std::string> uri { static_cast<std::string*>(data) };
        JSCValue *value { webkit_web_view_call_async_javascript_function_finish(WEBKIT_WEB_VIEW(web), result, nullptr) };

        if (!value)
            return;

        char *text { jsc_value_to_string(value) };
        gsize size { 0 };
        guchar *pixels { text && *text ? g_base64_decode(text, &size) : nullptr };
        g_free(text);
        g_object_unref(value);

        const SkImageInfo info { SkImageInfo::Make(Library::DrawnIconSize, Library::DrawnIconSize, kRGBA_8888_SkColorType, kUnpremul_SkAlphaType) };

        if (pixels && size == info.computeMinByteSize() && Library::Get())
            Library::Get()->setDrawnIcon(*uri, SkPixmap(info, pixels, info.minRowBytes()));

        g_free(pixels);
    }, new std::string(uri));
}

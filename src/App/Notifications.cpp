#include <App/Notifications.h>
#include <App/App.h>
#include <App/BrowserWindow.h>
#include <App/Library.h>
#include <App/Push.h>
#include <CZ/AK/Web/AKWebPlatform.h>
#include <CZ/Core/CZWeak.h>
#include <CZ/skia/core/SkBitmap.h>
#include <CZ/skia/core/SkCanvas.h>
#include <CZ/skia/core/SkImage.h>
#include <CZ/skia/core/SkRRect.h>
#include <CZ/skia/core/SkStream.h>
#include <CZ/skia/encode/SkPngEncoder.h>
#include <algorithm>
#include <chrono>
#include <cstring>
#include <filesystem>

using namespace CZ;
using namespace VY;
using AKWebPlatform::Callback;

static Notifications *s_notifications { nullptr };

std::string Notifications::OriginOf(const char *uri) noexcept
{
    if (!uri || !*uri)
        return {};

    WebKitSecurityOrigin *origin { webkit_security_origin_new_for_uri(uri) };
    char *text { webkit_security_origin_to_string(origin) };
    const std::string result { text ? text : "" };
    g_free(text);
    webkit_security_origin_unref(origin);
    return result;
}

bool Notifications::MayShow(const char *uri) noexcept
{
    const auto &sites { Library::Get()->notificationSites() };
    const auto it { sites.find(OriginOf(uri)) };
    return it != sites.end() && it->second;
}

/// The notification center reads a little markup in it.
static std::string Escaped(const std::string &text) noexcept
{
    char *escaped { g_markup_escape_text(text.c_str(), -1) };
    const std::string result { escaped };
    g_free(escaped);
    return result;
}

Notifications::Notifications(WebKitNetworkSession *session) noexcept : m_session(session), m_center(SVNotificationsClient::GetOrMake())
{
    s_notifications = this;
    WebKitWebContext *context { webkit_web_context_get_default() };

    g_signal_connect(context, "initialize-notification-permissions", Callback(+[](WebKitWebContext*, Notifications *self){ self->tellPermissions(); }), this);
    g_signal_connect(context, "show-notification", Callback(+[](WebKitWebContext*, WebKitNotification *notification, Notifications *self) -> gboolean {
        return self->show(notification, nullptr);
    }), this);

    // The service worker of a site, after its notification was clicked
    g_signal_connect(session, "open-window", Callback(+[](WebKitNetworkSession*, const char *uri, Notifications *self) -> WebKitWebView* {
        BrowserWindow *window { App::Active() };

        // Started only to show it
        if (!window)
        {
            window = &App::NewWindow(uri);
            window->activate(std::exchange(self->m_openToken, {}));
            return window->current()->webView();
        }

        AKWebView &view { window->newTab(uri) };
        window->activate(std::exchange(self->m_openToken, {}));
        return view.webView();
    }), this);

    if (!m_center)
        return;

    m_center->onActivationToken.subscribe(this, [this](UInt32 id, const std::string &token){
        if (Shown *shown { find(id) })
            shown->token = token;
    });
    m_center->onActionInvoked.subscribe(this, [this](UInt32 id, const std::string&){ clicked(id); });
    m_center->onClosed.subscribe(this, [this](UInt32 id, SVNotification::CloseReason){
        Shown *shown { find(id) };

        if (!shown)
            return;

        WebKitNotification *handle { WEBKIT_NOTIFICATION(g_object_ref(shown->handle)) };
        forget(handle);
        webkit_notification_close(handle); // The page is told
        g_object_unref(handle);
    });
}

Notifications::~Notifications() noexcept
{
    // They're still in the notification center
    std::vector<std::pair<UInt32, std::string>> shown;

    for (const auto &notification : m_shown)
        if (notification->id)
            shown.emplace_back(notification->id, notification->origin);

    if (Push::Get())
        Push::Get()->keepShown(shown);

    while (!m_shown.empty())
        forget(m_shown.back()->handle);

    g_signal_handlers_disconnect_by_data(webkit_web_context_get_default(), this);
    g_signal_handlers_disconnect_by_data(m_session, this);
    s_notifications = nullptr;
}

Notifications *Notifications::Get() noexcept { return s_notifications; }

bool Notifications::show(WebKitNotification *notification, WebKitWebView *web) noexcept
{
    if (!m_center)
        return false;

    const char *origin { webkit_notification_get_origin(notification) }, *title { webkit_notification_get_title(notification) }, *body { webkit_notification_get_body(notification) };
    const auto &shown { m_shown.emplace_back(std::make_unique<Shown>()) };
    shown->handle = WEBKIT_NOTIFICATION(g_object_ref(notification));
    shown->web = web;
    shown->origin = origin ? origin : "";

    if (web)
        g_object_add_weak_pointer(G_OBJECT(web), reinterpret_cast<gpointer*>(&shown->web));

    // By the page, or replaced by another one with its tag
    g_signal_connect(notification, "closed", Callback(+[](WebKitNotification *notification, Notifications *self){
        for (const auto &shown : self->m_shown)
            if (shown->handle == notification && shown->id)
                self->m_center->close(shown->id);

        self->forget(notification);
    }), this);

    // Which site it's from: the app is always Voyager
    SVNotification n;
    n.appName = "Voyager";
    n.appIcon = n.desktopEntry = "org.cuarzo.Voyager";

    // Its logo, once it's known
    std::error_code error;

    if (const auto icon { Library::Get()->notificationIcon(OriginOf(origin)) }; std::filesystem::exists(icon, error))
        n.appIcon = icon;

    n.summary = title ? title : "";
    n.body = Escaped(App::HostOf(shown->origin) + (body && *body ? "\n" + std::string(body) : ""));
    n.actions = { { "default", "Show" } };

    m_center->send(n, [weak = CZWeak<Notifications>(this), notification](UInt32 id){
        if (!weak || !id)
            return;

        for (const auto &shown : weak->m_shown)
            if (shown->handle == notification && !shown->id)
                return void(shown->id = id);

        weak->m_center->close(id); // Closed by the page meanwhile
    });
    return true;
}

Notifications::Shown *Notifications::find(UInt32 id) noexcept
{
    const auto it { std::find_if(m_shown.begin(), m_shown.end(), [id](const auto &shown){ return id && shown->id == id; }) };
    return it == m_shown.end() ? nullptr : it->get();
}

void Notifications::forget(WebKitNotification *handle) noexcept
{
    const auto it { std::find_if(m_shown.begin(), m_shown.end(), [handle](const auto &shown){ return shown->handle == handle; }) };

    if (it == m_shown.end())
        return;

    const std::unique_ptr<Shown> shown { std::move(*it) };
    m_shown.erase(it);

    if (shown->web)
        g_object_remove_weak_pointer(G_OBJECT(shown->web), reinterpret_cast<gpointer*>(&shown->web));

    g_signal_handlers_disconnect_by_data(handle, this);
    g_object_unref(handle);
}

void Notifications::clicked(UInt32 id) noexcept
{
    Shown *shown { find(id) };

    if (!shown)
        return;

    WebKitNotification *handle { WEBKIT_NOTIFICATION(g_object_ref(shown->handle)) };
    m_openToken = shown->token;

    // Its page, or another one of the site
    App::ShowPage(shown->web, shown->origin, shown->token);

    // Out of the notification center already. The site closes it when it wants
    forget(handle);
    webkit_notification_clicked(handle);
    g_object_unref(handle);

    if (Push::Get())
        Push::Get()->quitWhenIdle();
}

/* ---------------------------------------- Logos ---------------------------------------- */

static constexpr int IconSize { 128 };

/// Written as a square picture. The ones that fill it (made for phones, that cut them) get round corners, as the icons of the apps.
static void SaveIcon(const std::string &origin, const SkPixmap &pixels) noexcept
{
    const auto &sites { Library::Get()->notificationSites() };
    SkBitmap icon;

    // Denied meanwhile
    if (const auto it { sites.find(origin) }; (it != sites.end() && !it->second) || pixels.width() <= 0 || pixels.height() <= 0 || !icon.tryAllocN32Pixels(IconSize, IconSize))
        return;

    const auto solid { [&pixels](int x, int y){ return pixels.getAlphaf(x, y) > 0.98f; } };
    const int right { pixels.width() - 1 }, bottom { pixels.height() - 1 };
    const float scale { float(IconSize) / float(std::max(pixels.width(), pixels.height())) };
    const SkRect rect { SkRect::MakeXYWH((IconSize - pixels.width() * scale) / 2.f, (IconSize - pixels.height() * scale) / 2.f, pixels.width() * scale, pixels.height() * scale) };
    icon.eraseColor(SK_ColorTRANSPARENT);
    SkCanvas canvas { icon };

    if (solid(0, 0) && solid(right, 0) && solid(0, bottom) && solid(right, bottom))
        canvas.clipRRect(SkRRect::MakeRectXY(rect, IconSize * 0.225f, IconSize * 0.225f), true);

    canvas.drawImageRect(SkImages::RasterFromPixmapCopy(pixels), rect, SkSamplingOptions(SkCubicResampler::Mitchell()));

    const std::filesystem::path file { Library::Get()->notificationIcon(origin) };
    std::error_code error;
    std::filesystem::create_directories(file.parent_path(), error);
    SkFILEWStream out { file.c_str() };

    if (!out.isValid() || !SkPngEncoder::Encode(&out, icon.pixmap(), {}))
        std::filesystem::remove(file, error);
}

/// The one of the tabs, usually small.
static void SaveFavicon(const std::string &origin, WebKitWebView *web) noexcept
{
    WebKitImageList *icons { webkit_web_view_get_page_icons(web) };
    WebKitImage *largest { nullptr };

    for (gsize i = 0; icons && i < webkit_image_list_get_length(icons); i++)
        if (WebKitImage *image { webkit_image_list_get(icons, i) }; !largest || webkit_image_get_width(image) > webkit_image_get_width(largest))
            largest = image;

    GBytes *bytes { largest ? webkit_image_as_bytes(largest) : nullptr };

    if (!bytes)
        return;

    const SkPixmap pixels { SkImageInfo::Make(webkit_image_get_width(largest), webkit_image_get_height(largest), kBGRA_8888_SkColorType, kPremul_SkAlphaType),
                            g_bytes_get_data(bytes, nullptr), webkit_image_get_stride(largest) };

    if (g_bytes_get_size(bytes) >= pixels.rowBytes() * size_t(pixels.height()))
        SaveIcon(origin, pixels);
}

void Notifications::KeepIcon(WebKitWebView *web) noexcept
{
    // The page's process reads the picture: here come only its pixels
    static constexpr const char *Script { R"JS(
const found = [];
const add = (address, sizes, usual) => {
    const size = /any/i.test(sizes) ? 512 : Math.max(0, ...(sizes || '').split(/\s+/).map(s => parseInt(s) || 0)) || usual;
    if (address) found.push({ address, size });
};
for (const link of document.querySelectorAll('link[rel~="apple-touch-icon"], link[rel~="apple-touch-icon-precomposed"]'))
    add(link.href, link.getAttribute('sizes'), 180);
for (const link of document.querySelectorAll('link[rel~="icon"]'))
    add(link.href, link.getAttribute('sizes'), /svg/.test(link.type) || /\.svg$/.test(link.href) ? 512 : 32);
const get = address => fetch(address, { signal: AbortSignal.timeout(5000) });
try {
    const manifest = document.querySelector('link[rel~="manifest"]')?.href;
    if (manifest)
        for (const icon of (await (await get(manifest)).json()).icons ?? [])
            if (!icon.purpose || /any/.test(icon.purpose))
                add(new URL(icon.src, manifest).href, icon.sizes, 0);
} catch {}
// The first ones that are large enough, in their order, and then the largest
found.sort((a, b) => Math.min(b.size, size) - Math.min(a.size, size));
const canvas = document.createElement('canvas');
canvas.width = canvas.height = size;
const brush = canvas.getContext('2d', { willReadFrequently: true });
brush.imageSmoothingQuality = 'high';
for (const { address } of found.filter(icon => icon.size >= 48).slice(0, 4)) {
    try {
        const answer = await get(address);
        const data = answer.ok ? await answer.blob() : null;
        if (!data || data.size > 2097152) continue;
        const image = new Image();
        image.src = URL.createObjectURL(data);
        await image.decode();
        const w = image.naturalWidth || size, h = image.naturalHeight || size, scale = size / Math.max(w, h);
        brush.clearRect(0, 0, size, size);
        brush.drawImage(image, (size - w * scale) / 2, (size - h * scale) / 2, w * scale, h * scale);
        URL.revokeObjectURL(image.src);
        const pixels = brush.getImageData(0, 0, size, size).data;
        if (!pixels.some((value, i) => i % 4 === 3 && value > 128)) continue;
        let text = '';
        for (let i = 0; i < pixels.length; i += 4096)
            text += String.fromCharCode(...pixels.subarray(i, i + 4096));
        return btoa(text);
    } catch {}
}
return '';
)JS" };

    const std::string origin { OriginOf(webkit_web_view_get_uri(web)) };

    if (!origin.starts_with("http"))
        return;

    std::error_code error;
    const auto written { std::filesystem::last_write_time(Library::Get()->notificationIcon(origin), error) };

    if (!error && std::filesystem::file_time_type::clock::now() - written < std::chrono::days(7))
        return;

    GVariantDict arguments;
    g_variant_dict_init(&arguments, nullptr);
    g_variant_dict_insert(&arguments, "size", "d", double(IconSize));

    webkit_web_view_call_async_javascript_function(web, Script, -1, g_variant_dict_end(&arguments), "voyager", nullptr, nullptr, [](GObject *object, GAsyncResult *result, gpointer data){
        const std::unique_ptr<std::string> origin { static_cast<std::string*>(data) };
        WebKitWebView *web { WEBKIT_WEB_VIEW(object) };
        JSCValue *value { webkit_web_view_call_async_javascript_function_finish(web, result, nullptr) };
        gsize size { 0 };
        guchar *pixels { nullptr };

        if (value)
        {
            char *text { jsc_value_to_string(value) };
            pixels = text && *text ? g_base64_decode(text, &size) : nullptr;
            g_free(text);
            g_object_unref(value);
        }

        if (Library::Get())
        {
            const SkImageInfo info { SkImageInfo::Make(IconSize, IconSize, kRGBA_8888_SkColorType, kUnpremul_SkAlphaType) };

            if (pixels && size == info.computeMinByteSize())
                SaveIcon(*origin, SkPixmap(info, pixels, info.minRowBytes()));
            else if (OriginOf(webkit_web_view_get_uri(web)) == *origin)
                SaveFavicon(*origin, web);
        }

        g_free(pixels);
    }, new std::string(origin));
}

/* ------------------------------------- Permissions ------------------------------------- */

void Notifications::tellPermissions() noexcept
{
    GList *allowed { nullptr }, *denied { nullptr };

    for (const auto &[origin, may] : Library::Get()->notificationSites())
    {
        GList *&list { may ? allowed : denied };
        list = g_list_prepend(list, webkit_security_origin_new_for_uri(origin.c_str()));
    }

    webkit_web_context_initialize_notification_permissions(webkit_web_context_get_default(), allowed, denied);

    for (GList *list : { allowed, denied })
        g_list_free_full(list, [](gpointer origin){ webkit_security_origin_unref(static_cast<WebKitSecurityOrigin*>(origin)); });
}

bool Notifications::answer(WebKitPermissionRequest *request, WebKitWebView *web) noexcept
{
    const auto &sites { Library::Get()->notificationSites() };
    const auto it { sites.find(OriginOf(webkit_web_view_get_uri(web))) };

    if (it == sites.end())
    {
        if (Library::Get()->settings().askNotifications)
            return false;

        // None can ask. It isn't remembered: it's about all of them
        webkit_permission_request_deny(request);
        return true;
    }

    it->second ? webkit_permission_request_allow(request) : webkit_permission_request_deny(request);
    return true;
}

void Notifications::allow(const std::string &uri, bool allowed) noexcept
{
    if (const std::string origin { OriginOf(uri.c_str()) }; !origin.empty())
    {
        Library::Get()->setNotificationSite(origin, allowed);

        if (!allowed && Push::Get())
            Push::Get()->forget(origin);
    }

    tellPermissions();
}

void Notifications::forget(const std::string &origin) noexcept
{
    Library::Get()->forgetNotificationSite(origin);

    if (Push::Get())
        Push::Get()->forget(origin);

    tellPermissions();
}

void Notifications::reset() noexcept
{
    Library::Get()->forgetNotificationSites();

    if (Push::Get())
        Push::Get()->forget({});

    tellPermissions();
}

bool Notifications::query(WebKitPermissionStateQuery *query) noexcept
{
    if (strcmp(webkit_permission_state_query_get_name(query), "notifications"))
        return false;

    char *origin { webkit_security_origin_to_string(webkit_permission_state_query_get_security_origin(query)) };
    const auto &sites { Library::Get()->notificationSites() };
    const auto it { sites.find(origin ? origin : "") };
    g_free(origin);
    webkit_permission_state_query_finish(query, it == sites.end() && Library::Get()->settings().askNotifications ? WEBKIT_PERMISSION_STATE_PROMPT : it != sites.end() && it->second ? WEBKIT_PERMISSION_STATE_GRANTED : WEBKIT_PERMISSION_STATE_DENIED);
    return true;
}

#include <App/Capture.h>
#include <App/App.h>
#include <CZ/Marco/Roles/MMenu.h>
#include <string>

using namespace CZ;
using namespace VY;

static constexpr char AllowedKey[] { "cz-voyager-capture-site" };

Capture Capture::Of(WebKitWebView *web) noexcept
{
    if (!web)
        return {};

    return { webkit_web_view_get_camera_capture_state(web),
             webkit_web_view_get_microphone_capture_state(web),
             webkit_web_view_get_display_capture_state(web) };
}

void Capture::Watch(WebKitWebView *web, GCallback changed, gpointer data) noexcept
{
    for (const char *signal : { "notify::camera-capture-state", "notify::microphone-capture-state", "notify::display-capture-state" })
        g_signal_connect(web, signal, changed, data);
}

bool Capture::any() const noexcept
{
    return camera != WEBKIT_MEDIA_CAPTURE_STATE_NONE || microphone != WEBKIT_MEDIA_CAPTURE_STATE_NONE || screen != WEBKIT_MEDIA_CAPTURE_STATE_NONE;
}

bool Capture::active() const noexcept
{
    return camera == WEBKIT_MEDIA_CAPTURE_STATE_ACTIVE || microphone == WEBKIT_MEDIA_CAPTURE_STATE_ACTIVE || screen == WEBKIT_MEDIA_CAPTURE_STATE_ACTIVE;
}

const char *Capture::icon() const noexcept
{
    // The most private of the ones that aren't paused
    if (screen == WEBKIT_MEDIA_CAPTURE_STATE_ACTIVE)     return "screen_share";
    if (camera == WEBKIT_MEDIA_CAPTURE_STATE_ACTIVE)     return "videocam";
    if (microphone == WEBKIT_MEDIA_CAPTURE_STATE_ACTIVE) return "mic";
    if (camera == WEBKIT_MEDIA_CAPTURE_STATE_MUTED)      return "videocam_off";
    if (microphone == WEBKIT_MEDIA_CAPTURE_STATE_MUTED)  return "mic_off";
    return "stop_screen_share";
}

void Capture::fill(MMenu &menu, const std::function<WebKitWebView*()> &web) const noexcept
{
    struct Device
    {
        WebKitMediaCaptureState state;
        void (*set)(WebKitWebView*, WebKitMediaCaptureState);
        const char *pause, *resume, *stop;
    };

    const Device devices[] {
        { camera, &webkit_web_view_set_camera_capture_state, "Pause Camera", "Resume Camera", "Stop Using Camera" },
        { microphone, &webkit_web_view_set_microphone_capture_state, "Mute Microphone", "Unmute Microphone", "Stop Using Microphone" },
        { screen, &webkit_web_view_set_display_capture_state, "Pause Screen Sharing", "Resume Screen Sharing", "Stop Sharing Screen" }
    };

    const auto add { [&](const char *title, const Device &device, WebKitMediaCaptureState state){
        menu.addAction(title, [web, set = device.set, state]{
            if (WebKitWebView *view { web() })
                set(view, state);
        });
    } };

    for (const Device &device : devices)
        if (device.state == WEBKIT_MEDIA_CAPTURE_STATE_ACTIVE)
            add(device.pause, device, WEBKIT_MEDIA_CAPTURE_STATE_MUTED);
        else if (device.state == WEBKIT_MEDIA_CAPTURE_STATE_MUTED)
            add(device.resume, device, WEBKIT_MEDIA_CAPTURE_STATE_ACTIVE);

    menu.addDivider();

    for (const Device &device : devices)
        if (device.state != WEBKIT_MEDIA_CAPTURE_STATE_NONE)
            add(device.stop, device, WEBKIT_MEDIA_CAPTURE_STATE_NONE);
}

void Capture::Allow(WebKitWebView *web) noexcept
{
    const char *uri { webkit_web_view_get_uri(web) };
    g_object_set_data_full(G_OBJECT(web), AllowedKey, g_strdup(App::HostOf(uri ? uri : "").c_str()), g_free);
}

bool Capture::Allowed(WebKitWebView *web) noexcept
{
    const char *uri { webkit_web_view_get_uri(web) };
    const auto *site { static_cast<const char*>(g_object_get_data(G_OBJECT(web), AllowedKey)) };
    return site && App::HostOf(uri ? uri : "") == site;
}

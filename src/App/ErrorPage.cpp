#include <App/ErrorPage.h>
#include <App/App.h>
#include <string_view>

using namespace VY;

/* ------------------------------------------ Page ------------------------------------------ */

// Each thing that moves is a layer of its own: WebKit moves and fades them without drawing them again
static constexpr std::string_view Style { R"html(
:root { color-scheme: dark; }
* { box-sizing: border-box; }
html, body { height: 100%; margin: 0; }
body {
    display: flex; flex-direction: column; align-items: center; justify-content: safe center;
    padding: 24px; overflow-x: hidden;
    background: #081238 linear-gradient(#060d2a, #0d2260 65%, #1d4aa6) fixed;
    color: #fff; font: 15px/1.5 Inter, system-ui, sans-serif; text-align: center;
    cursor: default; -webkit-user-select: none;
}
h1 { margin: 8px 0; font-size: 26px; font-weight: 700; line-height: 1.25; }
p { text-wrap: balance; max-width: 520px; margin: 0 0 8px; color: #c9d8f7; overflow-wrap: anywhere; }
p b { color: #fff; font-weight: 600; }
small { max-width: 520px; margin-top: 20px; color: #a3b9e6; font-size: 12px; overflow-wrap: anywhere; -webkit-user-select: text; }
button {
    margin-top: 16px; padding: 7px 20px; border: 0; border-radius: 8px;
    background: #fff; color: #12327e; font: 600 14px Inter, system-ui, sans-serif;
}
button:active { background: #d5e2fb; }
button:focus-visible { outline: 3px solid #7fb4ff; outline-offset: 2px; }

#scene { position: relative; flex: none; width: 640px; height: 380px; }
#scene svg, #probe { position: absolute; overflow: visible; }
#stars { left: 0; top: 0; }
#earth { left: 30px; top: 22px; animation: float 7s ease-in-out infinite; }
#probe { left: 300px; top: 60px; width: 320px; height: 300px; animation: drift 6s ease-in-out infinite; }
#probe svg { left: 0; top: 0; }
#probe .eyes { animation: blink 5s infinite; transform-origin: 201px 170px; }
#probe .sweat { animation: sweat 3s ease-in infinite; }

.wave { left: 0; top: 0; opacity: 0; animation: 5s linear infinite; }
.wave path { fill: none; stroke-width: 6; stroke-linecap: round; }
.down { animation-name: down; } .down path { stroke: #8be0a4; }
.up   { animation-name: up; }   .up path   { stroke: #ffd479; }
.w1 { animation-delay: .5s; } .w2 { animation-delay: 1s; }
.up { animation-delay: 2.2s; } .up.w1 { animation-delay: 2.7s; } .up.w2 { animation-delay: 3.2s; }

/* They fade before the middle: neither reaches the other one */
@keyframes down {
    0% { transform: translate(168px, 118px) rotate(23deg) scale(.45); opacity: 0; }
    5%, 18% { opacity: 1; }
    30% { transform: translate(262px, 158px) rotate(23deg) scale(1); opacity: 0; }
    100% { transform: translate(262px, 158px) rotate(23deg) scale(1); opacity: 0; }
}
@keyframes up {
    0% { transform: translate(382px, 194px) rotate(203deg) scale(.45); opacity: 0; }
    5%, 18% { opacity: 1; }
    30% { transform: translate(288px, 154px) rotate(203deg) scale(1); opacity: 0; }
    100% { transform: translate(288px, 154px) rotate(203deg) scale(1); opacity: 0; }
}
@keyframes float { 50% { transform: translateY(5px); } }
@keyframes drift { 50% { transform: translate(5px, -9px) rotate(2.5deg); } }
@keyframes blink { 0%, 94%, 100% { transform: rotate(-20deg) scaleY(1) rotate(20deg); } 97% { transform: rotate(-20deg) scaleY(.1) rotate(20deg); } }
@keyframes sweat { 0% { transform: translate(-2px, -3px); opacity: 0; } 25% { opacity: 1; } 80%, 100% { transform: translate(6px, 10px); opacity: 0; } }

@media (prefers-reduced-motion: reduce) {
    #scene * { animation: none !important; }
    .down { opacity: .9; transform: translate(190px, 127px) rotate(23deg) scale(.6); }
    .down.w1 { opacity: .5; transform: translate(222px, 141px) rotate(23deg) scale(.8); }
    .up { opacity: .9; transform: translate(360px, 185px) rotate(203deg) scale(.6); }
    .up.w1 { opacity: .5; transform: translate(328px, 171px) rotate(203deg) scale(.8); }
}
@media (max-width: 680px), (max-height: 640px) { #scene { zoom: .7; } }
@media (max-width: 480px), (max-height: 480px) { #scene { zoom: .5; } }
)html" };

// The probe is the one of the logo (data/org.cuarzo.Voyager.svg), with its antenna seen from the side to have room for the face
static constexpr std::string_view Scene { R"html(
<div id="scene" role="img" aria-label="The Voyager probe, worried, and the Earth send each other signals that never arrive">
<svg id="stars" width="640" height="380" fill="#fff">
    <circle cx="20" cy="190" r="1.6" opacity=".7"/><circle cx="74" cy="300" r="2.2" opacity=".9"/><circle cx="168" cy="250" r="1.4" opacity=".6"/>
    <circle cx="232" cy="38" r="2" opacity=".8"/><circle cx="256" cy="330" r="1.8" opacity=".7"/><circle cx="330" cy="82" r="1.4" opacity=".6"/>
    <circle cx="404" cy="20" r="2.2" opacity=".9"/><circle cx="520" cy="48" r="1.5" opacity=".7"/><circle cx="612" cy="92" r="2" opacity=".85"/>
    <circle cx="628" cy="262" r="1.5" opacity=".6"/><circle cx="350" cy="352" r="2" opacity=".8"/><circle cx="196" cy="180" r="1.3" opacity=".5"/>
    <path d="M300 14l2.4 6.6 6.6 2.4-6.6 2.4-2.4 6.6-2.4-6.6-6.6-2.4 6.6-2.4zM128 330l2 5.4 5.4 2-5.4 2-2 5.4-2-5.4-5.4-2 5.4-2z"/>
</svg>

<svg class="wave down" width="1" height="1"><path d="M0 -26A34 34 0 0 1 0 26"/></svg>
<svg class="wave down w1" width="1" height="1"><path d="M0 -26A34 34 0 0 1 0 26"/></svg>
<svg class="wave down w2" width="1" height="1"><path d="M0 -26A34 34 0 0 1 0 26"/></svg>
<svg class="wave up" width="1" height="1"><path d="M0 -26A34 34 0 0 1 0 26"/></svg>
<svg class="wave up w1" width="1" height="1"><path d="M0 -26A34 34 0 0 1 0 26"/></svg>
<svg class="wave up w2" width="1" height="1"><path d="M0 -26A34 34 0 0 1 0 26"/></svg>

<svg id="earth" width="140" height="140" viewBox="-70 -70 140 140">
    <defs>
        <radialGradient id="sea" cx=".36" cy=".3" r=".8"><stop offset="0" stop-color="#6fc3ff"/><stop offset="1" stop-color="#1c62cf"/></radialGradient>
        <clipPath id="globe"><circle r="54"/></clipPath>
    </defs>
    <circle r="62" fill="#7cc4ff" opacity=".18"/>
    <circle r="54" fill="url(#sea)"/>
    <g clip-path="url(#globe)" fill="#62c97b">
        <path d="M-58 -30C-46 -52 -22 -58 -6 -50C2 -44 -10 -38 -14 -30C-18 -22 -30 -24 -34 -16C-38 -8 -50 -10 -60 -12Z"/>
        <path d="M20 -56C36 -52 52 -36 58 -16C48 -12 42 -22 32 -24C22 -26 14 -34 18 -42Z"/>
        <path d="M-40 34C-28 24 -14 32 -10 42C-8 52 -18 60 -28 58Z"/><path d="M34 22C44 16 58 20 58 30C52 44 40 48 32 42C26 36 26 28 34 22Z"/>
    </g>
    <g fill="none" stroke="#0c2d6b" stroke-width="3.4" stroke-linecap="round">
        <path d="M-25 -11L-13 -16M25 -11L13 -16M-8 23Q0 15 8 23"/>
    </g>
    <g fill="#0c2d6b"><ellipse cx="-17" cy="1" rx="4.6" ry="6.4"/><ellipse cx="17" cy="1" rx="4.6" ry="6.4"/></g>
    <g fill="#fff"><circle cx="-15.4" cy="-1.6" r="1.8"/><circle cx="18.6" cy="-1.6" r="1.8"/></g>
</svg>

<div id="probe">
<svg width="320" height="300" viewBox="-160 -150 320 300">
    <defs>
        <linearGradient id="bowl" x1="-240" y1="0" x2="240" y2="0" gradientUnits="userSpaceOnUse"><stop offset="0" stop-color="#fff"/><stop offset="1" stop-color="#b3caee"/></linearGradient>
        <linearGradient id="dish" x1="-240" y1="0" x2="240" y2="0" gradientUnits="userSpaceOnUse"><stop offset="0" stop-color="#94b5e8"/><stop offset="1" stop-color="#eaf2ff"/></linearGradient>
    </defs>
    <g transform="translate(20 -10) rotate(-34) scale(.44)" stroke-linecap="round" stroke-linejoin="round">
        <path fill="none" stroke="#dbe7fb" stroke-width="18" d="M-150 80H-318M150 80H300"/>
        <path fill="none" stroke="#dbe7fb" stroke-width="11" d="M30 200L112 400"/>
        <g fill="#fff" transform="translate(-318 80)"><rect x="-72" y="-25" width="44" height="50" rx="10"/><rect x="-22" y="-25" width="44" height="50" rx="10"/><rect x="28" y="-25" width="44" height="50" rx="10"/></g>
        <g transform="translate(312 80)"><rect x="-36" y="-36" width="72" height="72" rx="16" fill="#fff"/><circle r="15" fill="#5580c4"/></g>
        <rect x="-76" y="180" width="152" height="80" rx="16" fill="#7fa3dc"/>
        <path d="M-258 -44A258 262 0 0 0 258 -44Z" fill="url(#bowl)"/>
        <ellipse cy="-44" rx="258" ry="62" fill="#fff"/><ellipse cy="-44" rx="244" ry="53" fill="url(#dish)"/>
        <path fill="none" stroke="#5580c4" stroke-width="13" d="M0 -10L0 -174M-150 -62L0 -174M150 -62L0 -174"/>
        <circle cy="-174" r="32" fill="#fff"/>
        <g transform="rotate(14 0 90)">
            <g fill="#ff9fb0" opacity=".55"><ellipse cx="-118" cy="112" rx="24" ry="14"/><ellipse cx="118" cy="112" rx="24" ry="14"/></g>
            <path fill="none" stroke="#17336f" stroke-width="11" d="M-98 50Q-76 46 -54 32M98 50Q76 46 54 32"/>
            <path fill="none" stroke="#17336f" stroke-width="10" d="M-34 152Q-22 134 -10 146T14 146T34 150"/>
        </g>
    </g>
</svg>
<svg class="eyes" width="320" height="300" viewBox="-160 -150 320 300">
    <g transform="translate(20 -10) rotate(-34) scale(.44) rotate(14 0 90)">
        <ellipse cx="-64" cy="82" rx="21" ry="28" fill="#17336f"/><ellipse cx="64" cy="82" rx="21" ry="28" fill="#17336f"/>
        <g fill="#fff"><circle cx="-72" cy="72" r="8.5"/><circle cx="56" cy="72" r="8.5"/><circle cx="-57" cy="94" r="4.5"/><circle cx="71" cy="94" r="4.5"/></g>
    </g>
</svg>
<svg class="sweat" width="320" height="300" viewBox="-160 -150 320 300">
    <g transform="translate(20 -10) rotate(-34) scale(.44)"><path d="M178 24C194 48 200 60 200 72A22 22 0 0 1 156 72C156 60 162 48 178 24Z" fill="#6cc4ff"/></g>
</svg>
</div>
</div>
)html" };

static std::string Escape(const std::string &text) noexcept
{
    char *escaped { g_markup_escape_text(text.c_str(), gssize(text.size())) };
    std::string out { escaped };
    g_free(escaped);
    return out;
}

namespace
{
    struct Problem
    {
        std::string title;
        std::string text;        ///< HTML
        std::string advice {};   ///< HTML
        bool connection { true }; ///< With the picture
    };
}

static void Load(WebKitWebView *web, const std::string &uri, const Problem &problem, const std::string &details) noexcept
{
    std::string html { "<!DOCTYPE html><html lang=\"en\"><head><meta charset=\"utf-8\"><meta name=\"viewport\" content=\"width=device-width\"><title>" };
    html += Escape(problem.title) + "</title><style>";
    html += Style;
    html += "</style></head><body>";

    if (problem.connection)
        html += Scene;

    html += "<h1>" + Escape(problem.title) + "</h1><p>" + problem.text + "</p>";

    if (!problem.advice.empty())
        html += "<p>" + problem.advice + "</p>";

    // Its own reload() would load about:blank, the address it has for its scripts
    html += "<button onclick=\"location.href='" + std::string(ErrorPage::Retry) + "'\">Try Again</button>";

    if (!details.empty())
        html += "<small>" + Escape(details) + "</small>";

    html += "</body></html>";
    webkit_web_view_load_alternate_html(web, html.c_str(), uri.c_str(), nullptr);
}

/* ------------------------------------------ Problems ------------------------------------------ */

/// This computer: it doesn't need the network.
static bool IsLocal(const std::string &host) noexcept
{
    return host == "localhost" || host.ends_with(".localhost") || host == "::1" || host.starts_with("127.");
}

static Problem ProblemOf(const std::string &uri, const GError *error) noexcept
{
    const std::string host { App::HostOf(uri) }, site { host.empty() ? "the site" : "<b>" + Escape(host) + "</b>" };
    const std::string retry { "It may be busy or down for a moment. Try again in a few minutes." };
    const char *domainName { g_quark_to_string(error->domain) };
    const std::string_view domain { domainName ? domainName : "" };

    if (g_error_matches(error, WEBKIT_NETWORK_ERROR, WEBKIT_NETWORK_ERROR_FILE_DOES_NOT_EXIST) || uri.starts_with("file:"))
        return { "Can’t Open the File", "<b>" + Escape(uri) + "</b> doesn’t exist or can’t be read.", "It may have been moved, renamed or deleted.", false };

    if (g_error_matches(error, WEBKIT_NETWORK_ERROR, WEBKIT_NETWORK_ERROR_UNKNOWN_PROTOCOL) || g_error_matches(error, WEBKIT_POLICY_ERROR, WEBKIT_POLICY_ERROR_CANNOT_SHOW_URI))
        return { "Can’t Open the Address", "Voyager doesn’t know how to open <b>" + Escape(uri) + "</b>.", "Check that it’s written correctly.", false };

    if (g_error_matches(error, WEBKIT_POLICY_ERROR, WEBKIT_POLICY_ERROR_CANNOT_USE_RESTRICTED_PORT))
        return { "Address Not Allowed", "The port in the address of " + site + " is reserved for something other than web pages, so Voyager doesn’t open it.", "", false };

    if (error->domain == WEBKIT_POLICY_ERROR)
        return { "Can’t Open the Page", "Voyager can’t show what’s at " + site + ".", "", false };

    if (!IsLocal(host) && !g_network_monitor_get_network_available(g_network_monitor_get_default()))
        return { "You’re Not Connected to the Internet", "This computer has no network connection, so " + site + " can’t be reached.",
                 "Check that Wi‑Fi is on, or that the network cable is plugged in." };

    if (g_error_matches(error, G_RESOLVER_ERROR, G_RESOLVER_ERROR_NOT_FOUND) || g_error_matches(error, G_IO_ERROR, G_IO_ERROR_HOST_NOT_FOUND))
        return { "Can’t Find the Server", "There’s no server called " + site + ".", "Check that the address is written correctly. If it is, the site may no longer exist." };

    if (error->domain == G_RESOLVER_ERROR)
        return { "Can’t Find the Server", "The address of " + site + " couldn’t be looked up, because the network’s name service (DNS) isn’t answering.",
                 "Check your internet connection, or restart the router if other sites don’t open either." };

    if (g_error_matches(error, G_IO_ERROR, G_IO_ERROR_CONNECTION_REFUSED))
        return { "Can’t Connect to the Server", "The server of " + site + " was found, but it refused the connection.",
                 IsLocal(host) ? "Check that the program that serves it is running, and the port in the address." : retry };

    if (g_error_matches(error, G_IO_ERROR, G_IO_ERROR_TIMED_OUT) || (error->domain == WEBKIT_NETWORK_ERROR && std::string_view(error->message) == "Request timed out"))
        return { "The Server Isn’t Answering", "The server of " + site + " took too long to answer.", retry };

    if (g_error_matches(error, G_IO_ERROR, G_IO_ERROR_HOST_UNREACHABLE) || g_error_matches(error, G_IO_ERROR, G_IO_ERROR_NETWORK_UNREACHABLE))
        return { "Can’t Reach the Server", "There’s no way to get to the server of " + site + " from this network.",
                 "Check your internet connection, and the VPN if the site needs one." };

    if (error->domain == G_IO_ERROR && error->code >= G_IO_ERROR_PROXY_FAILED && error->code <= G_IO_ERROR_PROXY_NOT_ALLOWED)
        return { "Can’t Connect to the Proxy", "This network goes through a proxy server, and it didn’t let Voyager reach " + site + ".",
                 "Check the proxy in the network’s settings." };

    if (g_error_matches(error, G_IO_ERROR, G_IO_ERROR_CONNECTION_CLOSED) || g_error_matches(error, G_IO_ERROR, G_IO_ERROR_PARTIAL_INPUT))
        return { "The Connection Was Lost", "The server of " + site + " closed the connection before sending the whole page.", retry };

    if (error->domain == G_TLS_ERROR)
        return { "Can’t Make a Secure Connection", "Voyager and the server of " + site + " couldn’t agree on how to encrypt the connection.",
                 "The site may not support secure connections, or be badly configured." };

    // WebKit gives no code for this one, only the text. libsoup isn't linked: its code is SOUP_SESSION_ERROR_TOO_MANY_REDIRECTS
    if (std::string_view(error->message).starts_with("Load cannot follow more than") || (domain == "soup-session-error-quark" && error->code == 2))
        return { "Too Many Redirects", site + " keeps sending Voyager from one address to another, without ever showing a page.",
                 "Its cookies may be the cause: clearing them in Voyager’s settings may help.", false };

    return { "Can’t Open the Page", "Something went wrong while connecting to " + site + ".", "Check your internet connection and try again." };
}

bool ErrorPage::Show(WebKitWebView *web, const std::string &uri, const GError *error) noexcept
{
    // Stopped, or another page was opened meanwhile, or it's a download or a video, which are loaded in another way
    if (g_error_matches(error, WEBKIT_NETWORK_ERROR, WEBKIT_NETWORK_ERROR_CANCELLED) || g_error_matches(error, G_IO_ERROR, G_IO_ERROR_CANCELLED) ||
        g_error_matches(error, WEBKIT_MEDIA_ERROR, WEBKIT_MEDIA_ERROR_WILL_HANDLE_LOAD) ||
        g_error_matches(error, WEBKIT_POLICY_ERROR, WEBKIT_POLICY_ERROR_FRAME_LOAD_INTERRUPTED_BY_POLICY_CHANGE))
        return false;

    Load(web, uri, ProblemOf(uri, error), error->message ? error->message : "");
    return true;
}

void ErrorPage::ShowCertificate(WebKitWebView *web, const std::string &uri, GTlsCertificateFlags errors) noexcept
{
    const std::string host { App::HostOf(uri) }, site { "<b>" + Escape(host) + "</b>" };
    Problem problem { "The Connection Isn’t Private", "", "Voyager didn’t open the page: someone could be reading or changing what you send and receive." };

    if (errors & G_TLS_CERTIFICATE_BAD_IDENTITY)
        problem.text = "The server says it’s " + site + ", but its certificate belongs to another site.";
    else if (errors & G_TLS_CERTIFICATE_REVOKED)
        problem.text = "The certificate of " + site + " was revoked by who issued it.";
    else if (errors & (G_TLS_CERTIFICATE_EXPIRED | G_TLS_CERTIFICATE_NOT_ACTIVATED))
    {
        problem.text = "The certificate of " + site + (errors & G_TLS_CERTIFICATE_EXPIRED ? " has expired." : " isn’t valid yet.");
        problem.advice += " If it happens with many sites, check the date and time of this computer.";
    }
    else if (errors & G_TLS_CERTIFICATE_UNKNOWN_CA)
        problem.text = "The certificate of " + site + " was issued by someone this computer doesn’t trust.";
    else
        problem.text = "The certificate of " + site + " isn’t valid, so there’s no way to know that it’s really that site.";

    Load(web, uri, problem, "");
}

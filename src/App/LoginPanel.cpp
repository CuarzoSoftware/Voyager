#include <App/LoginPanel.h>
#include <App/App.h>
#include <PasswordMessages.h>
#include <CZ/AK/AKTheme.h>
#include <CZ/AK/Nodes/AKFontIcon.h>
#include <CZ/AK/Web/AKWebView.h>
#include <CZ/Core/Events/CZKeyboardKeyEvent.h>
#include <CZ/Core/Events/CZLayoutEvent.h>
#include <CZ/Core/Events/CZPointerButtonEvent.h>
#include <CZ/Core/Events/CZPointerMoveEvent.h>
#include <algorithm>
#include <cmath>
#include <linux/input-event-codes.h>

using namespace CZ;
using namespace VY;
using Status = SVPasswords::Status;

static constexpr size_t MaxLogins { 8 };
static constexpr float MinWidth { 250.f }, MaxWidth { 420.f }, RowHeight { 26.f }, Margin { 4.f };

class LoginPanel::Row final : public AKRoundSolidColor
{
public:
    Row(LoginPanel &panel, int index, const std::string &icon, const std::string &name, const std::string &detail) noexcept :
        AKRoundSolidColor(CZAdaptiveColor(0), CZBorderRadius::Make(5), &panel), m_panel(panel), m_index(index), m_icon(icon, 16, this)
    {
        layout().setFlexDirection(YGFlexDirectionRow);
        layout().setAlignItems(YGAlignCenter);
        layout().setHeight(RowHeight);
        layout().setPadding(YGEdgeHorizontal, 8.f);
        layout().setGap(YGGutterColumn, 7.f);
        m_icon.setPassive();

        for (AKText *text : { &m_name, &m_detail })
        {
            text->setPassive();
            text->setFontSize(13.f);
            text->setTruncates(true);
            text->layout().setFlexShrink(1.f);
        }

        m_name.setText(name);
        m_detail.setText(detail);
        m_detail.setVisible(!detail.empty());
        m_detail.layout().setFlexShrink(0.f);
        setSelected(false);
    }

    void setSelected(bool selected) noexcept
    {
        setBackgroundColor(selected ? AKTheme::ControlAccent : CZAdaptiveColor(0));
        m_name.setTextColor(selected ? AKTheme::White : AKTheme::Label);
        m_detail.setTextColor(selected ? CZAdaptiveColor(0xCCFFFFFF) : AKTheme::SecondaryLabel);
        m_icon.setColor(selected ? AKTheme::White : AKTheme::SecondaryLabel);
    }

protected:
    // With the press: it takes the keyboard focus from the page, which closes the panel
    void pointerButtonEvent(const CZPointerButtonEvent &e) override
    {
        AKRoundSolidColor::pointerButtonEvent(e);

        if (e.button == BTN_LEFT && e.pressed)
            m_panel.choose(size_t(m_index));
    }

    // Not when it only appears below the pointer
    void pointerMoveEvent(const CZPointerMoveEvent &e) override
    {
        AKRoundSolidColor::pointerMoveEvent(e);
        m_panel.select(m_index);
    }

private:
    LoginPanel &m_panel;
    int m_index;
    AKFontIcon m_icon;
    AKText m_name { "", this }, m_detail { "", this };
};

LoginPanel::LoginPanel(AKNode *parent) noexcept : AKRoundSolidColor(CZAdaptiveColor(0), CZBorderRadius::Make(8), parent)
{
    setStrokeColor(CZAdaptiveColor(0x33000000, 0x33FFFFFF));
    setStrokeWidth(1);
    layout().setPositionType(YGPositionTypeAbsolute);
    layout().setFlexDirection(YGFlexDirectionColumn);
    layout().setPadding(YGEdgeAll, 5.f);
    setCursor(CZCursorShape::Default);
    setVisible(false);
    addBackgroundEffect(&m_blur);
    m_blur.setMaterial(CZColorScheme::Light, { 1.8f, { 0.97f, 0.97f, 0.975f, 0.88f } });
    m_blur.setMaterial(CZColorScheme::Dark, { 1.8f, { 0.14f, 0.14f, 0.15f, 0.88f } });
    onLayoutChanged.subscribe(this, [this](const CZLayoutEvent&){
        const SkISize size { SkISize::Make(Int32(layout().calculatedWidth()), Int32(layout().calculatedHeight())) };
        m_blur.setRoundRectClip(CZRRect(SkIRect::MakeSize(size), 8, 8, 8, 8));
    });

    m_title.setPassive();
    m_title.setFontSize(11.f);
    m_title.setTruncates(true);
    m_title.setTextColor(AKTheme::SecondaryLabel);
    m_title.setFontStyle(SkFontStyle(SkFontStyle::kSemiBold_Weight, SkFontStyle::kNormal_Width, SkFontStyle::kUpright_Slant));
    m_title.layout().setMargin(YGEdgeHorizontal, 8.f);
    m_title.layout().setMargin(YGEdgeVertical, 3.f);
}

LoginPanel::~LoginPanel() noexcept = default;

/* ------------------------------------------ Page ------------------------------------------ */

std::string LoginPanel::OriginOf(WebKitWebView *web) noexcept
{
    const char *uri { web ? webkit_web_view_get_uri(web) : nullptr };

    if (!uri)
        return {};

    WebKitSecurityOrigin *origin { webkit_security_origin_new_for_uri(uri) };
    const std::string protocol { webkit_security_origin_get_protocol(origin) ? webkit_security_origin_get_protocol(origin) : "" };
    const std::string host { webkit_security_origin_get_host(origin) ? webkit_security_origin_get_host(origin) : "" };
    gchar *text { webkit_security_origin_to_string(origin) };
    const std::string out { text ? text : "" };
    g_free(text);
    webkit_security_origin_unref(origin);

    if (host.empty())
        return {};

    if (protocol == "https")
    {
        // The user may have gone on to a site whose certificate is wrong
        GTlsCertificate *certificate { nullptr };
        GTlsCertificateFlags errors { GTlsCertificateFlags(0) };
        return webkit_web_view_get_tls_info(web, &certificate, &errors) && !errors ? out : std::string();
    }

    // It doesn't go through the network
    const bool local { host == "localhost" || host.ends_with(".localhost") || host == "127.0.0.1" || host == "[::1]" || host == "::1" };
    return protocol == "http" && local ? out : std::string();
}

bool LoginPanel::messageReceived(AKWebView &view, WebKitUserMessage *message, int inset) noexcept
{
    const std::string name { webkit_user_message_get_name(message) };
    GVariant *parameters { webkit_user_message_get_parameters(message) };

    if (name == PasswordMessages::Left)
    {
        close();
        return true;
    }

    if (name != PasswordMessages::Field || !parameters || !g_variant_is_of_type(parameters, G_VARIANT_TYPE(PasswordMessages::FieldType)))
        return false;

    close();

    guint64 field;
    double x, y, width, height;
    gboolean password;
    g_variant_get(parameters, PasswordMessages::FieldType, &field, &x, &y, &width, &height, &password);
    m_origin = OriginOf(view.webView());

    // The numbers come from the page's process
    if (m_origin.empty() || !std::isfinite(x) || !std::isfinite(y) || !std::isfinite(width) || !std::isfinite(height))
        return true;

    m_view = &view;
    m_field = field;
    m_password = password;
    m_wanted = true;

    const double zoom { webkit_web_view_get_zoom_level(view.webView()) };
    const SkIRect page { view.worldRect() }, main { parent()->worldRect() };
    const float w { std::clamp(float(width * zoom), MinWidth, MaxWidth) };
    const float left { float(page.x() - main.x() + x * zoom) }, top { float(page.y() - main.y() + inset + (y + height) * zoom) + Margin };
    layout().setWidth(w);
    layout().setPosition(YGEdgeLeft, std::clamp(left, 0.f, std::max(0.f, float(main.width()) - w)));
    layout().setPosition(YGEdgeTop, std::clamp(top, float(inset), std::max(float(inset), float(main.height()) - 2.f * RowHeight)));
    find();
    return true;
}

void LoginPanel::pageChanged(WebKitWebView *web) noexcept
{
    if (!m_view || m_view->webView() != web)
        return;

    close();
    m_view = nullptr;
}

bool LoginPanel::current(UInt64 field) const noexcept { return m_view && m_field == field && OriginOf(m_view->webView()) == m_origin; }

/* ----------------------------------------- Logins ----------------------------------------- */

void LoginPanel::find() noexcept
{
    if (!m_passwords)
        m_passwords = SVPasswords::GetOrMake();

    m_passwords->find(m_origin, [this, alive = std::weak_ptr(m_alive), field = m_field](Status status, const std::vector<SVLogin> &logins){
        if (!alive.expired() && m_wanted && current(field))
            show(status, logins);
    });
}

void LoginPanel::show(Status status, const std::vector<SVLogin> &logins) noexcept
{
    close();
    const std::string site { App::HostOf(m_origin) };
    m_title.setText("Passwords for “" + (site.empty() ? m_origin : site) + "”");

    if (status == Status::Locked)
        addRow("lock", "Unlock Passwords…", "");

    for (const SVLogin &login : logins)
    {
        // Without a password there's nothing to fill but the name
        if ((!m_password && login.username.empty()) || m_logins.size() == MaxLogins)
            continue;

        m_logins.emplace_back(login);
        addRow("key", login.username.empty() ? "No user name" : login.username, m_password ? "••••••••" : "");
    }

    setVisible(!m_rows.empty());
}

void LoginPanel::addRow(const std::string &icon, const std::string &name, const std::string &detail) noexcept
{
    m_rows.emplace_back(std::make_unique<Row>(*this, int(m_rows.size()), icon, name, detail));
}

void LoginPanel::choose(size_t index) noexcept
{
    if (!m_view || index >= m_rows.size())
        return;

    // Later: the row chosen is what called this, and closing deletes it
    const auto alive { std::weak_ptr(m_alive) };
    const UInt64 field { m_field };

    if (index < m_logins.size())
        fill(m_logins[index]);
    else
        m_passwords->unlock(m_origin, [this, alive, field](Status status){
            if (!alive.expired() && status == Status::Ok && current(field))
            {
                m_view->setKeyboardFocus(true);
                m_wanted = true;
                find();
            }
        });

    setVisible(false);
}

void LoginPanel::fill(const SVLogin &login) noexcept
{
    if (!m_password)
        return send(login.username, {});

    m_passwords->password(login, [this, alive = std::weak_ptr(m_alive), field = m_field, username = login.username](Status, const auto &password){
        if (!alive.expired() && password && current(field))
            send(username, *password);
    });
}

void LoginPanel::send(const std::string &username, const std::string &password) noexcept
{
    webkit_web_view_send_message_to_page(m_view->webView(),
        webkit_user_message_new(PasswordMessages::Fill, g_variant_new(PasswordMessages::FillType, guint64(m_field), m_origin.c_str(), username.c_str(), password.c_str())),
        nullptr, nullptr, nullptr);
    m_view->setKeyboardFocus(true);
}

/* ------------------------------------------ Rows ------------------------------------------ */

void LoginPanel::close() noexcept
{
    setVisible(false);
    m_rows.clear();
    m_logins.clear();
    m_selected = -1;
    m_wanted = false;
}

void LoginPanel::select(int index) noexcept
{
    if (index == m_selected)
        return;

    m_selected = index;

    for (size_t i = 0; i < m_rows.size(); i++)
        m_rows[i]->setSelected(int(i) == index);
}

bool LoginPanel::key(const CZKeyboardKeyEvent &e) noexcept
{
    if (!visible() || m_rows.empty())
        return false;

    const int count { int(m_rows.size()) };

    switch (e.code)
    {
    case KEY_DOWN:
        select((m_selected + 1) % count);
        return true;
    case KEY_UP:
        select(m_selected <= 0 ? count - 1 : m_selected - 1);
        return true;
    case KEY_ESC:
        close();
        return true;
    case KEY_ENTER:
    case KEY_KPENTER:
        if (m_selected < 0)
            return false;

        choose(size_t(m_selected));
        return true;
    }

    return false;
}

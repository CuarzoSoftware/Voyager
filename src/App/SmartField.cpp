#include <App/SmartField.h>
#include <App/App.h>
#include <CZ/AK/AKTheme.h>
#include <CZ/Core/Events/CZPointerButtonEvent.h>
#include <CZ/Marco/Roles/MHelpTag.h>
#include <algorithm>
#include <linux/input-event-codes.h>

using namespace CZ;
using namespace VY;

SmartField::SmartField(AKNode *parent) noexcept : AKRoundSolidColor(CZAdaptiveColor(0x08000000, 0x14FFFFFF), CZBorderRadius::Make(6), parent)
{
    setStrokeColor(CZAdaptiveColor(0x1C000000, 0x1FFFFFFF));
    setStrokeWidth(1);
    setCursor(CZCursorShape::Text);
    layout().setHeight(28.f);

    // Centered in the whole field, not in what the button leaves
    m_site.setPassive();
    m_site.layout().setPositionType(YGPositionTypeAbsolute);
    m_site.layout().setPosition(YGEdgeAll, 0.f);
    m_site.layout().setPadding(YGEdgeHorizontal, 30.f);
    m_site.layout().setAlignItems(YGAlignCenter);
    m_site.layout().setJustifyContent(YGJustifyCenter);
    m_site.layout().setGap(YGGutterColumn, 4.f);
    m_icon.setPassive();
    m_icon.setColor(AKTheme::SecondaryLabel);
    m_icon.layout().setFlexShrink(0.f);
    m_text.setPassive();
    m_text.setFontSize(13.f);
    m_text.setTruncates(true);
    m_text.layout().setFlexShrink(1.f);

    m_reload.layout().setPositionType(YGPositionTypeAbsolute);
    m_reload.layout().setPosition(YGEdgeRight, 5.f);
    m_reload.layout().setPosition(YGEdgeTop, 4.f);
    m_reload.onClick.subscribe(this, [this](const auto &){ onReload.notify(); });
    MHelpTag::SetDynamic(&m_reload, [this]{ return m_loading ? MHelpTag::Tip { "Stop loading this page", "" } : MHelpTag::Tip { "Reload this page", "⌃R" }; });

    m_captureButton.layout().setPositionType(YGPositionTypeAbsolute);
    m_captureButton.layout().setPosition(YGEdgeRight, 29.f);
    m_captureButton.layout().setPosition(YGEdgeTop, 4.f);
    m_captureButton.setVisible(false);
    m_captureButton.onClick.subscribe(this, [this](const CZPointerButtonEvent &e){ onCapture.notify(e); });

    m_progress.setPassive();
    m_progress.setColor(AKTheme::ControlAccent);
    m_progress.layout().setPositionType(YGPositionTypeAbsolute);
    m_progress.layout().setPosition(YGEdgeLeft, 4.f);
    m_progress.layout().setPosition(YGEdgeBottom, 0.f);
    m_progress.layout().setHeight(2.f);
    m_progress.setVisible(false);

    // Over all the rest
    input.layout().setPositionType(YGPositionTypeAbsolute);
    input.layout().setPosition(YGEdgeAll, 0.f);
    input.layout().setHeight(28.f);
    input.setBorderRadius(CZBorderRadius::Make(6));
    input.setVisible(false);
    input.editor.onEditingFinished.subscribe(this, [this]{ finishEditing(); });

    setPage({});
}

void SmartField::setPage(const std::string &uri, bool failed) noexcept
{
    m_failed = failed;
    m_uri = uri == "about:blank" ? "" : uri;
    const std::string search { App::SearchOf(m_uri) }, host { App::HostOf(m_uri) };
    const char *icon { "" };
    std::string text { m_uri };

    if (!search.empty())
    {
        icon = "search";
        text = search;
    }
    else if (failed && !host.empty())
        text = host;
    else if (m_uri.starts_with("https://"))
    {
        icon = "lock";
        text = host;
    }
    else if (m_uri.starts_with("http://"))
        text = "Not Secure — " + host;
    else if (m_uri.starts_with("file://"))
        text = m_uri.substr(m_uri.rfind('/') + 1);

    const bool empty { m_uri.empty() };
    m_icon.setVisible(empty || *icon);

    if (m_icon.visible())
        m_icon.setIconFromName(empty ? "search" : icon);
    m_text.setText(empty ? "Search or enter website name" : text);
    m_text.setTextColor(empty ? AKTheme::SecondaryLabel : AKTheme::Label);
    m_reload.setVisible(!empty && !m_editing);
}

void SmartField::setCapture(const Capture &capture) noexcept
{
    m_capturing = capture.any();
    m_captureButton.setVisible(m_capturing && !m_editing);
    m_site.layout().setPadding(YGEdgeHorizontal, m_capturing ? 54.f : 30.f);

    if (!m_capturing)
        return;

    m_captureButton.icon.setIconFromName(capture.icon());
    m_captureButton.setIconColor(capture.active() ? AKTheme::SystemRed : AKTheme::SecondaryLabel);

    std::string what;

    for (const auto &[state, name] : { std::pair { capture.camera, "camera" }, { capture.microphone, "microphone" }, { capture.screen, "screen" } })
        if (state != WEBKIT_MEDIA_CAPTURE_STATE_NONE)
            what += (what.empty() ? "" : ", ") + std::string(name) + (state == WEBKIT_MEDIA_CAPTURE_STATE_MUTED ? " (paused)" : "");

    MHelpTag::Set(&m_captureButton, "This page is using your " + what);
}

void SmartField::setProgress(double progress) noexcept
{
    const bool loading { progress >= 0. };

    if (loading != m_loading)
        m_reload.icon.setIconFromName(loading ? "close" : "refresh");

    m_loading = loading;
    m_progress.setVisible(loading && !m_editing);

    if (loading)
        m_progress.layout().setWidth(float(std::clamp(progress, 0.05, 1.) * std::max(worldRect().width() - 8, 0)));
}

void SmartField::edit() noexcept
{
    if (!m_editing)
    {
        m_editing = true;
        input.setText(m_uri);
        input.setVisible(true);
        m_site.setVisible(false);
        m_reload.setVisible(false);
        m_captureButton.setVisible(false);
        m_progress.setVisible(false);
        onEditingChanged.notify(true);
    }

    input.focus();
    input.editor.selectAll();
}

void SmartField::finishEditing() noexcept
{
    if (!m_editing)
        return;

    m_editing = false;
    input.setVisible(false);
    m_site.setVisible(true);
    setPage(m_uri, m_failed);
    m_captureButton.setVisible(m_capturing);
    m_progress.setVisible(m_loading);
    onEditingChanged.notify(false);
}

void SmartField::pointerButtonEvent(const CZPointerButtonEvent &e)
{
    AKRoundSolidColor::pointerButtonEvent(e);

    // Once released: the press would leave the caret where it is
    if (e.button == BTN_LEFT && !e.pressed && !m_editing && !m_reload.isPointerOver() && !m_captureButton.isPointerOver())
        edit();
}

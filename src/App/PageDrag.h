#ifndef VY_PAGEDRAG_H
#define VY_PAGEDRAG_H

#include <App/App.h>
#include <CZ/AK/Web/AKWebView.h>
#include <CZ/AK/Nodes/AKImage.h>
#include <CZ/AK/Nodes/AKRoundSolidColor.h>
#include <CZ/AK/Nodes/AKText.h>
#include <CZ/Core/CZEventSource.h>
#include <CZ/Core/CZTimer.h>
#include <CZ/Core/CZWeak.h>
#include <CZ/Marco/MDNDOffer.h>
#include <CZ/Marco/Roles/MDND.h>
#include <CZ/Marco/Roles/MToplevel.h>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace VY
{
    class PageDrag;
    class PageDrop;
}

/// Drags what's in the pages of a window (images, links, the selection) out of them, with its icon.
class VY::PageDrag final : public CZ::CZObject
{
public:
    PageDrag(CZ::MToplevel &window) noexcept;
    ~PageDrag() noexcept;

    /// @return Whether it's being dragged.
    bool start(CZ::AKWebView &view, const CZ::AKWebDrag &drag) noexcept;

    /// The one going on in any window, nullptr if there isn't any.
    static PageDrag *Active() noexcept;

    const CZ::AKWebDrag &drag() const noexcept { return m_drag; }

    /// Where it comes from, nullptr if its tab was closed.
    CZ::AKWebView *source() const noexcept { return m_source.get(); }

private:
    /// The icon and what's in it. A new one for each drag: compositors don't agree on whether the position of a
    /// surface used again is kept.
    struct Icon
    {
        Icon() noexcept;
        CZ::MDND dnd;
        CZ::AKImage image;
        CZ::AKRoundSolidColor label; // Without an image: the link
        CZ::AKText title { "", &label };
        CZ::AKText address { "", &label };
    };

    void makeIcon() noexcept;
    void send(const std::string &type, CZ::Int32 fd) noexcept;
    void sendPicture(CZ::Int32 fd) noexcept;
    void ended(CZ::UInt32 operation) noexcept;

    CZ::MToplevel &m_window;
    std::unique_ptr<Icon> m_icon;
    CZ::AKWebDrag m_drag;
    CZ::CZWeak<CZ::AKWebView> m_source;
    std::string m_picture, m_pictureType; // The address of the picture dragged, and the type it's offered as
};

/// Drops on the page shown by a window what's dragged over it: from a page, or from another app.
class VY::PageDrop final : public CZ::CZObject
{
public:
    /// @param pageAt Returns the page at a position of the window, nullptr if there isn't any.
    PageDrop(CZ::MToplevel &window, std::function<CZ::AKWebView*(const SkPoint &pos)> pageAt) noexcept;

    /// Tells what's dragged what the page would do with it: also to be called when that changes.
    void reply() noexcept;

    /// Asked before opening an address dropped on a page: true if it's shown somewhere else.
    std::function<bool(const std::string &uri, const CZ::AKWebView &view)> openElsewhere;

private:
    /// Data of another app being read.
    struct Read
    {
        std::string type;
        std::string data;
        std::shared_ptr<CZ::CZEventSource> source; // nullptr once it's whole
    };

    void moved(CZ::MDNDOffer &offer, const SkPoint &pos) noexcept;
    void left() noexcept;
    void dropped(CZ::MDNDOffer &offer, const SkPoint &pos) noexcept;
    void read(CZ::MDNDOffer &offer) noexcept;
    bool readSome(Read &read) noexcept;
    void finishReading() noexcept;
    void takeData() noexcept;
    bool ready() const noexcept;
    const CZ::AKWebDragData *data() const noexcept;
    std::string address() const noexcept;
    CZ::UInt32 operation() const noexcept;

    std::function<CZ::AKWebView*(const SkPoint &pos)> m_pageAt;
    CZ::CZWeak<CZ::AKWebView> m_view; // Under the pointer
    CZ::CZWeak<CZ::MDNDOffer> m_offer;
    SkPoint m_pos {};
    CZ::UInt32 m_operations { 0 };
    std::vector<std::unique_ptr<Read>> m_reads;
    CZ::AKWebDragData m_data; // Of the other app
};

#endif // VY_PAGEDRAG_H

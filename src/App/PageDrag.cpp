#include <App/PageDrag.h>
#include <CZ/AK/AKApp.h>
#include <CZ/AK/AKTheme.h>
#include <CZ/AK/Input/AKPointer.h>
#include <CZ/Core/CZTime.h>
#include <algorithm>
#include <cctype>
#include <cmath>
#include <csignal>
#include <cstring>
#include <fcntl.h>
#include <filesystem>
#include <fstream>
#include <poll.h>
#include <sys/epoll.h>
#include <thread>
#include <unistd.h>

using namespace CZ;
using namespace VY;

/// The largest side of the icon: WebKit already limits images, but not what pages draw themselves.
static constexpr float MaxIconSize { 320.f };
static constexpr float LabelMaxWidth { 260.f };

/// Another app's data is read once it's dropped at the latest: it isn't waited for longer, nor is more of it taken.
static constexpr UInt32 ReadTimeoutMs { 1000 };
static constexpr size_t MaxReadSize { 32 * 1024 * 1024 };

static constexpr const char *PlainText { "text/plain" }, *UTF8Text { "text/plain;charset=utf-8" }, *URIList { "text/uri-list" };

static PageDrag *s_active { nullptr };

/// Marco's flags. Wayland has no links: they're copies.
static CZBitset<MDNDOffer::Action> ActionsOf(UInt32 operations) noexcept
{
    CZBitset<MDNDOffer::Action> actions { MDNDOffer::NoAction };

    if (operations & (AKWebDrag::Copy | AKWebDrag::Link))
        actions.add(MDNDOffer::Copy);
    if (operations & AKWebDrag::Move)
        actions.add(MDNDOffer::Move);

    return actions;
}

static std::string FirstURI(const AKWebDragData &data) noexcept
{
    for (const auto &[type, list] : data)
        if (type == URIList)
            return list.substr(0, list.find_first_of("\r\n"));

    return {};
}

/// Replaces what HTML escapes. "&" is the last one, so nothing is replaced twice.
static std::string Unescape(std::string text) noexcept
{
    for (const auto &[entity, character] : { std::pair { "&lt;", "<" }, { "&gt;", ">" }, { "&quot;", "\"" }, { "&nbsp;", " " }, { "&amp;", "&" } })
        for (size_t at = 0; (at = text.find(entity, at)) != std::string::npos; at++)
            text.replace(at, strlen(entity), character);

    return text;
}

/// The text of a dragged link: WebKit only gives it in the HTML, as <a href="...">text</a>.
static std::string LinkText(const AKWebDrag &drag) noexcept
{
    const std::string *html { drag.find("text/html") };
    const size_t end { html ? html->rfind("</a>") : std::string::npos };
    const size_t start { end == std::string::npos ? end : html->rfind('>', end) };

    if (start == std::string::npos)
        return {};

    return Unescape(html->substr(start + 1, end - start - 1));
}

/* ------------------------------------------- Source ------------------------------------------- */

PageDrag::Icon::Icon() noexcept :
    image(&dnd), label(CZAdaptiveColor(0xF2F6F6F6, 0xF2323232), CZBorderRadius::Make(6), &dnd)
{
    image.setPassive();
    image.layout().setPositionType(YGPositionTypeAbsolute);
    label.setPassive();
    label.layout().setFlexDirection(YGFlexDirectionColumn);
    label.layout().setPadding(YGEdgeHorizontal, 10.f);
    label.layout().setPadding(YGEdgeVertical, 6.f);
    label.layout().setMaxWidth(LabelMaxWidth);
    title.setTruncates(true);
    title.setFontSize(12.f);
    title.setTextColor(AKTheme::Label);
    title.layout().setMaxWidth(LabelMaxWidth - 20.f);
    address.setTruncates(true);
    address.setFontSize(11.f);
    address.setTextColor(AKTheme::SecondaryLabel);
    address.layout().setMaxWidth(LabelMaxWidth - 20.f);
}

PageDrag::PageDrag(MToplevel &window) noexcept : m_window(window) {}

PageDrag::~PageDrag() noexcept
{
    if (s_active == this)
        s_active = nullptr;
}

/// Writes it and closes @p fd, in the background: the other app may take its time to read it.
static void WriteAll(int fd, std::string text) noexcept
{
    std::thread([copy = fd, data = std::move(text)]{
        sigset_t signals;
        sigemptyset(&signals);
        sigaddset(&signals, SIGPIPE);
        pthread_sigmask(SIG_BLOCK, &signals, nullptr);

        for (size_t sent = 0; sent < data.size();)
        {
            const ssize_t n { write(copy, data.data() + sent, data.size() - sent) };

            if (n > 0)
                sent += size_t(n);
            else if (n < 0 && errno == EAGAIN)
            {
                pollfd ready { copy, POLLOUT, 0 };
                poll(&ready, 1, -1);
            }
            else if (n == 0 || errno != EINTR)
                break;
        }

        close(copy);
    }).detach();
}

void PageDrag::send(const std::string &type, Int32 fd) noexcept
{
    if (!m_pictureType.empty() && type == m_pictureType)
        return sendPicture(fd);

    const std::string *data { m_drag.find(type) };

    if (const int copy { data ? fcntl(fd, F_DUPFD_CLOEXEC, 0) : -1 }; copy >= 0)
        WriteAll(copy, *data);
}

/// The bytes of a data: address, empty if they can't be read.
static std::string DecodeData(const std::string &uri) noexcept
{
    const size_t comma { uri.find(',') };

    if (comma == std::string::npos)
        return {};

    gsize size { 0 };
    std::string data;
    GBytes *bytes { g_uri_unescape_bytes(uri.c_str() + comma + 1, -1, nullptr, nullptr) };

    if (!bytes)
        return {};

    const char *raw { static_cast<const char*>(g_bytes_get_data(bytes, &size)) };
    data.assign(raw ? raw : "", size);
    g_bytes_unref(bytes);

    if (uri.substr(0, comma).ends_with(";base64"))
    {
        std::erase_if(data, [](unsigned char c){ return std::isspace(c); });
        guchar *decoded { g_base64_decode(data.c_str(), &size) };
        data.assign(reinterpret_cast<const char*>(decoded), size);
        g_free(decoded);
    }

    return data;
}

/// Not kept in the drag: it goes on after the drag ends, once it's dropped.
void PageDrag::sendPicture(Int32 fd) noexcept
{
    const int copy { fcntl(fd, F_DUPFD_CLOEXEC, 0) };

    if (copy < 0)
        return;

    if (m_picture.starts_with("data:"))
        return WriteAll(copy, DecodeData(m_picture));

    if (!m_source || !m_source->webView())
    {
        close(copy);
        return;
    }

    // From WebKit's cache, or downloaded again with the page's cookies
    App::Fetch(m_source->webView(), m_picture, [copy](const std::string &path){
        if (path.empty())
        {
            close(copy);
            return;
        }

        std::ifstream file { path, std::ios::binary };
        std::string data { std::istreambuf_iterator<char>(file), {} };
        std::error_code error;
        std::filesystem::remove_all(std::filesystem::path(path).parent_path(), error);
        WriteAll(copy, std::move(data));
    });
}

/// The address of the picture, if that's all what's dragged. Its link's one is in the other data, if it has a link.
static std::string PictureOf(const AKWebDrag &drag) noexcept
{
    const std::string *html { drag.find("text/html") };

    if (!html)
        return {};

    size_t start { 0 };

    if (html->starts_with("<meta"))
        start = html->find('>') + 1;

    // With nothing else after it
    if (html->compare(start, 5, "<img ") != 0)
        return {};

    size_t end { start };

    for (char quote = 0; end < html->size() && (quote || (*html)[end] != '>'); end++)
        if (const char c { (*html)[end] }; quote ? c == quote : c == '"' || c == '\'')
            quote = quote ? 0 : c;

    if (html->find_first_not_of(" \r\n", end + 1) != std::string::npos)
        return {};

    const size_t src { html->find(" src=\"", start) };

    if (src == std::string::npos || src > end)
        return {};

    return Unescape(html->substr(src + 6, html->find('"', src + 6) - src - 6));
}

/// Of the file the picture is saved as: the end of its address.
static std::string PictureName(const std::string &uri) noexcept
{
    std::string name;

    if (!uri.starts_with("data:") && !uri.starts_with("blob:"))
    {
        const std::string path { uri.substr(0, uri.find_first_of("?#")) };
        const size_t host { path.find("://") }, slash { path.rfind('/') };

        // Not the host itself
        if (slash != std::string::npos && (host == std::string::npos || slash > host + 2))
            if (char *text { g_uri_unescape_string(path.c_str() + slash + 1, nullptr) })
            {
                name = g_utf8_validate(text, -1, nullptr) ? text : "";
                g_free(text);
            }
    }

    std::erase_if(name, [](unsigned char c){ return c < 0x20 || c == 0x7F || c == '/'; });
    return name.empty() ? "image" : name;
}

/// How browsers offer a file that isn't in the disk (Chromium too).
static std::string FileType(const std::string &name) noexcept
{
    std::string type { "application/octet-stream;name=\"" };

    for (const char c : name)
    {
        if (c == '\\' || c == '"')
            type += '\\';
        type += c;
    }

    return type + '"';
}

PageDrag *PageDrag::Active() noexcept { return s_active; }

bool PageDrag::start(AKWebView &view, const AKWebDrag &drag) noexcept
{
    if (s_active || drag.data.empty())
        return false;

    m_drag = drag;

    // Both names of the text
    if (const std::string *text { m_drag.find(PlainText) })
        m_drag.data.emplace_back(UTF8Text, std::string(*text));

    std::vector<std::string> types;

    for (const auto &[type, data] : m_drag.data)
        types.emplace_back(type);

    // Can be dropped in a folder
    m_picture = PictureOf(m_drag);
    m_pictureType = m_picture.empty() ? "" : FileType(PictureName(m_picture));

    if (!m_picture.empty())
        types.emplace_back(m_pictureType);

    makeIcon();

    if (!m_icon->dnd.start(m_window, AKApp::Get()->pointer().history().button, types, ActionsOf(drag.operations)))
        return false;

    m_source = &view;
    s_active = this;
    return true;
}

void PageDrag::makeIcon() noexcept
{
    m_icon = std::make_unique<Icon>();
    MDND &dnd { m_icon->dnd };
    dnd.onSend = [this](const std::string &type, Int32 fd){ send(type, fd); };
    dnd.onFinished.subscribe(this, [this]{ ended(m_icon->dnd.action() == MDNDOffer::Move ? AKWebDrag::Move : AKWebDrag::Copy); });
    dnd.onCancelled.subscribe(this, [this]{ ended(0); });

    const bool hasImage { m_drag.image && !m_drag.size.isEmpty() };
    m_icon->image.setVisible(hasImage);
    m_icon->label.setVisible(!hasImage);

    if (hasImage)
    {
        const float k { std::min(1.f, MaxIconSize / float(std::max(m_drag.size.width(), m_drag.size.height()))) };
        const Int32 width { std::max(1, Int32(std::round(m_drag.size.width() * k))) }, height { std::max(1, Int32(std::round(m_drag.size.height() * k))) };
        m_icon->image.setImage(m_drag.image);
        m_icon->image.layout().setWidth(width);
        m_icon->image.layout().setHeight(height);
        dnd.layout().setWidth(width);
        dnd.layout().setHeight(height);
        dnd.setHotspot({ std::clamp(Int32(m_drag.hotspot.x() * k), 0, width), std::clamp(Int32(m_drag.hotspot.y() * k), 0, height) });
        return;
    }

    // The text of a link, and where it goes
    const std::string uri { FirstURI(m_drag.data) }, *text { m_drag.find(PlainText) };
    std::string title { LinkText(m_drag) };

    if (title.empty() && text)
        title = *text;

    std::replace_if(title.begin(), title.end(), [](char c){ return c == '\n' || c == '\r' || c == '\t'; }, ' ');

    if (title.empty())
        title = uri.empty() ? "Item" : uri;

    m_icon->title.setText(title);
    m_icon->address.setText(uri);
    m_icon->address.setVisible(!uri.empty() && uri != title);
    dnd.setHotspot({ -12, -12 });
}

void PageDrag::ended(UInt32 operation) noexcept
{
    if (s_active == this)
        s_active = nullptr;

    if (m_source)
        m_source->dragEnd(operation);

    m_source = nullptr;
    m_drag = {};
}

/* ------------------------------------------- Target ------------------------------------------- */

PageDrop::PageDrop(MToplevel &window, std::function<AKWebView*(const SkPoint&)> pageAt) noexcept : m_pageAt(std::move(pageAt))
{
    window.onDNDEnter.subscribe(this, [this](MDNDOffer &offer, const SkPoint &pos){
        m_offer = &offer;
        m_data.clear();
        m_reads.clear();

        if (!PageDrag::Active())
            read(offer);

        moved(offer, pos);
    });
    window.onDNDMotion.subscribe(this, [this](MDNDOffer &offer, const SkPoint &pos){ moved(offer, pos); });
    window.onDNDLeave.subscribe(this, [this](MDNDOffer &){
        left();
        m_offer = nullptr;
        m_reads.clear();
        m_data.clear();
    });
    window.onDNDDrop.subscribe(this, [this](MDNDOffer &offer, const SkPoint &pos){ dropped(offer, pos); });
}

const AKWebDragData *PageDrop::data() const noexcept
{
    const PageDrag *drag { PageDrag::Active() };

    // The view knows what was dragged from itself
    if (drag && drag->source() && drag->source() == m_view.get())
        return nullptr;

    return drag ? &drag->drag().data : &m_data;
}

/// Of what's over a tab without a page yet, empty if there's a page or no address.
std::string PageDrop::address() const noexcept
{
    const AKWebDragData *dragged { data() };
    return m_view && dragged && m_view->uri().empty() ? FirstURI(*dragged) : std::string();
}

UInt32 PageDrop::operation() const noexcept
{
    if (!m_view)
        return 0;

    return address().empty() ? m_view->dragOperation() : UInt32(AKWebDrag::Copy);
}

bool PageDrop::ready() const noexcept
{
    return std::all_of(m_reads.begin(), m_reads.end(), [](const auto &read){ return !read->source; });
}

void PageDrop::moved(MDNDOffer &offer, const SkPoint &pos) noexcept
{
    AKWebView *view { m_pageAt(pos) };

    if (view != m_view.get())
    {
        left();
        m_view = view;
    }

    m_pos = pos;
    m_operations = 0;

    if (offer.sourceActions().has(MDNDOffer::Copy))
        m_operations |= AKWebDrag::Copy | AKWebDrag::Link;
    if (offer.sourceActions().has(MDNDOffer::Move))
        m_operations |= AKWebDrag::Move;
    if (const PageDrag *drag { PageDrag::Active() })
        m_operations = drag->drag().operations;

    if (view && ready())
        view->dragMove(data(), pos, m_operations);

    reply();
}

void PageDrop::left() noexcept
{
    if (!m_view)
        return;

    m_view->dragLeave();
    m_view = nullptr;
}

void PageDrop::reply() noexcept
{
    if (!m_offer)
        return;

    const UInt32 operation { this->operation() };

    if (!operation || m_offer->mimeTypes().empty())
    {
        m_offer->accept("");
        m_offer->setActions(MDNDOffer::NoAction, MDNDOffer::NoAction);
        return;
    }

    const MDNDOffer::Action action { operation & AKWebDrag::Move ? MDNDOffer::Move : MDNDOffer::Copy };
    m_offer->accept(m_offer->mimeTypes().front());
    m_offer->setActions(action, action);
}

void PageDrop::dropped(MDNDOffer &offer, const SkPoint &pos) noexcept
{
    finishReading();
    moved(offer, pos);

    if (m_view)
    {
        if (const std::string uri { address() }; !uri.empty())
        {
            m_view->dragLeave();

            if (!openElsewhere || !openElsewhere(uri, *m_view))
            {
                m_view->setKeyboardFocus(true);
                m_view->load(uri);
            }

            offer.finish();
        }
        else if (m_view->dragOperation())
        {
            m_view->setKeyboardFocus(true);
            m_view->dragDrop(data(), pos, m_operations);
            offer.finish();
        }
        else
            m_view->dragLeave();

        m_view = nullptr;
    }

    m_offer = nullptr;
    m_reads.clear();
    m_data.clear();
}

/* Another app's data: pages ask what is over them before it's dropped, so it's read when it enters */

void PageDrop::read(MDNDOffer &offer) noexcept
{
    const auto add { [&](const char *type){
        if (!offer.hasMimeType(type))
            return false;

        const Int32 fd { offer.receive(type) };

        if (fd < 0)
            return false;

        fcntl(fd, F_SETFL, fcntl(fd, F_GETFL) | O_NONBLOCK);
        auto read { std::make_unique<Read>() };
        read->type = type;
        read->source = CZEventSource::Make(fd, EPOLLIN, CZOwn::Own, [this, read = read.get()](int, UInt32, CZEventSource*){
            if (readSome(*read))
                return;

            read->source.reset();

            if (ready())
            {
                takeData();

                if (m_view)
                    m_view->dragMove(data(), m_pos, m_operations);

                reply();
            }
        });
        m_reads.emplace_back(std::move(read));
        return true;
    } };

    add(URIList);
    add("text/html");

    if (!add(UTF8Text))
        add(PlainText);
}

/// @return false once there's no more.
bool PageDrop::readSome(Read &read) noexcept
{
    char buffer[65536];

    while (true)
    {
        const ssize_t n { ::read(read.source->fd(), buffer, sizeof(buffer)) };

        if (n > 0)
        {
            read.data.append(buffer, size_t(n));

            if (read.data.size() > MaxReadSize)
            {
                read.data.clear();
                return false;
            }
        }
        else if (n == 0)
            return false;
        else if (errno == EAGAIN)
            return true;
        else if (errno != EINTR)
            return false;
    }
}

void PageDrop::takeData() noexcept
{
    m_data.clear();

    for (const auto &read : m_reads)
        if (!read->data.empty())
            m_data.emplace_back(read->type == UTF8Text ? PlainText : read->type, std::move(read->data));

    m_reads.clear();
}

void PageDrop::finishReading() noexcept
{
    if (m_reads.empty())
        return;

    const UInt64 limit { CZTime::Ms() + ReadTimeoutMs };

    for (const auto &read : m_reads)
        while (read->source && readSome(*read))
        {
            const UInt64 now { CZTime::Ms() };
            pollfd ready { read->source->fd(), POLLIN, 0 };

            if (now >= limit || poll(&ready, 1, int(limit - now)) <= 0)
            {
                read->data.clear();
                break;
            }
        }

    takeData();
}

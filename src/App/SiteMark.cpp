#include <App/SiteMark.h>
#include <App/App.h>
#include <App/Library.h>
#include <CZ/AK/AKDraw.h>
#include <CZ/AK/AKTheme.h>
#include <CZ/Ream/RImage.h>
#include <CZ/skia/core/SkBitmap.h>
#include <CZ/skia/core/SkCanvas.h>
#include <CZ/skia/core/SkFont.h>
#include <CZ/skia/core/SkPath.h>
#include <cctype>
#include <drm_fourcc.h>
#include <unordered_map>

using namespace CZ;
using namespace VY;

static constexpr CZAdaptiveColor Gray { 0xFF8A8A8E, 0xFF98989D };

/// In white, by its outline: the middle of a line of text isn't the middle of its letters.
static std::shared_ptr<RImage> LetterOf(const std::string &host) noexcept
{
    static constexpr int Size { SiteMark::Size * 4 };
    static std::unordered_map<char, std::weak_ptr<RImage>> made;
    const char letter { host.empty() ? '?' : char(std::toupper(static_cast<unsigned char>(host[0]))) };

    if (const auto image { made[letter].lock() })
        return image;

    const SkFont font { AKDraw::Font(11.f * Size / SiteMark::Size, 700) };
    SkPath path;
    SkBitmap bitmap;

    if (!font.getPath(font.unicharToGlyph(letter), &path) || !bitmap.tryAllocN32Pixels(Size, Size))
        return nullptr;

    bitmap.eraseColor(SK_ColorTRANSPARENT);
    SkCanvas canvas { bitmap };
    SkPaint paint;
    paint.setAntiAlias(true);
    paint.setColor(SK_ColorWHITE);
    const SkRect bounds { path.computeTightBounds() };
    canvas.translate(Size / 2.f - bounds.centerX(), Size / 2.f - bounds.centerY());
    canvas.drawPath(path, paint);
    const RPixelBufferInfo info { { Size, Size }, UInt32(bitmap.rowBytes()), DRM_FORMAT_ARGB8888, static_cast<UInt8*>(bitmap.getPixels()), kPremul_SkAlphaType };
    const auto image { RImage::MakeFromPixels(info, { DRM_FORMAT_ARGB8888, { DRM_FORMAT_MOD_LINEAR } }) };
    made[letter] = image;
    return image;
}

SiteMark::SiteMark(AKNode *parent) noexcept : AKContainer(YGFlexDirectionRow, false, parent)
{
    setPassive();
    layout().setWidth(float(Size));
    layout().setHeight(float(Size));
    layout().setFlexShrink(0.f);
    m_tile.setPassive();
    m_tile.layout().setWidth(float(Size));
    m_tile.layout().setHeight(float(Size));
    m_image.setPassive();
    m_image.layout().setPositionType(YGPositionTypeAbsolute);
    m_image.layout().setPosition(YGEdgeAll, 0.f);
    m_image.setColor(CZAdaptiveColor(0xFFFFFFFF));
    Library::Get()->onIconsChanged.subscribe(this, [this]{ update(); });
    update();
}

void SiteMark::setURI(const std::string &uri) noexcept
{
    if (m_uri == uri)
        return;

    m_uri = uri;
    update();
}

void SiteMark::setSelected(bool selected) noexcept
{
    if (m_selected == selected)
        return;

    m_selected = selected;
    update();
}

void SiteMark::update() noexcept
{
    const Library::Mark mark { Library::Get()->mark(m_uri) };
    const std::shared_ptr<RImage> icon { mark.shape || m_uri.empty() ? nullptr : Library::Get()->icon(m_uri) };

    // Black ones wouldn't be seen in dark mode
    const bool black { mark.color && SkColorGetR(mark.color) + SkColorGetG(mark.color) + SkColorGetB(mark.color) < 120 };
    const CZAdaptiveColor color { !m_selected ? Gray : !mark.color ? AKTheme::ControlAccent :
                                  black ? CZAdaptiveColor(mark.color, mark.shape ? 0xFFFFFFFF : Gray.dark()) : CZAdaptiveColor(mark.color) };
    m_tile.setVisible(!mark.shape && !icon);
    m_tile.setBackgroundColor(color);
    m_image.enableReplaceImageColor(bool(mark.shape));
    m_image.setColor(mark.shape ? color : CZAdaptiveColor(0xFFFFFFFF));
    m_image.setOpacity(icon && !m_selected ? 0.75f : 1.f);
    m_image.setImage(mark.shape ? mark.shape : icon ? icon : LetterOf(App::HostOf(m_uri)));
}

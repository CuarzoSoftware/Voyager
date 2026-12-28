#include <App/SiteIcon.h>
#include <App/Library.h>
#include <CZ/AK/AKTheme.h>

using namespace CZ;
using namespace VY;

SiteIcon::SiteIcon(Int32 size, AKNode *parent) noexcept : AKIconTile("public", CZAdaptiveColor(0), size, parent)
{
    icon.setSize(UInt32(size)); // As large as the images
    setIconColor(AKTheme::SecondaryLabel);
    Library::Get()->onIconsChanged.subscribe(this, [this]{ update(); });
}

void SiteIcon::setURI(const std::string &uri) noexcept
{
    m_uri = uri;
    update();
}

void SiteIcon::update() noexcept { setImage(m_uri.empty() ? nullptr : Library::Get()->icon(m_uri)); }

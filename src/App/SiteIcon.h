#ifndef VY_SITEICON_H
#define VY_SITEICON_H

#include <CZ/AK/Nodes/AKIconTile.h>
#include <string>

namespace VY
{
    /// The icon of a page's site: a globe until it's known, or if it has none.
    class SiteIcon final : public CZ::AKIconTile
    {
    public:
        SiteIcon(CZ::Int32 size, CZ::AKNode *parent) noexcept;
        void setURI(const std::string &uri) noexcept;


    private:
        void update() noexcept;
        std::string m_uri;
    };
}

#endif // VY_SITEICON_H

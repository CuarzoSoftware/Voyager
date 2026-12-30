#include <App/DownloadsPopover.h>
#include <App/App.h>
#include <CZ/AK/AKTheme.h>
#include <CZ/AK/Nodes/AKFontIcon.h>
#include <CZ/AK/Nodes/AKIconButton.h>
#include <CZ/AK/Nodes/AKPressable.h>
#include <CZ/AK/Nodes/AKProgressBar.h>
#include <CZ/Core/Events/CZPointerButtonEvent.h>

using namespace CZ;
using namespace VY;

static constexpr float Width { 300.f };

class DownloadsPopover::Row final : public AKPressable
{
public:
    Row(AKNode *parent) noexcept : AKPressable(CZBorderRadius::Make(6), parent)
    {
        layout().setFlexDirection(YGFlexDirectionRow);
        layout().setAlignItems(YGAlignCenter);
        layout().setHeight(46.f);
        layout().setPadding(YGEdgeHorizontal, 8.f);
        layout().setGap(YGGutterColumn, 9.f);
        m_icon.setPassive();
        m_icon.setColor(AKTheme::ControlAccent);
        m_icon.layout().setFlexShrink(0.f);
        m_column.setPassive();
        m_column.layout().setFlex(1.f);
        m_column.layout().setMinWidth(0.f);
        m_column.layout().setGap(YGGutterRow, 4.f);

        for (AKText *text : { &m_name, &m_state })
        {
            text->setTruncates(true);
            text->layout().setMaxWidthPercent(100.f);
        }

        m_name.setFontSize(13.f);
        m_name.setTextColor(AKTheme::Label);
        m_state.setFontSize(11.f);
        m_state.setTextColor(AKTheme::SecondaryLabel);
        m_progress.layout().setWidthPercent(100.f);

        m_action.onClick.subscribe(this, [this](const auto &){
            if (m_download.state == App::Download::Running)
                App::CancelDownload(m_download.path);
            else
                App::ShowDownload(m_download.path);
        });
        updateState();
    }

    void show(const App::Download &download) noexcept
    {
        m_download = download;
        const bool running { download.state == App::Download::Running };
        m_name.setText(download.name);
        m_state.setText(download.state == App::Download::Failed ? "Not downloaded" : "Downloaded");
        m_state.setVisible(!running);
        m_progress.setVisible(running);
        m_progress.setIndeterminate(running && !download.total);
        m_progress.setValue(float(download.progress));
        m_action.icon.setIconFromName(running ? "cancel" : "search");
        m_action.setVisible(download.state != App::Download::Failed);
    }

protected:
    void updateState() noexcept override
    {
        setBackgroundColor(hovered() && m_download.state == App::Download::Done ? CZAdaptiveColor(0x12000000, 0x1AFFFFFF) : CZAdaptiveColor(0));
    }

    void clicked(const CZPointerButtonEvent &) noexcept override
    {
        if (m_download.state == App::Download::Done && !m_action.isPointerOver())
            App::OpenDownload(m_download.path);
    }

private:
    App::Download m_download;
    AKFontIcon m_icon { "insert_drive_file", 28, this };
    AKContainer m_column { YGFlexDirectionColumn, false, this };
    AKText m_name { "", &m_column }, m_state { "", &m_column };
    AKProgressBar m_progress { &m_column };
    AKIconButton m_action { "cancel", 20, this };
};

DownloadsPopover::DownloadsPopover() noexcept
{
    content.layout().setWidth(Width);
    m_header.layout().setAlignItems(YGAlignCenter);
    m_header.layout().setMargin(YGEdgeBottom, 8.f);
    m_title.setFontSize(13.f);
    m_title.setFontStyle(SkFontStyle(SkFontStyle::kSemiBold_Weight, SkFontStyle::kNormal_Width, SkFontStyle::kUpright_Slant));
    m_title.setTextColor(AKTheme::Label);
    m_space.layout().setFlex(1.f);
    m_clear.onClick.subscribe(this, [](const auto &){ App::ClearDownloads(); });
    m_list.layout().setWidthPercent(100.f);
    m_list.layout().setFlexShrink(0.f);
    setFittedScroll(&m_scroll);
}

DownloadsPopover::~DownloadsPopover() noexcept = default;

void DownloadsPopover::update() noexcept
{
    const auto &all { App::Downloads() };

    while (m_rows.size() > all.size())
        m_rows.pop_back();

    while (m_rows.size() < all.size())
        m_rows.emplace_back(std::make_unique<Row>(&m_list));

    bool finished { false };

    // The latest one first
    for (size_t i = 0; i < all.size(); i++)
    {
        const App::Download &download { all[all.size() - 1 - i] };
        finished |= !download.handle;
        m_rows[i]->show(download);
    }

    m_clear.setEnabled(finished);
}

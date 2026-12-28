#include <App/App.h>
#include <App/BrowserWindow.h>
#include <CZ/Core/CZTimer.h>
#include <CZ/Marco/MApp.h>
#include <CZ/Marco/MAppRequest.h>
#include <CZ/Marco/MTheme.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>

using namespace CZ;
using namespace VY;

int main(int argc, char **argv)
{
    MAppRequest request;
    request.action = "open";

    for (int i = 1; i < argc; i++)
    {
        if (argv[i][0] == '-')
        {
            printf("Usage: cz-voyager [ADDRESS...]\n\n"
                   "Browses the web. Each address (or file) is opened in a tab, of the window that's\n"
                   "already open if there's one.\n");
            return strcmp(argv[i], "--help") && strcmp(argv[i], "-h");
        }

        request.parameters.emplace_back(App::AddressFor(argv[i]));
    }

    if (request.send("org.cuarzo.Voyager"))
        return 0;

    auto app { MApp::Make() };

    if (!app)
        return 1;

    app->setAppId("org.cuarzo.Voyager");
    MTheme::CSDMoveOutset = 60;
    App::Init();
    App::InitMenuBar();

    app->setRequestHandler([](const MAppRequest &request){
        BrowserWindow *window { App::Active() };

        if (!window)
            return;

        for (const std::string &uri : request.parameters)
            window->newTab(uri);

        if (request.parameters.empty())
            App::NewWindow();
    });

    BrowserWindow &window { App::NewWindow(request.parameters.empty() ? "" : request.parameters[0]) };

    for (size_t i = 1; i < request.parameters.size(); i++)
        window.newTab(request.parameters[i], true);

    // For tests: how the current page is being drawn, each second
    CZTimer stats;

    if (getenv("VOYAGER_STATS"))
    {
        stats.setCallback([](CZTimer *timer){
            if (BrowserWindow *active { App::Active() }; active && active->current())
            {
                const auto &s { active->current()->stats() };
                printf("submitted %lu drawn %lu imported %lu fences %lu shm %lu damage %.2f%% late %lu longest %.1f ms\n", s.submitted, s.drawn, s.imported, s.fences, s.shm,
                       s.totalPx ? 100. * double(s.damagedPx) / double(s.totalPx) : 0.,
                       s.late, double(s.longestGapUs) / 1000.);
                active->current()->resetGaps();
                fflush(stdout);
            }
            timer->start(1000);
        });
        stats.start(1000);
    }

    const int code { app->run() };
    stats.stop();
    App::Unload();
    return code;
}

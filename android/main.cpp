#include "xr_3da/stdafx.h"
#include "xrEngine/x_ray.h"
#include "xrEngine/defines.h"
#include "xrGame/xrGame.h"
#include "Include/xrRender/xrRender.h"
#include <SDL.h>

extern "C" int SDL_main(int argc, char** argv)
{
    const char* root = argc > 1 ? argv[1] : nullptr;
    if (!root || chdir(root) != 0)
    {
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "OpenXRay game directory is unavailable");
        return EXIT_FAILURE;
    }

    try
    {
        SDL_SetHint(SDL_HINT_ORIENTATIONS, "LandscapeLeft LandscapeRight");
        SDL_SetHint(SDL_HINT_TOUCH_MOUSE_EVENTS, "0");
        SDL_SetHint(SDL_HINT_MOUSE_TOUCH_EVENTS, "0");
        SDL_SetHint(SDL_HINT_ANDROID_TRAP_BACK_BUTTON, "1");
        const bool shoc = access("gamedata.db0", F_OK) == 0;
        if (access(shoc ? "fsgame_shoc.ltx" : "fsgame.ltx", R_OK) != 0)
            throw std::runtime_error("OpenXRay filesystem configuration is unavailable");

        std::string params = shoc ? "-shoc -fsltx ./fsgame_shoc.ltx -nosplash" : "-fsltx ./fsgame.ltx -nosplash";
        bool showFPS = false;
        for (int i = 2; i < argc; ++i)
        {
            if (!strcmp(argv[i], "-nointro"))
                params.append(" -nointro -nogameintro");
            else if (!strcmp(argv[i], "-nosound"))
                params.append(" -nosound");
            else if (!strcmp(argv[i], "-showfps"))
                showFPS = true;
        }
        CApplication app{ params.c_str(), &xrGame,
            { xray::render::render_gl::GetRendererModule() } };
        psDeviceFlags.set(rsShowFPS, showFPS);
        return app.Run();
    }
    catch (const std::exception& e)
    {
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "%s", e.what());
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "OpenXRay", e.what(), nullptr);
        return EXIT_FAILURE;
    }
}

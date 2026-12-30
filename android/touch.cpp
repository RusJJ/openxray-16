#include "xrUICore/pch.hpp"
#include "xrUICore/Cursor/UICursor.h"
#include "xrEngine/IInputReceiver.h"
#include "xrEngine/xr_input.h"

bool AndroidIntroPlaying(IInputReceiver* receiver);

namespace
{
struct Touch
{
    SDL_FingerID id;
    float x, y;
    SDL_Scancode horizontal, vertical;
    bool active;
};

Touch move{}, look{}, pointer{}, use{}, jump{}, fire{};

void Key(SDL_Scancode key, bool pressed)
{
    if (key == SDL_SCANCODE_UNKNOWN)
        return;

    SDL_Event event{};
    event.type = pressed ? SDL_KEYDOWN : SDL_KEYUP;
    event.key.state = pressed ? SDL_PRESSED : SDL_RELEASED;
    event.key.keysym.scancode = key;
    event.key.keysym.sym = SDL_GetKeyFromScancode(key);
    SDL_PushEvent(&event);
}

void Axis(SDL_Scancode& current, float delta, SDL_Scancode negative, SDL_Scancode positive)
{
    const SDL_Scancode next = delta < -0.035f ? negative : delta > 0.035f ? positive : SDL_SCANCODE_UNKNOWN;
    if (current != next)
    {
        Key(current, false);
        Key(next, true);
        current = next;
    }
}

void Button(bool pressed)
{
    SDL_Event event{};
    event.type = pressed ? SDL_MOUSEBUTTONDOWN : SDL_MOUSEBUTTONUP;
    event.button.button = SDL_BUTTON_LEFT;
    event.button.state = pressed ? SDL_PRESSED : SDL_RELEASED;
    SDL_PushEvent(&event);
}
}

void AndroidTouchUpdate(bool reset)
{
    if (reset)
    {
        move = look = pointer = use = jump = fire = {};
        SDL_FlushEvents(SDL_FINGERDOWN, SDL_FINGERMOTION);
        return;
    }

    SDL_Event events[64];
    const int count = SDL_PeepEvents(events, std::size(events), SDL_GETEVENT, SDL_FINGERDOWN, SDL_FINGERMOTION);
    for (int i = 0; i < count; ++i)
    {
        const auto& finger = events[i].tfinger;
        const bool down = finger.type == SDL_FINGERDOWN;
        const bool up = finger.type == SDL_FINGERUP;
        Touch* touch = nullptr;
        if (down)
        {
            if (AndroidIntroPlaying(pInput->CurrentIR()) || (GEnv.UI && GetUICursor().IsVisible()))
                touch = &pointer;
            else if (finger.x < 0.4f)
                touch = &move;
            else if (finger.x < 0.88f)
                touch = &look;
            else
                touch = finger.y < 0.33f ? &jump : finger.y < 0.66f ? &use : &fire;
            if (touch->active)
                continue;
            *touch = { finger.fingerId, finger.x, finger.y, SDL_SCANCODE_UNKNOWN, SDL_SCANCODE_UNKNOWN, true };
        }
        else
        {
            for (auto* slot : { &move, &look, &pointer, &use, &jump, &fire })
                if (slot->active && slot->id == finger.fingerId)
                    touch = slot;
            if (!touch)
                continue;
        }

        if (touch == &pointer)
        {
            if (GEnv.UI && GetUICursor().IsVisible())
            {
                const Fvector2 pos = GetUICursor().GetCursorPosition();
                pInput->CurrentIR()->IR_OnMouseMove(
                    lroundf((finger.x - pos.x / UI_BASE_WIDTH) * Device.dwWidth),
                    lroundf((finger.y - pos.y / UI_BASE_HEIGHT) * Device.dwHeight));
            }
            if (down || up)
                Button(down);
        }
        else if (touch == &move)
        {
            Axis(move.horizontal, up ? 0.f : finger.x - move.x, SDL_SCANCODE_A, SDL_SCANCODE_D);
            Axis(move.vertical, up ? 0.f : finger.y - move.y, SDL_SCANCODE_W, SDL_SCANCODE_S);
        }
        else if (touch == &look)
        {
            const int dx = lroundf((finger.x - look.x) * Device.dwWidth);
            const int dy = lroundf((finger.y - look.y) * Device.dwHeight);
            if (dx || dy)
                pInput->CurrentIR()->IR_OnMouseMove(dx, dy);
            look.x += float(dx) / Device.dwWidth;
            look.y += float(dy) / Device.dwHeight;
        }
        else if (down || up)
        {
            if (touch == &fire)
                Button(down);
            else
                Key(touch == &jump ? SDL_SCANCODE_SPACE : SDL_SCANCODE_F, down);
        }
        if (up)
            touch->active = false;
    }
}

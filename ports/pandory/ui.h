// ui.cpp: what core/sdl/sdl.cpp and core/wsi/gl_context.cpp call
#pragma once
#include <atomic>
union SDL_Event;
void pandoryBeforeEvents();
bool pandoryEvent(const SDL_Event& event);	// true: handled
void pandoryAfterEvents();
void pandoryCreateDriver();
namespace pandory { extern std::atomic<bool> fullSpeed; }	// KEEP FULL SPEED (full_speed.cpp)

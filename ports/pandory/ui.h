// ui.cpp: what core/sdl/sdl.cpp and core/wsi/gl_context.cpp call
#pragma once
union SDL_Event;
void pandoryBeforeEvents();
bool pandoryEvent(const SDL_Event& event);	// true: handled
void pandoryAfterEvents();
void pandoryCreateDriver();

// Pandory DX: the box's SDL is 2.0.7. The few joystick calls Flycast makes that came later report "not supported".
#pragma once
#include <SDL.h>
#if !SDL_VERSION_ATLEAST(2, 0, 9)
static inline int SDL_JoystickRumble(SDL_Joystick *, Uint16, Uint16, Uint32) { return -1; }
#endif
#if !SDL_VERSION_ATLEAST(2, 0, 12)
static inline void SDL_JoystickSetPlayerIndex(SDL_Joystick *, int) {}
#endif
#if !SDL_VERSION_ATLEAST(2, 0, 18)
static inline SDL_bool SDL_JoystickHasRumble(SDL_Joystick *) { return SDL_FALSE; }
#endif
#if !SDL_VERSION_ATLEAST(2, 0, 14)
#define SDL_HAPTIC_STEERING_AXIS SDL_HAPTIC_CARTESIAN	// never reached: no wheel here has haptics
#endif
#if !SDL_VERSION_ATLEAST(2, 0, 18)
#define SDL_WINDOWEVENT_DISPLAY_CHANGED 0x7f	// never sent by 2.0.7
#endif

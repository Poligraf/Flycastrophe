// The Pandory DX cabinet's keys. Pure (no SDL, no emulator; the clock is the steps, 60 a second), tested by tests/keys_test.cpp.
//  * Start is held back 6 steps (100 ms), so that the first key of 1 + 2 (the menu) does nothing in the game; a shorter tap still
//    reaches the game, for at least 5 steps. In an arcade game Start puts a coin in first: a cabinet has no coin key.
//  * A key keeps what it was when it went down until it is let go, whatever opens or closes meanwhile.
#pragma once
#include <cstdint>

namespace pandory
{
enum Button { Up, Down, Left, Right, B1, B2, B3, B4, B5, B6, Start, Select, ButtonCount };
enum Layout { LayoutNormal, LayoutFighting, LayoutDriving, LayoutCount };
enum Stick { StickBoth, StickPad, StickAnalog, StickCount };	// what the joystick moves

struct Key { uint16_t scancode; uint8_t player, button; };	// SDL scancodes, as the box's gpio-keys send them
constexpr Key Keys[] = {
	{ 82, 0, Up }, { 81, 0, Down }, { 80, 0, Left }, { 79, 0, Right },	// arrows
	{ 4, 0, B1 }, { 5, 0, B2 }, { 6, 0, B3 }, { 7, 0, B4 }, { 8, 0, B5 }, { 9, 0, B6 },	// A B C D E F
	{ 30, 0, Start }, { 12, 0, Select },	// 1, I
	{ 75, 1, Up }, { 78, 1, Down }, { 74, 1, Left }, { 77, 1, Right },	// PageUp, PageDown, Home, End
	{ 14, 1, B1 }, { 15, 1, B2 }, { 16, 1, B3 }, { 17, 1, B4 }, { 18, 1, B5 }, { 19, 1, B6 },	// K L M N O P
	{ 31, 1, Start }, { 38, 1, Select },	// 2, 9
};

// the emulated pad (core/input/gamepad.h, DreamcastKey) and its two triggers
enum : uint32_t { PadC = 1, PadB = 2, PadA = 4, PadStart = 8, PadUp = 16, PadDown = 32, PadLeft = 64, PadRight = 128, PadZ = 256,
	PadY = 512, PadX = 1024, PadCoin = 2048, TrigL = 1u << 30, TrigR = 1u << 31 };
constexpr uint32_t PadMap[LayoutCount][6] = {
	{ PadA, PadB, PadX, PadY, TrigL, TrigR },
	{ PadX, PadY, TrigL, PadA, PadB, TrigR },	// three punches, three kicks
	{ TrigR, TrigL, PadA, PadB, PadX, PadY },	// gas, brake
};
constexpr uint32_t ArcadeMap[6] = { PadA, PadB, PadC, PadX, PadY, PadZ };	// the machine's own buttons 1 to 6

class StartKey
{
public:
#ifndef PANDORY_HOLD
#define PANDORY_HOLD 6
#endif
	static constexpr int Hold = PANDORY_HOLD, Coin = 4, Gap = 2, Pulse = 5;

	// down: the key now. What the game gets in this step: PadStart, PadCoin or 0
	uint32_t step(bool down, bool coins)
	{
		const bool pressed = down && !was;
		was = down;
		if (blocked) {
			blocked = down;
			return 0;
		}
		if (age < 0) {
			if (!pressed)
				return 0;
			age = 0;
		}
		const int now = age++;
		if (now < Hold)
			return 0;
		if (coins && now < Hold + Coin)
			return PadCoin;
		const int startAt = coins ? Hold + Coin + Gap : Hold;
		if (now < startAt)
			return 0;
		if (down || now < startAt + Pulse)
			return PadStart;
		age = -1;
		return 0;
	}
	void cancel(bool down) {
		age = -1;
		was = blocked = down;	// held: nothing until it is let go
	}

private:
	int age = -1;
	bool was = false, blocked = false;
};

struct PadState { uint32_t on = 0; int x = 0, y = 0; };	// x, y: -1, 0, 1

class Pads
{
public:
	enum Action { None, Menu, Quit, Press };	// Press: a menu key, in `button`
	int button = -1;

	static const Key *find(int scancode)
	{
		for (const Key& k : Keys)
			if (k.scancode == scancode)
				return &k;
		return nullptr;
	}

	// a key went down or up (no repeats). menu: a menu or the list has the keys
	Action key(int scancode, bool down, bool menu)
	{
		const Key *k = find(scancode);
		if (k == nullptr)
			return None;
		const int p = k->player, b = k->button;
		held[p][b] = down;
		if (down)
			tapped[p][b] = 2;	// a press shorter than a frame still counts for one
		else
			dead[p][b] = false;
		if (b == Start)
		{
			const bool both = down && held[!p][Start] && !chord, was = chord;
			if (both) {
				chord = true;
				start[0].cancel(true), start[1].cancel(true);
				tapped[0][Start] = tapped[1][Start] = 0;
				dead[0][Start] = dead[1][Start] = true;
				return Menu;
			}
			const bool wasDead = startDead[p];
			startDead[p] = false;	// a new press, or let go
			if (!held[0][Start] && !held[1][Start])
				chord = false;
			// in a menu Start chooses as it is let go, so that the first of 1 + 2 chooses nothing
			if (menu && !down && !was && !wasDead) {
				button = B1;
				return Press;
			}
			return None;
		}
		if (down && b == B4 && held[p][Start])
			return Quit;
		if (down && b == Select)
			return Menu;
		if (down && menu) {
			button = b;
			return Press;
		}
		return None;
	}

	// a menu or the list opened or closed: what is held now does nothing until it is let go
	void reset()
	{
		for (int p = 0; p < 2; p++)
		{
			for (int b = 0; b < ButtonCount; b++) {
				dead[p][b] = held[p][b];
				tapped[p][b] = 0;
			}
			startDead[p] = held[p][Start];
			start[p].cancel(held[p][Start]);
		}
	}

	// the direction held now in a menu, or -1
	int direction() const
	{
		for (int p = 0; p < 2; p++)
			for (int b = Up; b <= Right; b++)
				if (held[p][b] && !dead[p][b])
					return b;
		return -1;
	}

	// 60 times a second while the game runs
	void step(bool arcade)
	{
		for (int p = 0; p < 2; p++)
		{
			startOn[p] = start[p].step(held[p][Start] || tapped[p][Start] != 0, arcade);
			for (int b = 0; b < ButtonCount; b++)
			{
				on[p][b] = b != Start && (held[p][b] || tapped[p][b] != 0) && !dead[p][b];
				if (tapped[p][b] != 0)
					tapped[p][b]--;
			}
		}
	}

	PadState state(int p, int layout, int stick, bool arcade) const
	{
		PadState s;
		s.on = startOn[p];
		for (int i = 0; i < 6; i++)
			if (on[p][B1 + i])
				s.on |= arcade ? ArcadeMap[i] : PadMap[layout][i];
		if (stick != StickAnalog)
		{
			if (on[p][Up]) s.on |= PadUp; else if (on[p][Down]) s.on |= PadDown;
			if (on[p][Left]) s.on |= PadLeft; else if (on[p][Right]) s.on |= PadRight;
		}
		if (stick != StickPad) {
			s.x = on[p][Right] - on[p][Left];
			s.y = on[p][Down] - on[p][Up];
		}
		return s;
	}

private:
	bool held[2][ButtonCount] {}, dead[2][ButtonCount] {}, on[2][ButtonCount] {};
	uint8_t tapped[2][ButtonCount] {};
	StartKey start[2];
	uint32_t startOn[2] {};
	bool startDead[2] {};	// held since before the menu opened
	bool chord = false;
};
}

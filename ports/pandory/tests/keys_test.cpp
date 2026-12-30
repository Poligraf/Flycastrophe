// g++ -std=c++17 -I.. keys_test.cpp && ./a.out : "keys ok". Must fail with -DPANDORY_HOLD=2.
#include "pandory_keys.h"
#include <cstdio>
using namespace pandory;
static int bad;
#define CHECK(c, ...) do { if (!(c)) { bad++; printf("FAIL: " __VA_ARGS__); puts(""); } } while (0)

// the cabinet's keys, written down here again: a key missing from the table must be noticed
static const int cabinet[2][ButtonCount] = {
	{ 82, 81, 80, 79, 4, 5, 6, 7, 8, 9, 30, 12 },
	{ 75, 78, 74, 77, 14, 15, 16, 17, 18, 19, 31, 38 },
};

int main()
{
	for (int p = 0; p < 2; p++)
		for (int b = 0; b < ButtonCount; b++)
		{
			const Key *k = Pads::find(cabinet[p][b]);
			CHECK(k != nullptr && k->player == p && k->button == b, "player %d's key %d (scancode %d) is missing or wrong", p + 1, b, cabinet[p][b]);
		}
	CHECK(Pads::find(40) == nullptr && Pads::find(41) == nullptr, "Enter or Esc is a game key");
	// Start: every press length, console and arcade
	for (int coins = 0; coins < 2; coins++)
		for (int len = 1; len <= 30; len++)
		{
			StartKey k;
			int coin = 0, start = 0, firstCoin = -1, firstStart = -1;
			for (int t = 0; t < 80; t++)
			{
				const uint32_t on = k.step(t < len, coins != 0);
				CHECK(on == 0 || on == PadCoin || on == PadStart, "coin and Start together, length %d", len);
				if (on == PadCoin) { coin++; if (firstCoin < 0) firstCoin = t; }
				if (on == PadStart) { start++; if (firstStart < 0) firstStart = t; }
			}
			CHECK(coin == (coins ? 4 : 0), "length %d: %d coin steps", len, coin);
			CHECK(start >= 5, "length %d: Start for %d steps", len, start);
			CHECK((coins ? firstCoin : firstStart) >= 6, "length %d: not held back", len);
			CHECK(!coins || firstCoin < firstStart, "length %d: Start before the coin", len);
		}
	// every button of both players in the game, one at a time, all layouts
	for (int arcade = 0; arcade < 2; arcade++)
		for (int layout = 0; layout < LayoutCount; layout++)
			for (const Key& key : Keys)
			{
				if (key.button == Start || key.button == Select)
					continue;
				Pads p;
				CHECK(p.key(key.scancode, true, false) == Pads::None, "scancode %d does something else", key.scancode);
				p.step(arcade != 0);
				const PadState s = p.state(key.player, layout, StickBoth, arcade != 0), other = p.state(!key.player, layout, StickBoth, arcade != 0);
				static const uint32_t dirs[] = { PadUp, PadDown, PadLeft, PadRight };
				static const int dx[] = { 0, 0, -1, 1 }, dy[] = { -1, 1, 0, 0 };
				if (key.button <= Right)
					CHECK(s.on == dirs[key.button] && s.x == dx[key.button] && s.y == dy[key.button], "direction %d wrong", key.scancode);
				else
					CHECK(s.on == (arcade ? ArcadeMap[key.button - B1] : PadMap[layout][key.button - B1]) && s.on != 0 && !s.x && !s.y, "button %d wrong", key.scancode);
				CHECK(other.on == 0 && other.x == 0 && other.y == 0, "scancode %d reaches the other player", key.scancode);
				p.key(key.scancode, false, false);
				for (int i = 0; i < 3; i++) p.step(arcade != 0);
				CHECK(p.state(key.player, layout, StickBoth, arcade != 0).on == 0, "scancode %d sticks", key.scancode);
			}
	// 1 + 2, any order, 0 to 5 steps apart: the menu, and nothing in the game
	for (int first = 0; first < 2; first++)
		for (int gap = 0; gap <= 5; gap++)
		{
			Pads p;
			uint32_t seen = 0;
			CHECK(p.key(first ? 31 : 30, true, false) == Pads::None, "one Start key opens something");
			for (int i = 0; i < gap; i++) { p.step(true); seen |= p.state(0, 0, 0, true).on | p.state(1, 0, 0, true).on; }
			CHECK(p.key(first ? 30 : 31, true, false) == Pads::Menu, "1 + 2 does not open the menu");
			p.reset();
			for (int i = 0; i < 20; i++) { p.step(true); seen |= p.state(0, 0, 0, true).on | p.state(1, 0, 0, true).on; }
			CHECK(p.key(30, false, true) == Pads::None && p.key(31, false, true) == Pads::None, "letting go of 1 + 2 chooses in the menu");
			CHECK(seen == 0, "1 + 2 reaches the game (%x, gap %d)", seen, gap);
			// Start alone chooses, as it is let go
			CHECK(p.key(30, true, true) == Pads::None && p.key(30, false, true) == Pads::Press && p.button == B1, "Start does not choose in a menu");
			// and works in the game again
			p.reset();
			p.key(30, true, false);
			seen = 0;
			for (int i = 0; i < 20; i++) { p.step(false); seen |= p.state(0, 0, 0, false).on; }
			CHECK(seen == PadStart, "Start is dead after the menu");
		}
	// Start + button 4, Select, both players
	for (int pl = 0; pl < 2; pl++)
	{
		Pads p;
		CHECK(p.key(pl ? 38 : 12, true, false) == Pads::Menu, "Select does not open the menu");
		p.key(pl ? 31 : 30, true, false);
		CHECK(p.key(pl ? 17 : 7, true, false) == Pads::Quit, "Start + button 4 does not quit");
		CHECK(p.key(pl ? 7 : 17, true, false) == Pads::None, "the other player's button 4 quits");
	}
	// held through a closing menu: dead until let go
	{
		Pads p;
		p.key(4, true, true);
		p.reset();
		p.step(false);
		CHECK(p.state(0, 0, 0, false).on == 0, "A held in the menu reaches the game");
		p.key(4, false, false); p.key(4, true, false); p.step(false);
		CHECK(p.state(0, 0, 0, false).on == PadA, "A is dead after the menu");
	}
	// a press shorter than a frame
	{
		Pads p;
		p.key(5, true, false); p.key(5, false, false); p.step(false);
		CHECK(p.state(0, 0, 0, false).on == PadB, "a short press is lost");
	}
	puts(bad ? "keys: FAILED" : "keys ok");
	return bad != 0;
}

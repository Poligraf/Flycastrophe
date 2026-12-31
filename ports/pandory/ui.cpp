// The Pandory DX's list, menu, messages and cabinet keys, in place of Flycast's desktop menu (core/ui). It has the functions of
// core/ui/gui.h that the rest of the program calls. Everything here runs on the main thread, which owns the window and the GL context;
// the console runs on a thread of its own (config::ThreadedRendering).
#include "ui.h"
#include "disc_set.h"
#include "imgread/common.h"
#include "pandory_keys.h"
#include "font8x8.h"
#include "headless.h"
#include "types.h"
#include "emulator.h"
#include "stdclass.h"
#include "cfg/option.h"
#include "hw/naomi/naomi_roms.h"
#include "input/gamepad_device.h"
#include "oslib/directory.h"
#include "oslib/oslib.h"
#include "rend/gles/gles.h"
#include "ui/gui.h"
#include "ui/imgui_driver.h"
#include "ui/mainui.h"
#include "wsi/gl_context.h"
#include <SDL.h>
#include <algorithm>
#include <atomic>
#include <csignal>
#include <cstdarg>
#include <functional>
#include <future>
#include <mutex>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>

GuiState gui_state = GuiState::Main;
std::unique_ptr<ImGuiDriver> imguiDriver;	// only its present() is used

namespace
{
pandory::Pads pads;
bool fromCommandLine, menuWanted, leaving;
std::string message;				// a screen of its own, until a button
std::string gameName;				// the file's name without its ending; names the settings file
std::vector<std::function<void()>> tasks;
std::mutex taskMutex;
std::atomic<u32> vblanks { 0 };
char speedLine[64];

int envInt(const char *name, int def)
{
	const char *e = getenv(name);
	return e != nullptr && *e != '\0' ? atoi(e) : def;
}

// ---- settings: <data>/settings/default.cfg, then <data>/settings/<game>.cfg
struct Options { int volume = 100, buttons = 0, stick = 0, frameskip = 2, shadows = 1, sort = 0, speed = 0, full = 1; } opt;
const struct { const char *name; int Options::*value; int max; } OptionList[] = {
	{ "volume", &Options::volume, 100 }, { "buttons", &Options::buttons, pandory::LayoutCount - 1 }, { "stick", &Options::stick, pandory::StickCount - 1 },
	{ "frameskip", &Options::frameskip, 2 }, { "shadows", &Options::shadows, 1 }, { "sort", &Options::sort, 1 }, { "speed", &Options::speed, 1 },
	{ "full_speed", &Options::full, 1 },
};
std::string settingsFile(const std::string& name) {
	return get_writable_data_path("settings/" + name + ".cfg");
}
void loadOptions(const std::string& name)
{
	if (FILE *f = fopen(settingsFile(name).c_str(), "r"))
	{
		char key[32];
		int v;
		while (fscanf(f, "%31s %d", key, &v) == 2)
			for (const auto& o : OptionList)
				if (!strcmp(key, o.name))
					opt.*o.value = std::clamp(v, 0, o.max);
		fclose(f);
	}
}
void saveOptions(const std::string& name)
{
	mkdir(get_writable_data_path("settings").c_str(), 0755);
	FILE *f = fopen(settingsFile(name).c_str(), "w");
	if (f == nullptr) {
		WARN_LOG(COMMON, "settings: cannot write %s", settingsFile(name).c_str());
		return;
	}
	for (const auto& o : OptionList)
		fprintf(f, "%s %d\n", o.name, opt.*o.value);
	fclose(f);
}
void applyOptions()
{
	config::AudioVolume.set(opt.volume);
	config::AudioVolume.calcDbPower();
	config::AutoSkipFrame.set(opt.frameskip);
	config::ModifierVolumes.set(opt.shadows != 0);
	config::PerStripSorting.set(opt.sort == 0);
	pandory::fullSpeed = opt.full != 0;
}

// ---- text: one 128x64 alpha texture of the 96 characters, two triangles a character, on a 640x480 screen
struct Vertex { float x, y, u, v; u8 colour[4]; };
std::vector<Vertex> vertices;
GLuint program, fontTexture;
const u8 Colours[4][3] = { { 160, 170, 190 }, { 255, 255, 255 }, { 255, 210, 60 }, { 90, 130, 220 } };

void textInit()
{
	const char *vs = "attribute vec4 p;attribute lowp vec4 c;varying mediump vec2 t;varying lowp vec4 v;"
			"void main(){gl_Position=vec4(p.xy,0.0,1.0);t=p.zw;v=c;}";
	const char *fs = "precision mediump float;uniform sampler2D s;varying mediump vec2 t;varying lowp vec4 v;"
			"void main(){gl_FragColor=vec4(v.rgb,v.a*texture2D(s,t).a);}";
	const GLuint a = glCreateShader(GL_VERTEX_SHADER), b = glCreateShader(GL_FRAGMENT_SHADER);
	glShaderSource(a, 1, &vs, nullptr);
	glCompileShader(a);
	glShaderSource(b, 1, &fs, nullptr);
	glCompileShader(b);
	program = glCreateProgram();
	glAttachShader(program, a);
	glAttachShader(program, b);
	glBindAttribLocation(program, 0, "p");
	glBindAttribLocation(program, 1, "c");
	glLinkProgram(program);
	glDeleteShader(a);
	glDeleteShader(b);
	static u8 px[64][128];
	for (int c = 0; c < 96; c++)
		for (int y = 0; y < 8; y++)
			for (int x = 0; x < 8; x++)
				px[c / 16 * 8 + y][c % 16 * 8 + x] = (font8x8[c][y] >> x) & 1 ? 255 : 0;
	glActiveTexture(GL_TEXTURE0);
	glGenTextures(1, &fontTexture);
	glBindTexture(GL_TEXTURE_2D, fontTexture);
	glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
	glTexImage2D(GL_TEXTURE_2D, 0, GL_ALPHA, 128, 64, 0, GL_ALPHA, GL_UNSIGNED_BYTE, px);
	glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
}
void text(const char *s, int x, int y, int size, const u8 *colour)
{
	for (; *s != '\0'; s++, x += size)
	{
		const int c = (u8)*s - 32;
		if (c <= 0 || c >= 96)
			continue;
		const float u = c % 16 / 16.f, v = c / 16 / 8.f;
		for (int i : { 0, 1, 2, 2, 1, 3 })
		{
			const int r = i & 1, b = i >> 1;
			vertices.push_back({ (x + r * size) / 320.f - 1, 1 - (y + b * size) / 240.f, u + r / 16.f, v + b / 8.f,
				{ colour[0], colour[1], colour[2], 255 } });
		}
	}
}
void flushText()
{
	if (vertices.empty())
		return;
	if (program == 0)
		textInit();
	glDisable(GL_DEPTH_TEST);
	glDisable(GL_STENCIL_TEST);
	glDisable(GL_CULL_FACE);
	glDisable(GL_SCISSOR_TEST);
	glEnable(GL_BLEND);
	glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
	glUseProgram(program);
	glActiveTexture(GL_TEXTURE0);
	glBindTexture(GL_TEXTURE_2D, fontTexture);
	glUniform1i(glGetUniformLocation(program, "s"), 0);
	glBindBuffer(GL_ARRAY_BUFFER, 0);
	glEnableVertexAttribArray(0);
	glEnableVertexAttribArray(1);
	for (int i = 2; i < 8; i++)
		glDisableVertexAttribArray(i);
	glVertexAttribPointer(0, 4, GL_FLOAT, GL_FALSE, sizeof(Vertex), &vertices[0].x);
	glVertexAttribPointer(1, 4, GL_UNSIGNED_BYTE, GL_TRUE, sizeof(Vertex), &vertices[0].colour);
	glDrawArrays(GL_TRIANGLES, 0, vertices.size());
	glDisableVertexAttribArray(0);
	glDisableVertexAttribArray(1);
	vertices.clear();
	glcache.Reset();	// what the renderer believes to be set
}

class Page
{
public:
	Page()
	{
		if (pandoryHeadless())
			return;
		glBindFramebuffer(GL_FRAMEBUFFER, 0);
		glViewport(0, 0, settings.display.width, settings.display.height);
		glDisable(GL_SCISSOR_TEST);
		glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
		glClearColor(0.02f, 0.03f, 0.08f, 1.f);
		glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
	}
	void line(int row, int colour, const char *fmt, ...) __attribute__((format(printf, 4, 5)))
	{
		char s[41];
		va_list a;
		va_start(a, fmt);
		vsnprintf(s, sizeof(s), fmt, a);
		va_end(a);
		text(s, 0, 16 + row * 16, 16, Colours[colour]);
	}
	~Page()
	{
		if (pandoryHeadless())
			vertices.clear();
		else {
			flushText();
			glcache.Reset();
			imguiDriver->setFrameRendered();
		}
	}
};

// ---- the game list
struct GameFile
{
	std::string name, path;
	bool operator<(const GameFile& o) const { return strcasecmp(name.c_str(), o.name.c_str()) < 0; }
};
std::vector<GameFile> games;
bool scanned;
int listAt, listTop, repeatWait;

bool endsWith(const std::string& s, const char *e) {
	const size_t n = strlen(e);
	return s.size() > n && !strcasecmp(s.c_str() + s.size() - n, e);
}
// an arcade set is known by its file name
const char *arcadeName(const std::string& set)
{
	for (const Game *g = Games; g->name != nullptr; g++)
		if (!strcasecmp(g->name, set.c_str()))
			return g->description;
	return nullptr;
}
void findGames(const std::string& dir, int depth)
{
	DIR *d = opendir(dir.c_str());
	if (d == nullptr)
		return;
	std::vector<std::string> sub, gdi, cue, other;
	while (dirent *e = readdir(d))
	{
		const std::string n = e->d_name;
		struct stat st;
		if (n[0] == '.' || stat((dir + "/" + n).c_str(), &st) != 0)
			continue;
		if (S_ISDIR(st.st_mode)) sub.push_back(n);
		else if (endsWith(n, ".gdi")) gdi.push_back(n);
		else if (endsWith(n, ".cue")) cue.push_back(n);
		else if (endsWith(n, ".cdi") || endsWith(n, ".chd")) other.push_back(n);
		else if (endsWith(n, ".zip") || endsWith(n, ".7z"))
		{
			const char *title = arcadeName(n.substr(0, n.rfind('.')));
			if (title != nullptr)
				games.push_back({ title, dir + "/" + n });
		}
	}
	closedir(d);
	if (gdi.empty())
		other.insert(other.end(), cue.begin(), cue.end());	// a .cue beside a .gdi is the same game
	for (const std::string& n : gdi)	// one .gdi in a folder of its own: the folder names the game
		games.push_back({ depth > 0 && gdi.size() == 1 ? dir.substr(dir.rfind('/') + 1) : n.substr(0, n.size() - 4), dir + "/" + n });
	for (const std::string& n : other)
		if (arcadeName(dir.substr(dir.rfind('/') + 1)) == nullptr)	// the disc of an arcade (GD-ROM) set: its .zip is listed
			games.push_back({ n.substr(0, n.size() - 4), dir + "/" + n });
	if (depth < 3)
		for (const std::string& n : sub)
			findGames(dir + "/" + n, depth + 1);
}
std::string lastGameFile() {
	return get_writable_data_path("settings/last_game.txt");
}
void scanGames()
{
	games.clear();
	const char *e = getenv("PANDORY_GAMES");
	if (e != nullptr && *e != '\0')
		findGames(e, 0);
	else {
		findGames("games", 0);
		findGames("../reicast/games", 0);	// the Reicast port's, if it is on the card
	}
	std::sort(games.begin(), games.end());
	scanned = true;
	NOTICE_LOG(COMMON, "games: %d", (int)games.size());
	if (FILE *f = fopen(lastGameFile().c_str(), "r"))
	{
		char b[512];
		if (fgets(b, sizeof(b), f) != nullptr) {
			b[strcspn(b, "\r\n")] = '\0';
			for (size_t i = 0; i < games.size(); i++)
				if (games[i].path == b)
					listAt = i;
		}
		fclose(f);
	}
}

// the menu key pressed since the last picture, a held direction repeated; -1 none
int pressed = -1;
int menuKey()
{
	int k = pressed;
	pressed = -1;
	const int held = pads.direction();
	repeatWait = held < 0 ? 0 : repeatWait + 1;
	if (k < 0 && repeatWait > 20 && repeatWait % 4 == 0)
		k = held;
	return k;
}

void rememberGame(const std::string& path)
{
	mkdir(get_writable_data_path("settings").c_str(), 0755);
	if (FILE *f = fopen(lastGameFile().c_str(), "w")) {
		fprintf(f, "%s\n", path.c_str());
		fclose(f);
	}
}

// the discs of the game that runs, the one in the drive included; empty: it has only one
std::vector<GameFile> discSet()
{
	if (!scanned)
		scanGames();
	std::vector<GameFile> set;
	if (!settings.platform.isArcade())
		for (const auto& g : games)
			if (g.path == settings.content.path || disc_sibling(g.name, gameName))
				set.push_back(g);
	if (set.size() < 2)
		set.clear();
	return set;
}
// Another disc: the lid opens, the game goes on and sees it (Shenmue waits for that), a moment later the lid closes over the new disc.
GameFile discNext;
u32 discAt;		// the vblank for closing the lid; 0: nothing to do
constexpr u32 LidOpen = 90;

// both with the game standing still
void openLid(const GameFile& disc)
{
	NOTICE_LOG(COMMON, "disc: lid open");
	gdr::openLid();		// not emu.openGdrom(): that forgets which game it is, and its memory card's name with it
	discNext = disc;
	discAt = std::max(1u, vblanks.load(std::memory_order_relaxed) + LidOpen);
}
void closeLid()
{
	discAt = 0;
	try {
		emu.insertGdrom(discNext.path);
		NOTICE_LOG(COMMON, "disc: in the drive now: %s", discNext.path.c_str());
		gameName = discNext.name;
	} catch (const FlycastException& e) {
		gui_error(discNext.name + ": " + e.what());
	}
	applyOptions();		// the disc change has loaded the settings anew
	saveOptions(gameName);
	rememberGame(discNext.path);
}

void quit()
{
	leaving = true;
	dc_exit();
}

void drawList()
{
	using namespace pandory;
	if (!scanned)
		scanGames();
	constexpr int Rows = 20;
	const int n = games.size();
	const int k = menuKey();
	if (k == Up) listAt--;
	if (k == Down) listAt++;
	if (k == Left) listAt -= Rows;
	if (k == Right) listAt += Rows;
	listAt = std::max(0, std::min(n - 1, listAt));
	if (listAt < listTop) listTop = listAt;
	if (listAt >= listTop + Rows) listTop = listAt - Rows + 1;
	menuWanted = false;
	if (k == B2) {
		quit();
		return;
	}
	if (k == B1 && n > 0)
	{
		rememberGame(games[listAt].path);
		gui_start_game(games[listAt].path);
		return;
	}
	Page p;
	p.line(1, 3, "  FLYCASTROPHE     PANDORY DX");
	for (int i = 0; i < Rows && listTop + i < n; i++)
		p.line(3 + i, listTop + i == listAt ? 2 : 0, "%s%.36s", listTop + i == listAt ? " > " : "   ", games[listTop + i].name.c_str());
	if (n == 0) {
		p.line(6, 1, "   NO GAMES FOUND");
		p.line(8, 0, "   DREAMCAST: .CHD .CUE .GDI .CDI");
		p.line(9, 0, "   NAOMI, ATOMISWAVE: .ZIP");
		p.line(11, 0, "   PUT THEM IN THE GAMES FOLDER");
	}
	p.line(25, 3, "  A START   B QUIT   %d/%d", n == 0 ? 0 : listAt + 1, n);
}

void drawMenu()
{
	using namespace pandory;
	enum { Resume, Volume, Buttons, Joystick, Skip, Full, Shadows, Sort, Speed, Disc, List, Quit, Count };
	static const char *const buttonNames[] = { "NORMAL", "FIGHTING", "DRIVING" };
	static const char *const padNames[] = { "A  B  X  Y  L  R", "X  Y  L  A  B  R", "R  L  A  B  X  Y" };
	static const char *const stickNames[] = { "PAD AND STICK", "PAD", "ANALOG STICK" };
	static const char *const skipNames[] = { "OFF", "SOME", "AUTO" };
	static const int volumes[] = { 0, 2, 5, 10, 15, 20, 30, 40, 50, 60, 80, 100 };
	static int at;
	static bool open;
	static std::vector<GameFile> discs;
	static int disc, discWas;
	if (!open)
	{
		open = true;
		discs = discSet();
		for (size_t i = 0; i < discs.size(); i++)
			if (discs[i].path == settings.content.path)
				disc = discWas = i;
	}
	const bool arcade = settings.platform.isArcade();
	const int k = menuKey();
	const int d = k == Right || k == B1 ? 1 : k == Left ? -1 : 0;
	if (k == Up) at = (at + Count - 1) % Count;
	if (k == Down) at = (at + 1) % Count;
	if (at == Disc && discs.empty())	// not shown
		at += k == Up ? -1 : 1;
	if (d != 0)
		switch (at)
		{
		case Volume:
			{
				int i = 0;
				while (i < (int)std::size(volumes) - 1 && volumes[i] < opt.volume) i++;
				opt.volume = volumes[std::clamp(i + d, 0, (int)std::size(volumes) - 1)];
			}
			break;
		case Buttons: opt.buttons = (opt.buttons + LayoutCount + d) % LayoutCount; break;
		case Joystick: opt.stick = (opt.stick + StickCount + d) % StickCount; break;
		case Skip: opt.frameskip = (opt.frameskip + 3 + d) % 3; break;
		case Full: opt.full ^= 1; break;
		case Shadows: opt.shadows ^= 1; break;
		case Sort: opt.sort ^= 1; break;
		case Speed: opt.speed ^= 1; break;
		case Disc: if (k != B1) disc = (disc + (int)discs.size() + d) % (int)discs.size(); break;
		}
	const bool change = k == B1 && at == Disc && disc != discWas;
	if (k == B2 || menuWanted || (k == B1 && at == Resume) || change)
	{
		menuWanted = open = false;
		at = Resume;
		applyOptions();
		saveOptions(gameName);
		if (change)
			openLid(discs[disc]);
		NOTICE_LOG(COMMON, "menu: closed");
		gui_setState(GuiState::Closed);
		return;
	}
	if (k == B1 && (at == List || at == Quit))
	{
		open = false;
		saveOptions(gameName);
		if (at == Quit)
			quit();
		else {
			fromCommandLine = false;
			gui_stop_game();
		}
		at = Resume;
		return;
	}
	Page p;
	char v[Count][40];
	snprintf(v[Resume], 40, "RESUME");
	snprintf(v[Volume], 40, "VOLUME        %d%%", opt.volume);
	snprintf(v[Buttons], 40, "BUTTONS       %s", arcade ? "THE MACHINE'S OWN" : buttonNames[opt.buttons]);
	snprintf(v[Joystick], 40, "JOYSTICK IS   %s", stickNames[opt.stick]);
	snprintf(v[Skip], 40, "FRAME SKIP    %s", skipNames[opt.frameskip]);
	snprintf(v[Full], 40, "KEEP FULL SPEED  %s", opt.full ? "ON" : "OFF");
	snprintf(v[Shadows], 40, "SHADOWS       %s", opt.shadows ? "ON" : "OFF");
	snprintf(v[Sort], 40, "TRANSPARENCY  %s", opt.sort ? "EXACT" : "FAST");
	snprintf(v[Speed], 40, "SHOW SPEED    %s", opt.speed ? "ON" : "OFF");
	std::string rest;
	snprintf(v[Disc], 40, "DISC          %d%s", discs.empty() ? 1 : disc_number(discs[disc].name, rest), disc == discWas ? "" : "  A PUTS IT IN");
	snprintf(v[List], 40, "BACK TO THE GAME LIST");
	snprintf(v[Quit], 40, "QUIT");
	p.line(1, 3, "  %.36s", gameName.c_str());
	for (int i = 0; i < Count; i++)
		if (i != Disc || !discs.empty())
			p.line(4 + i + (i > 0) + (i > Disc), i == at ? 2 : 0, "%s%s", i == at ? " > " : "   ", v[i]);
	p.line(19, 0, "   CABINET    A  B  C  D  E  F");
	p.line(20, 0, arcade ? "   MACHINE    1  2  3  4  5  6" : "   DREAMCAST  %s", padNames[opt.buttons]);
	p.line(25, 3, "  A CHOOSE  B BACK  LEFT RIGHT CHANGE");
}

// ---- loading, on a thread of its own
LoadProgress progress;
std::future<void> loading;

void drawLoading()
{
	if (loading.valid() && loading.wait_for(std::chrono::seconds(0)) == std::future_status::ready)
	{
		try {
			loading.get();
			applyOptions();
			gui_setState(GuiState::Closed);
			NOTICE_LOG(COMMON, "game: %s (volume %d, buttons %d, stick %d, frame skip %d, shadows %d, sort %d, full speed %d)", gameName.c_str(), opt.volume,
					opt.buttons, opt.stick, opt.frameskip, opt.shadows, opt.sort, opt.full);
		} catch (const std::exception& e) {
			gui_stop_game(e.what());
		}
		return;
	}
	Page p;
	p.line(12, 1, "  LOADING");
	p.line(14, 0, "  %.38s", gameName.c_str());
	const char *label = progress.label;
	if (label != nullptr)
		p.line(16, 0, "  %.24s %3d%%", label, (int)(progress.progress * 100.f));
}

bool drawMessage()
{
	if (message.empty())
		return false;
	const int k = menuKey();
	menuWanted = false;
	if (k == pandory::B1 || k == pandory::B2)
	{
		message.clear();
		if (fromCommandLine)
			quit();
		return true;
	}
	Page p;
	p.line(4, 2, "  THIS DID NOT WORK");
	int row = 7;
	std::string line;
	const auto put = [&] { if (row < 24) p.line(row++, 1, "  %s", line.c_str()); line.clear(); };
	for (size_t i = 0; i <= message.size(); i++)
	{
		if (i == message.size() || message[i] == '\n' || (message[i] == ' ' && line.size() > 26) || line.size() >= 36)
			put();
		if (i < message.size() && message[i] != '\n' && !(message[i] == ' ' && line.empty()))
			line += message[i];
	}
	p.line(25, 3, fromCommandLine ? "  A QUIT" : "  A BACK TO THE LIST");
	return true;
}

// asked to end from outside: as QUIT in the menu; the second time at once
volatile sig_atomic_t endAsked;
void onEnd(int)
{
	if (endAsked)
		_exit(1);
	endAsked = 1;
}

void onVblank(Event, void *) {
	vblanks.fetch_add(1, std::memory_order_relaxed);
}

// PANDORY_TESTKEYS="<ms>:<scancode>+,<ms>:<scancode>-,...": key events for the tests, ms since the program began
void testKeys()
{
	static const char *s = getenv("PANDORY_TESTKEYS");
	int at, sc;
	char d;
	while (s != nullptr && *s != '\0' && sscanf(s, "%d:%d%c", &at, &sc, &d) == 3 && at <= (int)SDL_GetTicks())
	{
		SDL_Event e {};
		e.type = d == '+' ? SDL_KEYDOWN : SDL_KEYUP;
		e.key.keysym.scancode = (SDL_Scancode)sc;
		SDL_PushEvent(&e);
		s = strchr(s, ',');
		if (s != nullptr)
			s++;
	}
}
}

// ---- called by core/sdl/sdl.cpp

void pandoryBeforeEvents()
{
	testKeys();
	if (endAsked && !leaving)
		quit();
}

bool pandoryEvent(const SDL_Event& event)
{
	if (event.type != SDL_KEYDOWN && event.type != SDL_KEYUP)
		return false;
	if (event.key.repeat != 0)
		return true;
	const bool down = event.type == SDL_KEYDOWN;
	const int sc = event.key.keysym.scancode;
	static int logged;
	if (down && logged < 24) {
		logged++;
		NOTICE_LOG(INPUT, "key: scancode %d (%s)%s", sc, SDL_GetScancodeName((SDL_Scancode)sc), pandory::Pads::find(sc) != nullptr ? ", the game's" : "");
	}
	if (down && sc == SDL_SCANCODE_ESCAPE)	// a PC keyboard
		menuWanted = true;
	switch (pads.key(sc, down, gui_is_open()))
	{
	case pandory::Pads::Menu:
		menuWanted = true;
		break;
	case pandory::Pads::Quit:
		NOTICE_LOG(COMMON, "quit: Start + button 4");
		quit();
		break;
	case pandory::Pads::Press:
		pressed = pads.button;
		break;
	default:
		break;
	}
	return true;
}

// after the events: what the emulated pads show. Only the bits the cabinet's keys set are changed: USB pads have theirs
void pandoryAfterEvents()
{
	static u32 last = SDL_GetTicks();
	static u32 mine[2];
	static bool stickMine[2];
	const u32 now = SDL_GetTicks();
	const bool arcade = !gui_is_open() && settings.platform.isArcade();	// while a game loads, the loader's thread sets it
	if (gui_is_open())
		last = now;
	else if (discAt != 0 && vblanks.load(std::memory_order_relaxed) >= discAt)
	{
		emu.stop();
		closeLid();
		emu.start();
	}
	else if (menuWanted && discAt == 0)
	{
		menuWanted = false;
		NOTICE_LOG(COMMON, "menu: open");
		emu.stop();
		pressed = -1;
		gui_setState(GuiState::Commands);
	}
	for (int i = 0; now - last >= 16 && i < 6; i++) {
		last += 16;
		pads.step(arcade);
	}
	if (now - last >= 16)
		last = now;
	for (int p = 0; p < 2; p++)
	{
		const pandory::PadState s = gui_is_open() ? pandory::PadState {} : pads.state(p, opt.buttons, opt.stick, arcade);
		const u32 bits = s.on & ~(pandory::TrigL | pandory::TrigR);
		kcode[p] = (kcode[p] | mine[p]) & ~bits;
		mine[p] = bits;
		if (s.on != 0 || s.x != 0 || s.y != 0 || stickMine[p])
		{
			lt[p] = s.on & pandory::TrigL ? 0xffff : 0;
			rt[p] = s.on & pandory::TrigR ? 0xffff : 0;
			joyx[p] = s.x < 0 ? -32768 : s.x * 32767;
			joyy[p] = s.y < 0 ? -32768 : s.y * 32767;
			stickMine[p] = s.on != 0 || s.x != 0 || s.y != 0;
		}
		// PANDORY_TESTPAD=1: what the console's pad shows, at each change
		static const bool say = envInt("PANDORY_TESTPAD", 0) != 0;
		static pandory::PadState was[2];
		if (say && (was[p].on != s.on || was[p].x != s.x || was[p].y != s.y)) {
			NOTICE_LOG(INPUT, "pad %d: %08X %d %d", p + 1, s.on, s.x, s.y);
			was[p] = s;
		}
	}
}

// ---- core/ui/gui.h

void gui_init()
{
	signal(SIGTERM, onEnd);
	signal(SIGINT, onEnd);
	EventManager::listen(Event::VBlank, onVblank);
	opt.volume = std::clamp(envInt("PANDORY_VOLUME", opt.volume), 0, 100);
	loadOptions("default");
	NOTICE_LOG(COMMON, "switches: threaded rendering %d, parse thread %d, sound thread %d, profile %d", (int)config::ThreadedRendering,
			(int)config::ParseThread, (int)config::ThreadedAudio, envInt("FLYCASTROPHE_PERF", 0));
}

void gui_term()
{
	EventManager::unlisten(Event::VBlank, onVblank);
	if (loading.valid()) {
		progress.cancelled = true;
		loading.wait();
	}
}

void gui_setState(GuiState newState)
{
	gui_state = newState;
	pads.reset();
	pressed = -1;
	repeatWait = 0;
	if (newState == GuiState::Closed && !leaving)
		emu.start();
}

void gui_start_game(const std::string& path)
{
	emu.unloadGame();
	const size_t slash = path.rfind('/'), dot = path.rfind('.');
	const size_t from = slash == std::string::npos ? 0 : slash + 1;
	gameName = path.substr(from, dot == std::string::npos || dot <= from ? std::string::npos : dot - from);
	// disc.gdi and track01.gdi say nothing: take the folder's name
	if (from > 1 && (!strcasecmp(gameName.c_str(), "disc") || !strncasecmp(gameName.c_str(), "track", 5))) {
		const std::string dir = path.substr(0, from - 1);
		gameName = dir.substr(dir.rfind('/') + 1);
	}
	opt = Options {};
	loadOptions("default");
	loadOptions(gameName);
	if (getenv("PANDORY_FRAMESKIP") != nullptr)
		opt.frameskip = std::clamp(envInt("PANDORY_FRAMESKIP", 2), 0, 2);
	message.clear();
	gui_setState(GuiState::Loading);
	progress.reset();
	loading = std::async(std::launch::async, [path] {
		ThreadName _("GameLoader");
		emu.loadGame(path.c_str(), &progress);
	});
}

void gui_stop_game(const std::string& why)
{
	discAt = 0;
	emu.unloadGame();
	gui_setState(GuiState::Main);
	if (!why.empty())
		gui_error(why);
}

void gui_error(const std::string& what)
{
	ERROR_LOG(COMMON, "%s", what.c_str());
	message = what;
}

void gui_display_ui()
{
	{
		std::vector<std::function<void()>> now;
		{
			std::lock_guard<std::mutex> _(taskMutex);
			now.swap(tasks);
		}
		for (auto& f : now)
			f();
	}
	if (drawMessage())
		return;
	switch (gui_state)
	{
	case GuiState::Main:
		if (!settings.content.path.empty() && !fromCommandLine) {
			fromCommandLine = true;
			gui_start_game(settings.content.path);
		}
		else if (fromCommandLine)
			quit();		// it was asked for one game, and that ended
		else
			drawList();
		break;
	case GuiState::Loading:
		drawLoading();
		break;
	case GuiState::Closed:
		break;
	default:
		drawMenu();
		break;
	}
}

void gui_display_osd()
{
	static u32 since, frames, startVblanks;
	const u32 now = SDL_GetTicks();
	frames++;
	if (now - since >= 1000)
	{
		const u32 v = vblanks.load(std::memory_order_relaxed);
		snprintf(speedLine, sizeof(speedLine), "%3d%%  %2d SHOWN", (int)((v - startVblanks) * 100000ull / 60 / (now - since)), (int)(frames * 1000 / (now - since)));
		since = now;
		frames = 0;
		startVblanks = v;
	}
	if (opt.speed == 0 || pandoryHeadless())
		return;
	const u8 dark[3] = { 0, 0, 0 };
	glViewport(0, 0, settings.display.width, settings.display.height);
	text(speedLine, 9, 9, 8, dark);
	text(speedLine, 8, 8, 8, Colours[2]);
	flushText();
}

void gui_runOnUiThread(std::function<void()> function) {
	std::lock_guard<std::mutex> _(taskMutex);
	tasks.push_back(std::move(function));
}

void os_notify(const char *msg, int, const char *details) {
	NOTICE_LOG(COMMON, "%s%s%s", msg, details != nullptr ? ": " : "", details != nullptr ? details : "");
}

void fatal_error(const char *format, ...)
{
	char s[2048];
	va_list args;
	va_start(args, format);
	vsnprintf(s, sizeof(s), format, args);
	va_end(args);
	ERROR_LOG(COMMON, "%s", s);
	fprintf(stderr, "%s\n", s);
	fflush(stderr);
}

// nothing of the desktop's is here
void gui_updateStyle() {}
void gui_open_settings() {}
void gui_display_profiler() {}
void gui_open_onboarding() {}
void gui_cancel_load() { progress.cancelled = true; }
void gui_refresh_files() { scanned = false; }
void gui_keyboard_input(u32) {}
void gui_keyboard_inputUTF8(const std::string&) {}
void gui_keyboard_key(u8, bool) {}
bool gui_keyboard_captured() { return false; }
bool gui_mouse_captured() { return false; }
void gui_set_mouse_position(int, int, bool) {}
void gui_set_mouse_button(int, bool, bool) {}
void gui_set_mouse_wheel(float) {}
void gui_set_insets(int, int, int, int) {}
void gui_setOnScreenKeyboardCallback(void (*)(bool)) {}
void gui_loadState(bool) {}
void gui_saveState(bool, bool) {}
void gui_cycleSaveStateSlot(int) {}
void gui_togglePause() {}
void gui_takeScreenshot() {}
std::string gui_getCurGameBoxartUrl() { return {}; }

// ---- the picture's way to the screen
namespace
{
// PANDORY_SHOT=<folder>, PANDORY_SHOT_AT=<seconds,seconds,...>: the screen as .ppm files, for tests on a PC (glReadPixels fails on the box)
void testShot()
{
	static const char *dir = getenv("PANDORY_SHOT"), *next = getenv("PANDORY_SHOT_AT");
	if (dir == nullptr || next == nullptr || *next == '\0' || SDL_GetTicks() < (u32)atoi(next) * 1000)
		return;
	const int w = settings.display.width, h = settings.display.height;
	std::vector<u8> px(w * h * 4);
	glBindFramebuffer(GL_FRAMEBUFFER, 0);
	glPixelStorei(GL_PACK_ALIGNMENT, 1);
	glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
	if (FILE *f = fopen((std::string(dir) + "/" + std::to_string(atoi(next)) + ".ppm").c_str(), "wb"))
	{
		fprintf(f, "P6 %d %d 255\n", w, h);
		for (int y = h - 1; y >= 0; y--)
			for (int x = 0; x < w; x++)
				fwrite(&px[(y * w + x) * 4], 1, 3, f);
		fclose(f);
	}
	next = strchr(next, ',');
	next = next != nullptr ? next + 1 : "";
}

class PandoryDriver : public ImGuiDriver
{
	void newFrame() override {}
	void renderDrawData(ImDrawData *, bool) override {}
	void setFrameRendered() override { frame = true; }
	void present() override
	{
		if (frame) {
			testShot();
			const u64 from = SDL_GetPerformanceCounter();
			GLGraphicsContext::Instance()->swap();
			swapTicks += SDL_GetPerformanceCounter() - from;
			// how long the swaps wait for the graphics chip, every 5 seconds
			static const bool say = envInt("FLYCASTROPHE_PERF", 0) != 0;
			if (++swaps >= 300 && say) {
				NOTICE_LOG(COMMON, "swap: %.1f ms each, %s", swapTicks * 1000.0 / SDL_GetPerformanceFrequency() / swaps, gl.direct ? "drawn to the window" : "through a texture");
				swaps = 0;
				swapTicks = 0;
			}
		}
		frame = false;
	}
	ImTextureID getTexture(const std::string&) override { return {}; }
	ImTextureID updateTexture(const std::string&, const u8 *, int, int, bool) override { return {}; }
	void deleteTexture(const std::string&) override {}
	bool frame = false;
	u64 swapTicks = 0;
	int swaps = 0;
};
}

void pandoryCreateDriver()
{
	program = fontTexture = 0;	// they went with their context
	imguiDriver = std::make_unique<PandoryDriver>();
}

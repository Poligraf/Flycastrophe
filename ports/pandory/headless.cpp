// Tests without a picture (PANDORY_HEADLESS=1): no window, no GL, everything else as on the box. The box's SDL has no OpenGL in its
// dummy video driver, so this is how the ARM program runs real games under qemu.
#include "headless.h"
#include "ui.h"
#include "ui/imgui_driver.h"
#include "wsi/context.h"
#include <cstdlib>
#include <memory>

bool pandoryHeadless()
{
	static const bool on = getenv("PANDORY_HEADLESS") != nullptr && atoi(getenv("PANDORY_HEADLESS")) != 0;
	return on;
}

namespace
{
class NullContext : public GraphicsContext
{
public:
	NullContext() : GraphicsContext(nullptr)
	{
		settings.display.width = 640;
		settings.display.height = 480;
		pandoryCreateDriver();
	}
	~NullContext() override { imguiDriver.reset(); }
	std::string getDriverName() override { return "none"; }
	std::string getDriverVersion() override { return ""; }
	bool isAMD() override { return false; }
};
}

void pandoryHeadlessContext()
{
	new NullContext();	// GraphicsContext keeps it (Instance, Term)
}

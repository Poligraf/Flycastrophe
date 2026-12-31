// KEEP FULL SPEED: while a game is too heavy for the box, the console's processor gets fewer cycles for the same time (sh4Slice), as few as
// needed and never below CPU_LOWEST percent. pandory_cpu.h decides, this measures. PANDORY_CPU=60..100: a fixed speed, for tests.
#include "types.h"
#include "hw/sh4/sh4_sched.h"
#include "log/Log.h"
#include "pandory_cpu.h"
#include "ui.h"
#include <cstdlib>
#include <ctime>

namespace pandory
{
std::atomic<bool> fullSpeed { true };		// the menu's switch

static double seconds(clockid_t clock)
{
	timespec t;
	clock_gettime(clock, &t);
	return t.tv_sec + t.tv_nsec * 1e-9;
}

static void setSpeed(int percent)
{
	static int was = 100;
	sh4Slice = SH4_TIMESLICE * percent / 100;
	if (percent != was)
		NOTICE_LOG(COMMON, "cpu: %d%%", percent);
	was = percent;
}

// the console's thread, at each vblank
void keepFullSpeed(double vblanksPerSecond)
{
	static CpuGov gov = CPU_GOV_START;
	static double start, cpu, last;
	static int vblanks;
	static const char *const fixed = getenv("PANDORY_CPU");
	if (fixed != nullptr)
		return setSpeed(std::max(50, std::min(100, atoi(fixed))));
	const double now = seconds(CLOCK_MONOTONIC);
	if (!fullSpeed)
	{
		gov = CPU_GOV_START;
		start = 0;
		return setSpeed(100);
	}
	if (start == 0 || now - last > 0.5)		// the first one, or the menu or a load was in between
	{
		if (now - last > 5)
			setSpeed((gov = CPU_GOV_START).now);
		start = last = now;
		cpu = seconds(CLOCK_THREAD_CPUTIME_ID);
		vblanks = 0;
		return;
	}
	last = now;
	vblanks++;
	if (now - start < 2)
		return;
	const double t = now - start, used = seconds(CLOCK_THREAD_CPUTIME_ID);
	const double speed = vblanks / t / vblanksPerSecond * 100, busy = (used - cpu) / t * 100;
	// slow although this thread had time to spare: it waited for the card or the pictures, a slower processor would not help
	setSpeed(cpu_step(&gov, speed, 100 - busy, busy < 85 ? 100 : 0));
	start = now;
	cpu = used;
	vblanks = 0;
}
}

// Pandory: whether two polygons can go into one draw. The words of a polygon hold bits that change nothing in what the GLES 2 renderer
// draws (rend/gles/gldraw.cpp, SetGPState, and the pixel shader): texture bits of a polygon without a texture, mirroring where clamping
// wins, the flat/smooth bit (GLES 2 has no flat). Games change them from polygon to polygon, and each change was a draw of its own.
#pragma once
#include "ta_ctx.h"
#include <cstdlib>

static inline bool sameDrawState(const PolyParam& a, const PolyParam& b)
{
	const u32 pcw = a.pcw.full ^ b.pcw.full, tsp = a.tsp.full ^ b.tsp.full;
	if ((pcw & 0x300C8) != 0 || ((a.isp.full ^ b.isp.full) & 0xF4000000) != 0	// texture, volume, shadow, clip | depth, culling on, z write
			|| a.tileclip != b.tileclip || a.texture != b.texture || a.tcw1.full != b.tcw1.full || a.tsp1.full != b.tsp1.full)
		return false;
	TSP d;
	d.full = tsp;
	if (d.SrcInstr || d.DstInstr || d.FogCtrl || d.ColorClamp)
		return false;
	if (!a.pcw.Texture)
		// fog mode 1 takes its strength from the offset colour
		return !d.UseAlpha && (a.pcw.Offset == b.pcw.Offset || a.tsp.FogCtrl != 1);
	if (a.tcw.full != b.tcw.full || a.pcw.Offset != b.pcw.Offset || d.ShadInstr || d.IgnoreTexA)
		return false;
	if (d.UseAlpha && a.tsp.ShadInstr >= 2)			// else the texture's alpha takes its place
		return false;
	if (d.FilterMode || (d.MipMapD && a.tcw.MipMapped))
		return false;
	if (d.ClampU || d.ClampV || (d.FlipU && !a.tsp.ClampU) || (d.FlipV && !a.tsp.ClampV))
		return false;
	return true;
}

static inline bool joinable(const PolyParam& a, const PolyParam& b)
{
	static const bool old = getenv("PANDORY_OLDJOIN") != nullptr;	// to compare
	if (old || a.isNaomi2() || b.isNaomi2())
		return a.equivalentIgnoreCullingDirection(b);
	return sameDrawState(a, b);
}

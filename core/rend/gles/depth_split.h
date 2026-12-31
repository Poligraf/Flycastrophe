// Pandory: depth and shadow volumes for a GPU without gl_FragDepth and with a coarse depth buffer (GLES 2, Mali-400).
// The same rules as in this port's sister, Reicast for the Pandory DX (core/rend/mali/mali.cpp there).
#pragma once
#include "hw/pvr/ta_ctx.h"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

struct DepthSplit { float scene, all; };	// the nearest depth (1/w) of the scene and of everything; equal: no near part

// The depth buffer gets a straight-line function of 1/w. One near thing, such as the score at 1/w = 7 over a street below 1, leaves
// the street a small part of the range. Where the polygons leave a gap, those in front of it get the last eighth for themselves.
static DepthSplit splitDepth(rend_context& ctx, float zmax)
{
	struct Span { float lo, hi; PolyParam *p; bool plane, shadow; };
	static std::vector<Span> s;
	s.clear();
	size_t all = 0;
	bool n2 = false;
	std::vector<PolyParam> *const lists[] = { &ctx.global_param_op, &ctx.global_param_pt, &ctx.global_param_tr };
	for (std::vector<PolyParam> *l : lists)
		for (PolyParam& p : *l)
		{
			p.nearPart = false;
			n2 |= p.isNaomi2();
			if (p.count < 3 || p.vtxMin > p.vtxMax || p.vtxMax >= ctx.verts.size())
				continue;
			const bool plane = l == lists[0] && &p == &l->front();		// the background plane
			Span x { 1e30f, 0, &p, plane, l == lists[0] && p.pcw.Shadow != 0 };
			for (u32 i = p.vtxMin; i <= p.vtxMax; i++)
			{
				const float z = ctx.verts[i].z;
				if (z < 1048576.f) { x.lo = std::min(x.lo, z); x.hi = std::max(x.hi, z); }
			}
			if (x.hi <= 0)
				continue;
			s.push_back(x);
			all += !plane;
		}
	DepthSplit d { zmax, zmax };
	// Naomi 2's vertices are placed by the shader, and several passes write depth with the volumes' shader: as they were
	if (n2 || s.empty() || ctx.render_passes.size() > 1)
		return d;
	std::sort(s.begin(), s.end(), [](const Span& a, const Span& b) { return a.hi > b.hi; });
	d.scene = d.all = s[0].hi;			// fZ_max is never below 1
	float lo = 1e30f, best = 4;			// a gap below a factor of 4 is not worth it
	size_t cut = 0, seen = 0;
	for (size_t i = 0; i < s.size(); i++)
	{
		if (i != 0 && !s[i].plane && s[i].hi * best < lo) { best = lo / s[i].hi; cut = i; }
		seen += !s[i].plane;
		if (s[i].plane || seen * 2 > all || (s[i].shadow && !ctx.modtrig.empty()))
			break;					// this is the scene, and all behind it
		lo = std::min(lo, s[i].lo);
	}
	if (cut != 0)
	{
		d.scene = s[cut].hi;
		for (size_t i = 0; i < cut; i++)
			s[i].p->nearPart = true;
	}
	static const bool say = getenv("PANDORY_ZLOG") != nullptr;
	if (say)
		printf("depth: scene to %g, all to %g, %zu of %zu polygons near, %zu volume triangles\n", d.scene, d.all, cut, s.size(), ctx.modtrig.size());
	return d;
}

struct P3 { float x, y, z; };
// where the edge from a (behind z) to b (in front) meets z; always in this direction, so that neighbours share the point
static P3 crossZ(const P3& a, const P3& b, float z)
{
	const float t = (z - a.z) / (b.z - a.z);
	return { a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, z };
}

// Shadow volumes reach far in front of everything that is drawn (Jet Set Radio: corners at 1/w = 100000). Outside the depth range the
// GPU cuts them off and the count of faces in front of a pixel is wrong, so what is nearer than the scene is laid flat just in front
// of it. 1/w is linear on the screen: this is plain 2D cutting. A second pass over the same picture changes nothing.
static void cutVolumes(rend_context& ctx, float scene)
{
	const float z = scene * 1.0004f;		// inside the 1.001 of the depth scale
	bool any = false;
	for (const ModTriangle& t : ctx.modtrig)
		if (t.z0 > z || t.z1 > z || t.z2 > z) { any = true; break; }
	if (!any)
		return;
	static std::vector<ModTriangle> out;
	out.clear();
	const auto put = [](const P3& a, const P3& b, const P3& c) { out.push_back({ a.x, a.y, a.z, b.x, b.y, b.z, c.x, c.y, c.z }); };
	for (std::vector<ModifierVolumeParam> *l : { &ctx.global_param_mvo, &ctx.global_param_mvo_tr })
		for (ModifierVolumeParam& p : *l)
		{
			const u32 first = out.size();
			for (u32 at = p.first; at < p.first + p.count && at < ctx.modtrig.size(); at++)
			{
				P3 a[3];
				static_assert(sizeof(a) == sizeof(ModTriangle));
				memcpy(a, &ctx.modtrig[at], sizeof(a));
				const int n = (a[0].z > z) + (a[1].z > z) + (a[2].z > z);
				if (n == 0 || p.isNaomi2())
					put(a[0], a[1], a[2]);
				else if (n == 3)
				{
					a[0].z = a[1].z = a[2].z = z;
					put(a[0], a[1], a[2]);
				}
				else
				{
					int k = 0;			// the corner that is alone on its side; the order of the corners stays
					while ((a[k].z > z) != (n == 1))
						k++;
					P3 b = a[(k + 1) % 3], c = a[(k + 2) % 3], s = a[k];
					const P3 u = n == 1 ? crossZ(b, s, z) : crossZ(s, b, z), w = n == 1 ? crossZ(c, s, z) : crossZ(s, c, z);
					if (n == 1) s.z = z; else b.z = c.z = z;
					put(s, u, w); put(u, b, c); put(u, c, w);
				}
			}
			p.first = first;
			p.count = out.size() - first;
		}
	ctx.modtrig.swap(out);
}

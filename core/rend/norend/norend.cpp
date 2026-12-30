#include "hw/pvr/ta.h"
#include "cfg/option.h"
#include "hw/pvr/ta_ctx.h"
#include "hw/pvr/Renderer_if.h"

struct norend : Renderer
{
	bool Init() override {
#ifdef PANDORY
		parseOffThread = config::ThreadedRendering && config::ParseThread && !settings.platform.isNaomi2();
#endif
		return true;
	}
#ifdef PANDORY
	bool parsesOffThread() override { return parseOffThread; }
	bool parseOffThread = false;
	// as rend/gles does on GLES 2: no primitive restart
	void Parse(TA_context *ctx) override {
		ta_parse(ctx, false, false);
	}
#endif
	void Term() override { }

	void Process(TA_context* ctx) override {
		rendContext = &ctx->rend;
#ifdef PANDORY
		if (ctx->parsed)
			ta_fetch_textures(ctx);
		else
			ta_parse(ctx, false);
#else
		ta_parse(ctx, true);
#endif
	}

	bool Render() override {
		return !rendContext->isRTT;
	}
	void RenderFramebuffer(const FramebufferInfo& info) override {
		rendContext = nullptr;
	}

	rend_context *rendContext;
};

Renderer *rend_norend() {
	return new norend();
}

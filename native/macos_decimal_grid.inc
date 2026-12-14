enum { NUI_DECIMAL_SYMBOLS = 11, NUI_DECIMAL_SLOTS = 6 };

typedef struct {
    int32_t rows, columns, cell_width, cell_height, font_size;
    uint32_t foreground, first_limit, second_limit, first, second, third;
} nu_decimal_frame_t;

typedef struct {
    float bounds[4], uv[4];
} nu_decimal_glyph_t;

typedef struct {
    nu_decimal_glyph_t glyphs[NUI_DECIMAL_SYMBOLS];
    float advances[NUI_DECIMAL_SYMBOLS];
    float kerning[NUI_DECIMAL_SYMBOLS * NUI_DECIMAL_SYMBOLS];
    float ascent;
} nu_decimal_font_t;

typedef struct {
    nu_decimal_frame_t grid;
    float scale, width, height;
} nu_decimal_uniforms_t;

_Static_assert(sizeof(nu_decimal_frame_t) == 44 && sizeof(nu_decimal_font_t) == 884 &&
               sizeof(nu_decimal_uniforms_t) == 56, "Decimal batch layout");

@interface NaxDecimalBatch : NSObject {
@public
    nu_decimal_uniforms_t uniforms;
    int font_size, scale, min_width, atlas_revision;
    CGSize drawable_size;
    int drawable_scale;
    id<MTLBuffer> values, font_buffer;
    id<MTLTexture> atlas;
    id<MTLRenderPipelineState> pipeline;
    MTLRenderPassDescriptor *pass;
}
@end
@implementation NaxDecimalBatch
@end

static NSString *nui_decimal_shader(void) {
    return
        @"#include <metal_stdlib>\n"
        "using namespace metal;\n"
        "struct Grid { int rows, columns, cell_width, cell_height, font_size;\n"
        "  uint foreground, first_limit, second_limit, first, second, third; };\n"
        "struct Frame { Grid grid; float scale, width, height; };\n"
        "struct Glyph { packed_float4 bounds; packed_float4 uv; };\n"
        "struct Font { Glyph glyphs[11]; float advances[11], kerning[121], ascent; };\n"
        "struct Out { float4 position [[position]]; float2 uv; float3 rgb [[flat]];\n"
        "  uint text [[flat]]; };\n"
        "vertex Out decimal_vertex(uint vid [[vertex_id]], uint id [[instance_id]],\n"
        "                           constant Frame &frame [[buffer(0)]],\n"
        "                           constant Font &font [[buffer(1)]],\n"
        "                           const device uint *values [[buffer(2)]]) {\n"
        "  const uint corners[] = {0, 1, 2, 2, 1, 3};\n"
        "  uint corner = corners[vid];\n"
        "  float2 edge = float2(corner & 1, corner >> 1);\n"
        "  Grid grid = frame.grid;\n"
        "  uint count = grid.rows * grid.columns;\n"
        "  bool text = id >= count;\n"
        "  uint cell = text ? (id - count) / 6 : id;\n"
        "  uint value = min(values[cell], 99999u);\n"
        "  float2 size = float2(grid.cell_width, grid.cell_height);\n"
        "  float2 origin = float2(cell % grid.columns, cell / grid.columns) * size;\n"
        "  float2 p = (origin + edge * size) * frame.scale;\n"
        "  Out out = {};\n"
        "  out.text = text;\n"
        "  uint rgb = value < grid.first_limit ? grid.first :\n"
        "             (value < grid.second_limit ? grid.second : grid.third);\n"
        "  if (text) {\n"
        "    uint slot = (id - count) % 6;\n"
        "    uint first = value < 1000 ? 2 : (value < 10000 ? 1 : 0);\n"
        "    if (slot < first) { out.position = float4(-2, -2, 0, 1); return out; }\n"
        "    uint digits[] = {value / 10000, value / 1000 % 10, value / 100 % 10,\n"
        "                     10, value / 10 % 10, value % 10};\n"
        "    float width = 0;\n"
        "    float offset = 0;\n"
        "    for (uint i = first; i < 6; ++i) {\n"
        "      if (i > first) width += font.kerning[digits[i - 1] * 11 + digits[i]];\n"
        "      if (i == slot) offset = width;\n"
        "      width += font.advances[digits[i]];\n"
        "    }\n"
        "    int inset = (grid.cell_width - int(ceil(width))) / 2;\n"
        "    float4 bounds = font.glyphs[digits[slot]].bounds;\n"
        "    float4 uv = font.glyphs[digits[slot]].uv;\n"
        "    p = (origin + float2(float(inset) + offset, font.ascent)) * frame.scale;\n"
        "    p += bounds.xy + edge * bounds.zw;\n"
        "    out.uv = float2(edge.x ? uv.z : uv.x, edge.y ? uv.w : uv.y);\n"
        "    rgb = grid.foreground;\n"
        "  }\n"
        "  out.position = float4(p.x / frame.width * 2.0 - 1.0,\n"
        "                        1.0 - p.y / frame.height * 2.0, 0, 1);\n"
        "  out.rgb = float3((rgb >> 16) & 255, (rgb >> 8) & 255, rgb & 255) / 255.0;\n"
        "  return out;\n"
        "}\n"
        "fragment float4 decimal_fragment(Out in [[stage_in]], texture2d<float> atlas [[texture(0)]]) {\n"
        "  constexpr sampler nearest(coord::normalized, filter::nearest, address::clamp_to_edge);\n"
        "  return float4(in.rgb, in.text ? atlas.sample(nearest, in.uv).r : 1.0);\n"
        "}\n";
}

static id<MTLRenderPipelineState> nui_decimal_pipeline(void) {
    NSError *error = nil;
    id<MTLLibrary> library = [g_mtl_device newLibraryWithSource:nui_decimal_shader() options:nil error:&error];
    if (!library) {
        fprintf(stderr, "[NaxUI] decimal Metal shader: %s\n", error.localizedDescription.UTF8String);
        return nil;
    }
    MTLRenderPipelineDescriptor *descriptor = [MTLRenderPipelineDescriptor new];
    descriptor.label = @"NaxUI decimal grid";
    descriptor.vertexFunction = [library newFunctionWithName:@"decimal_vertex"];
    descriptor.fragmentFunction = [library newFunctionWithName:@"decimal_fragment"];
    MTLRenderPipelineColorAttachmentDescriptor *color = descriptor.colorAttachments[0];
    color.pixelFormat = MTLPixelFormatBGRA8Unorm;
    color.blendingEnabled = YES;
    color.sourceRGBBlendFactor = MTLBlendFactorSourceAlpha;
    color.destinationRGBBlendFactor = MTLBlendFactorOneMinusSourceAlpha;
    color.sourceAlphaBlendFactor = MTLBlendFactorOne;
    color.destinationAlphaBlendFactor = MTLBlendFactorOneMinusSourceAlpha;
    id<MTLRenderPipelineState> pipeline = [g_mtl_device newRenderPipelineStateWithDescriptor:descriptor error:&error];
    if (!pipeline) fprintf(stderr, "[NaxUI] decimal Metal pipeline: %s\n", error.localizedDescription.UTF8String);
    return pipeline;
}

static int nui_decimal_min_width(const nu_decimal_font_t *font) {
    float widest = 0;
    for (int whole = 1; whole <= 3; whole++) {
        float previous[NUI_DECIMAL_SYMBOLS];
        for (int i = 0; i < NUI_DECIMAL_SYMBOLS; i++)
            previous[i] = i == 10 || (i == 0 && whole > 1) ? -INFINITY : font->advances[i];
        for (int slot = 1; slot < whole + 3; slot++) {
            float next[NUI_DECIMAL_SYMBOLS];
            for (int i = 0; i < NUI_DECIMAL_SYMBOLS; i++) {
                next[i] = -INFINITY;
                if ((slot == whole) != (i == 10)) continue;
                for (int j = 0; j < NUI_DECIMAL_SYMBOLS; j++) {
                    float extent = previous[j] + font->kerning[j * NUI_DECIMAL_SYMBOLS + i];
                    next[i] = MAX(next[i], extent + font->advances[i]);
                }
            }
            memcpy(previous, next, sizeof(previous));
        }
        for (int i = 0; i < 10; i++) widest = MAX(widest, previous[i]);
    }
    return (int)ceilf(widest);
}

static BOOL nui_decimal_atlas(NaxDecimalBatch *batch, int size, int scale) {
    if (nu_glyph_atlas_scale(g_glyph_atlas) != scale) return NO;
    CTFontRef font = nui_font_for(size, 0, 0);
    if (!font || CTFontGetSymbolicTraits(font) & kCTFontTraitColorGlyphs) return NO;
    static const char symbols[] = "0123456789.";
    UniChar chars[NUI_DECIMAL_SYMBOLS];
    CGGlyph glyphs[NUI_DECIMAL_SYMBOLS];
    CGSize advances[NUI_DECIMAL_SYMBOLS];
    for (int i = 0; i < NUI_DECIMAL_SYMBOLS; i++) chars[i] = symbols[i];
    if (!CTFontGetGlyphsForCharacters(font, chars, glyphs, NUI_DECIMAL_SYMBOLS)) return NO;
    CTFontGetAdvancesForGlyphs(font, kCTFontOrientationHorizontal, glyphs, advances, NUI_DECIMAL_SYMBOLS);
    nu_decimal_font_t data = { .ascent = (float)CTFontGetAscent(font) };
    for (int i = 0; i < NUI_DECIMAL_SYMBOLS; i++) {
        data.advances[i] = (float)advances[i].width;
        for (int j = 0; j < NUI_DECIMAL_SYMBOLS; j++) {
            char pair[] = {symbols[i], symbols[j]};
            CTLineRef line = nui_shape_line(pair, sizeof(pair), size, 0, 0);
            if (!line) return NO;
            double width = CTLineGetTypographicBounds(line, NULL, NULL, NULL);
            CFRelease(line);
            data.kerning[i * NUI_DECIMAL_SYMBOLS + j] = (float)(width - advances[i].width - advances[j].width);
        }
    }

    nu_glyph_atlas_entry_t entries[NUI_DECIMAL_SYMBOLS];
    for (int i = 0; i < NUI_DECIMAL_SYMBOLS; i++) {
        nu_glyph_request_t request = {font, glyphs[i]};
        uint64_t key = nui_glyph_key(font, size, 0, glyphs[i]);
        if (!nu_glyph_atlas_ensure(g_glyph_atlas, key, &request, nui_rasterize_glyph, &entries[i]) &&
            (!nu_glyph_atlas_grow(g_glyph_atlas) ||
             !nu_glyph_atlas_ensure(g_glyph_atlas, key, &request, nui_rasterize_glyph, &entries[i]))) return NO;
    }
    if (!nui_metal_upload_atlas()) return NO;
    float aw = nu_glyph_atlas_width(g_glyph_atlas), ah = nu_glyph_atlas_height(g_glyph_atlas);
    for (int i = 0; i < NUI_DECIMAL_SYMBOLS; i++) {
        nu_glyph_atlas_entry_t e = entries[i];
        data.glyphs[i] = (nu_decimal_glyph_t){
            {e.quad_x, e.quad_y, e.quad_width, e.quad_height},
            {e.x / aw, e.y / ah, (e.x + e.width) / aw, (e.y + e.height) / ah},
        };
    }
    id<MTLBuffer> buffer = [g_mtl_device newBufferWithBytes:&data length:sizeof(data)
                                                   options:MTLResourceStorageModeShared];
    if (!buffer) return NO;
    batch->min_width = nui_decimal_min_width(&data);
    batch->atlas = g_mtl_atlas_texture;
    batch->atlas_revision = nu_glyph_atlas_rebuild_count(g_glyph_atlas);
    batch->font_buffer = buffer;
    batch->scale = scale;
    batch->font_size = size;
    return YES;
}

int nu_decimal_values(const void *grid, const uint32_t *values, int64_t count) {
    if (!grid || !values || count < 1 || count > 4096) return 0;
    NaxUIWindowContext *ctx = nui_active_context();
    size_t bytes = (size_t)count * sizeof(*values);
    if (ctx.decimalValuesKey != (uintptr_t)grid || ctx.decimalValues.length != bytes) {
        ctx.decimalValues = [NSMutableData dataWithLength:bytes];
        ctx.decimalValuesKey = (uintptr_t)grid;
    }
    if (!ctx.decimalValues) return 0;
    memcpy(ctx.decimalValues.mutableBytes, values, bytes);
    return 1;
}

int nu_decimal_stage(const nu_decimal_frame_t *frame, const uint32_t *values) {
    NaxUIWindowContext *ctx = nui_active_context();
    ctx.decimalPending = NO;
    if (g_snapshot || !g_mtl_ready || g_mtl_failed || !ctx.metalLayer || !values ||
        frame->rows <= 0 || frame->columns <= 0 || frame->cell_width <= 0 || frame->cell_height <= 0 ||
        frame->font_size != 11 ||
        (int64_t)frame->cell_width * frame->columns != ctx->back.logical_width ||
        (int64_t)frame->cell_height * frame->rows != ctx->back.logical_height ||
        (int64_t)frame->rows * frame->columns > 4096) return 0;
    size_t bytes = (size_t)frame->rows * frame->columns * sizeof(*values);
    int scale = ctx->pixel_scale;
    NaxDecimalBatch *batch = ctx.decimalBatch;
    if (!batch) {
        ctx.decimalBatch = batch = [NaxDecimalBatch new];
        batch->pipeline = nui_decimal_pipeline();
        batch->pass = [MTLRenderPassDescriptor renderPassDescriptor];
        batch->pass.colorAttachments[0].loadAction = MTLLoadActionDontCare;
        batch->pass.colorAttachments[0].storeAction = MTLStoreActionStore;
    }
    if (!batch->pipeline) return 0;
    if ((batch->font_size != frame->font_size || batch->scale != scale ||
         batch->atlas != g_mtl_atlas_texture ||
         batch->atlas_revision != nu_glyph_atlas_rebuild_count(g_glyph_atlas)) &&
        !nui_decimal_atlas(batch, frame->font_size, scale)) return 0;
    if (batch->min_width > frame->cell_width || frame->cell_height < frame->font_size * 2 - 2) return 0;
    if (batch->values.length < bytes) {
        batch->values = [g_mtl_device newBufferWithLength:bytes options:MTLResourceStorageModeShared];
        if (!batch->values) return 0;
    }
    memcpy(batch->values.contents, values, bytes);
    batch->uniforms = (nu_decimal_uniforms_t){*frame, scale,
        (float)ctx->back.logical_width * scale, (float)ctx->back.logical_height * scale};
    ctx.decimalPending = YES;
    return 1;
}

static void nui_decimal_encode(id<MTLRenderCommandEncoder> encoder, NaxDecimalBatch *batch) {
    [encoder setRenderPipelineState:batch->pipeline];
    [encoder setVertexBytes:&batch->uniforms length:sizeof(batch->uniforms) atIndex:0];
    [encoder setVertexBuffer:batch->font_buffer offset:0 atIndex:1];
    [encoder setVertexBuffer:batch->values offset:0 atIndex:2];
    [encoder setFragmentTexture:batch->atlas atIndex:0];
    const nu_decimal_frame_t *grid = &batch->uniforms.grid;
    [encoder drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:6
              instanceCount:(NSUInteger)grid->rows * grid->columns * (1 + NUI_DECIMAL_SLOTS)];
}

static void nui_decimal_paint_fallback(NaxDecimalBatch *batch) {
    const nu_decimal_frame_t *f = &batch->uniforms.grid;
    const uint32_t *values = batch->values.contents;
    nu_clear(f->columns * f->cell_width, f->rows * f->cell_height, 0xffffff);
    for (int i = 0; i < f->columns * f->rows; i++) {
        unsigned v = MIN(values[i], 99999u);
        int rgb = v < f->first_limit ? f->first : v < f->second_limit ? f->second : f->third;
        int x = i % f->columns * f->cell_width, y = i / f->columns * f->cell_height;
        nu_rect(x, y, f->cell_width, f->cell_height, rgb, 255, 0);
        char text[7];
        snprintf(text, sizeof(text), "%u.%02u", v / 100, v % 100);
        int width = nu_measure_text(text, f->font_size, 0);
        nu_text(x + (f->cell_width - width) / 2, y, text, f->font_size, 0, f->foreground, 255);
    }
}

static int nui_decimal_present(void) {
    NaxUIWindowContext *ctx = nui_active_context();
    if (!ctx.decimalPending) return 0;
    ctx.decimalPending = NO;
    NaxDecimalBatch *batch = ctx.decimalBatch;
    CAMetalLayer *layer = ctx.metalLayer;
    if (ctx.view.layer != layer) ctx.view.layer = layer;
    CGSize size = CGSizeMake(batch->uniforms.width, batch->uniforms.height);
    if (batch->drawable_scale != ctx->pixel_scale || !CGSizeEqualToSize(batch->drawable_size, size)) {
        layer.contentsScale = ctx->pixel_scale;
        layer.frame = ctx.view.bounds;
        layer.drawableSize = size;
        batch->drawable_size = size;
        batch->drawable_scale = ctx->pixel_scale;
    }
    id<CAMetalDrawable> drawable = [layer nextDrawable];
    id<MTLCommandBuffer> buffer = drawable ? [g_mtl_queue commandBuffer] : nil;
    batch->pass.colorAttachments[0].texture = drawable.texture;
    id<MTLRenderCommandEncoder> encoder = buffer ? [buffer renderCommandEncoderWithDescriptor:batch->pass] : nil;
    if (encoder) {
        nui_decimal_encode(encoder, batch);
        [encoder endEncoding];
        [buffer presentDrawable:drawable];
        [buffer commit];
        [buffer waitUntilCompleted];
    }
    batch->pass.colorAttachments[0].texture = nil;
    if (buffer.status != MTLCommandBufferStatusCompleted) {
        nui_metal_fail("decimal-drawable-unavailable");
        nui_decimal_paint_fallback(batch);
        return 0;
    }
    ctx.view.nuiImage = nil;
    ctx->present_backend = NU_PRESENT_METAL;
    ctx->present_reason[0] = 0;
    ctx->decimal_frames++;
    ctx->metal_frames++;
    ctx->present_frames++;
    return 1;
}

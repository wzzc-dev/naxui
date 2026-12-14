// Offscreen readback of the actual queued frame and production render encoder.
// This file is only included by the visual comparison binary.
#include <assert.h>

static uint64_t bench_metal_pixels(NaxUIWindowContext *ctx) {
    if (ctx.listPending) return 0;
    if (ctx->metal_frames == 0 && !ctx.decimalPending && getenv("NAXUI_BENCH_GRID_PIXELS")) {
        // Nearest sampling at a half-pixel boundary depends on atlas placement.
        // Prime the ordinary path in the same order as the decimal batch.
        assert(nui_decimal_atlas([NaxDecimalBatch new], 11, ctx->pixel_scale));
    }
    size_t w = ctx->back.logical_width * ctx->pixel_scale;
    size_t h = ctx->back.logical_height * ctx->pixel_scale;
    MTLTextureDescriptor *descriptor = [MTLTextureDescriptor
        texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm width:w height:h mipmapped:NO];
    descriptor.storageMode = MTLStorageModeShared;
    descriptor.usage = MTLTextureUsageRenderTarget;
    id<MTLTexture> frame = [g_mtl_device newTextureWithDescriptor:descriptor];
    MTLRenderPassDescriptor *pass = [MTLRenderPassDescriptor renderPassDescriptor];
    pass.colorAttachments[0].texture = frame;
    pass.colorAttachments[0].loadAction = MTLLoadActionClear;
    pass.colorAttachments[0].storeAction = MTLStoreActionStore;
    pass.colorAttachments[0].clearColor = MTLClearColorMake(0, 0, 0, 1);
    id<MTLCommandBuffer> buffer = [g_mtl_queue commandBuffer];
    id<MTLRenderCommandEncoder> encoder = [buffer renderCommandEncoderWithDescriptor:pass];
    assert(frame && encoder);
    if (ctx.decimalPending) {
        nui_decimal_encode(encoder, ctx.decimalBatch);
    } else {
        nui_rasterize_background(&ctx->back);
        descriptor.pixelFormat = MTLPixelFormatRGBA8Unorm;
        descriptor.usage = MTLTextureUsageShaderRead;
        id<MTLTexture> background = [g_mtl_device newTextureWithDescriptor:descriptor];
        assert(background);
        [background replaceRegion:MTLRegionMake2D(0, 0, w, h)
                        mipmapLevel:0 withBytes:CGBitmapContextGetData(ctx->back.ctx)
                        bytesPerRow:CGBitmapContextGetBytesPerRow(ctx->back.ctx)];
        assert(nui_build_glyph_quads() == 1 && nui_metal_upload_atlas());
        assert(nui_metal_upload_vertices(&g_mtl_glyph_buffer, g_glyph_vertices, g_glyph_vertex_count));
        assert(nui_metal_upload_vertices(&g_mtl_color_buffer, g_color_vertices, g_color_vertex_count));
        [encoder setRenderPipelineState:g_mtl_pipeline];
        [encoder setFragmentTexture:background atIndex:0];
        [encoder drawPrimitives:MTLPrimitiveTypeTriangleStrip vertexStart:0 vertexCount:4];
        assert(nui_metal_draw_glyph_quads(encoder, w, h));
        assert(nui_metal_draw_color_quads(encoder, w, h));
    }
    [encoder endEncoding];
    [buffer commit];
    [buffer waitUntilCompleted];
    assert(buffer.status == MTLCommandBufferStatusCompleted);
    void *pixels = malloc(w * h * 4);
    assert(pixels);
    [frame getBytes:pixels bytesPerRow:w * 4 fromRegion:MTLRegionMake2D(0, 0, w, h) mipmapLevel:0];
    uint64_t hash = nui_hash_mix(1469598103934665603ULL, pixels, w * h * 4);
    free(pixels);
    return hash;
}

static uint64_t bench_composition_pixels(NaxUIWindowContext *ctx) {
    NaxListTiles *tiles = ctx.listTiles;
    size_t w = tiles->frame.width * ctx->pixel_scale;
    size_t h = tiles->frame.height * ctx->pixel_scale;
    CGColorSpaceRef space = CGColorSpaceCreateDeviceRGB();
    CGContextRef bitmap = CGBitmapContextCreate(NULL, w, h, 8, w * 4, space,
        kCGBitmapByteOrder32Little | kCGImageAlphaPremultipliedFirst);
    CGColorSpaceRelease(space);
    assert(bitmap);
    CGContextScaleCTM(bitmap, ctx->pixel_scale, ctx->pixel_scale);
    CGContextSetInterpolationQuality(bitmap, kCGInterpolationNone);
    [tiles->root renderInContext:bitmap];
    uint64_t hash = nui_hash_mix(1469598103934665603ULL,
                                CGBitmapContextGetData(bitmap), w * h * 4);
    CGContextRelease(bitmap);
    return hash;
}

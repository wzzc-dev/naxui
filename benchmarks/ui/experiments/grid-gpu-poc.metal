#include <metal_stdlib>
using namespace metal;

struct Glyph {
    packed_float4 bounds;
    packed_float4 uv;
};

struct GridFont {
    Glyph glyphs[11];
    float advances[11];
    float kerning[11 * 11];
    float ascent;
};

struct Frame {
    uint index;
    uint use_values;
    float scale;
    float width;
    float height;
};

struct GridVertex {
    float4 position [[position]];
    float2 uv;
    float3 color [[flat]];
    uint text [[flat]];
};

vertex GridVertex grid_vertex(uint vertex_id [[vertex_id]], uint instance [[instance_id]],
                              constant Frame &frame [[buffer(0)]],
                              constant GridFont &font [[buffer(1)]],
                              const device uint *values [[buffer(2)]]) {
    const uint corners[] = {0, 1, 2, 2, 1, 3};
    uint corner = corners[vertex_id];
    float2 edge = float2(corner & 1, corner >> 1);
    bool text = instance >= 600;
    uint cell = text ? (instance - 600) / 6 : instance;
    uint value = frame.use_values ? values[cell] : (cell * 7919 + frame.index * 31) % 100000;
    float2 cell_origin = float2((cell % 20) * 40, (cell / 20) * 20);
    float2 p = (cell_origin + edge * float2(40, 20)) * frame.scale;
    GridVertex out = {};
    out.text = text;
    uint rgb = value < 33300 ? 0xf6c9c4 : (value < 66600 ? 0xf4e8b8 : 0xc6e9c8);

    if (text) {
        uint slot = (instance - 600) % 6;
        uint first = value < 1000 ? 2 : (value < 10000 ? 1 : 0);
        if (slot < first) {
            out.position = float4(-2, -2, 0, 1);
            return out;
        }
        uint digits[] = {value / 10000, value / 1000 % 10, value / 100 % 10,
                         10, value / 10 % 10, value % 10};
        float width = 0;
        float offset = 0;
        for (uint i = first; i < 6; ++i) {
            if (i > first) width += font.kerning[digits[i - 1] * 11 + digits[i]];
            if (i == slot) offset = width;
            width += font.advances[digits[i]];
        }
        int inset = (40 - int(ceil(width))) / 2;
        float4 bounds = font.glyphs[digits[slot]].bounds;
        float4 uv = font.glyphs[digits[slot]].uv;
        p = (cell_origin + float2(float(inset) + offset, font.ascent)) * frame.scale;
        p += bounds.xy + edge * bounds.zw;
        out.uv = float2(edge.x ? uv.z : uv.x, edge.y ? uv.w : uv.y);
        rgb = 0x101010;
    }
    out.position = float4((p.x / frame.width) * 2.0 - 1.0,
                          1.0 - (p.y / frame.height) * 2.0, 0, 1);
    out.color = float3((rgb >> 16) & 255, (rgb >> 8) & 255, rgb & 255) / 255.0;
    return out;
}

fragment float4 grid_fragment(GridVertex in [[stage_in]], texture2d<float> atlas [[texture(0)]]) {
    constexpr sampler glyphs(coord::normalized, filter::nearest, address::clamp_to_edge);
    float alpha = in.text ? atlas.sample(glyphs, in.uv).r : 1.0;
    return float4(in.color, alpha);
}

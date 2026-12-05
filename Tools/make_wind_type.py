"""Iron Horizon's own material type for anything the wind moves (leaves, needles, branches, grass): the engine's
EnhancedPBR type unchanged, plus a "wind" property group and a vertex step that bends each vertex in world space
after the usual transform. The same step runs in every pass the material pipeline builds (lit, depth, shadows, motion
vectors), so shadows and the picture move together.

The bend grows with the square of the height above the plant's own foot (the object's origin): bend m per m^2. A
gust field rolls across the land in the wind's direction, so neighbouring trees sway together and far ones don't, and
leaves and blade tips flutter a few cm (flutter m). The top moves along an arc (it drops a little as it leans).

usage: python3 Tools/make_wind_type.py <hearth-engine checkout>
writes Assets/Materials/IHTypes/: IHWind.materialtype, IHWind.azsli, IHWind_Defines.azsli and a copy of the engine's
MaterialInputs (the type's "$import"s are relative to it). Not engine code: a project material type.
"""
import json
import re
import shutil
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / "Assets" / "Materials" / "IHTypes"

WIND_GROUP = {
    "name": "wind",
    "displayName": "Wind",
    "description": "Iron Horizon: how the wind moves this (bend grows with the square of the height above the foot).",
    "properties": [
        {"name": "bend", "displayName": "Bend", "description": "Sideways metres per square metre of height, at full gust",
         "type": "Float", "defaultValue": 0.0, "min": 0.0, "max": 1.0,
         "connection": {"type": "ShaderInput", "name": "m_windBend"}},
        {"name": "flutter", "displayName": "Flutter", "description": "Leaf and blade-tip flutter, metres",
         "type": "Float", "defaultValue": 0.0, "min": 0.0, "max": 0.5,
         "connection": {"type": "ShaderInput", "name": "m_windFlutter"}},
        {"name": "fadeEnd", "displayName": "Fade end",
         "description": "Iron Horizon (grass): metres from the camera where this has shrunk into the ground; 0 never",
         "type": "Float", "defaultValue": 0.0, "min": 0.0, "max": 500.0,
         "connection": {"type": "ShaderInput", "name": "m_windFadeEnd"}},
        {"name": "fadeLength", "displayName": "Fade length", "description": "Metres over which it shrinks (no edge where the grass stops)",
         "type": "Float", "defaultValue": 15.0, "min": 0.1, "max": 200.0,
         "connection": {"type": "ShaderInput", "name": "m_windFadeLength"}},
        {"name": "camera", "displayName": "Camera", "description": "Set by the game each frame: where the camera is (the fade is measured from it)",
         "type": "Vector3", "defaultValue": [0.0, 0.0, 0.0], "connection": {"type": "ShaderInput", "name": "m_windCamera"}},
        {"name": "grassCell", "displayName": "GPU grass cell", "description": "GPU grass: the size of each tuft's square in the tile mesh, m (0: not GPU grass)",
         "type": "Float", "defaultValue": 0.0, "min": 0.0, "max": 20.0, "connection": {"type": "ShaderInput", "name": "m_grassCell"}},
        {"name": "flowers", "displayName": "Wildflowers", "description": "GPU grass tile of wildflowers (1): full size, only where the grass is left wild (mown off elsewhere)",
         "type": "Float", "defaultValue": 0.0, "min": 0.0, "max": 1.0, "connection": {"type": "ShaderInput", "name": "m_flowers"}},
        {"name": "grassFadeIn", "displayName": "GPU grass fade in", "description": "GPU grass: oval metres where this detail level starts coming in (0: from the camera)",
         "type": "Float", "defaultValue": 0.0, "min": 0.0, "max": 1000.0, "connection": {"type": "ShaderInput", "name": "m_grassFadeIn"}},
        {"name": "grassFadeInLength", "displayName": "GPU grass fade in length", "description": "GPU grass: metres over which it comes in",
         "type": "Float", "defaultValue": 15.0, "min": 0.1, "max": 200.0, "connection": {"type": "ShaderInput", "name": "m_grassFadeInLength"}},
        {"name": "grassLive", "displayName": "GPU grass live map", "description": "Set by the game: how much of the grass is left round the camera (dug, trampled)",
         "type": "Image", "connection": {"type": "ShaderInput", "name": "m_grassLive"}},
        {"name": "grassLiveMin", "displayName": "GPU grass live map min corner", "type": "Vector2", "defaultValue": [0.0, 0.0],
         "connection": {"type": "ShaderInput", "name": "m_grassLiveMin"}},
        {"name": "grassLiveSize", "displayName": "GPU grass live map size", "type": "Float", "defaultValue": 1.0, "min": 1.0, "max": 100000.0,
         "connection": {"type": "ShaderInput", "name": "m_grassLiveSize"}},
        {"name": "grassLiveOn", "displayName": "GPU grass live map on", "type": "Float", "defaultValue": 0.0, "min": 0.0, "max": 1.0,
         "connection": {"type": "ShaderInput", "name": "m_grassLiveOn"}},
        {"name": "waterKind", "displayName": "Water", "description": "Dec 5 (the owner: all water fluid and real): 1 run-off, floods and ponds (muddy), 2 the lake and its river (clear); 0 not water",
         "type": "Float", "defaultValue": 0.0, "min": 0.0, "max": 2.0, "connection": {"type": "ShaderInput", "name": "m_waterKind"}},
        {"name": "waterNormal", "displayName": "Water ripples", "description": "Tools/make_world.py water_normal: the bigger ripples",
         "type": "Image", "connection": {"type": "ShaderInput", "name": "m_waterNormal"}},
        {"name": "waterFine", "displayName": "Water fine ripples", "description": "Tools/make_world.py water_fine_normal: the small ripples",
         "type": "Image", "connection": {"type": "ShaderInput", "name": "m_waterFine"}},
        {"name": "waterIce", "displayName": "Water ice", "description": "Set by the game (Dec 5): 0 open water, 1 the ponds, floods and slow streams frozen over (fast water freezes last)",
         "type": "Float", "defaultValue": 0.0, "min": 0.0, "max": 1.0, "connection": {"type": "ShaderInput", "name": "m_waterIce"}},
        {"name": "snowShell", "displayName": "Snow shell", "description": "1: this is the snow layer (a flat grid stood on the ground and lifted by the snow's depth)",
         "type": "Float", "defaultValue": 0.0, "min": 0.0, "max": 1.0, "connection": {"type": "ShaderInput", "name": "m_snowShell"}},
        {"name": "snowDepth", "displayName": "Snow depth", "description": "Set by the game: metres of snow lying",
         "type": "Float", "defaultValue": 0.0, "min": 0.0, "max": 1000.0, "connection": {"type": "ShaderInput", "name": "m_snowDepth"}},
        {"name": "snowTrack", "displayName": "Snow on the track", "description": "Set by the game: how much of the snow lies on the track bed (the plow clears it)",
         "type": "Float", "defaultValue": 1.0, "min": 0.0, "max": 1.0, "connection": {"type": "ShaderInput", "name": "m_snowTrack"}},
        {"name": "floodShell", "displayName": "Flood water", "description": "1: this is the standing water (a flat grid stood on the ground and raised to the water's level)",
         "type": "Float", "defaultValue": 0.0, "min": 0.0, "max": 1.0, "connection": {"type": "ShaderInput", "name": "m_floodShell"}},
        {"name": "floodMap", "displayName": "Flood map", "description": "Tools/make_flood_map.py: R,G height above its stream, B drainage, A 0 round the lake",
         "type": "Image", "connection": {"type": "ShaderInput", "name": "m_floodMap"}},
        {"name": "floodRiver", "displayName": "Rivers", "description": "Set by the game: the slow (river) stream level, in metres a small gully would stand",
         "type": "Float", "defaultValue": 0.0, "min": 0.0, "max": 1000.0, "connection": {"type": "ShaderInput", "name": "m_floodRiver"}},
        {"name": "baseflow", "displayName": "Ground water", "description": "Set by the game: 0..1, the ground water keeping the rivers and creeks running between rains",
         "type": "Float", "defaultValue": 0.6, "min": 0.0, "max": 1.0, "connection": {"type": "ShaderInput", "name": "m_baseflow"}},
        {"name": "floodLevel", "displayName": "Run-off", "description": "Set by the game: metres the run-off stands in the smallest gullies",
         "type": "Float", "defaultValue": 0.0, "min": 0.0, "max": 1000.0, "connection": {"type": "ShaderInput", "name": "m_floodLevel"}},
        {"name": "pondMap", "displayName": "Pond map", "description": "Tools/make_flood_map.py: R,G which closed hollow a spot lies in (0 none)",
         "type": "Image", "connection": {"type": "ShaderInput", "name": "m_pondMap"}},
        {"name": "pondLevels", "displayName": "Pond levels", "description": "Set by the game (Sim::Ponds): each hollow's water level, m (texel = hollow number)",
         "type": "Image", "connection": {"type": "ShaderInput", "name": "m_pondLevels"}},
        {"name": "pondsOn", "displayName": "Ponds on", "description": "Set by the game once the pond levels are there",
         "type": "Float", "defaultValue": 0.0, "min": 0.0, "max": 1.0, "connection": {"type": "ShaderInput", "name": "m_pondsOn"}},
        {"name": "lakeRise", "displayName": "Lake level", "description": "Set by the game: metres the lake stands over (or under) its usual shore",
         "type": "Float", "defaultValue": 0.0, "min": -100.0, "max": 1000.0, "connection": {"type": "ShaderInput", "name": "m_lakeRise"}},
        {"name": "grassMap", "displayName": "GPU grass map", "description": "Tools/make_grass_map.py: R height, G grass, B mowing",
         "type": "Image", "connection": {"type": "ShaderInput", "name": "m_grassMap"}},
        {"name": "grassMapMin", "displayName": "GPU grass map min corner", "type": "Vector2", "defaultValue": [0.0, 0.0],
         "connection": {"type": "ShaderInput", "name": "m_grassMapMin"}},
        {"name": "grassMapSize", "displayName": "GPU grass map size", "type": "Vector2", "defaultValue": [1.0, 1.0],
         "connection": {"type": "ShaderInput", "name": "m_grassMapSize"}},
        {"name": "grassHeights", "displayName": "GPU grass map heights", "description": "The heights 0 and 1 in the map's red stand for, m",
         "type": "Vector2", "defaultValue": [0.0, 1.0], "connection": {"type": "ShaderInput", "name": "m_grassHeights"}},
        {"name": "snowCover", "displayName": "Snow cover", "description": "Set by the game: how much snow has settled on everything (0-1): it lies on the upward faces of branches, needles, leaves and rocks",
         "type": "Float", "defaultValue": 0.0, "min": 0.0, "max": 1.0, "connection": {"type": "ShaderInput", "name": "m_snowCover"}},
        {"name": "strength", "displayName": "Wind strength", "description": "Set by the game: the wind now against a fresh breeze (1); bends and flutter scale with it",
         "type": "Float", "defaultValue": 1.0, "min": 0.0, "max": 10.0, "connection": {"type": "ShaderInput", "name": "m_windStrength"}},
        {"name": "direction", "displayName": "Wind direction", "description": "Set by the game: the way the wind blows (x, y)",
         "type": "Vector2", "defaultValue": [0.8, 0.6], "connection": {"type": "ShaderInput", "name": "m_windDirection"}},
        {"name": "snowLine", "displayName": "Snow line", "description": "Set by the game: above this height (m) snow lies on things (the freezing level)",
         "type": "Float", "defaultValue": 100000.0, "min": -1000.0, "max": 100000.0, "connection": {"type": "ShaderInput", "name": "m_snowLine"}},
        {"name": "wetness", "displayName": "Wet", "description": "Set by the game: how wet from rain (0-1): wet paint, bark and leaves go darker and shine",
         "type": "Float", "defaultValue": 0.0, "min": 0.0, "max": 1.0, "connection": {"type": "ShaderInput", "name": "m_wetness"}},
        {"name": "trainLine", "displayName": "Train", "description": "Set by the game each frame: the train from its head (x, y) to its tail (z, w)",
         "type": "Vector4", "defaultValue": [0.0, 0.0, 0.0, 0.0], "connection": {"type": "ShaderInput", "name": "m_trainLine"}},
        {"name": "trainSpeed", "displayName": "Train speed", "description": "Set by the game each frame: m/s",
         "type": "Float", "defaultValue": 0.0, "min": 0.0, "max": 200.0, "connection": {"type": "ShaderInput", "name": "m_trainSpeed"}},
        {"name": "ahead", "displayName": "Ahead", "description": "Set by the game each frame: the way the camera is heading (x, y) and how many times farther the grass reaches that way (z)",
         "type": "Vector3", "defaultValue": [1.0, 0.0, 1.0], "connection": {"type": "ShaderInput", "name": "m_windAhead"}},
    ],
}

GROUND_GROUP = {
    "name": "groundBlend",
    "displayName": "Ground Blend",
    "description": "Iron Horizon: the base of a trunk or rock takes the ground's colour and faces up (Frostbite's terrain "
                   "blend), from the terrain's own colour map.",
    "properties": [
        {"name": "height", "displayName": "Height", "description": "How far up from the plant's or rock's foot it "
         "reaches, m (0: off)", "type": "Float", "defaultValue": 0.0, "min": 0.0, "max": 5.0,
         "connection": {"type": "ShaderInput", "name": "m_groundBlendHeight"}},
        {"name": "offset", "displayName": "Offset", "description": "Where the blend starts above the foot, m (feet sit "
         "a little under the ground)", "type": "Float", "defaultValue": 0.3,
         "connection": {"type": "ShaderInput", "name": "m_groundBlendOffset"}},
        {"name": "map", "displayName": "Ground Colour Map", "description": "The terrain's colour map",
         "type": "Image", "connection": {"type": "ShaderInput", "name": "m_groundMap"}},
        {"name": "mapMin", "displayName": "Map Min Corner", "type": "Vector2", "defaultValue": [0.0, 0.0],
         "connection": {"type": "ShaderInput", "name": "m_groundMapMin"}},
        {"name": "mapSize", "displayName": "Map Size", "type": "Vector2", "defaultValue": [1.0, 1.0],
         "connection": {"type": "ShaderInput", "name": "m_groundMapSize"}},
    ],
}

GROUND_CODE = r'''
// ---- Iron Horizon ground blend (Tools/make_wind_type.py) ----
void IH_GroundBlend(inout Surface surface, VsSystemValues SV, const MaterialParameters params)
{
    if (params.m_groundBlendHeight <= 0.0)
    {
        return;
    }
    float3 foot = mul(GetObjectToWorldMatrix(SV), float4(0.0, 0.0, 0.0, 1.0)).xyz;
    float3 p = surface.position;
    // a ragged edge, as soil and moss creep up unevenly
    float ragged = 0.35 * params.m_groundBlendHeight * (sin(p.x * 7.1 + p.y * 3.3) * sin(p.y * 5.7 - p.z * 4.1) + 0.3 * sin(p.z * 23.0 + p.x * 11.0));
    float h = p.z - foot.z - params.m_groundBlendOffset + ragged;
    float w = 1.0 - smoothstep(0.0, params.m_groundBlendHeight, h);
    if (w <= 0.0)
    {
        return;
    }
    float2 uv = (p.xy - params.m_groundMapMin) / params.m_groundMapSize;
    uv.y = 1.0 - uv.y;   // the map's top row is the north edge
    real3 ground = real3(GetMaterialTexture(params.m_groundMap).Sample(GetMaterialTextureSampler(), uv).rgb);
    // keep the surface's own light and dark (bark furrows, rock cracks) under the ground's colour
    real lum = dot(surface.baseColor, real3(0.3, 0.59, 0.11));
    real3 tinted = ground * saturate(lum / max(dot(ground, real3(0.3, 0.59, 0.11)), 0.02));
    real3 blended = lerp(surface.baseColor, lerp(ground, tinted, 0.5), real(w));
    surface.SetAlbedoAndSpecularF0(blended, real(0.5), surface.metallic);
    surface.normal = normalize(lerp(surface.normal, real3(0.0, 0.0, 1.0), real(w * 0.6)));
    surface.roughnessLinear = lerp(surface.roughnessLinear, real(0.95), real(w));
    surface.CalculateRoughnessA();
}

// snow settled on things (Dec 4, the owner: "snow can build up over everything the longer it snows"): it lies on the
// faces turned to the sky, first on the flattest, in clumps, and the more that's fallen the more of each it covers;
// the faces underneath stay dark (real snow-laden pines look striped from below)
void IH_SnowCover(inout Surface surface, const MaterialParameters params)
{
    // rain (Dec 4): a film of water darkens what it wets and makes it shine (paint and bark ~15% darker, the surface
    // much smoother); it runs off what faces down
    if (params.m_wetness > 0.0)
    {
        float w = params.m_wetness * (0.55 + 0.45 * saturate(surface.normal.z + 0.6));
        surface.SetAlbedoAndSpecularF0(surface.baseColor * real(1.0 - 0.18 * w), real(0.5), surface.metallic);
        surface.roughnessLinear = lerp(surface.roughnessLinear, surface.roughnessLinear * 0.3, real(w));
        surface.CalculateRoughnessA();
    }
    // above the freezing level (the snow line) the trees and rocks hold snow too, more the higher they stand
    float lineCover = saturate((surface.position.z - params.m_snowLine) / 150.0) * 0.9;
    float cover = max(params.m_snowCover, lineCover);
    if (cover <= 0.0) return;
    float3 p = surface.position;
    float clumps = 0.5 + 0.25 * sin(p.x * 3.1 + sin(p.y * 2.3) * 2.0) + 0.25 * sin(p.y * 4.7 - p.z * 3.9);
    float up = surface.normal.z;
    float need = lerp(0.95, 0.15, cover) + (clumps - 0.5) * 0.35;
    float w = saturate((up - need) * 5.0);
    if (w <= 0.0) return;
    real3 snow = real3(0.82, 0.84, 0.88);
    surface.SetAlbedoAndSpecularF0(lerp(surface.baseColor, snow, real(w)), real(0.5), surface.metallic * (1.0 - w));
    surface.roughnessLinear = lerp(surface.roughnessLinear, real(0.6), real(w));
    surface.CalculateRoughnessA();
}

// ---- water (Dec 5, the owner: "ALL water in the game needs to be Fluid and Look like real water") ----
float2 IH_RippleAt(const MaterialParameters params, bool fine, float2 uv)
{
    float3 n = fine ? GetMaterialTexture(params.m_waterFine).Sample(GetMaterialTextureSampler(), uv).rgb
                    : GetMaterialTexture(params.m_waterNormal).Sample(GetMaterialTextureSampler(), uv).rgb;
    return n.xy * 2.0 - 1.0;
}

// ripples carried along with the water (a flow map: two copies half a cycle apart, each drifting with the current,
// cross-faded so neither is ever dragged out long), the big ones and the small ones crossing at an angle
float2 IH_FlowRipples(const MaterialParameters params, bool fine, float2 p, float2 dir, float speed, float scale, float t)
{
    const float cycle = fine ? 2.5 : 4.0;
    float ph0 = frac(t / cycle);
    float ph1 = frac(t / cycle + 0.5);
    float w1 = abs(ph0 - 0.5) * 2.0;
    float2 uv = p / scale;
    float2 run = dir * speed * cycle / scale;
    float2 a = IH_RippleAt(params, fine, uv - run * ph0);
    float2 b = IH_RippleAt(params, fine, uv - run * ph1 + float2(0.37, 0.61));
    return lerp(a, b, w1);
}

void IH_Water(inout Surface surface, const MaterialParameters params)
{
    float3 p = surface.position;
    float t = SceneSrg::m_time;
    bool lake = params.m_waterKind > 1.5;
    float ground, grow, mown;
    IH_GrassMap(p.xy, params, ground, grow, mown);
    float depth = max(p.z - ground, 0.0);
    // which way it runs: downhill along the ground under it; still water drifts with the wind
    float gx0, gx1, gy0, gy1, g2, m2;
    IH_GrassMap(p.xy + float2(6.0, 0.0), params, gx1, g2, m2);
    IH_GrassMap(p.xy - float2(6.0, 0.0), params, gx0, g2, m2);
    IH_GrassMap(p.xy + float2(0.0, 6.0), params, gy1, g2, m2);
    IH_GrassMap(p.xy - float2(0.0, 6.0), params, gy0, g2, m2);
    float2 grad = float2(gx1 - gx0, gy1 - gy0) / 12.0;
    float slope = length(grad);
    float2 wind = length(params.m_windDirection) > 0.01 ? normalize(params.m_windDirection) : float2(0.8, 0.6);
    bool running = !lake && slope > 0.003;
    float2 dir = running ? -grad / slope : wind;
    float speed = running ? clamp(slope * 30.0, 0.15, 2.2) : 0.05 + 0.12 * params.m_windStrength;
    float2 side = float2(-dir.y, dir.x);
    float2 big = IH_FlowRipples(params, false, p.xy, dir, speed, lake ? 14.0 : 7.0, t);
    float2 small = IH_FlowRipples(params, true, p.xy + side * 3.0, normalize(dir + side * 0.6), speed * 1.4, lake ? 3.2 : 1.8, t);
    float rough = running ? 0.35 + saturate(slope * 8.0) * 0.6 : 0.25 + 0.35 * params.m_windStrength;
    float2 n = big * 0.6 * rough + small * 0.45 * rough;
    // rain on the water: rings spreading from each drop
    if (params.m_wetness > 0.05)
    {
        for (int k = 0; k < 2; ++k)
        {
            float cellSize = k == 0 ? 0.7 : 0.45;
            float2 q = p.xy / cellSize + float2(k * 0.5, k * 0.25);
            float2 c = floor(q);
            float2 f = frac(q) - 0.5;
            float h = IH_Hash(c + k * 13.0);
            float life = frac(t * 1.1 + h);
            float2 at = (float2(IH_Hash(c + 1.7), IH_Hash(c + 5.3)) - 0.5) * 0.5;
            float2 v = f - at;
            float r = length(v);
            float ring = exp(-pow((r - life * 0.45) * 28.0, 2.0)) * (1.0 - life);
            n += (v / max(r, 1e-3)) * ring * 0.9 * saturate(params.m_wetness * 1.5);
        }
    }
    float3 N = normalize(float3(n, 1.0));
    surface.normal = real3(N);
    // its colour: run-off and floods carry mud; the lake is clear and green-blue, darker the deeper
    float3 shallowCol = lake ? float3(0.06, 0.12, 0.11) : float3(0.20, 0.16, 0.10);
    float3 deepCol = lake ? float3(0.008, 0.028, 0.035) : float3(0.085, 0.065, 0.04);
    // Beer-Lambert: light through the water dies off exponentially with depth, red first in clear water; muddy water
    // in a few inches. What gets through shows the ground, rails and ties under it; the rest is the water's own colour.
    float3 sigma = lake ? float3(0.55, 0.16, 0.10) : float3(5.5, 6.0, 7.0);    // per metre
    float3 through = exp(-sigma * depth);
    float hide = 1.0 - dot(through, float3(0.3, 0.45, 0.25));
    float3 col = lerp(shallowCol, deepCol, saturate(hide * 1.15));
    float alpha = 0.06 + 0.88 * hide;
    // more reflection at a low angle (Fresnel), so the far water mirrors the sky and hills
    float3 V = normalize(ViewSrg::m_worldPosition - p);
    float fres = pow(1.0 - saturate(dot(N, V)), 5.0);
    alpha = saturate(alpha + fres * 0.7);
    // foam: a broken line along the shore, and white water where it runs fast
    float churn = 0.5 + 0.5 * sin(dot(p.xy, side) * 2.3 + sin(dot(p.xy, dir) * 0.9 - t * speed * 2.0) * 2.5)
                * sin(dot(p.xy, dir) * 3.1 - t * speed * 3.0);
    // the shore's foam: a thin broken line right at the water's edge (not the whole shallow sheet: Dec 5, a shallow
    // flood read as grey stone)
    float foam = saturate(1.0 - abs(depth - 0.012) / 0.012) * saturate(churn * 1.6 - 0.5) * 0.55;
    if (running) foam = max(foam, saturate(slope * 7.0 - 0.35) * churn);
    col = lerp(col, float3(0.78, 0.78, 0.74), foam);
    alpha = max(alpha, foam * 0.9);
    // the edge itself melts into the ground (no hard rim where the water stops)
    alpha *= saturate(depth / 0.025 + foam);
    float roughW = lerp(0.035, 0.45, foam);
    // ice (Dec 5, the owner: "see if water freezing ... is in yet"): below freezing the still water skins over first
    // (puddles and ponds before the lake, which has its own ice), the floods next, running water last and the fast
    // riffles not at all; the ice is flat and grey-blue, cracked, see-through where it's thin, and white once snow
    // lies on it
    if (!lake && params.m_waterIce > 0.001)
    {
        float ice = saturate(params.m_waterIce * 1.5 - (running ? 0.35 + saturate(slope * 9.0) : 0.0));
        float crack = abs(sin(dot(p.xy, float2(1.7, 2.9)) + sin(p.y * 0.8) * 2.0) * sin(dot(p.xy, float2(-2.3, 1.1)) * 1.3));
        crack = saturate((0.06 - crack) / 0.06);
        float3 iceN = normalize(float3(n * 0.08, 1.0));
        N = normalize(lerp(N, iceN, ice));
        surface.normal = real3(N);
        float3 iceCol = lerp(float3(0.30, 0.36, 0.40), float3(0.62, 0.70, 0.74), saturate(depth * 2.0)) * (1.0 - crack * 0.25);
        float snowOn = saturate(params.m_snowDepth * 30.0) * ice;
        iceCol = lerp(iceCol, float3(0.92, 0.94, 0.97), snowOn);
        col = lerp(col, iceCol, ice);
        alpha = lerp(alpha, lerp(0.55 + 0.4 * saturate(depth * 4.0), 1.0, snowOn), ice);
        roughW = lerp(roughW, lerp(0.10 + crack * 0.3, 0.75, snowOn), ice);
    }
    surface.SetAlbedoAndSpecularF0(real3(col), real(0.25), real(0.0));
    surface.roughnessLinear = real(roughW);
    surface.CalculateRoughnessA();
    surface.alpha = real(alpha);
}

Surface EvaluateSurface_IHGround(VsOutput IN, VsSystemValues SV, PixelGeometryData geoData, const MaterialParameters params, float4 uvDxDy, bool customDerivatives)
{
    Surface surface = EvaluateSurface_EnhancedPBR(IN, SV, geoData, params, uvDxDy, customDerivatives);
    if (params.m_waterKind > 0.5)
    {
        IH_Water(surface, params);
        return surface;
    }
    IH_GroundBlend(surface, SV, params);
    IH_SnowCover(surface, params);
    return surface;
}

Surface EvaluateSurface_IHGround(VsOutput IN, VsSystemValues SV, PixelGeometryData geoData, const MaterialParameters params)
{
    Surface surface = EvaluateSurface_EnhancedPBR(IN, SV, geoData, params);
    if (params.m_waterKind > 0.5)
    {
        IH_Water(surface, params);
        return surface;
    }
    IH_GroundBlend(surface, SV, params);
    IH_SnowCover(surface, params);
    return surface;
}
'''

WIND_CODE = r'''
// ---- Iron Horizon wind (Tools/make_wind_type.py) ----
float3 IH_WindOffset(float3 wp, float3 foot, float time, float bend, float flutter, float2 dir)
{
    float h = max(wp.z - foot.z, 0.0);
    float phase = dot(foot.xy, float2(0.013, 0.021));
    // gusts roll across the land with the wind: neighbours sway together
    float along = dot(foot.xy, dir);
    float gust = 0.55 + 0.45 * sin(time * 0.35 - along * 0.02) * sin(time * 0.13 + phase * 1.7);
    float sway = gust * (0.8 + 0.2 * sin(time * 1.3 + phase * 6.0));
    float dx = bend * h * h * sway;
    float3 offset = float3(dir * dx, -0.5 * dx * dx / max(h, 0.1));   // along an arc
    float f = flutter * (0.3 + gust) * sin(time * 7.0 + dot(wp, float3(1.7, 2.3, 1.1)));
    offset += float3(f * 0.6, f * 0.4, f);
    return offset;
}

float IH_Hash(float2 p)
{
    return frac(sin(dot(p, float2(127.1, 311.7))) * 43758.5453);
}

// how far a spot is from the camera, in an oval reaching m_windAhead.z times farther the way the camera is heading
// the grass map at a spot (Tools/make_grass_map.py): the ground's height there, how much grass grows, how it's mown.
// The four texels round the spot are blended here (the height is split over R and G, high and low byte, so the
// texture's own filtering would mix them wrongly). Returns false off the map.
bool IH_GrassMap(float2 p, const MaterialParameters params, out float ground, out float grow, out float mown)
{
    float2 uv = (p - params.m_grassMapMin) / params.m_grassMapSize;   // rows run south to north
    uint w, h;
    GetMaterialTexture(params.m_grassMap).GetDimensions(w, h);
    float2 t = uv * float2(w, h) - 0.5;
    int2 i0 = int2(floor(t));
    float2 fr = t - float2(i0);
    int2 hi = int2(w, h) - 1;
    float4 a = GetMaterialTexture(params.m_grassMap).Load(int3(clamp(i0, 0, hi), 0));
    float4 b = GetMaterialTexture(params.m_grassMap).Load(int3(clamp(i0 + int2(1, 0), 0, hi), 0));
    float4 c = GetMaterialTexture(params.m_grassMap).Load(int3(clamp(i0 + int2(0, 1), 0, hi), 0));
    float4 d = GetMaterialTexture(params.m_grassMap).Load(int3(clamp(i0 + int2(1, 1), 0, hi), 0));
    float4 ha = float4(a.r, b.r, c.r, d.r) * 255.0 * 256.0 + float4(a.g, b.g, c.g, d.g) * 255.0;
    float hgt = lerp(lerp(ha.x, ha.y, fr.x), lerp(ha.z, ha.w, fr.x), fr.y) / 65535.0;
    float4 m = lerp(lerp(a, b, fr.x), lerp(c, d, fr.x), fr.y);
    ground = lerp(params.m_grassHeights.x, params.m_grassHeights.y, hgt);
    grow = m.b;
    mown = m.a;
    return all(uv > 0.0) && all(uv < 1.0);
}

// the flood map at a spot (Tools/make_flood_map.py, the same texels as the grass map): how high the spot stands above
// the stream (or hollow) its water runs to, how much ground drains there, and whether that's the lake
void IH_FloodMap(float2 p, const MaterialParameters params, out float above, out float drain, out float notLake)
{
    float2 uv = (p - params.m_grassMapMin) / params.m_grassMapSize;
    uint w, h;
    GetMaterialTexture(params.m_floodMap).GetDimensions(w, h);
    float2 t = uv * float2(w, h) - 0.5;
    int2 i0 = int2(floor(t));
    float2 fr = t - float2(i0);
    int2 hi = int2(w, h) - 1;
    float4 a = GetMaterialTexture(params.m_floodMap).Load(int3(clamp(i0, 0, hi), 0));
    float4 b = GetMaterialTexture(params.m_floodMap).Load(int3(clamp(i0 + int2(1, 0), 0, hi), 0));
    float4 c = GetMaterialTexture(params.m_floodMap).Load(int3(clamp(i0 + int2(0, 1), 0, hi), 0));
    float4 d = GetMaterialTexture(params.m_floodMap).Load(int3(clamp(i0 + int2(1, 1), 0, hi), 0));
    float4 ea = float4(a.r, b.r, c.r, d.r) * 255.0 * 256.0 + float4(a.g, b.g, c.g, d.g) * 255.0;
    above = lerp(lerp(ea.x, ea.y, fr.x), lerp(ea.z, ea.w, fr.x), fr.y) / 65535.0 * 64.0 - 16.0;
    float4 m = lerp(lerp(a, b, fr.x), lerp(c, d, fr.x), fr.y);
    drain = m.b;
    notLake = m.a;
}

// the water standing in the closed hollow at a spot (Sim::Ponds, the game's level for each), m; very low where none.
// Of the four texels round the spot, the highest pond's level, so a pond's edge follows the ground, not the texels.
float IH_PondLevel(float2 p, const MaterialParameters params)
{
    if (params.m_pondsOn <= 0.0) return -1.0e6;
    float2 uv = (p - params.m_grassMapMin) / params.m_grassMapSize;
    uint w, h, lw, lh;
    GetMaterialTexture(params.m_pondMap).GetDimensions(w, h);
    GetMaterialTexture(params.m_pondLevels).GetDimensions(lw, lh);
    int2 i0 = int2(floor(uv * float2(w, h) - 0.5));
    int2 hi = int2(w, h) - 1;
    float level = -1.0e6;
    for (int k = 0; k < 4; ++k)
    {
        float4 t = GetMaterialTexture(params.m_pondMap).Load(int3(clamp(i0 + int2(k & 1, k >> 1), 0, hi), 0));
        uint id = uint(round(t.r * 255.0)) * 256u + uint(round(t.g * 255.0));
        if (id > 0u && id < lw * lh)
        {
            // stored 10,000 m up (Forest::UpdatePondImage): 0 means nothing there
            float stored = GetMaterialTexture(params.m_pondLevels).Load(int3(int(id % lw), int(id / lw), 0)).r;
            if (stored > 1.0) level = max(level, stored - 10000.0);
        }
    }
    return level;
}

// where the camera is (Dec 4, the FPS hunt): read from the view being drawn, so the game no longer changes the grass
// materials as the camera moves (each change made the renderer rebuild every mesh drawn with them: half the frame
// time while moving). A shadow view (orthographic) isn't the camera: there the game's own copy, sent every 25 m, is used.
float2 IH_CameraXY(const MaterialParameters params)
{
    return ViewSrg::m_projectionMatrix[3][3] > 0.5 ? params.m_windCamera.xy : ViewSrg::m_worldPosition.xy;
}

float IH_Oval(float2 p, const MaterialParameters params)
{
    float2 d = p - IH_CameraXY(params);
    float along = dot(d, params.m_windAhead.xy);
    float2 side = d - along * params.m_windAhead.xy;
    along = along > 0.0 ? along / max(params.m_windAhead.z, 1.0) : along;
    return sqrt(along * along + dot(side, side));
}

float3 IH_WindWorld(float4x4 objectToWorld, float3 position, float time, const MaterialParameters params)
{
    float3 foot = mul(objectToWorld, float4(0.0, 0.0, 0.0, 1.0)).xyz;   // the plant's own foot (its origin)
    float3 wp = mul(objectToWorld, float4(position, 1.0)).xyz;
    // GPU grass (Dec 3, the owner: like Trainz 22's TurfFX): the mesh is a flat tile of tufts, one in each square
    // of m_grassCell metres. Each tuft is stood on the ground here, from the grass map's heights, and kept,
    // thinned or left out by how much grass grows there and how it's mown; nothing is placed by the game.
    // the snow (Dec 4, the owner: thick snow that builds up, on the track too): a flat tile of fine grid stood on the
    // ground from the grass map and lifted by the depth the game says has fallen, drifted a little, shallower on the
    // ballast (the rail heads stay in sight), fading to nothing at the edge of its reach where the ground's own snow
    // colour carries on
    // standing water (Dec 4, the owner: rain builds up into flooded rivers and low ground, the lake rises and falls; "make
    // it realistic"): a flat grid stood on the ground and raised to the water's level there. The flood map says how
    // high each spot stands above the stream its water runs to; the water in that stream stands at the run-off the
    // game says, more in the bigger valleys (up to ~36x, as a river draining the map rises ~18 ft), or round the lake at the lake's own level. Where that's higher
    // than the spot, it's under water, and the surface lies flat at the stream's level, so it fills the hollows and
    // spreads up the valley floors the way real floods do. Elsewhere the grid sits just under the ground, unseen.
    if (params.m_floodShell > 0.0)
    {
        float2 root = foot.xy + position.xy;
        float ground, grow, mown;
        bool onMap = IH_GrassMap(root, params, ground, grow, mown);
        float above, drain, notLake;
        IH_FloodMap(root, params, above, drain, notLake);
        // gullies answer the rain fast, big valleys slowly and much higher (Weather::Flood, FloodRiver)
        float stage = lerp(params.m_lakeRise, lerp(params.m_floodLevel, params.m_floodRiver, drain) * (1.0 + 35.0 * drain * sqrt(drain)), notLake);
        // between rains the bigger valleys keep their river or creek, fed by the ground water (a river draining the whole
        // map ~1.5 ft deep in a wet spring; a small valley's creek a few inches; the gullies dry)
        float base = params.m_baseflow * 0.6 * pow(saturate((drain - 0.35) / 0.65), 2.0);   // (our valleys have no cut channel yet: a low base keeps it a river, not a sheet over the floor)
        // (only along the stream's own line: the valleys have no cut channel yet, and a level over a flat floor would spread
        // as a sheet through the trees)
        base *= saturate(1.0 - above / 0.12);
        stage = max(stage, lerp(0.0, base, notLake));
        // run-off in the streams, or water trapped in a hollow (a pond: deeper hollows keep theirs longer)
        float depth = max(stage - above, IH_PondLevel(root, params) - ground);
        float dist = IH_Oval(root, params);
        float reach = saturate((params.m_windFadeEnd - dist) / max(params.m_windFadeLength, 0.1));
        // dry: kept well under the ground (Dec 4: 1 ft wasn't enough, the terrain's close-up displacement dips its hollows
        // deeper and the hidden water showed through in blotches among the trees)
        float z = depth > 0.0 ? ground + depth : ground - 2.5;
        z = lerp(ground - 2.5, z, reach);
        if (!onMap || abs(position.z) > 5.0) z = ground - 1.0;
        return float3(root, z);
    }
    if (params.m_snowShell > 0.0)
    {
        float2 root = foot.xy + position.xy;
        float ground, grow, mown;
        bool onMap = IH_GrassMap(root, params, ground, grow, mown);
        float drift = 0.7 + 0.3 * sin(root.x * 0.11 + sin(root.y * 0.07) * 2.0) * cos(root.y * 0.09 - root.x * 0.03);
        float depth = params.m_snowDepth * drift;
        if (mown < 0.05) depth *= params.m_snowTrack;   // the track bed: as deep as everywhere till a train ploughs it
        float dist = IH_Oval(root, params);
        depth *= saturate((params.m_windFadeEnd - dist) / max(params.m_windFadeLength, 0.1));
        // shells sit a hair below the ground where there's no snow yet (the ground shows through cleanly)
        // (a few inches over the map's ground: the terrain's close-up displacement lifts its bumps above the smooth map)
        float z = depth > 0.005 ? ground + depth + 0.12 * saturate(depth / 0.05) : ground - 2.5;   // (well under the displaced ground)
        if (!onMap || abs(position.z) > 5.0) z = ground - 0.5;
        return float3(root, z);
    }
    if (params.m_grassCell > 0.0)
    {
        float2 cellLocal = (floor(position.xy / params.m_grassCell) + 0.5) * params.m_grassCell;
        float2 cellWorld = foot.xy + cellLocal;
        // each tuft moved a random way by up to a third of its square, so the tile's grid never shows as rows
        float2 shift = (float2(IH_Hash(cellWorld + 3.1), IH_Hash(cellWorld + 7.7)) - 0.5) * params.m_grassCell * 0.66;
        float2 root = cellWorld + shift;
        float ground, grow, mown;
        bool onMap = IH_GrassMap(root, params, ground, grow, mown);
        // the living ground round the camera (Forest::UpdateLive): dug or trampled spots, grass coming back
        if (params.m_grassLiveOn > 0.0)
        {
            float2 luv = (root - params.m_grassLiveMin) / params.m_grassLiveSize;
            if (all(luv > 0.0) && all(luv < 1.0))
                grow *= GetMaterialTexture(params.m_grassLive).SampleLevel(GetMaterialTextureSampler(), luv, 0).r;
        }
        float r = IH_Hash(root);
        // keep it in proportion to the grass there (bare under the trees, thick in the meadows), none on the ballast
        float keep = (r < saturate(grow * 1.6) && mown > 0.02 && onMap) ? 1.0 : 0.0;
        keep *= abs(position.z) < 5.0 ? 1.0 : 0.0;   // the tile's tall bounds sliver is never drawn (nor its shadow)
        keep *= params.m_snowDepth < 0.35 ? 1.0 : 0.0;   // buried under deep snow
        // the handover between the near, middle and far tiles (Dec 4): over each band a tuft at a time drops out of the
        // one and comes into the next (each tuft's own threshold), so there's no line where the grass changes, in
        // every pass, shadows too
        float dist = IH_Oval(root, params);
        float t = IH_Hash(root + 29.0);
        if (params.m_windFadeEnd > 0.0 && dist > params.m_windFadeEnd - params.m_windFadeLength * t) keep = 0.0;
        if (params.m_grassFadeIn > 0.0 && dist < params.m_grassFadeIn + params.m_grassFadeInLength * t) keep = 0.0;
        float size = (0.6 + 0.4 * grow) * lerp(0.4, 1.0, mown) * (0.85 + 0.3 * IH_Hash(root + 17.0)) * keep;   // wild meadow up to ~22 in, mown ~8 in
        // wildflowers (Dec 4): a flower isn't shrunk by mowing, it's cut off; they stand full size where the grass is
        // left long, thin out where it's sparse, and none on the mown right-of-way
        if (params.m_flowers > 0.0)
            size = (mown > 0.6 && grow > 0.25 ? 1.0 : 0.0) * (0.85 + 0.3 * IH_Hash(root + 17.0)) * keep;
        float3 rootW = float3(root, ground - 0.03);
        wp = rootW + float3(position.xy - cellLocal, position.z) * size;
        foot = rootW;
    }
    // grass: shrinks down into the ground over the last stretch before it stops, so there's no edge (the owner,
    // Dec 3: "the grass rendering needs to be fixed"); measured from the camera in every pass, shadows too
    if (params.m_windFadeEnd > 0.0 && params.m_grassCell <= 0.0)
    {
        // an oval, reaching m_windAhead.z times farther the way the camera is heading (the owner, Dec 3: "grass needs
        // to be far out infront of the train"); both set by the game each frame (Forest::Update)
        float2 d = foot.xy - IH_CameraXY(params);
        float2 ahead = params.m_windAhead.xy;
        float along = dot(d, ahead);
        float2 side = d - along * ahead;
        along = along > 0.0 ? along / max(params.m_windAhead.z, 1.0) : along;
        float dist = sqrt(along * along + dot(side, side));
        float keep = saturate((params.m_windFadeEnd - dist) / max(params.m_windFadeLength, 0.1));
        wp = foot + (wp - foot) * keep;
    }
    // the weather's wind (Dec 4): a gale bends the trees several times as far as a breeze, flutter with it
    float2 windDir = length(params.m_windDirection) > 0.01 ? normalize(params.m_windDirection) : float2(0.8, 0.6);
    float3 offset = IH_WindOffset(wp, foot, time, params.m_windBend * params.m_windStrength, params.m_windFlutter * sqrt(params.m_windStrength), windDir);
    // a passing train's blast (Dec 4, "realism"): the air a train drags along and throws aside lays the grass over
    // away from the track beside it, most by the locomotive's nose and along a fast train, fluttering as it goes past;
    // it falls off over ~15 ft from the train's side
    if (params.m_grassCell > 0.0 && params.m_trainSpeed > 1.0)
    {
        float2 a = params.m_trainLine.xy, b = params.m_trainLine.zw;
        float2 ab = b - a;
        float t = saturate(dot(foot.xy - a, ab) / max(dot(ab, ab), 1e-3));
        float2 away = foot.xy - (a + ab * t);
        float d = length(away);
        float near = exp(-max(d - 1.6, 0.0) / 4.5) * (d > 1.7 ? 1.0 : 0.0);   // not on the ballast under it
        float nose = 1.0 + 1.5 * exp(-t * 12.0);   // strongest at the head, where the air's pushed aside first
        float blast = saturate(params.m_trainSpeed / 30.0);
        blast *= blast * near * nose;
        float h = max(wp.z - foot.z, 0.0);
        float lay = min(blast * h * 1.6, h * 0.85);
        float flutter = 0.25 * blast * sin(time * 19.0 + dot(foot.xy, float2(3.1, 2.7)));
        offset += float3(away / max(d, 1e-3) * (lay + flutter * h), -0.4 * lay * lay / max(h, 0.05));
    }
    return wp + offset;
}

void IH_ApplyWind(inout VsOutput OUT, float3 position, VsSystemValues SV, const MaterialParameters params)
{
#if MATERIAL_USES_VERTEX_POSITION
    float3 wp = IH_WindWorld(GetObjectToWorldMatrix(SV), position, SceneSrg::m_time, params);
    OUT.position = mul(GetViewProjectionMatrix(SV), float4(wp, 1.0));
#if MATERIAL_USES_VERTEX_POSITIONWS
    OUT.worldPosition = wp;
#endif
#endif
#if MATERIAL_USES_VERTEX_PREV_POSITION
    OUT.worldPosPrev = IH_WindWorld(GetObjectToWorldMatrixPrev(SV), position, SceneSrg::m_prevTime, params);
#endif
}
'''


def wrapper(base):
    return f'''
VsOutput EvaluateVertexGeometry_IHWind(VsInput IN, VsSystemValues SV, const MaterialParameters params)
{{
    VsOutput OUT = {base}(IN, SV, params);
    IH_ApplyWind(OUT, IN.position, SV, params);
    return OUT;
}}
'''


def main(engine):
    types = Path(engine) / "Gems" / "Atom" / "Feature" / "Common" / "Assets" / "Materials" / "Types"
    OUT.mkdir(parents=True, exist_ok=True)
    if (OUT / "MaterialInputs").exists():
        shutil.rmtree(OUT / "MaterialInputs")
    shutil.copytree(types / "MaterialInputs", OUT / "MaterialInputs")
    # the type: EnhancedPBR's, with the wind group and our shader code (its // comments kept as they are)
    text = (types / "EnhancedPBR.materialtype").read_text()
    text = text.replace('"materialShaderDefines": "EnhancedPBR_Defines.azsli"', '"materialShaderDefines": "IHWind_Defines.azsli"')
    text = text.replace('"materialShaderCode": "EnhancedPBR.azsli"', '"materialShaderCode": "IHWind.azsli"')
    text = re.sub(r'("description":\s*)"Material Type with properties used to define Enhanced PBR[^"]*"',
                  r'\1"Iron Horizon: Enhanced PBR that the wind moves (Tools/make_wind_type.py)."', text, count=1)
    group = json.dumps(WIND_GROUP, indent=4).replace("\n", "\n            ")
    marker = '"$import": "MaterialInputs/GeneralCommonPropertyGroup.json"\n            }'
    assert marker in text
    ground = json.dumps(GROUND_GROUP, indent=4).replace("\n", "\n            ")
    text = text.replace(marker, marker + ",\n            " + group + ",\n            " + ground)
    (OUT / "IHWind.materialtype").write_text(text)
    (OUT / "IHWind_Defines.azsli").write_text((types / "EnhancedPBR_Defines.azsli").read_text())
    # the shader code: EnhancedPBR's, each branch's vertex step wrapped
    code = (types / "EnhancedPBR.azsli").read_text()
    pix = "    #include <Atom/Feature/Common/Assets/Shaders/Materials/EnhancedPBR/EnhancedPBR_VertexEval.azsli>\n"
    surf = "    #include <Atom/Feature/Common/Assets/Shaders/Materials/EnhancedPBR/EnhancedPBR_SurfaceEval.azsli>\n"
    assert code.count(surf) == 1
    code = code.replace(surf, "    #define EvaluateSurface EvaluateSurface_IHGround\n" + surf + GROUND_CODE)
    geo = "    #include <Atom/Feature/Common/Assets/Shaders/Materials/BasePBR/BasePBR_VertexEval.azsli>\n"
    dep = "    #include <Atom/Feature/Common/Assets/Shaders/Materials/DepthPass_VertexEval.azsli>\n"
    for inc in (pix, geo, dep):
        assert code.count(inc) == 1, inc
    code = code.replace(pix, "    #define EvaluateVertexGeometry EvaluateVertexGeometry_IHWind\n" + pix + WIND_CODE + wrapper("EvaluateVertexGeometry_EnhancedPBR"))
    code = code.replace(geo, "    #define EvaluateVertexGeometry EvaluateVertexGeometry_IHWind\n" + geo + WIND_CODE + wrapper("EvaluateVertexGeometry_BasePBR"))
    code = code.replace(dep, "    #define EvaluateVertexGeometry EvaluateVertexGeometry_IHWind\n" + dep + WIND_CODE + wrapper("EvaluateVertexGeometry_DepthPass"))
    (OUT / "IHWind.azsli").write_text("// Iron Horizon: the engine's EnhancedPBR.azsli with wind (Tools/make_wind_type.py)\n" + code)
    print("wind material type written to", OUT.relative_to(ROOT))


if __name__ == "__main__":
    main(sys.argv[1] if len(sys.argv) > 1 else "/home/claude/hearth-engine")

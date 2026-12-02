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
    ],
}

WIND_CODE = r'''
// ---- Iron Horizon wind (Tools/make_wind_type.py) ----
float3 IH_WindOffset(float3 wp, float3 foot, float time, float bend, float flutter)
{
    const float2 dir = float2(0.8, 0.6);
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

float3 IH_WindWorld(float4x4 objectToWorld, float3 position, float time, const MaterialParameters params)
{
    float3 foot = mul(objectToWorld, float4(0.0, 0.0, 0.0, 1.0)).xyz;   // the plant's own foot (its origin)
    float3 wp = mul(objectToWorld, float4(position, 1.0)).xyz;
    return wp + IH_WindOffset(wp, foot, time, params.m_windBend, params.m_windFlutter);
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
    text = text.replace(marker, marker + ",\n            " + group)
    (OUT / "IHWind.materialtype").write_text(text)
    (OUT / "IHWind_Defines.azsli").write_text((types / "EnhancedPBR_Defines.azsli").read_text())
    # the shader code: EnhancedPBR's, each branch's vertex step wrapped
    code = (types / "EnhancedPBR.azsli").read_text()
    pix = "    #include <Atom/Feature/Common/Assets/Shaders/Materials/EnhancedPBR/EnhancedPBR_VertexEval.azsli>\n"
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

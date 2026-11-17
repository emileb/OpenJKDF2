// Added (OpenTouch): std3D_DrawSceneFbo's scene (tex) + emissive (tex2) composite in one full-screen pass.
// Same result as drawing tex with SRC_ALPHA/ONE_MINUS_SRC_ALPHA over the (0,0,0,1) clear, then tex2 with SRC_ALPHA/SRC_ALPHA.
uniform sampler2D tex;
uniform sampler2D tex2;
uniform vec2 iResolution;
uniform float param1;
uniform float param2;
uniform float param3;
in vec4 f_color;
in vec2 f_uv;
in vec3 f_coord;
out vec4 fragColor;

vec4 texfbo(vec4 sampled_color)
{
    vec4 o = sampled_color * f_color * vec4(param2, param2, param2, param1);
    if (param3 != 1.0) // Added: skip gamma at the default 1.0 (pow is slow on mobile GPUs)
        o.rgb = pow(o.rgb, vec3(1.0/param3));
    return clamp(o, 0.0, 1.0);
}

void main(void)
{
    vec4 s0 = texfbo(texture(tex, f_uv));
    vec4 s1 = texfbo(texture(tex2, f_uv));
    vec4 c1 = vec4(s0.rgb * s0.a, s0.a * s0.a + (1.0 - s0.a));
    fragColor = clamp((s1 + c1) * s1.a, 0.0, 1.0);
}

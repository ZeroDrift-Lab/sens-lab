// Sens Lab - GLSL 330 shaders, embedded so the program is a single executable.
#pragma once

// Lit world shader: Blinn-Phong with 4 point lights, hemisphere ambient,
// procedural neon grid on surfaces, fresnel orbs, enemy rim light, exponential fog.
// matType: 0 grid surface, 1 lit solid, 2 target orb, 3 enemy, 4 flat emissive
static const char* LIT_VS = R"(#version 330
in vec3 vertexPosition;
in vec2 vertexTexCoord;
in vec3 vertexNormal;
uniform mat4 mvp;
uniform mat4 matModel;
uniform mat4 matNormal;
out vec3 fragPos;
out vec3 fragNormal;
void main(){
    fragPos = vec3(matModel * vec4(vertexPosition, 1.0));
    fragNormal = normalize(vec3(matNormal * vec4(vertexNormal, 0.0)));
    gl_Position = mvp * vec4(vertexPosition, 1.0);
}
)";

static const char* LIT_FS = R"(#version 330
in vec3 fragPos;
in vec3 fragNormal;
uniform vec4 colDiffuse;
uniform vec3 viewPos;
uniform int matType;
uniform float time;
uniform float flash;
uniform vec3 lightPos[4];
uniform vec3 lightCol[4];
out vec4 finalColor;

float gridLine(vec2 p, float spacing, float w){
    vec2 q = p / spacing;
    vec2 g = abs(fract(q - 0.5) - 0.5) * spacing;
    vec2 fw = fwidth(p);
    vec2 l = 1.0 - smoothstep(vec2(0.0), fw * 1.5 + vec2(w), g);
    return max(l.x, l.y);
}
void main(){
    vec3 N = normalize(fragNormal);
    vec3 V = normalize(viewPos - fragPos);
    vec3 base = colDiffuse.rgb;
    float dist = length(viewPos - fragPos);
    vec3 fogCol = vec3(0.030, 0.052, 0.072);
    float fog = clamp(1.0 - exp(-dist * 0.026), 0.0, 0.93);

    if (matType == 2) {                       // target orb: glowing core + fresnel shell
        float nv = max(dot(N, V), 0.0);
        float fres = pow(1.0 - nv, 2.2);
        float core = pow(nv, 7.0);
        vec3 c = base * (1.25 + fres * 2.6) + vec3(1.0, 0.86, 0.88) * core * 0.95;
        c *= 1.0 + flash * 0.8;
        finalColor = vec4(mix(c, fogCol, fog * 0.35), 1.0);
        return;
    }
    if (matType == 4) {                       // emissive strips
        vec3 c = base * (1.6 + 0.15 * sin(time * 2.0 + fragPos.y));
        finalColor = vec4(mix(c, fogCol, fog * 0.55), 1.0);
        return;
    }
    vec3 lit = mix(vec3(0.030, 0.038, 0.048), vec3(0.11, 0.16, 0.20), N.y * 0.5 + 0.5);
    for (int i = 0; i < 4; i++) {
        vec3 L = lightPos[i] - fragPos; float d = length(L); L /= d;
        float att = 1.0 / (1.0 + 0.018 * d + 0.0035 * d * d);
        float diff = max(dot(N, L), 0.0);
        float spec = pow(max(dot(N, normalize(L + V)), 0.0), 56.0);
        lit += lightCol[i] * (diff + spec * 0.7) * att;
    }
    vec3 c = base * lit;
    if (matType == 0) {
        bool floorLike = abs(N.y) > 0.5;
        vec2 p = floorLike ? fragPos.xz : (abs(N.x) > 0.5 ? fragPos.zy : fragPos.xy);
        float g1 = gridLine(p, 2.0, 0.012);
        float g2 = gridLine(p, 10.0, 0.035);
        vec3 gc = floorLike ? vec3(0.25, 0.84, 0.77) : vec3(0.93, 0.91, 0.88);
        float gi = floorLike ? 0.55 : 0.16;
        float pulse = floorLike ? 0.85 + 0.15 * sin(time * 0.8 - length(fragPos.xz) * 0.25) : 1.0;
        c += gc * (g1 * gi * 0.55 + g2 * gi * 1.25) * pulse;
        if (!floorLike) {
            float s = smoothstep(0.0, 0.03, fragPos.y - 6.0) * (1.0 - smoothstep(0.0, 0.03, fragPos.y - 6.3));
            c += vec3(1.0, 0.27, 0.33) * s * 1.7;
        }
    }
    if (matType == 3) {                       // enemy: red rim, flashes when you're on target
        float fres = pow(1.0 - max(dot(N, V), 0.0), 2.6);
        c += vec3(1.0, 0.28, 0.34) * fres * (1.3 + flash * 1.6) + base * 0.12 + vec3(1.0, 0.5, 0.55) * flash * 0.25;
    }
    finalColor = vec4(mix(c, fogCol, fog), 1.0);
}
)";

// Bright pass for bloom.
static const char* BRIGHT_FS = R"(#version 330
in vec2 fragTexCoord;
in vec4 fragColor;
uniform sampler2D texture0;
out vec4 finalColor;
void main(){
    vec3 c = texture(texture0, fragTexCoord).rgb;
    float l = max(c.r, max(c.g, c.b));
    finalColor = vec4(c * smoothstep(0.52, 0.95, l), 1.0);
}
)";

// Separable 9-tap Gaussian (linear-sampling weights).
static const char* BLUR_FS = R"(#version 330
in vec2 fragTexCoord;
in vec4 fragColor;
uniform sampler2D texture0;
uniform vec2 dir;
out vec4 finalColor;
void main(){
    vec2 uv = fragTexCoord;
    vec3 c = texture(texture0, uv).rgb * 0.2270270270;
    c += texture(texture0, uv + dir * 1.3846153846).rgb * 0.3162162162;
    c += texture(texture0, uv - dir * 1.3846153846).rgb * 0.3162162162;
    c += texture(texture0, uv + dir * 3.2307692308).rgb * 0.0702702703;
    c += texture(texture0, uv - dir * 3.2307692308).rgb * 0.0702702703;
    finalColor = vec4(c, 1.0);
}
)";

// Final composite: bloom add, soft tonemap, chromatic aberration at the edges,
// vignette, film grain, and a red edge flash on misses.
static const char* COMP_FS = R"(#version 330
in vec2 fragTexCoord;
in vec4 fragColor;
uniform sampler2D texture0;
uniform sampler2D bloomTex;
uniform float bloomStr;
uniform float time;
uniform float flash;
uniform vec2 res;
out vec4 finalColor;
void main(){
    vec2 uv = fragTexCoord;
    vec2 d = uv - 0.5;
    float r2 = dot(d, d);
    float ca = 0.006 * r2;
    vec3 c;
    c.r = texture(texture0, uv + d * ca).r;
    c.g = texture(texture0, uv).g;
    c.b = texture(texture0, uv - d * ca).b;
    c += texture(bloomTex, uv).rgb * bloomStr;
    c = c / (1.0 + c * 0.12) * 1.08;
    float vig = smoothstep(0.75, 0.12, r2 * 1.5);
    c *= mix(0.5, 1.0, vig);
    c += vec3(1.0, 0.27, 0.33) * flash * (1.0 - vig) * 0.6;
    float n = fract(sin(dot(uv * res + time * 61.0, vec2(12.9898, 78.233))) * 43758.5453);
    c += (n - 0.5) * 0.022;
    finalColor = vec4(c, 1.0);
}
)";

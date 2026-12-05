// Sens Lab - a native aim trainer that finds your best Valorant or CS2 sensitivity.
//
// Two blind tests run at hidden sensitivities around your current one:
//   * Flick:    single targets at random angles. Measures Fitts throughput, accuracy,
//               reaction time, and where your first (ballistic) movement stops.
//   * Tracking: a strafing enemy at slow / medium / fast speeds. Measures time on target,
//               closeness to the chest, lag behind the strafe, recovery after direction
//               changes and correction noise.
// The model in model.hpp fits a performance curve per test, fuses them with your chosen
// flick/tracking weighting, and bootstraps a confidence range.
//
// Built on raylib 5.5 (fetched automatically by CMake). Each game mode copies that game's
// sens scale (degrees of turn per mouse count), field of view and movement speeds.

#define RAYMATH_DISABLE_CPP_OPERATORS
#include "raylib.h"
#include "raymath.h"
#include "model.hpp"
#include "shaders.hpp"

#if defined(SENSLAB_RAW_GLFW) && defined(__has_include)
#  if __has_include(<GLFW/glfw3.h>)
#    define GLFW_INCLUDE_NONE
#    include <GLFW/glfw3.h>
#    define SENSLAB_HAVE_GLFW 1
#  endif
#endif

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <functional>
#include <random>
#include <sstream>
#include <string>
#include <vector>

// ============================================================ small math
static inline Vector3 operator+(Vector3 a, Vector3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
static inline Vector3 operator-(Vector3 a, Vector3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
static inline Vector3 operator*(Vector3 a, float s) { return {a.x * s, a.y * s, a.z * s}; }
static inline float dot3(Vector3 a, Vector3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
static inline Vector3 cross3(Vector3 a, Vector3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
static inline float len3(Vector3 a) { return std::sqrt(dot3(a, a)); }
static inline Vector3 norm3(Vector3 a) { float l = len3(a); return l > 1e-9f ? a * (1.f / l) : Vector3{0, 0, 0}; }
static inline float clampf(float v, float a, float b) { return v < a ? a : (v > b ? b : v); }
static inline double wrapA(double a) { while (a > PI) a -= 2 * PI; while (a < -PI) a += 2 * PI; return a; }
static std::mt19937 RNG((unsigned)time(nullptr));
static float frand(float a, float b) { return std::uniform_real_distribution<float>(a, b)(RNG); }

static std::string F(const char* f, ...) {
    char buf[1024]; va_list ap; va_start(ap, f); vsnprintf(buf, sizeof buf, f, ap); va_end(ap); return buf;
}

// ============================================================ constants
static const Vector3 EYE{0, 4.6f, 0};
static const float FLICK_DIST = 14.f, ORB_R = 0.5f;
static const float FEET_Y = 3.0f, ENEMY_Z = 14.2f, LANE = 6.5f;
static const float BODY_R = 0.32f, HEAD_R = 0.17f, AIM_H = 1.30f;
static const char* SPEED_NAMES[3] = {"Slow", "Medium", "Fast"};

// Per-game conventions. Both games are Hor+: the vertical FOV is fixed and the horizontal FOV
// grows with the aspect ratio.
struct GameDef {
    const char* name; const char* other;
    double yaw;          // degrees of turn per mouse count at sens 1.0
    float vfov;          // vertical FOV, degrees
    double toOther;      // multiply this game's sens by this to get the other game's
    float speeds[3], flipMin[3], flipMax[3], accel;   // strafing enemy: m/s, seconds between direction changes, m/s^2
    double defSens;
};
static const GameDef GAMES[2] = {
    // Valorant: 0.07 deg/count; 103 deg horizontal at 16:9 = 70.53 deg vertical. Near-instant acceleration.
    {"Valorant", "CS2", 0.07, 70.53f, 0.07 / 0.022, {3.0f, 6.0f, 9.5f}, {0.7f, 0.45f, 0.25f}, {1.6f, 1.1f, 0.7f}, 70.f, 0.4},
    // CS2: m_yaw 0.022 deg/count; 90 deg horizontal at 4:3 = 73.74 deg vertical (106.26 deg at 16:9).
    // Shift-walk 130 u/s, rifle run 225 u/s, knife 250 u/s (1 unit is about 1 inch); slower acceleration
    // and short counter-strafe ADAD at the fast speed.
    {"CS2", "Valorant", 0.022, 73.74f, 0.022 / 0.07, {3.3f, 5.7f, 6.35f}, {0.7f, 0.4f, 0.2f}, {1.6f, 1.0f, 0.5f}, 32.f, 1.27},
};
static int ACT = 0;   // game whose rules drive the 3D view: the menu choice, or the running test / practice
static const GameDef& GM() { return GAMES[ACT]; }
static const double FLICK_TIMEOUT = 2.6;

static const Color C_RED{255, 70, 85, 255}, C_BONE{236, 232, 225, 255}, C_SLATE{15, 25, 35, 255};
static const Color C_TEAL{63, 214, 196, 255}, C_DIM{163, 173, 184, 255}, C_PANEL{11, 19, 27, 232};
static const Color C_YEL{255, 214, 74, 255};
static Color withA(Color c, float a) { c.a = (unsigned char)clampf(a * 255.f, 0.f, 255.f); return c; }

// ============================================================ settings
struct LenOpt { const char* name; const char* desc; int flicks; float trackSec; bool refine; };
static const LenOpt LENS[3] = {{"Quick", "about 2.5 min", 10, 12.f, false},
                               {"Standard", "about 5 min", 15, 15.f, true},
                               {"Precise", "about 7 min", 20, 20.f, true}};
static const char* LEN_NAMES[3] = {"Quick", "Standard", "Precise"};
static const char* W_NAMES[4] = {"Default 60/40", "Balanced 50/50", "Flick 75/25", "Tracking 30/70"};
static const char* GAME_NAMES[2] = {"Valorant", "CS2"};
static const double W_FLICK[4] = {0.6, 0.5, 0.75, 0.3};
static const Color XH_COLORS[4] = {{236, 232, 225, 255}, {63, 255, 158, 255}, {51, 231, 255, 255}, {255, 238, 58, 255}};
static const char* XHS_NAMES[3] = {"Small", "Medium", "Large"};
static const char* SND_NAMES[3] = {"Off", "Low", "High"};
static const float SND_VOL[3] = {0.f, 0.35f, 0.8f};
static const char* GFX_NAMES[4] = {"Low", "Medium", "High", "Ultra"};
static const float GFX_SS[4] = {1.f, 1.f, 1.5f, 2.f};
static const bool GFX_BLOOM[4] = {false, true, true, true};
static const char* FPS_NAMES[4] = {"144", "240", "360", "Unlimited"};
static const int FPS_VAL[4] = {144, 240, 360, 0};
static const char* ONOFF[2] = {"Off", "On"};

struct Settings { double sensG[2] = {0.4, 1.27}; int game = 0, dpi = 800, length = 1, weighting = 0, xhColor = 0, xhSize = 1, sound = 2, gfx = 2, fps = 1, showFps = 0; };
static Settings S;
static double& SENS() { return S.sensG[S.game]; }   // sens for the game selected on the menu
// Settings, history and reports live in a per-user folder, so an installed copy in
// Program Files can still save: %APPDATA%\SensLab, ~/Library/Application Support/SensLab,
// or ~/.local/share/senslab. Falls back to the working directory.
static std::string dataDir() {
    static std::string dir;
    if (!dir.empty()) return dir;
    namespace fs = std::filesystem;
    fs::path p;
#if defined(_WIN32)
    if (const char* a = std::getenv("APPDATA")) p = fs::path(a) / "SensLab";
#elif defined(__APPLE__)
    if (const char* h = std::getenv("HOME")) p = fs::path(h) / "Library" / "Application Support" / "SensLab";
#else
    if (const char* x = std::getenv("XDG_DATA_HOME")) p = fs::path(x) / "senslab";
    else if (const char* h = std::getenv("HOME")) p = fs::path(h) / ".local" / "share" / "senslab";
#endif
    std::error_code ec;
    if (!p.empty() && (fs::create_directories(p, ec), fs::is_directory(p, ec))) dir = p.string();
    else dir = ".";
    return dir;
}
static std::string dataFile(const std::string& name) { return (std::filesystem::path(dataDir()) / name).string(); }
static const std::string CFG_FILE = dataFile("senslab.cfg");
static const std::string HIST_FILE = dataFile("senslab_history.csv");

static void loadSettings() {
    std::ifstream f(CFG_FILE); std::string line;
    while (std::getline(f, line)) {
        size_t p = line.find('='); if (p == std::string::npos) continue;
        std::string k = line.substr(0, p), v = line.substr(p + 1);
        double d = std::atof(v.c_str()); int i = (int)d;
        if (k == "sens" || k == "sensVal") S.sensG[0] = d; else if (k == "sensCS") S.sensG[1] = d; else if (k == "game") S.game = i;
        else if (k == "dpi") S.dpi = i; else if (k == "length") S.length = i;
        else if (k == "weighting") S.weighting = i; else if (k == "xhColor") S.xhColor = i; else if (k == "xhSize") S.xhSize = i;
        else if (k == "sound") S.sound = i; else if (k == "gfx") S.gfx = i; else if (k == "fps") S.fps = i; else if (k == "showFps") S.showFps = i;
    }
    for (int g = 0; g < 2; g++) if (!(S.sensG[g] > 0.001 && S.sensG[g] < 40)) S.sensG[g] = GAMES[g].defSens;
    S.game = std::clamp(S.game, 0, 1);
    S.dpi = std::clamp(S.dpi, 100, 32000); S.length = std::clamp(S.length, 0, 2); S.weighting = std::clamp(S.weighting, 0, 3);
    S.xhColor = std::clamp(S.xhColor, 0, 3); S.xhSize = std::clamp(S.xhSize, 0, 2); S.sound = std::clamp(S.sound, 0, 2);
    S.gfx = std::clamp(S.gfx, 0, 3); S.fps = std::clamp(S.fps, 0, 3); S.showFps = std::clamp(S.showFps, 0, 1);
}
static void saveSettings() {
    std::ofstream f(CFG_FILE);
    f << "game=" << S.game << "\nsensVal=" << S.sensG[0] << "\nsensCS=" << S.sensG[1] << "\ndpi=" << S.dpi << "\nlength=" << S.length << "\nweighting=" << S.weighting
      << "\nxhColor=" << S.xhColor << "\nxhSize=" << S.xhSize << "\nsound=" << S.sound << "\ngfx=" << S.gfx
      << "\nfps=" << S.fps << "\nshowFps=" << S.showFps << "\n";
}
static double cm360(double sens, int dpi, int game) { return 2.54 * 360.0 / (GAMES[game].yaw * sens * dpi); }

// ============================================================ graphics resources
struct GfxRes {
    Shader lit{}, bright{}, blur{}, comp{};
    int lType = -1, lTime = -1, lFlash = -1, lView = -1, lLP = -1, lLC = -1, bDir = -1;
    int cBloomTex = -1, cBloomStr = -1, cTime = -1, cFlash = -1, cRes = -1;
    RenderTexture2D scene{}, bA{}, bB{};
    int rw = 0, rh = 0, bw = 0, bh = 0; bool rtOk = false;
    Mesh sphere{}, cube{}, cyl{}; Material mat{};
};
static GfxRes G;

struct Box { Vector3 p, s; Color c; int type; };
static std::vector<Box> WORLD;
static std::vector<Vector4> MOTES;

static void initWorld() {
    auto add = [](Vector3 p, Vector3 s, Color c, int t) { WORLD.push_back({p, s, c, t}); };
    add({0, -0.1f, 0}, {64, 0.2f, 64}, {28, 40, 52, 255}, 0);                // floor
    add({0, 18.1f, 0}, {64, 0.2f, 64}, {16, 24, 32, 255}, 0);                // ceiling
    add({32, 9, 0}, {0.4f, 18, 64}, {30, 42, 54, 255}, 0);
    add({-32, 9, 0}, {0.4f, 18, 64}, {30, 42, 54, 255}, 0);
    add({0, 9, 32}, {64, 18, 0.4f}, {30, 42, 54, 255}, 0);
    add({0, 9, -32}, {64, 18, 0.4f}, {30, 42, 54, 255}, 0);
    add({0, 1.5f, 0}, {3.2f, 3, 3.2f}, {44, 58, 70, 255}, 1);                // your platform
    for (int s = -1; s <= 1; s += 2) {
        add({0, 3.02f, 1.6f * s}, {3.2f, 0.05f, 0.05f}, C_TEAL, 4);
        add({1.6f * s, 3.02f, 0}, {0.05f, 0.05f, 3.2f}, C_TEAL, 4);
    }
    add({0, 2.75f, ENEMY_Z}, {18, 0.5f, 2.4f}, {44, 58, 70, 255}, 1);       // catwalk the enemy strafes on
    add({0, 3.01f, ENEMY_Z - 1.2f}, {18, 0.04f, 0.06f}, C_RED, 4);
    add({0, 3.01f, ENEMY_Z + 1.2f}, {18, 0.04f, 0.06f}, C_RED, 4);
    for (float x : {-8.f, -3.f, 3.f, 8.f}) add({x, 1.25f, ENEMY_Z}, {0.4f, 2.5f, 0.4f}, {36, 48, 60, 255}, 1);
    const float boxes[][3] = {{-12, 9, 2.2f}, {12, 20, 1.6f}, {17, -3, 2}, {-16, -8, 1.8f}, {4, -17, 2.4f}, {-4, 22, 1.4f}, {-21, 13, 2}, {20, 8, 1.5f}};
    for (auto& b : boxes) {
        float h = b[2] * 1.6f;
        add({b[0], h / 2, b[1]}, {b[2] * 2, h, b[2] * 2}, {38, 52, 64, 255}, 1);
        add({b[0], h + 0.02f, b[1]}, {b[2] * 2 + 0.05f, 0.04f, 0.06f}, C_TEAL, 4);
    }
    const float pil[][2] = {{24, 24}, {-24, 24}, {24, -24}, {-24, -24}};
    for (int i = 0; i < 4; i++) add({pil[i][0], 9, pil[i][1]}, {0.35f, 18, 0.35f}, i % 2 ? C_RED : C_TEAL, 4);
    add({0, 12, 31.75f}, {40, 0.12f, 0.1f}, C_TEAL, 4);
    add({0, 12, -31.75f}, {40, 0.12f, 0.1f}, C_TEAL, 4);
    add({31.75f, 12, 0}, {0.1f, 0.12f, 40}, C_RED, 4);
    add({-31.75f, 12, 0}, {0.1f, 0.12f, 40}, C_RED, 4);
    for (int i = 0; i < 180; i++) MOTES.push_back({frand(-28, 28), frand(0.3f, 17), frand(-28, 28), frand(0, 6.28f)});
}

static void unloadTargets() {
    if (!G.rtOk) return;
    UnloadRenderTexture(G.scene); UnloadRenderTexture(G.bA); UnloadRenderTexture(G.bB); G.rtOk = false;
}
static void buildTargets() {
    int sw = GetScreenWidth(), sh = GetScreenHeight();
    if (sw <= 0 || sh <= 0) return;
    unloadTargets();
    float ss = GFX_SS[S.gfx];
    while (sw * ss * sh * ss > 16.6e6f && ss > 1.f) ss -= 0.25f;
    G.rw = std::max(1, (int)(sw * ss)); G.rh = std::max(1, (int)(sh * ss));
    G.bw = std::max(1, sw / 4); G.bh = std::max(1, sh / 4);
    G.scene = LoadRenderTexture(G.rw, G.rh);
    G.bA = LoadRenderTexture(G.bw, G.bh);
    G.bB = LoadRenderTexture(G.bw, G.bh);
    SetTextureFilter(G.scene.texture, TEXTURE_FILTER_BILINEAR);
    SetTextureFilter(G.bA.texture, TEXTURE_FILTER_BILINEAR);
    SetTextureFilter(G.bB.texture, TEXTURE_FILTER_BILINEAR);
    G.rtOk = true;
}
static void initGfx() {
    G.lit = LoadShaderFromMemory(LIT_VS, LIT_FS);
    G.lit.locs[SHADER_LOC_MATRIX_MODEL] = GetShaderLocation(G.lit, "matModel");
    G.lit.locs[SHADER_LOC_MATRIX_NORMAL] = GetShaderLocation(G.lit, "matNormal");
    G.lit.locs[SHADER_LOC_VECTOR_VIEW] = GetShaderLocation(G.lit, "viewPos");
    G.lType = GetShaderLocation(G.lit, "matType"); G.lTime = GetShaderLocation(G.lit, "time");
    G.lFlash = GetShaderLocation(G.lit, "flash"); G.lView = GetShaderLocation(G.lit, "viewPos");
    G.lLP = GetShaderLocation(G.lit, "lightPos[0]"); G.lLC = GetShaderLocation(G.lit, "lightCol[0]");
    float lp[12] = {-20, 12, 20, 20, 12, 20, 0, 13, -18, 0, 9, 9};
    float lc[12] = {0.28f, 0.92f, 0.85f, 1.1f, 0.3f, 0.36f, 0.18f, 0.6f, 0.55f, 0.75f, 0.73f, 0.7f};
    SetShaderValueV(G.lit, G.lLP, lp, SHADER_UNIFORM_VEC3, 4);
    SetShaderValueV(G.lit, G.lLC, lc, SHADER_UNIFORM_VEC3, 4);
    G.bright = LoadShaderFromMemory(nullptr, BRIGHT_FS);
    G.blur = LoadShaderFromMemory(nullptr, BLUR_FS); G.bDir = GetShaderLocation(G.blur, "dir");
    G.comp = LoadShaderFromMemory(nullptr, COMP_FS);
    G.cBloomTex = GetShaderLocation(G.comp, "bloomTex"); G.cBloomStr = GetShaderLocation(G.comp, "bloomStr");
    G.cTime = GetShaderLocation(G.comp, "time"); G.cFlash = GetShaderLocation(G.comp, "flash"); G.cRes = GetShaderLocation(G.comp, "res");
    G.sphere = GenMeshSphere(1, 28, 28); G.cube = GenMeshCube(1, 1, 1); G.cyl = GenMeshCylinder(1, 1, 20);
    G.mat = LoadMaterialDefault(); G.mat.shader = G.lit;
    buildTargets();
}

// ============================================================ font, text, sound
static Font FONT; static bool fontCustom = false;
static void loadFont() {
    std::vector<int> cps; for (int c = 32; c < 127; c++) cps.push_back(c);
    for (int c : {0xB0, 0xB7, 0xD7, 0xB1, 0x2013, 0x2014, 0x2019, 0x2022, 0xB2, 0x2191, 0x2193}) cps.push_back(c);
    const char* cands[] = {"font.ttf", "C:/Windows/Fonts/bahnschrift.ttf", "C:/Windows/Fonts/segoeuib.ttf", "C:/Windows/Fonts/arialbd.ttf",
                           "/System/Library/Fonts/Supplemental/Arial Bold.ttf", "/Library/Fonts/Arial Bold.ttf",
                           "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf", "/usr/share/fonts/TTF/DejaVuSans-Bold.ttf",
                           "/usr/share/fonts/dejavu-sans-fonts/DejaVuSans-Bold.ttf"};
    for (const char* c : cands) {
        if (!FileExists(c)) continue;
        FONT = LoadFontEx(c, 96, cps.data(), (int)cps.size());
        if (FONT.texture.id != 0) { GenTextureMipmaps(&FONT.texture); SetTextureFilter(FONT.texture, TEXTURE_FILTER_TRILINEAR); fontCustom = true; return; }
    }
    FONT = GetFontDefault();
}
static float U = 1.f;           // UI scale, 1.0 at 1080p
static Vector2 MP{0, 0};        // mouse position (menus)
static bool MCLICK = false;     // left click this frame, for menus (consumed by the first widget that takes it)
static bool captured = false;   // mouse captured for aiming
static bool QUIT = false;

static Vector2 measure(const std::string& s, float size) { return MeasureTextEx(FONT, s.c_str(), size, size * 0.01f); }
static void text(const std::string& s, float x, float y, float size, Color c, int align = 0) {
    if (align) { float w = measure(s, size).x; x -= align == 1 ? w / 2 : w; }
    DrawTextEx(FONT, s.c_str(), {std::round(x), std::round(y)}, size, size * 0.01f, c);
}
static void textSh(const std::string& s, float x, float y, float size, Color c, int align = 0) {
    text(s, x + 2, y + 2, size, {0, 0, 0, (unsigned char)(c.a * 0.7f)}, align); text(s, x, y, size, c, align);
}
static float wrapText(const std::string& s, float x, float y, float w, float size, Color c, float lh = 1.3f) {
    std::istringstream in(s); std::string word, line; float yy = y;
    while (in >> word) {
        std::string t = line.empty() ? word : line + " " + word;
        if (measure(t, size).x > w && !line.empty()) { text(line, x, yy, size, c); yy += size * lh; line = word; }
        else line = t;
    }
    if (!line.empty()) { text(line, x, yy, size, c); yy += size * lh; }
    return yy - y;
}

enum Sfx { SFX_HIT, SFX_MISS, SFX_START, SFX_DONE, SFX_CLICK, SFX_TICK, SFX_COUNT };
static Sound SFX[SFX_COUNT]; static bool audioOk = false;
static Sound makeTone(float f0, float f1, float dur, float vol, int wave) {
    const int sr = 44100; int n = (int)(dur * sr);
    static std::vector<std::vector<short>> store; store.emplace_back(n);
    std::vector<short>& d = store.back(); double ph = 0;
    for (int i = 0; i < n; i++) {
        double t = (double)i / sr, k = t / dur, f = f0 * std::pow(f1 / f0, k);
        ph += 2 * PI * f / sr;
        double s = wave == 0 ? std::sin(ph) : wave == 1 ? (2 / PI) * std::asin(std::sin(ph)) : (std::sin(ph) > 0 ? 0.6 : -0.6);
        if (wave == 3) s = (std::sin(ph) + 0.6 * ((RNG() % 2000) / 1000.0 - 1.0) * std::exp(-k * 20));
        double env = std::exp(-k * 5.0) * std::min(1.0, t * 500.0);
        d[i] = (short)clampf((float)(s * env * vol * 32767.0), -32767.f, 32767.f);
    }
    Wave w{}; w.frameCount = (unsigned)n; w.sampleRate = sr; w.sampleSize = 16; w.channels = 1; w.data = d.data();
    return LoadSoundFromWave(w);
}
static void initSounds() {
    InitAudioDevice(); audioOk = IsAudioDeviceReady(); if (!audioOk) return;
    SFX[SFX_HIT] = makeTone(1500, 2900, 0.07f, 0.45f, 3);
    SFX[SFX_MISS] = makeTone(230, 80, 0.13f, 0.5f, 0);
    SFX[SFX_START] = makeTone(520, 790, 0.14f, 0.25f, 2);
    SFX[SFX_DONE] = makeTone(660, 1320, 0.25f, 0.35f, 1);
    SFX[SFX_CLICK] = makeTone(900, 700, 0.03f, 0.25f, 1);
    SFX[SFX_TICK] = makeTone(880, 880, 0.08f, 0.3f, 1);
    SetMasterVolume(SND_VOL[S.sound]);
}
static void sfx(int s) { if (audioOk && S.sound > 0) PlaySound(SFX[s]); }

// ============================================================ camera & aiming
static float yawA = 0, pitchA = 0.05f;   // view angles, radians (yaw 0 looks down +z)
static double curSens = 0.4;
static int skipFrames = 0;
static Vector3 fwdOf(double y, double p) { return {(float)(std::sin(y) * std::cos(p)), (float)std::sin(p), (float)(std::cos(y) * std::cos(p))}; }
static Vector3 fwd() { return fwdOf(yawA, pitchA); }
static void rawMotion() {
#ifdef SENSLAB_HAVE_GLFW
    GLFWwindow* w = glfwGetCurrentContext();
    if (w && glfwRawMouseMotionSupported()) glfwSetInputMode(w, GLFW_RAW_MOUSE_MOTION, GLFW_TRUE);
#endif
}
static void capture() { DisableCursor(); rawMotion(); captured = true; skipFrames = 3; }
static void release() { EnableCursor(); captured = false; }
static void lookAt(Vector3 p) { Vector3 d = norm3(p - EYE); yawA = std::atan2(d.x, d.z); pitchA = std::asin(clampf(d.y, -1, 1)); }

// Project a world point to screen pixels using the same camera as the renderer.
static bool project(Vector3 p, Vector2& out) {
    float sw = (float)GetScreenWidth(), sh = (float)GetScreenHeight();
    Vector3 f = fwd(), r = norm3(cross3(f, {0, 1, 0})), u = cross3(r, f), v = p - EYE;
    float z = dot3(v, f); if (z < 0.05f) return false;
    float focal = (sh / 2) / std::tan(GM().vfov / 2 * DEG2RAD);
    out = {sw / 2 + dot3(v, r) / z * focal, sh / 2 - dot3(v, u) / z * focal};
    return true;
}
static bool rayHitsSphere(Vector3 o, Vector3 d, Vector3 c, float r) {
    Vector3 oc = c - o; float t = dot3(oc, d); if (t < 0) return false;
    Vector3 p = o + d * t; Vector3 q = c - p; return dot3(q, q) <= r * r;
}
static float segSegDist(Vector3 p1, Vector3 q1, Vector3 p2, Vector3 q2) {   // closest distance between two segments
    Vector3 d1 = q1 - p1, d2 = q2 - p2, r = p1 - p2;
    float a = dot3(d1, d1), e = dot3(d2, d2), f = dot3(d2, r), c = dot3(d1, r), b = dot3(d1, d2), den = a * e - b * b;
    float s = den > 1e-8f ? clampf((b * f - c * e) / den, 0, 1) : 0.f, t = (b * s + f) / e;
    if (t < 0) { t = 0; s = clampf(-c / a, 0, 1); } else if (t > 1) { t = 1; s = clampf((b - c) / a, 0, 1); }
    return len3((p1 + d1 * s) - (p2 + d2 * t));
}

// True if a target at p would sit inside, or be hidden behind, solid level geometry.
static bool blocked(Vector3 p, float r) {
    for (int i = 1; i <= 24; i++) {
        Vector3 q = EYE + (p - EYE) * (i / 24.f);
        float m = i == 24 ? r + 0.15f : 0.1f;
        for (const Box& b : WORLD) {
            if (b.type != 1) continue;
            if (std::fabs(q.x - b.p.x) < b.s.x / 2 + m && std::fabs(q.z - b.p.z) < b.s.z / 2 + m &&
                q.y < b.p.y + b.s.y / 2 + m && q.y > b.p.y - b.s.y / 2 - m) return true;
        }
    }
    return false;
}

// ============================================================ effects
struct Particle { Vector3 p, v; float life, max, size; Color c; };
struct Ring { Vector3 p; float life; };
struct FText { Vector3 p; std::string s; float life; };
static std::vector<Particle> PARTS; static std::vector<Ring> RINGS; static std::vector<FText> FTEXT;
static float hitMarker = 0, missFlash = 0;
static void burst(Vector3 at) {
    for (int i = 0; i < 46; i++) {
        float u = frand(-1, 1), th = frand(0, 6.283f), s = std::sqrt(1 - u * u), sp = frand(2, 9);
        PARTS.push_back({at, {s * std::cos(th) * sp, u * sp + 1.5f, s * std::sin(th) * sp}, 0, frand(0.35f, 0.8f), frand(0.03f, 0.09f),
                         frand(0, 1) < 0.7f ? Color{255, 90, 100, 255} : C_BONE});
    }
    RINGS.push_back({at, 0});
}
static void onHit(Vector3 at, const std::string& label) { burst(at); hitMarker = 0.15f; sfx(SFX_HIT); if (!label.empty()) FTEXT.push_back({at, label, 0}); }
static void onMiss() { missFlash = 0.14f; sfx(SFX_MISS); }

// ============================================================ targets & enemy
struct Orb { Vector3 p; float r; double born; float bob = 0, by = 0; };
static std::vector<Orb> ORBS;
struct Enemy { float x = 0, vx = 0, dir = 1, phase = 0, tFlip = 0, nextFlip = 1; int spd = 0; float flash = 0; bool moving = true; };
static Enemy EN;
static std::function<void()> onReversal;
static Vector3 enemyFeet() { return {EN.x, FEET_Y, ENEMY_Z}; }
static Vector3 enemyAim() { return {EN.x, FEET_Y + AIM_H, ENEMY_Z}; }
static void enemySetSpeed(int s) { EN.spd = s; EN.nextFlip = frand(GM().flipMin[s], GM().flipMax[s]); EN.tFlip = 0; }
static void enemyUpdate(float dt) {
    if (EN.moving) {
        EN.tFlip += dt;
        bool flip = EN.tFlip >= EN.nextFlip || (EN.x > LANE && EN.dir > 0) || (EN.x < -LANE && EN.dir < 0);
        if (flip) { EN.dir = -EN.dir; EN.tFlip = 0; EN.nextFlip = frand(GM().flipMin[EN.spd], GM().flipMax[EN.spd]); if (onReversal) onReversal(); }
        float want = EN.dir * GM().speeds[EN.spd], acc = GM().accel * dt;
        EN.vx += clampf(want - EN.vx, -acc, acc);
    } else EN.vx += (0 - EN.vx) * std::min(1.f, dt * 12.f);
    EN.x += EN.vx * dt; EN.phase += std::fabs(EN.vx) * dt * 2.4f;
}
static bool enemyHit(Vector3 o, Vector3 d, bool* head) {
    Vector3 f = enemyFeet();
    bool h = rayHitsSphere(o, d, f + Vector3{0, 1.72f, 0}, HEAD_R);
    if (head) *head = h;
    return h || segSegDist(o, o + d * 200.f, f + Vector3{0, 0.25f, 0}, f + Vector3{0, 1.5f, 0}) <= BODY_R;
}

// ============================================================ drawing the scene
static void drawMeshT(const Mesh& m, Vector3 pos, Vector3 sc, Color c, int type, float flash = 0) {
    G.mat.maps[MATERIAL_MAP_DIFFUSE].color = c;
    SetShaderValue(G.lit, G.lType, &type, SHADER_UNIFORM_INT);
    SetShaderValue(G.lit, G.lFlash, &flash, SHADER_UNIFORM_FLOAT);
    DrawMesh(m, G.mat, MatrixMultiply(MatrixScale(sc.x, sc.y, sc.z), MatrixTranslate(pos.x, pos.y, pos.z)));
}
static void drawEnemy(double t) {
    Vector3 f = enemyFeet(); float fl = EN.flash;
    Color body{58, 32, 40, 255}, dark{30, 22, 28, 255};
    drawMeshT(G.sphere, f + Vector3{0, 0.01f, 0}, {0.55f, 0.01f, 0.32f}, {4, 6, 8, 255}, 1);
    float st = std::sin(EN.phase) * 0.16f * std::min(1.f, std::fabs(EN.vx) / 3.f);
    for (int s = -1; s <= 1; s += 2) drawMeshT(G.cyl, f + Vector3{0.13f * s + st * s, 0, 0}, {0.1f, 0.9f, 0.1f}, dark, 3, fl);
    drawMeshT(G.cyl, f + Vector3{0, 0.85f, 0}, {0.28f, 0.68f, 0.24f}, body, 3, fl);
    drawMeshT(G.sphere, f + Vector3{0, 1.5f, 0}, {0.3f, 0.14f, 0.24f}, body, 3, fl);
    for (int s = -1; s <= 1; s += 2) drawMeshT(G.cyl, f + Vector3{0.36f * s, 0.95f, 0}, {0.07f, 0.55f, 0.07f}, dark, 3, fl);
    drawMeshT(G.cyl, f + Vector3{0, 1.52f, 0}, {0.07f, 0.1f, 0.07f}, dark, 3, fl);
    drawMeshT(G.sphere, f + Vector3{0, 1.72f, 0}, {HEAD_R, HEAD_R * 1.05f, HEAD_R}, {80, 40, 48, 255}, 3, fl);
    drawMeshT(G.cube, f + Vector3{0, 1.74f, -0.15f}, {0.2f, 0.045f, 0.03f}, C_TEAL, 4);
    (void)t;
}
static void drawCircleFacing(Vector3 c, float r, Color col) {
    Vector3 n = fwd(), ax = cross3({0, 0, 1}, n); float al = len3(ax), ang = std::acos(clampf(n.z, -1, 1)) * RAD2DEG;
    if (al < 1e-5f) ax = {0, 1, 0}, ang = 0; else ax = ax * (1.f / al);
    DrawCircle3D(c, r, ax, ang, col);
}
static void drawScene(double t, float dt, bool showEnemy) {
    Vector3 vp = EYE; SetShaderValue(G.lit, G.lView, &vp, SHADER_UNIFORM_VEC3);
    float tt = (float)t; SetShaderValue(G.lit, G.lTime, &tt, SHADER_UNIFORM_FLOAT);
    for (const Box& b : WORLD) drawMeshT(G.cube, b.p, b.s, b.c, b.type);
    if (showEnemy) drawEnemy(t);
    Vector3 f = fwd();
    for (Orb& o : ORBS) {
        float age = (float)(t - o.born); if (age < 0) continue;
        float e = 1 - std::pow(1 - std::min(1.f, age / 0.12f), 3.f);
        Vector3 p = o.p; if (o.bob != 0) p.y = o.by + std::sin((float)t * 1.4f + o.bob) * 0.35f;
        bool hov = rayHitsSphere(EYE, f, p, o.r);
        drawMeshT(G.sphere, p, {o.r * e, o.r * e, o.r * e}, C_RED, 2, hov ? 0.7f : 0.f);
        drawMeshT(G.sphere, {p.x, 0.02f, p.z}, {o.r * 1.1f * e, 0.01f, o.r * 1.1f * e}, {6, 8, 10, 255}, 1);
    }
    // additive: motes, particles, rings
    BeginBlendMode(BLEND_ADDITIVE);
    for (const Vector4& m : MOTES) DrawCube({m.x, m.y + std::sin((float)t * 0.4f + m.w) * 0.6f, m.z}, 0.035f, 0.035f, 0.035f, {90, 160, 160, 255});
    for (size_t i = 0; i < PARTS.size();) {
        Particle& p = PARTS[i]; p.life += dt;
        if (p.life > p.max) { PARTS[i] = PARTS.back(); PARTS.pop_back(); continue; }
        p.v.y -= 9.f * dt; p.p = p.p + p.v * dt;
        float a = 1 - p.life / p.max;
        DrawSphereEx(p.p, p.size * (0.4f + 0.6f * a), 3, 5, withA(p.c, a));
        i++;
    }
    for (size_t i = 0; i < RINGS.size();) {
        Ring& r = RINGS[i]; r.life += dt;
        if (r.life > 0.35f) { RINGS[i] = RINGS.back(); RINGS.pop_back(); continue; }
        float k = r.life / 0.35f; Color c = withA(C_RED, (1 - k) * 0.9f);
        for (int j = 0; j < 3; j++) drawCircleFacing(r.p, 0.5f + k * 1.8f + j * 0.03f, c);
        i++;
    }
    EndBlendMode();
}

static void renderSceneToTargets(double t, float dt, bool showEnemy) {
    Camera3D cam{};
    cam.position = EYE; cam.target = EYE + fwd(); cam.up = {0, 1, 0};
    cam.fovy = GM().vfov;
    cam.projection = CAMERA_PERSPECTIVE;
    BeginTextureMode(G.scene);
    ClearBackground({8, 13, 18, 255});
    BeginMode3D(cam); drawScene(t, dt, showEnemy); EndMode3D();
    EndTextureMode();
    if (!GFX_BLOOM[S.gfx]) return;
    Rectangle dst{0, 0, (float)G.bw, (float)G.bh}, srcB{0, 0, (float)G.bw, -(float)G.bh};
    BeginTextureMode(G.bA); ClearBackground(BLACK); BeginShaderMode(G.bright);
    DrawTexturePro(G.scene.texture, {0, 0, (float)G.rw, -(float)G.rh}, dst, {0, 0}, 0, WHITE);
    EndShaderMode(); EndTextureMode();
    for (int i = 0; i < 3; i++) {
        float sp = 1.f + i * 1.25f, dh[2] = {sp / G.bw, 0}, dv[2] = {0, sp / G.bh};
        BeginTextureMode(G.bB); ClearBackground(BLACK); BeginShaderMode(G.blur);
        SetShaderValue(G.blur, G.bDir, dh, SHADER_UNIFORM_VEC2); DrawTexturePro(G.bA.texture, srcB, dst, {0, 0}, 0, WHITE);
        EndShaderMode(); EndTextureMode();
        BeginTextureMode(G.bA); ClearBackground(BLACK); BeginShaderMode(G.blur);
        SetShaderValue(G.blur, G.bDir, dv, SHADER_UNIFORM_VEC2); DrawTexturePro(G.bB.texture, srcB, dst, {0, 0}, 0, WHITE);
        EndShaderMode(); EndTextureMode();
    }
}
static void compositeToScreen(double t) {
    float sw = (float)GetScreenWidth(), sh = (float)GetScreenHeight();
    BeginShaderMode(G.comp);
    float str = GFX_BLOOM[S.gfx] ? 1.15f : 0.f, tt = (float)std::fmod(t, 1000.0), fl = missFlash / 0.14f, res[2] = {sw, sh};
    SetShaderValue(G.comp, G.cBloomStr, &str, SHADER_UNIFORM_FLOAT);
    SetShaderValue(G.comp, G.cTime, &tt, SHADER_UNIFORM_FLOAT);
    SetShaderValue(G.comp, G.cFlash, &fl, SHADER_UNIFORM_FLOAT);
    SetShaderValue(G.comp, G.cRes, res, SHADER_UNIFORM_VEC2);
    SetShaderValueTexture(G.comp, G.cBloomTex, GFX_BLOOM[S.gfx] ? G.bA.texture : G.scene.texture);
    DrawTexturePro(G.scene.texture, {0, 0, (float)G.rw, -(float)G.rh}, {0, 0, sw, sh}, {0, 0}, 0, WHITE);
    EndShaderMode();
}
static void drawCrosshair() {
    int cx = GetScreenWidth() / 2, cy = GetScreenHeight() / 2;
    const int L[3] = {5, 7, 10}, Gp[3] = {3, 4, 5}; int l = L[S.xhSize], g = Gp[S.xhSize];
    Color c = XH_COLORS[S.xhColor], o{0, 0, 0, 200};
    auto bar = [&](int x, int y, int w, int h) { DrawRectangle(x - 1, y - 1, w + 2, h + 2, o); };
    bar(cx - g - l, cy - 1, l, 2); bar(cx + g, cy - 1, l, 2); bar(cx - 1, cy - g - l, 2, l); bar(cx - 1, cy + g, 2, l); bar(cx - 1, cy - 1, 2, 2);
    DrawRectangle(cx - g - l, cy - 1, l, 2, c); DrawRectangle(cx + g, cy - 1, l, 2, c);
    DrawRectangle(cx - 1, cy - g - l, 2, l, c); DrawRectangle(cx - 1, cy + g, 2, l, c); DrawRectangle(cx - 1, cy - 1, 2, 2, c);
    if (hitMarker > 0) {
        float a = hitMarker / 0.15f, d = 8 + (1 - a) * 6;
        for (int sx = -1; sx <= 1; sx += 2) for (int sy = -1; sy <= 1; sy += 2)
            DrawLineEx({cx + sx * d, cy + sy * d}, {cx + sx * (d + 7), cy + sy * (d + 7)}, 2.f, withA(WHITE, a));
    }
}
static void drawFloatTexts(float dt) {
    for (size_t i = 0; i < FTEXT.size();) {
        FText& f = FTEXT[i]; f.life += dt;
        if (f.life > 0.75f) { FTEXT[i] = FTEXT.back(); FTEXT.pop_back(); continue; }
        Vector2 s; if (project(f.p + Vector3{0, 0.9f + f.life * 0.9f, 0}, s)) textSh(f.s, s.x, s.y, 24 * U, withA(C_BONE, 1 - f.life / 0.75f), 1);
        i++;
    }
}

// ============================================================ UI widgets
static void tri2(Vector2 a, Vector2 b, Vector2 c, Color col) { DrawTriangle(a, b, c, col); DrawTriangle(a, c, b, col); }
static void cutRect(Rectangle r, float c, Color col) {
    DrawRectangleRec({r.x, r.y, r.width, r.height - c}, col);
    DrawRectangleRec({r.x, r.y + r.height - c, r.width - c, c}, col);
    tri2({r.x + r.width - c, r.y + r.height - c}, {r.x + r.width - c, r.y + r.height}, {r.x + r.width, r.y + r.height - c}, col);
}
static void cutOutline(Rectangle r, float c, float th, Color col) {
    DrawLineEx({r.x, r.y}, {r.x + r.width, r.y}, th, col); DrawLineEx({r.x, r.y}, {r.x, r.y + r.height}, th, col);
    DrawLineEx({r.x + r.width, r.y}, {r.x + r.width, r.y + r.height - c}, th, col);
    DrawLineEx({r.x, r.y + r.height}, {r.x + r.width - c, r.y + r.height}, th, col);
    DrawLineEx({r.x + r.width - c, r.y + r.height}, {r.x + r.width, r.y + r.height - c}, th, col);
}
static void panel(Rectangle r) { DrawRectangleRec(r, C_PANEL); DrawRectangleLinesEx(r, 1, {236, 232, 225, 38}); }
enum { B_PRI, B_SEC, B_GHOST };
static bool button(Rectangle r, const std::string& label, int style = B_SEC, bool selected = false, float fs = 0) {
    bool h = !captured && CheckCollisionPointRec(MP, r); float c = 10 * U;
    if (style == B_PRI) cutRect(r, c, h ? Color{255, 102, 114, 255} : C_RED);
    else if (style == B_SEC) {
        cutRect(r, c, selected ? Color{74, 30, 40, 255} : (h ? Color{54, 66, 78, 255} : Color{33, 44, 55, 255}));
        if (selected) cutOutline(r, c, 2, C_RED);
    }
    Color fg = style == B_PRI ? C_SLATE : style == B_GHOST ? (h ? C_BONE : C_DIM) : C_BONE;
    if (fs <= 0) fs = 25 * U;
    float lw = measure(label, fs).x; if (lw > r.width - 18 * U) fs *= (r.width - 18 * U) / lw;
    text(label, r.x + r.width / 2, r.y + (r.height - fs) / 2, fs, fg, 1);
    if (style == B_GHOST && h) DrawLineEx({r.x + r.width / 2 - measure(label, fs).x / 2, r.y + r.height / 2 + fs * 0.55f}, {r.x + r.width / 2 + measure(label, fs).x / 2, r.y + r.height / 2 + fs * 0.55f}, 1.5f, C_BONE);
    bool clicked = h && MCLICK;
    if (clicked) { MCLICK = false; sfx(SFX_CLICK); }
    return clicked;
}
static int segmented(Rectangle r, const char* const* opts, int n, int cur) {
    float gap = 8 * U, w = (r.width - gap * (n - 1)) / n;
    for (int i = 0; i < n; i++) if (button({r.x + i * (w + gap), r.y, w, r.height}, opts[i], B_SEC, i == cur, 21 * U)) cur = i;
    return cur;
}
struct NumField { std::string buf; bool focus = false, isInt = false; };
static NumField fSens, fDpi;
static bool numField(Rectangle r, NumField& f, const char* label) {   // returns true when an edit is committed
    text(label, r.x, r.y - 28 * U, 20 * U, C_DIM);
    bool h = CheckCollisionPointRec(MP, r), commit = false;
    if (MCLICK) { if (h) { f.focus = true; MCLICK = false; } else if (f.focus) { f.focus = false; commit = true; } }
    DrawRectangleRec(r, {5, 10, 15, 235}); DrawRectangleLinesEx(r, f.focus ? 2.f : 1.f, f.focus ? C_RED : Color{236, 232, 225, h ? (unsigned char)90 : (unsigned char)50});
    if (f.focus) {
        int ch;
        while ((ch = GetCharPressed()) > 0)
            if (((ch >= '0' && ch <= '9') || (ch == '.' && !f.isInt && f.buf.find('.') == std::string::npos)) && f.buf.size() < 8) f.buf.push_back((char)ch);
        if ((IsKeyPressed(KEY_BACKSPACE) || IsKeyPressedRepeat(KEY_BACKSPACE)) && !f.buf.empty()) f.buf.pop_back();
        if (IsKeyPressed(KEY_ENTER) || IsKeyPressed(KEY_KP_ENTER) || IsKeyPressed(KEY_TAB)) { f.focus = false; commit = true; }
    }
    float fs = 30 * U;
    std::string shown = f.buf + ((f.focus && std::fmod(GetTime(), 1.0) < 0.5) ? "|" : "");
    text(shown, r.x + 14 * U, r.y + (r.height - fs) / 2, fs, C_BONE);
    return commit;
}
static void syncFields() { fSens.buf = F("%.3f", SENS()); fDpi.buf = F("%d", S.dpi); fDpi.isInt = true; }
static void commitFields() {
    double v = std::atof(fSens.buf.c_str()); if (v > 0.001 && v < 40) SENS() = v;
    int d = std::atoi(fDpi.buf.c_str()); if (d >= 100 && d <= 32000) S.dpi = d;
    syncFields(); saveSettings();
}

// ============================================================ charts
struct Axes {
    Rectangle r; double x0, x1, y0, y1;
    float X(double x) const { return r.x + (float)((x - x0) / (x1 - x0)) * r.width; }
    float Y(double y) const { return r.y + r.height - (float)((y - y0) / (y1 - y0)) * r.height; }
};
static Axes axes(Rectangle box, double x0, double x1, double y0, double y1, double base, const char* yfmt) {
    float L = 62 * U, B = 36 * U, T = 30 * U, R = 14 * U;
    Axes a{{box.x + L, box.y + T, box.width - L - R, box.height - T - B}, x0, x1, y0, y1};
    for (int i = 0; i <= 4; i++) {
        double v = y0 + (y1 - y0) * i / 4; float y = a.Y(v);
        DrawLineEx({a.r.x, y}, {a.r.x + a.r.width, y}, 1, {236, 232, 225, 22});
        text(F(yfmt, v), a.r.x - 10 * U, y - 10 * U, 18 * U, C_DIM, 2);
    }
    int nt = a.r.width < 520 * U ? 3 : 5;
    for (int i = 0; i < nt; i++) {
        double x = x0 + (x1 - x0) * i / (nt - 1);
        text(F("%.3f", base * std::exp(x)), a.X(x), a.r.y + a.r.height + 10 * U, 18 * U, C_DIM, 1);
    }
    return a;
}
static void plotFn(const Axes& a, const std::function<double(double)>& f, Color c, float th) {
    Vector2 prev{};
    for (int i = 0; i <= 90; i++) {
        double x = a.x0 + (a.x1 - a.x0) * i / 90.0, y = std::clamp(f(x), a.y0, a.y1);
        Vector2 p{a.X(x), a.Y(y)}; if (i) DrawLineEx(prev, p, th, c); prev = p;
    }
}
static void vline(const Axes& a, double x, Color c, float th, bool dashed, const std::string& label, bool right) {
    float px = a.X(x), y0 = a.r.y - 4 * U, y1 = a.r.y + a.r.height;
    if (dashed) for (float y = y0; y < y1; y += 12 * U) DrawLineEx({px, y}, {px, std::min(y1, y + 6 * U)}, th, c);
    else DrawLineEx({px, y0}, {px, y1}, th, c);
    if (!label.empty()) text(label, px + (right ? 8 * U : -8 * U), a.r.y - 26 * U, 18 * U, c, right ? 0 : 2);
}
static void dot(const Axes& a, double x, double y, Color c) {
    Vector2 p{a.X(x), a.Y(std::clamp(y, a.y0, a.y1))};
    DrawCircleV(p, 7 * U, C_SLATE); DrawCircleV(p, 5.5f * U, c);
}
static void legend(float x, float y, std::vector<std::pair<std::string, Color>> items) {
    for (auto& it : items) {
        DrawRectangle((int)x, (int)(y + 8 * U), (int)(18 * U), (int)(4 * U), it.second);
        text(it.first, x + 26 * U, y, 18 * U, C_DIM); x += 26 * U + measure(it.first, 18 * U).x + 22 * U;
    }
}
struct Table { std::vector<std::string> head; std::vector<std::vector<std::string>> rows; int hi = -1; };
static float drawTable(float x, float y, float w, const Table& t, float fs) {
    size_t n = t.head.size(); std::vector<float> cw(n, 0);
    for (size_t i = 0; i < n; i++) cw[i] = measure(t.head[i], fs).x;
    for (auto& r : t.rows) for (size_t i = 0; i < n && i < r.size(); i++) cw[i] = std::max(cw[i], measure(r[i], fs).x);
    float total = 0; for (float c : cw) total += c;
    float gap = n > 1 ? std::max(12 * U, (w - total) / (n - 1)) : 0, rh = fs * 1.55f;
    float xx = x;
    for (size_t i = 0; i < n; i++) { text(t.head[i], i ? xx + cw[i] : xx, y, fs, C_DIM, i ? 2 : 0); xx += cw[i] + gap; }
    float yy = y + rh; DrawLineEx({x, yy - 6 * U}, {x + w, yy - 6 * U}, 1, {236, 232, 225, 40});
    for (size_t r = 0; r < t.rows.size(); r++) {
        Color c = (int)r == t.hi ? C_RED : C_BONE; xx = x;
        for (size_t i = 0; i < n && i < t.rows[r].size(); i++) { text(t.rows[r][i], i ? xx + cw[i] : xx, yy, fs, c, i ? 2 : 0); xx += cw[i] + gap; }
        yy += rh;
    }
    return yy - y;
}

// ============================================================ test state
enum class Scr { Menu, Settings, Ready, Flick, Track, Pause, Results, PFlick, PTrack, PDone };
static Scr scr = Scr::Menu, pausedFrom = Scr::Menu;
enum class Kind { Full, Flick, Track };
static const char* KIND_NAMES[3] = {"Full test", "Flick test", "Tracking test"};
struct Stage { double m; bool warm; int phase; };
struct TestRun {
    Kind kind = Kind::Full; std::vector<Stage> plan; int stage = 0, part = 0, nFlick = 15, totalStages = 0;
    float trackSec = 15; bool refine = true, refined = false; double base = 0.4, wF = 0.6; int game = 0;
    std::vector<sl::FlickRound> F; std::vector<sl::TrackRound> T;
};
static TestRun TEST;
static bool hasFlickPart() { return TEST.kind != Kind::Track; }
static bool hasTrackPart() { return TEST.kind != Kind::Flick; }

struct FlickAttempt {
    double born = 0, y0 = 0, p0 = 0, ty = 0, tp = 0, dx = 0, dy = 0, dl = 1, rA = 0;
    bool mv = false, hasStop = false; double pk = 0, stop = 0, mx = 0, react = -1, ms = 0, ly = 0, lp = 0, spE = 0; int clicks = 0;
};
static FlickAttempt FA; static sl::FlickRound curF; static int flickLeft = 0, flickTotal = 0;

struct TrackRun {
    sl::TrackRound round; std::vector<int> order; size_t seg = 0; float segDur = 2.5f, segT = 0, countdown = 0;
    sl::TrackSeg cur; double prevYaw = 0, prevTYaw = 0; float relE = 0, sinceRev = 10; bool measuring = false;
    float liveOn = 0, liveT = 0; int lastTick = -1;
};
static TrackRun TR;

// practice
struct Practice { int game = 0; double end = 0, last = 0, pausedAt = 0; int hits = 0, clicks = 0, score = 0; std::vector<double> ttk; float tOn = 0, tHead = 0, tAll = 0, err = 0; float spdT = 0; bool tracking = false; double sens = 0.4; };
static Practice PR;

// ready screen
static std::string readyTitle, readyNext; static std::vector<std::string> readyLines;

// results
static sl::Report REP; static bool haveRep = false; static int resTab = 0; static std::string resMsg; static Kind repKind = Kind::Full; static int repGame = 0;
struct HistRow { std::string date, kind, game = "Valorant"; double base = 0, rec = 0, lo = 0, hi = 0; int dpi = 0, conf = 0; };
static std::vector<HistRow> HIST;
static void loadHistory() {
    HIST.clear(); std::ifstream f(HIST_FILE); std::string line;
    while (std::getline(f, line)) {
        if (line.empty() || line[0] == 'd') continue;
        std::vector<std::string> c; std::stringstream ss(line); std::string cell;
        while (std::getline(ss, cell, ',')) c.push_back(cell);
        if (c.size() < 8) continue;
        HistRow h; h.date = c[0]; h.kind = c[1]; h.base = std::atof(c[2].c_str()); h.dpi = std::atoi(c[3].c_str());
        h.rec = std::atof(c[4].c_str()); h.lo = std::atof(c[5].c_str()); h.hi = std::atof(c[6].c_str()); h.conf = std::atoi(c[7].c_str());
        if (c.size() > 10 && !c[10].empty()) h.game = c[10];
        HIST.push_back(h);
    }
}
static std::string nowStr(const char* f) { char b[64]; time_t t = time(nullptr); strftime(b, sizeof b, f, localtime(&t)); return b; }

// ------------------------------------------------------------ flick round
static void spawnFlick(double now) {
    float sw = (float)GetScreenWidth(), sh = (float)GetScreenHeight();
    double bty = yawA + 0.3, btp = clampf(pitchA, -14 * DEG2RAD, 18 * DEG2RAD); bool found = false;
    for (int k = 0; k < 80 && !found; k++) {
        double d = frand(10, 44) * DEG2RAD, th = frand(0, 6.2832f), tp = pitchA + d * std::sin(th);
        if (tp < -16 * DEG2RAD || tp > 22 * DEG2RAD) continue;
        double ty = yawA - d * std::cos(th) / std::cos((pitchA + tp) / 2);
        Vector2 s; Vector3 p = EYE + fwdOf(ty, tp) * FLICK_DIST;
        if (blocked(p, ORB_R)) continue;
        bty = ty; btp = tp;
        if (project(p, s) && s.x > sw * 0.07f && s.x < sw * 0.93f && s.y > sh * 0.1f && s.y < sh * 0.9f) found = true;
    }
    ORBS.clear(); ORBS.push_back({EYE + fwdOf(bty, btp) * FLICK_DIST, ORB_R, now});
    FA = FlickAttempt{}; FA.born = now; FA.y0 = yawA; FA.p0 = pitchA; FA.ty = bty; FA.tp = btp;
    double c = std::cos((pitchA + btp) / 2); FA.dx = wrapA(bty - yawA) * c; FA.dy = btp - pitchA;
    FA.dl = std::max(1e-4, std::hypot(FA.dx, FA.dy)); FA.rA = std::asin(ORB_R / FLICK_DIST); FA.ly = yawA; FA.lp = pitchA;
}
static void recordFlick(double tm) {
    sl::FlickRec e; e.distDeg = FA.dl * RAD2DEG; e.radDeg = FA.rA * RAD2DEG; e.timeMs = tm; e.clicks = FA.clicks;
    e.landing = FA.hasStop ? FA.stop / FA.dl : (tm > 0 ? std::min(FA.mx / FA.dl, 1.2) : -1);
    e.over = FA.mx > FA.dl + FA.rA; e.reactMs = FA.react;
    curF.recs.push_back(e);
}
static void advanceTest();
static void nextFlick(double now) {
    flickLeft--;
    if (flickLeft <= 0) { ORBS.clear(); sl::summarize(curF); TEST.F.push_back(curF); advanceTest(); }
    else spawnFlick(now);
}
static void updateFlick(float dt, double now, bool click) {
    double dyaw = wrapA(yawA - FA.ly), dp = pitchA - FA.lp; FA.ly = yawA; FA.lp = pitchA;
    double sp = dt > 0 ? std::hypot(dyaw * std::cos(pitchA), dp) / dt * RAD2DEG : 0;
    FA.spE += (sp - FA.spE) * (1 - std::exp(-dt / 0.012));
    double c = std::cos((FA.p0 + FA.tp) / 2), pr = (wrapA(yawA - FA.y0) * c * FA.dx + (pitchA - FA.p0) * FA.dy) / FA.dl;
    if (!FA.mv && FA.spE > 40) { FA.mv = true; FA.react = (now - FA.born) * 1000; FA.ms = now; }
    if (FA.mv) {
        FA.pk = std::max(FA.pk, FA.spE);
        if (!FA.hasStop && now - FA.ms > 0.045 && FA.pk > 80 && FA.spE < std::max(30.0, FA.pk * 0.18)) { FA.hasStop = true; FA.stop = pr; }
        FA.mx = std::max(FA.mx, pr);
    }
    if (click && !ORBS.empty()) {
        FA.clicks++;
        if (rayHitsSphere(EYE, fwd(), ORBS[0].p, ORBS[0].r * 1.04f)) {
            double tm = (now - FA.born) * 1000; recordFlick(tm); onHit(ORBS[0].p, F("%.0f ms", tm)); nextFlick(now); return;
        }
        onMiss();
    }
    if (now - FA.born > FLICK_TIMEOUT) { recordFlick(-1); FTEXT.push_back({ORBS[0].p, "too slow", 0}); nextFlick(now); }
}

// ------------------------------------------------------------ tracking round
static void beginTrackMeasure() {
    TR.measuring = true; EN.moving = true; TR.prevYaw = yawA;
    Vector3 a = enemyAim(); TR.prevTYaw = std::atan2(a.x - EYE.x, a.z - EYE.z); TR.relE = 0; TR.sinceRev = 10;
}
static void trackAccumulate(float dt, sl::TrackSeg& s) {
    Vector3 a = enemyAim(), toA = a - EYE; float d = len3(toA); Vector3 f = fwd();
    float err = std::acos(clampf(dot3(f, toA * (1.f / d)), -1, 1)), rad = std::atan(BODY_R / d);
    float k = std::exp(-0.5f * (err / rad) * (err / rad));
    bool head = false, on = enemyHit(EYE, f, &head);
    double tYaw = std::atan2(toA.x, toA.z), errYaw = wrapA(tYaw - yawA) * std::cos(pitchA);
    if (std::fabs(EN.vx) > 0.6f * GM().speeds[EN.spd]) { s.lagInt += errYaw * (EN.vx > 0 ? 1 : -1) / rad * dt; s.lagT += dt; }
    if (dt > 0) {
        double camR = wrapA(yawA - TR.prevYaw) / dt, tR = wrapA(tYaw - TR.prevTYaw) / dt, rel = (camR - tR) * std::cos(pitchA) * RAD2DEG;
        TR.relE += (float)((rel - TR.relE) * (1 - std::exp(-dt / 0.03)));
        s.jitInt += TR.relE * TR.relE * dt;
    }
    TR.prevYaw = yawA; TR.prevTYaw = tYaw;
    TR.sinceRev += dt; if (TR.sinceRev < 0.6f && !on) s.offRev += dt;
    s.t += dt; if (on) s.tOn += dt; if (head) s.tHead += dt; s.kInt += k * dt; s.errInt += err * RAD2DEG * dt;
    TR.liveT += dt; if (on) TR.liveOn += dt;
    EN.flash += ((on ? 1.f : 0.f) - EN.flash) * std::min(1.f, dt * 18.f);
}
static void startTrackRound(const Stage& st) {
    TR = TrackRun{}; TR.round.mult = st.m; TR.round.sens = TEST.base * st.m; TR.round.warm = st.warm; TR.round.phase = st.phase;
    if (st.warm) { TR.order = {0, 1, 2}; TR.segDur = 2.0f; }
    else { TR.order = {0, 0, 1, 1, 2, 2}; std::shuffle(TR.order.begin(), TR.order.end(), RNG); TR.segDur = TEST.trackSec / 6.f; }
    EN = Enemy{}; EN.x = frand(-2, 2); EN.moving = false; enemySetSpeed(TR.order[0]); TR.cur.speed = TR.order[0];
    lookAt(enemyAim()); TR.countdown = 1.5f; TR.lastTick = -1;
    onReversal = [] { if (TR.measuring) { TR.cur.revs++; TR.sinceRev = 0; } };
}
static void updateTrack(float dt) {
    enemyUpdate(dt);
    if (TR.countdown > 0) {
        int sec = (int)std::ceil(TR.countdown); if (sec != TR.lastTick) { TR.lastTick = sec; sfx(SFX_TICK); }
        TR.countdown -= dt; if (TR.countdown <= 0) { beginTrackMeasure(); sfx(SFX_START); }
        EN.flash += ((enemyHit(EYE, fwd(), nullptr) ? 1.f : 0.f) - EN.flash) * std::min(1.f, dt * 18.f);
        return;
    }
    trackAccumulate(dt, TR.cur); TR.segT += dt;
    if (TR.segT >= TR.segDur) {
        TR.round.segs.push_back(TR.cur); TR.seg++;
        if (TR.seg >= TR.order.size()) { sl::summarize(TR.round); TEST.T.push_back(TR.round); EN.moving = false; advanceTest(); return; }
        TR.cur = sl::TrackSeg{}; TR.cur.speed = TR.order[TR.seg]; enemySetSpeed(TR.order[TR.seg]); TR.segT = 0;
    }
}

// ------------------------------------------------------------ test flow
static void startCurrentRound() {
    const Stage& st = TEST.plan[TEST.stage];
    curSens = TEST.base * st.m;
    if (TEST.part == 0) {
        curF = sl::FlickRound{}; curF.mult = st.m; curF.sens = curSens; curF.warm = st.warm; curF.phase = st.phase;
        flickTotal = flickLeft = st.warm ? 8 : TEST.nFlick;
        scr = Scr::Flick; spawnFlick(GetTime());
    } else { scr = Scr::Track; ORBS.clear(); startTrackRound(st); }
    sfx(SFX_START);
}
static std::string stageLabel(int s) { return TEST.plan[s].warm ? std::string("Warm-up") : F("Stage %d of %d", s, TEST.totalStages - 1); }
static std::string roundSummary(bool flick) {
    if (flick && !TEST.F.empty()) { auto& r = TEST.F.back(); return F("Flick: score %.2f, %.0f%% accuracy, %.0f ms median hit", r.score, r.acc * 100, r.medianMs); }
    if (!flick && !TEST.T.empty()) { auto& r = TEST.T.back(); return F("Tracking: score %.0f, on target %.0f%%, head %.0f%%", r.score, r.onPct, r.headPct); }
    return "";
}
static void goReady(const std::string& title, std::vector<std::string> lines) {
    readyTitle = title; readyLines = std::move(lines);
    const Stage& st = TEST.plan[TEST.stage];
    readyNext = "Next: " + stageLabel(TEST.stage) + (TEST.part == 0 ? " - flick" : " - tracking") + (st.warm ? " at your current sens" : " at a hidden sens");
    scr = Scr::Ready;
}
static void finishTest();
static void advanceTest() {
    bool wasFlick = TEST.part == 0; bool wasWarm = TEST.plan[TEST.stage].warm;
    if (TEST.part == 0 && hasTrackPart()) TEST.part = 1;
    else { TEST.stage++; TEST.part = hasFlickPart() ? 0 : 1; }
    bool refineNow = false;
    if (TEST.stage == (int)TEST.plan.size() && TEST.refine && !TEST.refined) {
        TEST.refined = true; refineNow = true;
        sl::Report pre = sl::analyze(TEST.F, TEST.T, TEST.base, TEST.wF, false);
        double m = sl::clampd(pre.mult, 0.45, 2.2);
        std::vector<double> ms = {m / 1.15, m, m * 1.15}; std::shuffle(ms.begin(), ms.end(), RNG);
        for (double x : ms) TEST.plan.push_back({x, false, 2});
    }
    if (TEST.stage >= (int)TEST.plan.size()) { finishTest(); return; }
    std::vector<std::string> L; L.push_back(roundSummary(wasFlick));
    if (wasWarm && !TEST.plan[TEST.stage].warm) L.push_back("From now on every round uses a hidden sensitivity. Keep your grip, posture and mousepad position the same.");
    if (refineNow) L.push_back("Sweep done. Three refine stages now test close to your best region.");
    if (!wasWarm && TEST.part == 1 && hasTrackPart() && hasFlickPart()) L.push_back("Same hidden sens, now tracking: keep the crosshair on the enemy's chest as it strafes.");
    sfx(SFX_DONE);
    goReady(wasWarm ? "Warm-up done" : "Round complete", L);
}
static void startTest(Kind k) {
    commitFields();
    TEST = TestRun{}; TEST.kind = k; TEST.base = SENS(); TEST.game = S.game; ACT = S.game; TEST.wF = W_FLICK[S.weighting];
    const LenOpt& L = LENS[S.length]; TEST.nFlick = L.flicks; TEST.trackSec = L.trackSec; TEST.refine = L.refine;
    TEST.plan.push_back({1.0, true, 0});
    std::vector<double> ms = {0.6, 0.77, 1.0, 1.3, 1.67}; std::shuffle(ms.begin(), ms.end(), RNG);
    for (double m : ms) TEST.plan.push_back({m, false, 1});
    TEST.totalStages = (int)TEST.plan.size() + (TEST.refine ? 3 : 0);
    TEST.part = hasFlickPart() ? 0 : 1;
    yawA = 0; pitchA = 0; ORBS.clear(); capture();
    std::vector<std::string> L2;
    L2.push_back(k == Kind::Track ? "6 seconds of tracking at your current sens to get loose." :
                 k == Kind::Flick ? "8 targets at your current sens to get loose." : "8 flick targets, then 6 seconds of tracking, at your current sens.");
    L2.push_back("Flicks: hit each red orb as fast as you can. Tracking: hold the crosshair on the strafing enemy's chest.");
    goReady("Warm-up", L2);
}
static void finishTest() {
    release(); ORBS.clear(); EN.moving = true;
    REP = sl::analyze(TEST.F, TEST.T, TEST.base, TEST.wF, true, (unsigned)time(nullptr));
    haveRep = true; repKind = TEST.kind; repGame = TEST.game; resTab = 0; resMsg.clear(); sfx(SFX_DONE);
    bool exists = FileExists(HIST_FILE.c_str());
    std::ofstream h(HIST_FILE, std::ios::app);
    if (!exists) h << "date,kind,base,dpi,recommended,range_lo,range_hi,confidence,flick_best,track_best,game\n";
    h << nowStr("%Y-%m-%d %H:%M") << "," << KIND_NAMES[(int)TEST.kind] << "," << F("%.3f", TEST.base) << "," << S.dpi << ","
      << F("%.3f", REP.sens) << "," << F("%.3f", REP.ciLo) << "," << F("%.3f", REP.ciHi) << "," << (int)std::lround(REP.conf * 100) << ","
      << (REP.hasFlick ? F("%.3f", TEST.base * std::exp(REP.flick.xOpt)) : std::string("")) << ","
      << (REP.hasTrack ? F("%.3f", TEST.base * std::exp(REP.track.xOpt)) : std::string("")) << "," << GAMES[TEST.game].name << "\n";
    h.close(); loadHistory();
    scr = Scr::Results;
}

// ------------------------------------------------------------ practice
static Orb gridOrb(double now) {
    for (int k = 0; k < 40; k++) {
        float yw = frand(-25, 25) * DEG2RAD, pt = frand(-2, 15) * DEG2RAD; Vector3 p = EYE + fwdOf(yw, pt) * FLICK_DIST; bool ok = !blocked(p, ORB_R);
        for (auto& o : ORBS) if (len3(o.p - p) < 1.8f) ok = false;
        if (ok) return {p, ORB_R, now};
    }
    return {EYE + fwdOf(0, 0.12) * FLICK_DIST, ORB_R, now};
}
static void startPractice(bool tracking, double sens, int game) {
    PR = Practice{}; PR.tracking = tracking; PR.sens = sens; PR.game = game; ACT = game; curSens = sens;
    double now = GetTime(); PR.end = now + 60; PR.last = now;
    yawA = 0; pitchA = 0; ORBS.clear(); capture();
    if (tracking) { EN = Enemy{}; EN.moving = true; enemySetSpeed(1); onReversal = nullptr; lookAt(enemyAim()); scr = Scr::PTrack; }
    else { for (int i = 0; i < 3; i++) ORBS.push_back(gridOrb(now)); scr = Scr::PFlick; }
    sfx(SFX_START);
}
static void endPractice() { release(); ORBS.clear(); EN.moving = true; sfx(SFX_DONE); scr = Scr::PDone; }
static void updatePractice(float dt, double now, bool click) {
    if (now >= PR.end) { endPractice(); return; }
    if (PR.tracking) {
        PR.spdT += dt; if (PR.spdT > 4) { PR.spdT = 0; enemySetSpeed((int)(RNG() % 3)); }
        enemyUpdate(dt);
        Vector3 a = enemyAim(), toA = a - EYE; float d = len3(toA);
        bool head = false, on = enemyHit(EYE, fwd(), &head);
        PR.tAll += dt; if (on) PR.tOn += dt; if (head) PR.tHead += dt;
        PR.err += std::acos(clampf(dot3(fwd(), toA * (1.f / d)), -1, 1)) * RAD2DEG * dt;
        EN.flash += ((on ? 1.f : 0.f) - EN.flash) * std::min(1.f, dt * 18.f);
        return;
    }
    if (!click) return;
    PR.clicks++;
    for (size_t i = 0; i < ORBS.size(); i++) if (rayHitsSphere(EYE, fwd(), ORBS[i].p, ORBS[i].r * 1.04f)) {
        double t = (now - PR.last) * 1000; PR.last = now; PR.hits++; PR.ttk.push_back(t);
        int pts = (int)(100 + std::max(0.0, 800 - t) / 4); PR.score += pts;
        onHit(ORBS[i].p, F("+%d", pts)); ORBS.erase(ORBS.begin() + i); ORBS.push_back(gridOrb(now)); return;
    }
    onMiss();
}

// ------------------------------------------------------------ pause
static void pauseGame() {
    pausedFrom = scr; release();
    if (scr == Scr::PFlick || scr == Scr::PTrack) PR.pausedAt = GetTime();
    scr = Scr::Pause;
}
static void resumeGame() {
    capture(); double now = GetTime();
    if (pausedFrom == Scr::Flick) { scr = Scr::Flick; spawnFlick(now); }
    else if (pausedFrom == Scr::Track) {   // discard the interrupted segment, re-run it after a short countdown
        TR.cur = sl::TrackSeg{}; TR.cur.speed = TR.order[TR.seg]; TR.segT = 0; TR.measuring = false; EN.moving = false;
        lookAt(enemyAim()); TR.countdown = 1.0f; TR.lastTick = -1; scr = Scr::Track;
    } else if (pausedFrom == Scr::PFlick || pausedFrom == Scr::PTrack) { PR.end += now - PR.pausedAt; PR.last = now; scr = pausedFrom; }
    else scr = Scr::Ready;
}
static void restartRound() {
    capture();
    if (pausedFrom == Scr::PFlick || pausedFrom == Scr::PTrack) { startPractice(pausedFrom == Scr::PTrack, PR.sens, PR.game); return; }
    if (pausedFrom == Scr::Flick || pausedFrom == Scr::Track) startCurrentRound(); else scr = Scr::Ready;
}

// ============================================================ screens
static void drawMenu() {
    float sh = (float)GetScreenHeight();
    float w = 620 * U, h = std::min(sh - 40 * U, 960 * U), x = 64 * U, y = (sh - h) / 2;
    panel({x, y, w, h});
    float px = x + 38 * U, pw = w - 76 * U, yy = y + 34 * U;
    text("Sens Lab", px, yy, 82 * U, C_BONE); yy += 92 * U;
    yy += wrapText("Blind flick and tracking tests at hidden sensitivities. The model fits a performance curve for each and picks the sens you aim best with.", px, yy, pw, 22 * U, C_DIM) + 18 * U;
    int ng = segmented({px, yy, pw, 52 * U}, GAME_NAMES, 2, S.game);
    if (ng != S.game) { commitFields(); S.game = ng; ACT = ng; syncFields(); saveSettings(); }
    yy += 52 * U + 46 * U;
    float fw = (pw - 20 * U) / 2;
    bool c1 = numField({px, yy, fw, 60 * U}, fSens, F("Your %s sens", GAMES[S.game].name).c_str());
    bool c2 = numField({px + fw + 20 * U, yy, fw, 60 * U}, fDpi, "Mouse DPI");
    if (c1 || c2) commitFields();
    yy += 72 * U;
    double s = std::atof(fSens.buf.c_str()); int d = std::atoi(fDpi.buf.c_str());
    if (s > 0 && d > 0) text(F("eDPI %.0f  \xC2\xB7  %.1f cm/360  \xC2\xB7  %s %.3f", s * d, cm360(s, d, S.game), GAMES[S.game].other, s * GAMES[S.game].toOther), px, yy, 21 * U, C_TEAL);
    yy += 44 * U;
    if (button({px, yy, pw, 66 * U}, F("Full test: flick + tracking  (%s)", LENS[S.length].desc), B_PRI, false, 26 * U)) startTest(Kind::Full);
    yy += 78 * U;
    float bw = (pw - 12 * U) / 2;
    if (button({px, yy, bw, 54 * U}, "Flick test only")) startTest(Kind::Flick);
    if (button({px + bw + 12 * U, yy, bw, 54 * U}, "Tracking test only")) startTest(Kind::Track);
    yy += 66 * U;
    if (button({px, yy, bw, 54 * U}, "Practice flicks")) { commitFields(); startPractice(false, SENS(), S.game); }
    if (button({px + bw + 12 * U, yy, bw, 54 * U}, "Practice tracking")) { commitFields(); startPractice(true, SENS(), S.game); }
    yy += 66 * U;
    if (button({px, yy, bw, 54 * U}, "Settings")) { commitFields(); scr = Scr::Settings; }
    if (button({px + bw + 12 * U, yy, bw, 54 * U}, "Quit")) QUIT = true;
    yy += 82 * U;
    if (haveRep && button({px, yy - 12 * U, pw, 44 * U}, F("View last results: %.3f", REP.sens), B_GHOST, false, 21 * U)) scr = Scr::Results;
    if (haveRep) yy += 40 * U;
    if (!HIST.empty()) {
        text("Recent results", px, yy, 20 * U, C_DIM); yy += 30 * U;
        for (int i = (int)HIST.size() - 1, n = 0; i >= 0 && n < 3; i--, n++) {
            auto& r = HIST[i];
            text(F("%s   %s %.3f  (from %.3f, %d DPI, %d%%)", r.date.c_str(), r.game.c_str(), r.rec, r.base, r.dpi, r.conf), px, yy, 19 * U, C_BONE); yy += 27 * U;
        }
    }
    text("Esc pauses  \xC2\xB7  F11 borderless fullscreen", px, y + h - 40 * U, 18 * U, C_DIM);
}
static void drawSettings() {
    float sw = (float)GetScreenWidth(), sh = (float)GetScreenHeight();
    float w = std::min(sw - 40 * U, 960 * U), h = std::min(sh - 40 * U, 900 * U), x = (sw - w) / 2, y = (sh - h) / 2;
    panel({x, y, w, h});
    float px = x + 40 * U, cx = x + 300 * U, cw = w - 340 * U, yy = y + 34 * U, rh = 50 * U, step = 84 * U;
    text("Settings", px, yy, 52 * U, C_BONE); yy += 82 * U;
    auto row = [&](const char* label, const char* note) {
        text(label, px, yy + 12 * U, 23 * U, C_BONE);
        if (note) text(note, cx, yy + rh + 6 * U, 17 * U, C_DIM);
    };
    int old;
    row("Test length", nullptr);
    S.length = segmented({cx, yy, cw, rh}, LEN_NAMES, 3, S.length); text(F("%d flicks + %.0f s tracking per stage%s", LENS[S.length].flicks, LENS[S.length].trackSec, LENS[S.length].refine ? ", plus 3 refine stages" : ""), cx, yy + rh + 6 * U, 17 * U, C_DIM);
    yy += step;
    row("Weighting", "How much flicking vs tracking counts in the final pick. Valorant and CS2 both reward flicks most.");
    S.weighting = segmented({cx, yy, cw, rh}, W_NAMES, 4, S.weighting); yy += step;
    row("Crosshair", nullptr);
    for (int i = 0; i < 4; i++) {
        Vector2 c{cx + 26 * U + i * 60 * U, yy + rh / 2}; bool h2 = CheckCollisionPointCircle(MP, c, 22 * U);
        if (i == S.xhColor) DrawRing(c, 20 * U, 23 * U, 0, 360, 40, C_BONE);
        DrawCircleV(c, 15 * U, XH_COLORS[i]); if (h2) DrawRing(c, 17 * U, 19 * U, 0, 360, 40, withA(C_BONE, 0.5f));
        if (h2 && MCLICK) { S.xhColor = i; MCLICK = false; sfx(SFX_CLICK); }
    }
    S.xhSize = segmented({cx + 270 * U, yy, cw - 270 * U, rh}, XHS_NAMES, 3, S.xhSize); yy += step * 0.8f;
    row("Sound", nullptr); old = S.sound; S.sound = segmented({cx, yy, cw, rh}, SND_NAMES, 3, S.sound);
    if (old != S.sound) SetMasterVolume(SND_VOL[S.sound]);
    yy += step * 0.8f;
    row("Graphics", "High and Ultra render at 1.5x / 2x resolution for clean edges. Medium and up add bloom.");
    old = S.gfx; S.gfx = segmented({cx, yy, cw, rh}, GFX_NAMES, 4, S.gfx); if (old != S.gfx) buildTargets(); yy += step;
    row("FPS cap", "Higher is smoother. Unlimited uses as much GPU as it can.");
    old = S.fps; S.fps = segmented({cx, yy, cw, rh}, FPS_NAMES, 4, S.fps); if (old != S.fps) SetTargetFPS(FPS_VAL[S.fps]); yy += step;
    row("Show FPS", nullptr); S.showFps = segmented({cx, yy, std::min(cw, 300 * U), rh}, ONOFF, 2, S.showFps);
    if (button({px, y + h - 84 * U, 220 * U, 54 * U}, "Back", B_PRI) || IsKeyPressed(KEY_ESCAPE)) { saveSettings(); scr = Scr::Menu; }
}
static void drawStageDots(float cx, float y) {
    int n = TEST.totalStages; float dw = 26 * U, gap = 6 * U, total = n * dw + (n - 1) * gap, x = cx - total / 2;
    for (int i = 0; i < n; i++) {
        Color c = i < TEST.stage ? C_TEAL : i == TEST.stage ? C_RED : Color{236, 232, 225, 45};
        DrawRectangleRec({x + i * (dw + gap), y, dw, 6 * U}, c);
    }
}
static void drawReady() {
    float sw = (float)GetScreenWidth(), sh = (float)GetScreenHeight(), w = std::min(sw - 40 * U, 760 * U), x = (sw - w) / 2;
    float h = 230 * U + readyLines.size() * 62 * U, y = (sh - h) / 2 - 60 * U;
    panel({x, y, w, h}); float yy = y + 30 * U;
    text(readyTitle, sw / 2, yy, 48 * U, C_BONE, 1); yy += 66 * U;
    for (auto& l : readyLines) {
        float lw = measure(l, 22 * U).x;
        if (lw < w - 80 * U) { text(l, sw / 2, yy, 22 * U, C_DIM, 1); yy += 34 * U; }
        else yy += wrapText(l, x + 40 * U, yy, w - 80 * U, 22 * U, C_DIM) + 4 * U;
    }
    yy += 12 * U; drawStageDots(sw / 2, yy); yy += 26 * U;
    text(readyNext, sw / 2, yy, 21 * U, C_BONE, 1); yy += 40 * U;
    float a = 0.55f + 0.45f * std::sin((float)GetTime() * 4.f);
    text("Click to start", sw / 2, yy, 30 * U, withA(C_RED, a), 1);
}
static void hudBar(const std::string& a, const std::string& b, const std::string& c, float prog) {
    float sw = (float)GetScreenWidth(), w = std::min(sw - 40 * U, 640 * U), x = (sw - w) / 2, y = 22 * U;
    textSh(a, x, y, 30 * U, C_BONE); textSh(b, sw / 2, y + 6 * U, 22 * U, C_DIM, 1); textSh(c, x + w, y + 6 * U, 22 * U, C_DIM, 2);
    DrawRectangleRec({x, y + 44 * U, w, 5 * U}, {236, 232, 225, 40});
    DrawRectangleRec({x, y + 44 * U, w * clampf(prog, 0, 1), 5 * U}, C_RED);
}
static void drawHud(double now) {
    float sw = (float)GetScreenWidth(), sh = (float)GetScreenHeight();
    if (scr == Scr::Flick || (scr == Scr::Pause && pausedFrom == Scr::Flick)) {
        const Stage& st = TEST.plan[TEST.stage];
        hudBar(stageLabel(TEST.stage) + "  \xC2\xB7  Flick", F("%d target%s left", flickLeft, flickLeft == 1 ? "" : "s"), st.warm ? F("Sens %.3f", curSens) : "Sens hidden", 1.f - (float)flickLeft / flickTotal);
    } else if (scr == Scr::Track || (scr == Scr::Pause && pausedFrom == Scr::Track)) {
        const Stage& st = TEST.plan[TEST.stage];
        float prog = (TR.seg * TR.segDur + TR.segT) / (TR.order.size() * TR.segDur);
        hudBar(stageLabel(TEST.stage) + "  \xC2\xB7  Tracking", F("%s strafe  \xC2\xB7  %.1f m/s", SPEED_NAMES[EN.spd], GM().speeds[EN.spd]),
               st.warm ? F("Sens %.3f", curSens) : "Sens hidden", prog);
        if (TR.liveT > 0.3f) textSh(F("On target %.0f%%", 100 * TR.liveOn / TR.liveT), sw / 2, sh / 2 + 60 * U, 24 * U, withA(C_BONE, 0.85f), 1);
        if (TR.countdown > 0) {
            textSh(F("%d", (int)std::ceil(TR.countdown)), sw / 2, sh / 2 - 150 * U, 96 * U, C_RED, 1);
            textSh("Lock onto the enemy's chest", sw / 2, sh / 2 - 46 * U, 24 * U, C_BONE, 1);
        }
    } else if (scr == Scr::PFlick || scr == Scr::PTrack) {
        float left = (float)std::max(0.0, PR.end - now);
        if (PR.tracking) hudBar("Practice  \xC2\xB7  Tracking", F("%s strafe  \xC2\xB7  on target %.0f%%", SPEED_NAMES[EN.spd], PR.tAll > 0 ? 100 * PR.tOn / PR.tAll : 0.f), F("%.1f s  \xC2\xB7  sens %.3f", left, PR.sens), 1 - left / 60.f);
        else hudBar(F("Score %d", PR.score), F("%d hits  \xC2\xB7  %.0f%% accuracy", PR.hits, PR.clicks ? 100.f * PR.hits / PR.clicks : 100.f), F("%.1f s  \xC2\xB7  sens %.3f", left, PR.sens), 1 - left / 60.f);
    }
}
static void drawPause() {
    float sw = (float)GetScreenWidth(), sh = (float)GetScreenHeight(), w = std::min(sw - 40 * U, 640 * U), h = 300 * U, x = (sw - w) / 2, y = (sh - h) / 2;
    panel({x, y, w, h});
    text("Paused", sw / 2, y + 30 * U, 52 * U, C_BONE, 1);
    wrapText("When you resume, the interrupted target or tracking segment is replaced with a fresh one, so the pause doesn't count.", x + 40 * U, y + 100 * U, w - 80 * U, 21 * U, C_DIM);
    float bw = (w - 80 * U - 24 * U) / 3, by = y + h - 86 * U;
    if (button({x + 40 * U, by, bw, 54 * U}, "Resume", B_PRI)) resumeGame();
    else if (button({x + 40 * U + bw + 12 * U, by, bw, 54 * U}, "Restart round")) restartRound();
    else if (button({x + 40 * U + 2 * (bw + 12 * U), by, bw, 54 * U}, "Quit to menu")) { scr = Scr::Menu; ORBS.clear(); EN.moving = true; }
}
static void drawPDone() {
    float sw = (float)GetScreenWidth(), sh = (float)GetScreenHeight(), w = std::min(sw - 40 * U, 640 * U), h = 400 * U, x = (sw - w) / 2, y = (sh - h) / 2;
    panel({x, y, w, h});
    text(PR.tracking ? "Tracking practice done" : "Flick practice done", sw / 2, y + 30 * U, 44 * U, C_BONE, 1);
    text(F("60 seconds at %s sens %.3f", GAMES[PR.game].name, PR.sens), sw / 2, y + 86 * U, 21 * U, C_DIM, 1);
    std::vector<std::pair<std::string, std::string>> kv;
    if (PR.tracking) kv = {{"On target", F("%.0f%%", PR.tAll > 0 ? 100 * PR.tOn / PR.tAll : 0.f)}, {"On head", F("%.0f%%", PR.tAll > 0 ? 100 * PR.tHead / PR.tAll : 0.f)},
                           {"Avg error", F("%.2f\xC2\xB0", PR.tAll > 0 ? PR.err / PR.tAll : 0.f)}, {"Time", "60 s"}};
    else kv = {{"Score", F("%d", PR.score)}, {"Accuracy", F("%.0f%%", PR.clicks ? 100.f * PR.hits / PR.clicks : 0.f)},
               {"Targets hit", F("%d", PR.hits)}, {"Avg per kill", PR.ttk.empty() ? "-" : F("%.0f ms", sl::meanv(PR.ttk))}};
    float cw = (w - 80 * U - 12 * U) / 2;
    for (int i = 0; i < 4; i++) {
        Rectangle r{x + 40 * U + (i % 2) * (cw + 12 * U), y + 130 * U + (i / 2) * 84 * U, cw, 72 * U};
        DrawRectangleRec(r, {0, 0, 0, 80}); text(kv[i].first, r.x + 14 * U, r.y + 10 * U, 18 * U, C_DIM); text(kv[i].second, r.x + 14 * U, r.y + 32 * U, 32 * U, C_BONE);
    }
    float bw = (w - 80 * U - 12 * U) / 2, by = y + h - 82 * U;
    if (button({x + 40 * U, by, bw, 54 * U}, "Again", B_PRI)) startPractice(PR.tracking, PR.sens, PR.game);
    else if (button({x + 40 * U + bw + 12 * U, by, bw, 54 * U}, "Menu")) scr = Scr::Menu;
}

static std::string reportText() {
    const sl::Report& R = REP; std::ostringstream o;
    const GameDef& gd = GAMES[repGame];
    o << "Sens Lab report  " << nowStr("%Y-%m-%d %H:%M") << "\n" << gd.name << " " << KIND_NAMES[(int)repKind] << ", base sens " << F("%.3f", TEST.base) << " at " << S.dpi << " DPI\n\n";
    o << "Recommended " << gd.name << " sens: " << F("%.3f", R.sens) << "  (80% range " << F("%.3f", R.ciLo) << " - " << F("%.3f", R.ciHi) << ", confidence " << (int)std::lround(R.conf * 100) << "%)\n";
    o << "eDPI " << (int)std::lround(R.sens * S.dpi) << ", " << F("%.1f", cm360(R.sens, S.dpi, repGame)) << " cm/360, " << gd.other << " equivalent " << F("%.3f", R.sens * gd.toOther) << "\n";
    if (R.hasFlick) o << "Flick best: " << F("%.3f", TEST.base * std::exp(R.flick.xOpt)) << "\n";
    if (R.hasTrack) o << "Tracking best: " << F("%.3f", TEST.base * std::exp(R.track.xOpt)) << "\n";
    o << "\nInsights\n"; for (auto& s : R.insights) o << "- " << s << "\n";
    if (!TEST.F.empty()) {
        o << "\nFlick rounds (sens, score, throughput bits/s, accuracy, median ms, landing %, overshoot %, reaction ms)\n";
        for (auto& r : TEST.F) if (!r.warm) o << F("%.3f", r.sens) << "  " << F("%.2f", r.score) << "  " << F("%.2f", r.tp) << "  " << F("%.0f%%", r.acc * 100) << "  " << F("%.0f", r.medianMs) << "  " << (r.hasLand ? F("%.0f%%", r.landPct) : std::string("-")) << "  " << F("%.0f%%", r.overPct) << "  " << F("%.0f", r.reactMs) << "\n";
    }
    if (!TEST.T.empty()) {
        o << "\nTracking rounds (sens, score, on target %, head %, avg error deg, lag, ms lost per turn, correction noise deg/s, slow/med/fast)\n";
        for (auto& r : TEST.T) if (!r.warm) o << F("%.3f", r.sens) << "  " << F("%.0f", r.score) << "  " << F("%.0f%%", r.onPct) << "  " << F("%.0f%%", r.headPct) << "  " << F("%.2f", r.errDeg) << "  " << F("%+.2f", r.lag) << "  " << F("%.0f", r.lostMs) << "  " << F("%.0f", r.jitter) << "  " << F("%.0f/%.0f/%.0f", r.spScore[0], r.spScore[1], r.spScore[2]) << "\n";
    }
    return o.str();
}
static void drawResults() {
    float sw = (float)GetScreenWidth(), sh = (float)GetScreenHeight(), m = 28 * U;
    Rectangle P{m, m, sw - 2 * m, sh - 2 * m}; panel(P);
    const sl::Report& R = REP; double b = TEST.base; const GameDef& gd = GAMES[repGame];
    text("Your results", P.x + 32 * U, P.y + 24 * U, 44 * U, C_BONE);
    text(F("%s %s  \xC2\xB7  base %.3f at %d DPI  \xC2\xB7  weighting %s", gd.name, KIND_NAMES[(int)repKind], b, S.dpi, W_NAMES[S.weighting]), P.x + 32 * U, P.y + 76 * U, 19 * U, C_DIM);
    const char* tabs[3] = {"Overview", "Flick", "Tracking"};
    float tw = 170 * U; for (int i = 0; i < 3; i++) if (button({P.x + P.width - 32 * U - (3 - i) * (tw + 8 * U) + 8 * U, P.y + 28 * U, tw, 48 * U}, tabs[i], B_SEC, resTab == i, 22 * U)) resTab = i;
    Rectangle C{P.x + 32 * U, P.y + 120 * U, P.width - 64 * U, P.height - 120 * U - 96 * U};
    double x0 = R.lo, x1 = R.hi; if (x1 - x0 < 0.2) { x0 -= 0.1; x1 += 0.1; }

    if (resTab == 0) {
        float lw = std::min(C.width * 0.38f, 540 * U), yy = C.y;
        text(F("Best %s sens for you", gd.name), C.x, yy, 22 * U, C_DIM); yy += 26 * U;
        text(F("%.3f", R.sens), C.x - 4 * U, yy, 136 * U, C_RED); yy += 140 * U;
        int pct = (int)std::lround((R.sens / b - 1) * 100);
        text(F("80%% range %.3f - %.3f  \xC2\xB7  %s", R.ciLo, R.ciHi, std::abs(pct) < 3 ? "same as your current" : F("%+d%% vs your %.3f", pct, b).c_str()), C.x, yy, 21 * U, C_BONE); yy += 46 * U;
        std::vector<std::pair<std::string, std::string>> cards = {
            {"eDPI", F("%.0f", R.sens * S.dpi)}, {"cm/360", F("%.1f cm", cm360(R.sens, S.dpi, repGame))},
            {F("%s equivalent", gd.other), F("%.3f", R.sens * gd.toOther)}, {"Confidence", F("%.0f%%", R.conf * 100)},
            {"Flick best", R.hasFlick ? F("%.3f", b * std::exp(R.flick.xOpt)) : "-"}, {"Tracking best", R.hasTrack ? F("%.3f", b * std::exp(R.track.xOpt)) : "-"}};
        float cw = (lw - 12 * U) / 2, ch = 80 * U;
        for (size_t i = 0; i < cards.size(); i++) {
            Rectangle r{C.x + (i % 2) * (cw + 12 * U), yy + (i / 2) * (ch + 12 * U), cw, ch};
            DrawRectangleRec(r, {0, 0, 0, 80}); text(cards[i].first, r.x + 14 * U, r.y + 10 * U, 18 * U, C_DIM);
            text(cards[i].second, r.x + 14 * U, r.y + 34 * U, 34 * U, i == 3 ? C_TEAL : C_BONE);
            if (i == 3) { DrawRectangleRec({r.x + 14 * U, r.y + ch - 10 * U, cw - 28 * U, 4 * U}, {236, 232, 225, 40}); DrawRectangleRec({r.x + 14 * U, r.y + ch - 10 * U, (cw - 28 * U) * (float)R.conf, 4 * U}, C_TEAL); }
        }
        float rx = C.x + lw + 36 * U, rw = C.width - lw - 36 * U, chH = C.height * 0.5f;
        text("How each test scored by sensitivity (each scaled to its own best)", rx, C.y, 20 * U, C_BONE);
        legend(rx, C.y + 28 * U, {{"Flick", C_TEAL}, {"Tracking", C_BONE}, {"Combined", C_RED}});
        Axes a = axes({rx, C.y + 56 * U, rw, chH - 56 * U}, x0, x1, 0, 1.05, b, "%.1f");
        auto at = [&](const std::vector<double>& g) { return [&g, &R](double x) { if (R.gx.empty()) return 0.0; double t = (x - R.gx.front()) / (R.gx.back() - R.gx.front()) * (g.size() - 1); int i = std::clamp((int)t, 0, (int)g.size() - 2); double f = t - i; return g[i] * (1 - f) + g[i + 1] * f; }; };
        if (R.hasFlick) plotFn(a, at(R.gF), C_TEAL, 2.5f * U);
        if (R.hasTrack) plotFn(a, at(R.gT), C_BONE, 2.5f * U);
        if (R.hasFlick && R.hasTrack) plotFn(a, at(R.gJ), C_RED, 4.f * U);
        bool right = R.x >= 0;
        vline(a, 0, withA(C_BONE, 0.6f), 1.5f, true, "current", !right);
        vline(a, R.x, C_RED, 2.5f, false, F("best %.3f", R.sens), right);
        float iy = C.y + chH + 24 * U;
        text("What the model found", rx, iy, 22 * U, C_BONE); iy += 34 * U;
        for (auto& s : R.insights) {
            if (iy > C.y + C.height - 24 * U) break;
            DrawRectangle((int)rx, (int)(iy + 9 * U), (int)(6 * U), (int)(6 * U), C_RED);
            iy += wrapText(s, rx + 18 * U, iy, rw - 18 * U, 19 * U, C_BONE, 1.28f) + 6 * U;
        }
    } else if (resTab == 1) {
        if (!R.hasFlick) text("This run didn't include a flick test.", C.x, C.y, 24 * U, C_DIM);
        else {
            double ymax = 0; for (auto& r : TEST.F) if (!r.warm) ymax = std::max(ymax, r.score);
            float chH = C.height * 0.52f;
            text(F("Flick score by sensitivity  \xC2\xB7  peak %.3f  \xC2\xB7  fit R\xC2\xB2 %.2f  \xC2\xB7  %s", b * std::exp(R.flick.xOpt), R.flick.r2, R.flick.sharp > 0.12 ? "sens-sensitive" : "sens-tolerant"), C.x, C.y, 20 * U, C_BONE);
            legend(C.x, C.y + 28 * U, {{"Sweep round", C_TEAL}, {"Refine round", C_BONE}, {"Fitted curve", withA(C_RED, 0.8f)}});
            Axes a = axes({C.x, C.y + 56 * U, C.width, chH - 56 * U}, x0, x1, 0, ymax * 1.2 + 1e-6, b, "%.1f");
            plotFn(a, [&](double x) { return R.flick(x); }, withA(C_RED, 0.75f), 2.5f * U);
            vline(a, 0, withA(C_BONE, 0.6f), 1.5f, true, "current", R.flick.xOpt < 0);
            vline(a, R.flick.xOpt, C_RED, 2.5f, false, F("flick best %.3f", b * std::exp(R.flick.xOpt)), R.flick.xOpt >= 0);
            for (auto& r : TEST.F) if (!r.warm) dot(a, std::log(r.mult), r.score, r.phase == 2 ? C_BONE : C_TEAL);
            Table t; t.head = {"Sens", "Score", "Throughput", "Accuracy", "Median hit", "First flick lands", "Overshoot", "Reaction"};
            std::vector<const sl::FlickRound*> rs; for (auto& r : TEST.F) if (!r.warm) rs.push_back(&r);
            std::sort(rs.begin(), rs.end(), [](auto* a2, auto* b2) { return a2->mult < b2->mult; });
            double best = -1; for (size_t i = 0; i < rs.size(); i++) if (rs[i]->score > best) { best = rs[i]->score; t.hi = (int)i; }
            for (auto* r : rs) t.rows.push_back({F("%.3f", r->sens), F("%.2f", r->score), F("%.2f bit/s", r->tp), F("%.0f%%", r->acc * 100), F("%.0f ms", r->medianMs),
                                                 r->hasLand ? F("%.0f%%", r->landPct) : "-", F("%.0f%%", r->overPct), F("%.0f ms", r->reactMs)});
            drawTable(C.x, C.y + chH + 20 * U, C.width, t, 19 * U);
        }
    } else {
        if (!R.hasTrack) text("This run didn't include a tracking test.", C.x, C.y, 24 * U, C_DIM);
        else {
            double ymax = 0; for (auto& r : TEST.T) if (!r.warm) for (int s = 0; s < 3; s++) ymax = std::max({ymax, r.score, r.spScore[s]});
            float chH = C.height * 0.52f;
            text(F("Tracking score by sensitivity  \xC2\xB7  peak %.3f  \xC2\xB7  fit R\xC2\xB2 %.2f", b * std::exp(R.track.xOpt), R.track.r2), C.x, C.y, 20 * U, C_BONE);
            legend(C.x, C.y + 28 * U, {{"All speeds", C_BONE}, {"Slow", C_TEAL}, {"Medium", C_YEL}, {"Fast", C_RED}});
            Axes a = axes({C.x, C.y + 56 * U, C.width, chH - 56 * U}, x0, x1, 0, std::min(100.0, ymax * 1.15 + 1e-6), b, "%.0f");
            const Color sc[3] = {C_TEAL, C_YEL, C_RED};
            for (int s = 0; s < 3; s++) if (R.speed[s].valid) plotFn(a, [&R, s](double x) { return R.speed[s](x); }, withA(sc[s], 0.7f), 2.f * U);
            plotFn(a, [&](double x) { return R.track(x); }, C_BONE, 3.5f * U);
            vline(a, 0, withA(C_BONE, 0.6f), 1.5f, true, "current", R.track.xOpt < 0);
            vline(a, R.track.xOpt, C_RED, 2.5f, false, F("tracking best %.3f", b * std::exp(R.track.xOpt)), R.track.xOpt >= 0);
            for (auto& r : TEST.T) if (!r.warm) dot(a, std::log(r.mult), r.score, C_BONE);
            Table t; t.head = {"Sens", "Score", "On target", "Head", "Avg error", "Lag", "Lost per turn", "Noise", "Slow", "Medium", "Fast"};
            std::vector<const sl::TrackRound*> rs; for (auto& r : TEST.T) if (!r.warm) rs.push_back(&r);
            std::sort(rs.begin(), rs.end(), [](auto* a2, auto* b2) { return a2->mult < b2->mult; });
            double best = -1; for (size_t i = 0; i < rs.size(); i++) if (rs[i]->score > best) { best = rs[i]->score; t.hi = (int)i; }
            for (auto* r : rs) t.rows.push_back({F("%.3f", r->sens), F("%.0f", r->score), F("%.0f%%", r->onPct), F("%.0f%%", r->headPct), F("%.2f\xC2\xB0", r->errDeg),
                                                 F("%+.2f", r->lag), F("%.0f ms", r->lostMs), F("%.0f\xC2\xB0/s", r->jitter), F("%.0f", r->spScore[0]), F("%.0f", r->spScore[1]), F("%.0f", r->spScore[2])});
            float th = drawTable(C.x, C.y + chH + 20 * U, C.width, t, 19 * U);
            std::string sp; for (int s = 0; s < 3; s++) if (R.speed[s].valid) sp += F("%s%s best %.3f", sp.empty() ? "" : "   \xC2\xB7   ", SPEED_NAMES[s], b * std::exp(R.speed[s].xOpt));
            if (!sp.empty()) text("Per speed: " + sp, C.x, C.y + chH + 30 * U + th, 19 * U, C_DIM);
            text("Lag: + means the crosshair trails the strafe (in hitbox radii). Noise: jitter of your aim relative to the enemy.", C.x, C.y + chH + 60 * U + th, 17 * U, C_DIM);
        }
    }
    float by = P.y + P.height - 78 * U, bx = P.x + 32 * U, gap = 10 * U;
    float bw = (P.width - 64 * U - 5 * gap) / 6;
    if (button({bx, by, bw, 52 * U}, "Practice flicks", B_PRI, false, 21 * U)) startPractice(false, R.sens, repGame);
    else if (button({bx + (bw + gap), by, bw, 52 * U}, "Practice tracking", B_SEC, false, 21 * U)) startPractice(true, R.sens, repGame);
    else if (button({bx + 2 * (bw + gap), by, bw, 52 * U}, "Retest around it", B_SEC, false, 21 * U)) { S.game = repGame; SENS() = std::round(R.sens * 1000) / 1000; syncFields(); saveSettings(); startTest(repKind); }
    else if (button({bx + 3 * (bw + gap), by, bw, 52 * U}, "Copy summary", B_SEC, false, 21 * U)) {
        SetClipboardText(F("%s sens %.3f @ %d DPI (eDPI %.0f, %.1f cm/360, range %.3f-%.3f) - Sens Lab", gd.name, R.sens, S.dpi, R.sens * S.dpi, cm360(R.sens, S.dpi, repGame), R.ciLo, R.ciHi).c_str());
        resMsg = "Copied to clipboard.";
    } else if (button({bx + 4 * (bw + gap), by, bw, 52 * U}, "Save report", B_SEC, false, 21 * U)) {
        std::string fn = dataFile("senslab_report_" + nowStr("%Y-%m-%d_%H%M") + ".txt"); std::ofstream o(fn); o << reportText();
        resMsg = o.good() ? "Saved " + fn : "Couldn't write the report file.";
    } else if (button({bx + 5 * (bw + gap), by, bw, 52 * U}, "Menu", B_GHOST, false, 21 * U) || IsKeyPressed(KEY_ESCAPE)) scr = Scr::Menu;
    if (!resMsg.empty()) text(resMsg, P.x + P.width - 32 * U, P.y + 88 * U, 19 * U, C_TEAL, 2);
}

#ifdef SENSLAB_SELFTEST
#include "../tests/selftest.inc"
#endif

// ============================================================ main loop
static bool inAimScene() { return scr == Scr::Flick || scr == Scr::Track || scr == Scr::PFlick || scr == Scr::PTrack; }
static void attract(float dt, double now) {
    yawA = (float)wrapA(yawA + dt * 0.05f); pitchA += (0.02f - pitchA) * std::min(1.f, dt * 2.f);
    if (ORBS.size() != 6) {
        ORBS.clear();
        for (int i = 0; i < 6; i++) { Vector3 p = EYE + fwdOf(i * 1.047 + 0.4, frand(-0.1f, 0.2f)) * frand(10, 18); ORBS.push_back({p, ORB_R, now + i * 0.12, (float)i * 1.3f + 1, p.y}); }
    }
    onReversal = nullptr; EN.moving = true; enemyUpdate(dt); EN.flash *= 0.9f;
}

int main() {
    loadSettings(); syncFields(); ACT = S.game;
    SetConfigFlags(FLAG_WINDOW_RESIZABLE | FLAG_MSAA_4X_HINT);
    SetTraceLogLevel(LOG_WARNING);
    InitWindow(1600, 900, "Sens Lab");
    SetWindowMinSize(960, 600);
    SetExitKey(KEY_NULL);
    SetTargetFPS(FPS_VAL[S.fps]);
    initSounds(); loadFont(); initWorld(); initGfx(); loadHistory();
    EN.moving = true; enemySetSpeed(1);

    while (!WindowShouldClose() && !QUIT) {
        float dt = std::min(GetFrameTime(), 0.05f); double now = GetTime();
        if (IsWindowResized()) buildTargets();
        U = clampf(GetScreenHeight() / 1080.f, 0.6f, 2.0f);
        MP = GetMousePosition(); MCLICK = !captured && IsMouseButtonPressed(MOUSE_BUTTON_LEFT);
        bool gameClick = captured && IsMouseButtonPressed(MOUSE_BUTTON_LEFT);
        if (IsKeyPressed(KEY_F11)) ToggleBorderlessWindowed();
#ifdef SENSLAB_SELFTEST
        { static long long fr = 0; selftest(++fr, gameClick, dt); }
#endif

        // aiming
        if (captured) {
            Vector2 md = GetMouseDelta();
            if (skipFrames > 0) skipFrames--;
            else if (inAimScene()) {
                double k = GM().yaw * curSens * DEG2RAD;
                yawA = (float)wrapA(yawA - md.x * k); pitchA = clampf((float)(pitchA - md.y * k), -1.5f, 1.5f);
            }
            if ((IsKeyPressed(KEY_ESCAPE) || !IsWindowFocused()) && (inAimScene() || scr == Scr::Ready)) pauseGame();
        }
        // update
        switch (scr) {
            case Scr::Menu: case Scr::Settings: ACT = S.game; attract(dt, now); break;
            case Scr::Results: case Scr::PDone: attract(dt, now); break;
            case Scr::Ready: if (gameClick || IsKeyPressed(KEY_SPACE)) startCurrentRound(); break;
            case Scr::Flick: updateFlick(dt, now, gameClick); break;
            case Scr::Track: updateTrack(dt); break;
            case Scr::PFlick: case Scr::PTrack: updatePractice(dt, now, gameClick); break;
            case Scr::Pause: break;
        }
        hitMarker = std::max(0.f, hitMarker - dt); missFlash = std::max(0.f, missFlash - dt);

        bool showEnemy = scr == Scr::Track || scr == Scr::PTrack || scr == Scr::Menu || scr == Scr::Settings || scr == Scr::Results || scr == Scr::PDone ||
                         (scr == Scr::Pause && (pausedFrom == Scr::Track || pausedFrom == Scr::PTrack)) ||
                         (scr == Scr::Ready && TEST.part == 1);
        if (G.rtOk) renderSceneToTargets(now, dt, showEnemy);

        BeginDrawing();
        ClearBackground(BLACK);
        if (G.rtOk) compositeToScreen(now);
        drawFloatTexts(dt);
        if (inAimScene() || scr == Scr::Ready || scr == Scr::Pause) drawCrosshair();
        drawHud(now);
        switch (scr) {
            case Scr::Menu: drawMenu(); break;
            case Scr::Settings: drawSettings(); break;
            case Scr::Ready: drawReady(); break;
            case Scr::Pause: drawPause(); break;
            case Scr::Results: drawResults(); break;
            case Scr::PDone: drawPDone(); break;
            default: break;
        }
        if (S.showFps) textSh(F("%d FPS", GetFPS()), GetScreenWidth() - 16 * U, GetScreenHeight() - 34 * U, 20 * U, C_DIM, 2);
        EndDrawing();
    }
    saveSettings();
    unloadTargets();
    if (audioOk) { for (auto& s : SFX) UnloadSound(s); CloseAudioDevice(); }
    CloseWindow();
    return 0;
}

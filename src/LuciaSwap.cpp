// LuciaSwap.asi - 露西亚模型替换插件 (GTA VI Xbox 1.0.2.1 / LarpCity + ViceHook)
//
// 原理（基于 RAGE 9 / GTA VI 1.0.2.1 实测机制）：
//   1. 原生 SET_PLAYER_MODEL 在自由模式不会执行队列，无法原地替换玩家模型。
//   2. 通过 ViceHook::spawnPed (异步任务 + 动态 TLS 槽) 在原地生成目标 64 位 MurmurHash3 模型，
//      再调用 CHANGE_PLAYER_PED (0x0AB768C90340657C) 将操控权与镜头平滑转移到新角色上。
//   3. 露西亚本体不会被删除，而是安全隐藏（隐身、无碰撞、冻结、无敌）并跟随在脚下 25m 处，
//      确保主线状态不丢失、随时可一键还原（F6），且死亡 2.5 秒后自动还原。
//
// 快捷键：
//   F4        : 打开 / 关闭 露西亚换模菜单（菜单打开时自动屏蔽游戏按键冲突）
//   ↑ / ↓     : 选择条目（菜单打开时）
//   ← / →     : 切换模型分类（菜单打开时）
//   Enter     : 确认替换 / 执行操作
//   Backspace : 关闭菜单
//   F5        : 快捷换成身边最近路人的外观模型
//   F6        : 快捷一键还原露西亚原模型
//   Insert    : ViceHook 热重载插件与 LuciaSwap.ini 配置

#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <mutex>
#include <sstream>
#include <string>
#include <vector>

#include "../vicehook/sdk/inc/main.h"
#include "../vicehook/sdk/inc/nativecaller.h"
#include "../vicehook/sdk/inc/natives.h"

namespace {

HMODULE g_module = nullptr;
std::wstring g_dir;

// ---------------------------------------------------------------------------
// 64-bit native IDs (GTA VI build 1794606036)
// ---------------------------------------------------------------------------
constexpr uint64_t kGetEntityModel            = 0x6DEF2C9A2589560Cull;
constexpr uint64_t kIsModelAPed               = 0x292E82253C0F6216ull;
constexpr uint64_t kRequestModel              = 0x9DB903CF05D701C5ull;
constexpr uint64_t kHasModelLoaded            = 0x622A2E49ED7C4747ull;
constexpr uint64_t kSetModelAsNoLongerNeeded  = 0xD742B065B5269106ull;
constexpr uint64_t kChangePlayerPed           = 0x0AB768C90340657Cull;
constexpr uint64_t kGetPedNearbyPeds          = 0x8173B594DC070A03ull;

constexpr uint64_t kKnownPedKey               = 0x6B13B6B43F959856ull;  // player_story000_00
constexpr uint32_t kJasonCharHash             = 0x072B3FF4u;
constexpr uint32_t kLuciaCharHash             = 0xD058819Fu;

// ---------------------------------------------------------------------------
// Logging & Helpers
// ---------------------------------------------------------------------------
void lsLog(const char* fmt, ...) {
    char buf[512];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    std::string line = "[LuciaSwap] ";
    line += buf;
    logLine(line.c_str());
}

void lsNotify(const char* fmt, ...) {
    char buf[512];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    lsLog("%s", buf);
    showNotification(buf);
}

std::string trim(const std::string& s) {
    size_t a = s.find_first_not_of(" \t\r\n");
    if (a == std::string::npos) return {};
    size_t b = s.find_last_not_of(" \t\r\n");
    return s.substr(a, b - a + 1);
}

static inline uint64_t rotl64(uint64_t x, int r) { return (x << r) | (x >> (64 - r)); }
static inline uint64_t fmix64(uint64_t k) {
    k ^= k >> 33;
    k *= 0xff51afd7ed558ccdull;
    k ^= k >> 33;
    k *= 0xc4ceb9fe1a85ec53ull;
    return k ^ (k >> 33);
}

// Low 64 bits of MurmurHash3_x64_128 (seed 0) over ASCII-lowercased string.
uint64_t modelKey(const std::string& name) {
    std::string low = name;
    for (char& c : low)
        if (c >= 'A' && c <= 'Z') c = char(c + 32);
    const uint8_t* data = reinterpret_cast<const uint8_t*>(low.data());
    const size_t len = low.size();
    const size_t nblocks = len / 16;
    uint64_t h1 = 0, h2 = 0;
    const uint64_t c1 = 0x87c37b91114253d5ull;
    const uint64_t c2 = 0x4cf5ad432745937full;
    for (size_t i = 0; i < nblocks; ++i) {
        uint64_t k1, k2;
        memcpy(&k1, data + i * 16, 8);
        memcpy(&k2, data + i * 16 + 8, 8);
        k1 *= c1; k1 = rotl64(k1, 31); k1 *= c2; h1 ^= k1;
        h1 = rotl64(h1, 27); h1 += h2; h1 = h1 * 5 + 0x52dce729ull;
        k2 *= c2; k2 = rotl64(k2, 33); k2 *= c1; h2 ^= k2;
        h2 = rotl64(h2, 31); h2 += h1; h2 = h2 * 5 + 0x38495ab5ull;
    }
    const uint8_t* tail = data + nblocks * 16;
    uint64_t k1 = 0, k2 = 0;
    switch (len & 15) {
    case 15: k2 ^= uint64_t(tail[14]) << 48; [[fallthrough]];
    case 14: k2 ^= uint64_t(tail[13]) << 40; [[fallthrough]];
    case 13: k2 ^= uint64_t(tail[12]) << 32; [[fallthrough]];
    case 12: k2 ^= uint64_t(tail[11]) << 24; [[fallthrough]];
    case 11: k2 ^= uint64_t(tail[10]) << 16; [[fallthrough]];
    case 10: k2 ^= uint64_t(tail[9]) << 8; [[fallthrough]];
    case 9:  k2 ^= uint64_t(tail[8]);
             k2 *= c2; k2 = rotl64(k2, 33); k2 *= c1; h2 ^= k2; [[fallthrough]];
    case 8:  k1 ^= uint64_t(tail[7]) << 56; [[fallthrough]];
    case 7:  k1 ^= uint64_t(tail[6]) << 48; [[fallthrough]];
    case 6:  k1 ^= uint64_t(tail[5]) << 40; [[fallthrough]];
    case 5:  k1 ^= uint64_t(tail[4]) << 32; [[fallthrough]];
    case 4:  k1 ^= uint64_t(tail[3]) << 24; [[fallthrough]];
    case 3:  k1 ^= uint64_t(tail[2]) << 16; [[fallthrough]];
    case 2:  k1 ^= uint64_t(tail[1]) << 8; [[fallthrough]];
    case 1:  k1 ^= uint64_t(tail[0]);
             k1 *= c1; k1 = rotl64(k1, 31); k1 *= c2; h1 ^= k1; break;
    default: break;
    }
    h1 ^= len; h2 ^= len;
    h1 += h2; h2 += h1;
    h1 = fmix64(h1); h2 = fmix64(h2);
    h1 += h2;
    return h1;
}

uint64_t parseModelKey(const std::string& raw) {
    std::string s = trim(raw);
    if (s.empty()) return 0;
    if (s.size() > 2 && s[0] == '0' && (s[1] == 'x' || s[1] == 'X'))
        return strtoull(s.c_str() + 2, nullptr, 16);
    return modelKey(s);
}

// ---------------------------------------------------------------------------
// Game / Entity Helpers
// ---------------------------------------------------------------------------
static inline bool bool8(uint64_t v) { return (v & 0xFF) != 0; }
Ped me() { return PLAYER::PLAYER_PED_ID(); }
int playerIdx() { return PLAYER::GET_PLAYER_INDEX(); }
bool exists(const Entity& e) { return e.valid() && ENTITY::DOES_ENTITY_EXIST(e); }
Vector3 coords(const Entity& e) { return ENTITY::GET_ENTITY_COORDS(e, FALSE); }
float heading(const Entity& e) { return ENTITY::GET_ENTITY_HEADING(e); }
Vector3 vec3(float x, float y, float z) { return Vector3{x, y, z, 0.f}; }
float dist3(Vector3 a, Vector3 b) {
    float dx = a.x - b.x, dy = a.y - b.y, dz = a.z - b.z;
    return std::sqrt(dx * dx + dy * dy + dz * dz);
}

uint64_t modelOf(const Entity& e) { return e.valid() ? vh::invoke<uint64_t>(kGetEntityModel, e) : 0; }
bool modelIsPed(uint64_t k) { return k && bool8(vh::invoke<uint64_t>(kIsModelAPed, k)); }

bool loadModel(uint64_t k, int timeoutMs = 8000) {
    if (!k) return false;
    vh::invoke<void>(kRequestModel, k, FALSE);
    for (int w = 0; w < timeoutMs; w += 50) {
        if (bool8(vh::invoke<uint64_t>(kHasModelLoaded, k))) return true;
        WAIT(50);
        vh::invoke<void>(kRequestModel, k, FALSE);
    }
    return bool8(vh::invoke<uint64_t>(kHasModelLoaded, k));
}

void releaseModel(uint64_t k) {
    if (k) vh::invoke<void>(kSetModelAsNoLongerNeeded, k);
}

void showEnt(const Entity& e) {
    if (e.valid()) ENTITY::SET_ENTITY_VISIBLE(e, TRUE);
}

void hidePed(const Ped& p, bool hide) {
    ENTITY::SET_ENTITY_VISIBLE(p, hide ? FALSE : TRUE);
    ENTITY::SET_ENTITY_COLLISION(p, hide ? FALSE : TRUE, hide ? FALSE : TRUE, FALSE);
    ENTITY::FREEZE_ENTITY_POSITION(p, hide ? TRUE : FALSE);
    ENTITY::SET_ENTITY_INVINCIBLE(p, hide ? TRUE : FALSE);
}

void teleport(const Entity& e, Vector3 p) {
    ENTITY::SET_ENTITY_COORDS(e, p, FALSE, FALSE, FALSE, FALSE, -1.0f);
}

int seatOf(const Ped& p, const Vehicle& v) {
    if (!exists(v)) return -2;
    for (int s = -1; s < 16; ++s)
        if (VEHICLE::GET_PED_IN_VEHICLE_SEAT(v, s) == p) return s;
    return -2;
}

void placeLike(const Ped& np, Vector3 pos, float h, const Vehicle& veh, int seat) {
    if (seat >= -1 && exists(veh)) {
        PED::SET_PED_INTO_VEHICLE(np, veh, seat);
    } else {
        teleport(np, pos);
        ENTITY::SET_ENTITY_HEADING(np, h);
    }
}

bool deleteEntity(Entity& e) {
    if (!exists(e)) { e = Entity{}; return true; }
    if (e == me()) return false;
    ENTITY::SET_ENTITY_AS_MISSION_ENTITY(e, TRUE, TRUE);
    Entity ref = e;
    if (ENTITY::IS_ENTITY_A_PED(ref)) PED::DELETE_PED(reinterpret_cast<Any>(&ref));
    else ENTITY::DELETE_ENTITY(reinterpret_cast<Any>(&ref));
    if (ENTITY::DOES_ENTITY_EXIST(e)) {
        ref = e;
        ENTITY::DELETE_ENTITY(reinterpret_cast<Any>(&ref));
    }
    bool gone = !ENTITY::DOES_ENTITY_EXIST(e);
    if (gone) e = Entity{};
    return gone;
}

bool takeControl(const Ped& p) {
    vh::invoke<uint64_t>(kChangePlayerPed, playerIdx(), p, TRUE, FALSE, FALSE);
    for (int i = 0; i < 30; ++i) {
        if (me() == p) return true;
        WAIT(50);
    }
    return me() == p;
}

uint32_t detectStoryChar(const Ped& p) {
    if (!exists(p)) return 0;
    uint32_t h = static_cast<uint32_t>(PERSCHAR::VI_GET_PERSCHAR_CHARACTER_HASH(p));
    if (h == kLuciaCharHash || h == kJasonCharHash) return h;
    for (uint32_t cand : {kLuciaCharHash, kJasonCharHash}) {
        Entity pc = PERSCHAR::_CREATE_PERSISTENT_CHARACTER(cand);
        if (pc.valid() && PERSCHAR::_GET_PERSCHAR_PED_INDEX(pc) == p) return cand;
    }
    return h;
}

Ped respawnStoryPed(uint32_t charHash) {
    if (!charHash) return Ped{};
    Entity pc = PERSCHAR::_CREATE_PERSISTENT_CHARACTER(charHash);
    if (!pc.valid() || !PERSCHAR::_IS_PERSISTENT_CHARACTER_VALID(pc)) return Ped{};
    Ped ped = PERSCHAR::_GET_PERSCHAR_PED_INDEX(pc);
    if (exists(ped)) return ped;
    PERSCHAR::_FORCE_SPAWN_PERSCHAR(pc);
    for (int i = 0; i < 60; ++i) {
        ped = PERSCHAR::_GET_PERSCHAR_PED_INDEX(pc);
        if (exists(ped)) return ped;
        WAIT(50);
    }
    return Ped{};
}

// ---------------------------------------------------------------------------
// State Persistence (survives ViceHook hot reload via Insert)
// ---------------------------------------------------------------------------
Ped g_original;
uint32_t g_originalChar = 0;
std::string g_activeLabel;
bool g_onlyLucia = false;
bool g_busy = false;
ULONGLONG g_showUntilMs = 0;

std::wstring statePath() { return g_dir + L"\\LuciaSwap.state.ini"; }
std::wstring configPath() { return g_dir + L"\\LuciaSwap.ini"; }

void saveState() {
    std::ofstream f(statePath(), std::ios::trunc);
    if (!f) return;
    if (g_original.valid()) {
        char buf[64];
        snprintf(buf, sizeof(buf), "%016llX:%016llX",
                 static_cast<unsigned long long>(g_original.a),
                 static_cast<unsigned long long>(g_original.b));
        f << "original_ped=" << buf << "\n";
        snprintf(buf, sizeof(buf), "%08X", g_originalChar);
        f << "original_char=" << buf << "\n";
        f << "active_label=" << g_activeLabel << "\n";
    }
}

void loadStateOnce() {
    static bool loaded = false;
    if (loaded) return;
    loaded = true;
    std::ifstream f(statePath());
    if (!f) return;
    std::string line, pedStr, charStr, lbl;
    while (std::getline(f, line)) {
        auto eq = line.find('=');
        if (eq == std::string::npos) continue;
        std::string k = trim(line.substr(0, eq));
        std::string v = trim(line.substr(eq + 1));
        if (k == "original_ped") pedStr = v;
        else if (k == "original_char") charStr = v;
        else if (k == "active_label") lbl = v;
    }
    if (pedStr.size() == 33 && pedStr[16] == ':') {
        Ped p;
        p.a = strtoull(pedStr.substr(0, 16).c_str(), nullptr, 16);
        p.b = strtoull(pedStr.substr(17).c_str(), nullptr, 16);
        if (exists(p) && p != me()) {
            g_original = p;
            g_originalChar = static_cast<uint32_t>(strtoul(charStr.c_str(), nullptr, 16));
            g_activeLabel = lbl;
            lsLog("Recovered swapped state after reload (char=0x%08X)", g_originalChar);
        }
    }
}

bool isSwapped() {
    loadStateOnce();
    return g_original.valid() && me() != g_original;
}

// ---------------------------------------------------------------------------
// Core Swap & Restore Actions
// ---------------------------------------------------------------------------
bool restoreOriginal(bool silent = false) {
    loadStateOnce();
    Ped cur = me();
    if (!g_original.valid()) {
        if (!silent) lsNotify("当前已经是原版主角，无需还原");
        return false;
    }
    g_busy = true;
    if (cur == g_original) {
        hidePed(g_original, false);
        g_original = Ped{};
        g_originalChar = 0;
        g_activeLabel.clear();
        saveState();
        g_busy = false;
        return true;
    }
    if (!exists(g_original)) {
        Ped back = respawnStoryPed(g_originalChar ? g_originalChar : kLuciaCharHash);
        if (!exists(back)) {
            g_busy = false;
            lsNotify("无法找回原角色实体，请重新读档");
            return false;
        }
        g_original = back;
    }
    const Vector3 pos = coords(cur);
    const float h = heading(cur);
    const Vehicle veh = PED::GET_VEHICLE_PED_IS_USING(cur, FALSE);
    const int seat = seatOf(cur, veh);

    hidePed(g_original, false);
    teleport(g_original, pos);
    ENTITY::SET_ENTITY_HEADING(g_original, h);
    if (!takeControl(g_original)) {
        hidePed(g_original, true);
        g_busy = false;
        lsNotify("还原控制权失败，请稍后重试");
        return false;
    }
    if (seat >= -1) {
        Ped tmp = cur;
        deleteEntity(tmp);
        placeLike(g_original, pos, h, veh, seat);
    } else {
        deleteEntity(cur);
    }
    showEnt(g_original);
    g_original = Ped{};
    g_originalChar = 0;
    g_activeLabel.clear();
    saveState();
    g_busy = false;
    if (!silent) lsNotify("已还原为露西亚/原版主角");
    return true;
}

bool swapToModel(uint64_t key, const std::string& label) {
    loadStateOnce();
    Ped cur = me();
    if (!cur.valid() || !key) return false;

    if (g_original.valid() && exists(g_original) && modelOf(g_original) == key && cur != g_original)
        return restoreOriginal();
    if (modelOf(cur) == key) {
        lsNotify("当前已经是该模型: %s", label.c_str());
        return true;
    }

    // Optional Lucia-only guard
    if (g_onlyLucia && !isSwapped()) {
        uint32_t ch = detectStoryChar(cur);
        if (ch != kLuciaCharHash) {
            lsNotify("已开启[仅替换露西亚]，当前角色不是露西亚");
            return false;
        }
    }

    g_busy = true;
    lsNotify("正在加载模型: %s ...", label.c_str());
    if (!loadModel(key, 8000)) {
        lsLog("Model 0x%016llX did not report loaded; trying spawnPed anyway",
              static_cast<unsigned long long>(key));
    }

    const Vector3 pos = coords(cur);
    const float h = heading(cur);
    const Vehicle veh = PED::GET_VEHICLE_PED_IS_USING(cur, FALSE);
    const int seat = seatOf(cur, veh);

    Ped np;
    bool made = spawnPed(key, vec3(pos.x, pos.y, pos.z + 0.5f), h, &np) != FALSE;
    releaseModel(key);
    if (!made || !exists(np)) {
        g_busy = false;
        lsNotify("模型生成失败（当前版本可能不含此模型）: %s", label.c_str());
        return false;
    }

    showEnt(np);
    ENTITY::SET_ENTITY_AS_MISSION_ENTITY(np, TRUE, TRUE);

    const bool first = !g_original.valid() || !exists(g_original);
    if (first) {
        g_original = cur;
        g_originalChar = detectStoryChar(cur);
        saveState();
    }

    if (!takeControl(np)) {
        deleteEntity(np);
        if (first) { g_original = Ped{}; g_originalChar = 0; saveState(); }
        g_busy = false;
        lsNotify("切换控制权失败，已保持原角色");
        return false;
    }

    if (cur == g_original) hidePed(cur, true);
    else deleteEntity(cur);

    placeLike(np, pos, h, veh, seat);
    showEnt(np);
    g_activeLabel = label;
    g_showUntilMs = GetTickCount64() + 2000;
    saveState();
    g_busy = false;

    lsNotify("替换成功: %s（按 F6 一键还原）", label.c_str());
    return true;
}

// ---------------------------------------------------------------------------
// Copy Nearest NPC
// ---------------------------------------------------------------------------
bool readablePtr(uint64_t p, size_t n) {
    if (p < 0x10000 || p + n < p) return false;
    MEMORY_BASIC_INFORMATION mi;
    for (uint64_t q = p & ~0xFFFull; q < p + n; q += 0x1000) {
        if (!VirtualQuery(reinterpret_cast<void*>(q), &mi, sizeof(mi)) || mi.State != MEM_COMMIT ||
            (mi.Protect & (PAGE_GUARD | PAGE_NOACCESS)) || !(mi.Protect & 0xEE))
            return false;
    }
    return true;
}

bool copyNearestNpc() {
    Ped self = me();
    if (!self.valid()) return false;
    Vector3 c = coords(self);
    std::vector<Ped> found;

    auto accept = [&](const Entity& e) {
        if (!e.valid() || e == self || e == g_original) return;
        for (const auto& o : found) if (o == e) return;
        if (!ENTITY::DOES_ENTITY_EXIST(e) || !ENTITY::IS_ENTITY_A_PED(e) || PED::IS_PED_A_PLAYER(e)) return;
        if (dist3(coords(e), c) > 25.0f) return;
        found.push_back(e);
    };

    if (nativeExists(kGetPedNearbyPeds)) {
        alignas(16) uint64_t buf[8] = {};
        PED::GET_PED_NEARBY_PEDS(self, reinterpret_cast<Any>(buf), -1);
        uint64_t arr = buf[0];
        if (readablePtr(arr, 0x30)) {
            const uint64_t* q = reinterpret_cast<const uint64_t*>(arr);
            uint64_t count = q[2];
            if (count > 0 && count <= 512 && readablePtr(arr + 0x28, static_cast<size_t>(count) * 16)) {
                for (uint64_t i = 0; i < count; ++i) {
                    Entity e{q[5 + i * 2], q[6 + i * 2]};
                    accept(e);
                }
            }
        }
    }

    if (found.empty()) {
        lsNotify("附近 25 米内没有可复制的路人 NPC");
        return false;
    }
    std::sort(found.begin(), found.end(), [&](const Ped& a, const Ped& b) {
        return dist3(coords(a), c) < dist3(coords(b), c);
    });
    uint64_t k = modelOf(found[0]);
    if (!k) {
        lsNotify("无法读取附近 NPC 的模型哈希");
        return false;
    }
    char label[64];
    snprintf(label, sizeof(label), "附近路人 (0x%016llX)", static_cast<unsigned long long>(k));
    return swapToModel(k, label);
}

// ---------------------------------------------------------------------------
// Model Catalog & Background Validation
// ---------------------------------------------------------------------------
struct ModelEntry {
    std::string category;
    std::string label;
    std::string modelName;
    uint64_t key = 0;
    int validState = 0;  // 0 = unchecked, 1 = valid, -1 = invalid
};

struct Category {
    std::string name;
    std::vector<int> indices;
};

std::vector<ModelEntry> g_models;
std::vector<Category> g_cats;
size_t g_valNext = 0;
bool g_valCalibrated = false;
int g_valAccepted = 0;

int ensureCategory(const std::string& name) {
    for (size_t i = 0; i < g_cats.size(); ++i)
        if (g_cats[i].name == name) return static_cast<int>(i);
    g_cats.push_back({name, {}});
    return static_cast<int>(g_cats.size() - 1);
}

void addModelEntry(const std::string& cat, const std::string& label, const std::string& model) {
    uint64_t k = parseModelKey(model);
    if (!k) return;
    int idx = static_cast<int>(g_models.size());
    g_models.push_back({cat, label.empty() ? model : label, model, k, 0});
    int ci = ensureCategory(cat);
    g_cats[ci].indices.push_back(idx);
}

void loadDefaultModels() {
    // 精选女性角色、剧情角色、执法/服务、帮派、趣味模型
    const struct { const char* cat; const char* lbl; const char* mdl; } kBuiltins[] = {
        // 剧情与主要角色
        {"剧情角色", "杰森 (Jason / 主角)", "player_story000_00"},
        {"剧情角色", "艾丽西亚 (Alicia)", "cs_alicia"},
        {"剧情角色", "安德里亚 (Andrea)", "cs_andrea"},
        {"剧情角色", "安娜贝尔 (Annabelle)", "cs_annabelle"},
        {"剧情角色", "贝莉 (Bailey)", "cs_bailey"},
        {"剧情角色", "布里安娜 (Briana)", "cs_briana"},
        {"剧情角色", "卡米拉 (Camila)", "cs_camila_fuentes"},
        {"剧情角色", "卡丝 (Cass)", "cs_cass"},
        {"剧情角色", "考特妮 (Courtney)", "cs_courtney"},
        {"剧情角色", "黛博拉 (Debora)", "cs_debora"},
        {"剧情角色", "舞者 (Bar Dancer)", "cs_bar_dancer"},
        {"剧情角色", "凯西 (Cellerica Cassie)", "cs_cellerica_cassie"},
        {"剧情角色", "珍娜 (Cellerica Jenna)", "cs_cellerica_jenna"},
        {"剧情角色", "劳伦 (Cellerica Lauren)", "cs_cellerica_lauren"},
        // 年轻女性路人
        {"街头女性", "潮流街头风", "a_f_y_aa_streetwear_casual_mixed_mid_00"},
        {"街头女性", "夜店时尚风", "a_f_y_aa_nightlife_sexy_mixed_mid_00"},
        {"街头女性", "夜店休闲风", "a_f_y_aa_nightlife_casual_mixed_mid_00"},
        {"街头女性", "海滩运动泳装", "a_f_y_aa_localsexy_swim_athletic_mid_00"},
        {"街头女性", "海滩派对风", "a_f_y_aa_localbeachpop_sexy_mixed_mid_00"},
        {"街头女性", "滑板女孩", "a_f_y_aa_skatewear_casual_mixed_mid_00"},
        {"街头女性", "篮球运动风", "a_f_y_aa_basketball_sport_mixed_mid_00"},
        {"街头女性", "嘻哈街头风", "a_f_y_aa_hiphop_casual_mixed_mid_00"},
        {"街头女性", "时尚名媛 (休闲)", "a_f_y_aa_sugarbaby_casual_mixed_mid_00"},
        {"街头女性", "时尚名媛 (夜店)", "a_f_y_aa_sugarbaby_nightlife_mixed_mid_00"},
        {"街头女性", "时尚名媛 (泳装)", "a_f_y_aa_sugarbaby_swim_mixed_high_00"},
        {"街头女性", "职场正装女性", "a_f_m_aa_corporate_formal_mixed_high_00"},
        // 制服与职业女性
        {"制服职业", "女警 (巡逻)", "ci_up_mmcops_f_00"},
        {"制服职业", "女警 (特勤 01)", "ie_copsc_f_00"},
        {"制服职业", "女警 (特勤 02)", "ie_copsc_f_01"},
        {"制服职业", "女狱警", "s_f_m_prison_guard_00"},
        {"制服职业", "空乘人员", "s_f_x_aa_airlineattendant_00"},
        {"制服职业", "酒吧调酒师 (性感)", "s_f_x_aa_bartendergeneralsexy_00"},
        {"制服职业", "正装酒吧侍者", "s_f_x_aa_barstaffformal_00"},
        {"制服职业", "银行高管柜员", "s_f_x_aa_banktellerhigh_00"},
        {"制服职业", "武器店女店员", "s_f_x_aa_ammunationcity_00"},
        // 帮派女性
        {"帮派成员", "CashCity 女帮派", "g_f_m_cashcity_00"},
        {"帮派成员", "Guardia 女帮派", "g_f_m_guardia_00"},
        {"帮派成员", "Kingfishers 女帮派", "g_f_m_kingfishers_00"},
        {"帮派成员", "FinalChapter 女帮派", "g_f_m_finalchapter_00"},
        // 趣味动物
        {"趣味动物", "佛州短吻鳄", "a_c_alligator_01"},
        {"趣味动物", "双头鳄鱼", "crr_alligator_twohead_m_00"},
    };
    for (const auto& b : kBuiltins) addModelEntry(b.cat, b.lbl, b.mdl);
}

void loadConfig() {
    g_models.clear();
    g_cats.clear();
    g_valNext = 0;
    g_valCalibrated = false;
    g_valAccepted = 0;

    std::ifstream f(configPath());
    if (!f) {
        loadDefaultModels();
        return;
    }
    std::string line;
    bool inModels = false;
    while (std::getline(f, line)) {
        // Strip UTF-8 BOM on first line if present
        if (line.size() >= 3 && static_cast<unsigned char>(line[0]) == 0xEF &&
            static_cast<unsigned char>(line[1]) == 0xBB && static_cast<unsigned char>(line[2]) == 0xBF) {
            line.erase(0, 3);
        }
        std::string s = trim(line);
        if (s.empty() || s[0] == '#' || s[0] == ';') continue;
        if (s.front() == '[' && s.back() == ']') {
            std::string sec = trim(s.substr(1, s.size() - 2));
            inModels = (sec == "models" || sec == "Models");
            continue;
        }
        if (!inModels) {
            auto eq = s.find('=');
            if (eq != std::string::npos) {
                std::string k = trim(s.substr(0, eq));
                std::string v = trim(s.substr(eq + 1));
                if (k == "only_lucia") g_onlyLucia = (v == "1" || v == "true" || v == "on");
            }
        } else {
            // Format: Category|DisplayName|model_name_or_0xHash
            size_t p1 = s.find('|');
            if (p1 == std::string::npos) {
                addModelEntry("自定义", s, s);
            } else {
                size_t p2 = s.find('|', p1 + 1);
                if (p2 == std::string::npos) {
                    std::string cat = trim(s.substr(0, p1));
                    std::string mdl = trim(s.substr(p1 + 1));
                    addModelEntry(cat, mdl, mdl);
                } else {
                    std::string cat = trim(s.substr(0, p1));
                    std::string lbl = trim(s.substr(p1 + 1, p2 - p1 - 1));
                    std::string mdl = trim(s.substr(p2 + 1));
                    addModelEntry(cat, lbl, mdl);
                }
            }
        }
    }
    if (g_models.empty()) loadDefaultModels();
    lsLog("Loaded %zu models in %zu categories (only_lucia=%d)", g_models.size(), g_cats.size(), g_onlyLucia ? 1 : 0);
}

void validateSomeModels(int budget) {
    if (!me().valid()) return;
    if (!g_valCalibrated) {
        if (!modelIsPed(kKnownPedKey)) return;
        g_valCalibrated = true;
        lsLog("Model validator calibrated");
    }
    while (budget > 0 && g_valNext < g_models.size()) {
        ModelEntry& m = g_models[g_valNext++];
        --budget;
        if (m.validState != 0) continue;
        bool ok = modelIsPed(m.key);
        m.validState = ok ? 1 : -1;
        if (ok) ++g_valAccepted;
    }
}

// ---------------------------------------------------------------------------
// Input & Overlay Menu State
// ---------------------------------------------------------------------------
std::mutex g_keyLock;
std::vector<DWORD> g_keyQueue;

void onKeyboard(DWORD key, WORD, BYTE, BOOL, BOOL, BOOL, BOOL isUpNow) {
    if (isUpNow) return;
    std::lock_guard<std::mutex> lock(g_keyLock);
    if (g_keyQueue.size() < 16) g_keyQueue.push_back(key);
}

bool g_menuOpen = false;
int g_catIdx = 0;   // 0 = 快捷操作, 1..N = g_cats[g_catIdx - 1]
int g_rowIdx = 0;

struct MenuRow {
    std::string label;
    std::string rightTag;
    int actionType = 0;  // 0=model, 1=restore, 2=copyNear, 3=toggleOnlyLucia, 4=reloadIni
    int modelIndex = -1;
};

std::vector<MenuRow> buildCurrentRows() {
    std::vector<MenuRow> rows;
    if (g_catIdx == 0) {
        rows.push_back({"一键还原露西亚 / 原版主角", "[F6]", 1, -1});
        rows.push_back({"复制身边最近路人的模型", "[F5]", 2, -1});
        rows.push_back({"仅在操控露西亚时允许替换", g_onlyLucia ? "[开]" : "[关]", 3, -1});
        rows.push_back({"重新读取 LuciaSwap.ini 列表", "", 4, -1});
    } else if (g_catIdx - 1 < static_cast<int>(g_cats.size())) {
        const auto& cat = g_cats[g_catIdx - 1];
        for (int idx : cat.indices) {
            const auto& m = g_models[idx];
            if (g_valCalibrated && m.validState == -1) continue;  // hide rejected models
            std::string tag = (m.validState == 1) ? "✓" : "";
            rows.push_back({m.label, tag, 0, idx});
        }
    }
    return rows;
}

void drawMenu(const std::vector<MenuRow>& rows) {
    const float x = 0.03f, y = 0.06f, w = 0.28f;
    const float hdrH = 0.055f, tabH = 0.034f, rowH = 0.034f, footH = 0.045f;
    const int maxVis = 12;
    const int total = static_cast<int>(rows.size());
    const int vis = std::min(total, maxVis);
    int start = 0;
    if (total > maxVis) {
        start = std::clamp(g_rowIdx - maxVis / 2, 0, total - maxVis);
    }

    // Header
    drawRect(x, y, w, hdrH, 0xD91E2A48u);
    drawText("露西亚模型替换 Mod (LuciaSwap)", x + 0.012f, y + 0.008f, 0.022f, 0xFFFFFFFFu, 0);
    std::string status = isSwapped()
        ? ("状态: 已替换 -> " + g_activeLabel)
        : "状态: 原版角色（按 F6 随时还原）";
    drawText(status.c_str(), x + 0.012f, y + 0.032f, 0.015f, 0xA8D8FFFFu, 0);

    // Category tab bar
    float cy = y + hdrH;
    drawRect(x, cy, w, tabH, 0xE6111624u);
    int totalCats = 1 + static_cast<int>(g_cats.size());
    std::string catTitle = (g_catIdx == 0) ? "快捷操作" : g_cats[g_catIdx - 1].name;
    char tabBuf[128];
    snprintf(tabBuf, sizeof(tabBuf), "◀  [%d/%d] %s  ▶", g_catIdx + 1, totalCats, catTitle.c_str());
    drawText(tabBuf, x + w * 0.5f, cy + 0.007f, 0.018f, 0xFFD966FFu, 1);
    cy += tabH;

    // Rows
    if (rows.empty()) {
        drawRect(x, cy, w, rowH, 0xCC0D1018u);
        drawText("（该分类暂无可用模型）", x + 0.012f, cy + 0.007f, 0.017f, 0xAAAAAAFFu, 0);
        cy += rowH;
    } else {
        for (int i = 0; i < vis; ++i) {
            int idx = start + i;
            bool sel = (idx == g_rowIdx);
            drawRect(x, cy, w, rowH, sel ? 0xE63B78E7u : ((i & 1) ? 0xCC121622u : 0xCC0D1018u));
            uint32_t fg = sel ? 0xFFFFFFFFu : 0xE0E4EEFFu;
            drawText(rows[idx].label.c_str(), x + 0.012f, cy + 0.007f, 0.018f, fg, 0);
            if (!rows[idx].rightTag.empty()) {
                drawText(rows[idx].rightTag.c_str(), x + w - 0.012f, cy + 0.007f, 0.016f,
                         sel ? 0xFFF2B2FFu : 0x88CC88FFu, 2);
            }
            cy += rowH;
        }
    }

    // Footer
    drawRect(x, cy, w, footH, 0xE6111624u);
    drawText("↑↓选择  ←→分类  Enter替换  Backspace关闭", x + 0.010f, cy + 0.006f, 0.014f, 0xB8C2D8FFu, 0);
    drawText("F4菜单  F5复制路人  F6还原露西亚", x + 0.010f, cy + 0.024f, 0.014f, 0x8FA3C8FFu, 0);
}

// ---------------------------------------------------------------------------
// Per-frame Maintenance (keep Lucia safe & auto-restore on death)
// ---------------------------------------------------------------------------
void maintenanceTick() {
    static ULONGLONG nextFollow = 0;
    static ULONGLONG deadSince = 0;
    loadStateOnce();
    if (!g_original.valid() || g_busy) return;
    Ped p = me();
    if (!p.valid()) return;

    // Game switched control back on its own (cutscene / character switch)
    if (p == g_original) {
        hidePed(g_original, false);
        g_original = Ped{};
        g_originalChar = 0;
        g_activeLabel.clear();
        saveState();
        return;
    }

    ULONGLONG now = GetTickCount64();
    if (now < g_showUntilMs && !ENTITY::IS_ENTITY_VISIBLE(p)) showEnt(p);

    if (now >= nextFollow && exists(g_original)) {
        nextFollow = now + 1000;
        Vector3 c = coords(p);
        ENTITY::SET_ENTITY_COORDS_NO_OFFSET(g_original, vec3(c.x, c.y, c.z - 25.0f), TRUE, TRUE, FALSE, -1.0f);
        if (ENTITY::IS_ENTITY_VISIBLE(g_original)) hidePed(g_original, true);
    }

    if (ENTITY::IS_ENTITY_DEAD(p)) {
        if (!deadSince) deadSince = now;
        if (now - deadSince > 2500) {
            deadSince = 0;
            lsNotify("替换角色已死亡，自动还原露西亚");
            restoreOriginal(true);
        }
    } else {
        deadSince = 0;
    }
}

// ---------------------------------------------------------------------------
// Main Script Fiber
// ---------------------------------------------------------------------------
void scriptMain() {
    loadConfig();
    lsNotify("露西亚换模 Mod 已就绪！按 F4 打开菜单，F5 复制路人，F6 还原");

    for (;;) {
        validateSomeModels(8);
        maintenanceTick();

        std::vector<DWORD> keys;
        {
            std::lock_guard<std::mutex> lock(g_keyLock);
            keys.swap(g_keyQueue);
        }

        auto rows = buildCurrentRows();
        int totalCats = 1 + static_cast<int>(g_cats.size());
        if (g_catIdx >= totalCats) g_catIdx = 0;
        if (!rows.empty() && g_rowIdx >= static_cast<int>(rows.size())) g_rowIdx = static_cast<int>(rows.size()) - 1;
        if (g_rowIdx < 0) g_rowIdx = 0;

        for (DWORD vk : keys) {
            if (vk == VK_F4) {
                g_menuOpen = !g_menuOpen;
                continue;
            }
            if (vk == VK_F5 && !g_busy) {
                copyNearestNpc();
                continue;
            }
            if (vk == VK_F6 && !g_busy) {
                restoreOriginal();
                continue;
            }
            if (!g_menuOpen) continue;

            if (vk == VK_ESCAPE || vk == VK_BACK) {
                g_menuOpen = false;
            } else if (vk == VK_UP || vk == 'W') {
                if (!rows.empty()) g_rowIdx = (g_rowIdx - 1 + static_cast<int>(rows.size())) % static_cast<int>(rows.size());
            } else if (vk == VK_DOWN || vk == 'S') {
                if (!rows.empty()) g_rowIdx = (g_rowIdx + 1) % static_cast<int>(rows.size());
            } else if (vk == VK_LEFT || vk == 'A') {
                g_catIdx = (g_catIdx - 1 + totalCats) % totalCats;
                g_rowIdx = 0;
                rows = buildCurrentRows();
            } else if (vk == VK_RIGHT || vk == 'D') {
                g_catIdx = (g_catIdx + 1) % totalCats;
                g_rowIdx = 0;
                rows = buildCurrentRows();
            } else if (vk == VK_RETURN && !rows.empty() && !g_busy) {
                const auto& r = rows[g_rowIdx];
                if (r.actionType == 0 && r.modelIndex >= 0 && r.modelIndex < static_cast<int>(g_models.size())) {
                    const auto& m = g_models[r.modelIndex];
                    swapToModel(m.key, m.label);
                } else if (r.actionType == 1) {
                    restoreOriginal();
                } else if (r.actionType == 2) {
                    copyNearestNpc();
                } else if (r.actionType == 3) {
                    g_onlyLucia = !g_onlyLucia;
                    lsNotify("仅允许替换露西亚: %s", g_onlyLucia ? "开" : "关");
                } else if (r.actionType == 4) {
                    loadConfig();
                    g_catIdx = 0;
                    g_rowIdx = 0;
                    lsNotify("已重新加载 LuciaSwap.ini");
                }
            }
        }

        if (g_menuOpen) {
            blockGameInput(VH_BLOCK_KEYBOARD);
            drawMenu(rows);
        }

        WAIT(0);
    }
}

}  // namespace

BOOL WINAPI DllMain(HINSTANCE inst, DWORD reason, void*) {
    if (reason == DLL_PROCESS_ATTACH) {
        g_module = inst;
        DisableThreadLibraryCalls(inst);
        wchar_t path[MAX_PATH] = {};
        GetModuleFileNameW(inst, path, MAX_PATH);
        g_dir = path;
        auto slash = g_dir.find_last_of(L"\\/");
        if (slash != std::wstring::npos) g_dir.resize(slash);
        scriptRegister(inst, scriptMain);
        keyboardHandlerRegister(onKeyboard);
    } else if (reason == DLL_PROCESS_DETACH) {
        keyboardHandlerUnregister(onKeyboard);
        scriptUnregister(inst);
    }
    return TRUE;
}

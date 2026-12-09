// Input: ViceHook's own view of the keyboard and pads, and keeping them from
// the game while a plugin asks (blockGameInput).
//
// VIctory feeds the game's pad from GetAsyncKeyState (keyboard bindings) and
// XInputGetState (Xbox pads), both called in this process. While blocked,
// those answer "nothing pressed" (all keys; the pad's d-pad, A and B) to every
// caller but ViceHook, which calls the originals.
#define VICEHOOK_BUILDING
#include <windows.h>
#include <xinput.h>

#include <atomic>

#include "MinHook.h"
#include "core.h"
#include "../sdk/inc/main.h"

namespace {

using KeyFn = SHORT(WINAPI*)(int);
using PadFn = DWORD(WINAPI*)(DWORD, XINPUT_STATE*);
KeyFn g_key = GetAsyncKeyState;  // the original once hooked
PadFn g_pad;                     // the original XInputGetState, or null without XInput

std::atomic<uint32_t> g_block;
std::atomic<ULONGLONG> g_blockAt;
uint32_t g_blockNext;  // asked during the current tick

constexpr WORD kPadNav = XINPUT_GAMEPAD_DPAD_UP | XINPUT_GAMEPAD_DPAD_DOWN | XINPUT_GAMEPAD_DPAD_LEFT |
                         XINPUT_GAMEPAD_DPAD_RIGHT | XINPUT_GAMEPAD_A | XINPUT_GAMEPAD_B;

bool blocked(uint32_t what) {
    // A block lapses when ticks stop (pause menu, loading): never strand the player.
    return (g_block.load(std::memory_order_relaxed) & what) && GetTickCount64() - g_blockAt.load() < 500;
}

SHORT WINAPI hkKey(int vk) { return blocked(VH_BLOCK_KEYBOARD) ? 0 : g_key(vk); }

DWORD WINAPI hkPad(DWORD slot, XINPUT_STATE* state) {
    DWORD r = g_pad(slot, state);
    if (r == ERROR_SUCCESS && state && blocked(VH_BLOCK_PAD_NAV)) state->Gamepad.wButtons &= ~kPadNav;
    return r;
}

template <typename F>
bool hook(void* target, void* detour, F* original) {
    if (!target) return false;
    void* tramp = nullptr;
    if (MH_CreateHook(target, detour, &tramp) != MH_OK) return false;
    if (MH_EnableHook(target) != MH_OK) { MH_RemoveHook(target); return false; }
    *original = reinterpret_cast<F>(tramp);
    return true;
}

// Polling an empty XInput slot is slow (about a millisecond), so empty slots
// are only looked at again every two seconds.
XINPUT_STATE g_padState[XUSER_MAX_COUNT];
bool g_padOn[XUSER_MAX_COUNT];
ULONGLONG g_padRetry[XUSER_MAX_COUNT];
ULONGLONG g_padPolled;

void pollPads() {
    ULONGLONG now = GetTickCount64();
    if (!g_pad || now == g_padPolled) return;
    g_padPolled = now;
    for (DWORD i = 0; i < XUSER_MAX_COUNT; i++) {
        if (!g_padOn[i] && now < g_padRetry[i]) continue;
        g_padOn[i] = g_pad(i, &g_padState[i]) == ERROR_SUCCESS;
        if (!g_padOn[i]) g_padRetry[i] = now + 2000;
    }
}

}  // namespace

void inputStart() {
    if (!hook(reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"user32.dll"), "GetAsyncKeyState")),
              reinterpret_cast<void*>(&hkKey), &g_key))
        vhLog("input: GetAsyncKeyState not hooked, blockGameInput cannot block the keyboard");
    HMODULE x = GetModuleHandleW(L"xinput1_4.dll");
    if (!x) x = LoadLibraryW(L"xinput1_4.dll");
    void* get = x ? reinterpret_cast<void*>(GetProcAddress(x, "XInputGetState")) : nullptr;
    if (!hook(get, reinterpret_cast<void*>(&hkPad), &g_pad)) {
        g_pad = reinterpret_cast<PadFn>(get);
        vhLog("input: XInputGetState %s", get ? "not hooked, pads cannot be blocked" : "missing, no pad input");
    }
}

bool keyDownRaw(int vk) { return g_key(vk) < 0; }

WORD padButtonsRaw() {
    pollPads();
    WORD b = 0;
    for (int i = 0; i < XUSER_MAX_COUNT; i++)
        if (g_padOn[i]) b |= g_padState[i].Gamepad.wButtons;
    return b;
}

uint8_t padTriggersRaw() {
    pollPads();
    uint8_t t = 0;
    for (int i = 0; i < XUSER_MAX_COUNT; i++) {
        if (!g_padOn[i]) continue;
        if (g_padState[i].Gamepad.bLeftTrigger > XINPUT_GAMEPAD_TRIGGER_THRESHOLD) t |= 1;
        if (g_padState[i].Gamepad.bRightTrigger > XINPUT_GAMEPAD_TRIGGER_THRESHOLD) t |= 2;
    }
    return t;
}

void inputEndFrame() {
    g_block = g_blockNext;
    g_blockAt = GetTickCount64();
    g_blockNext = 0;
}

VH_API void blockGameInput(uint32_t what) { g_blockNext |= what; }

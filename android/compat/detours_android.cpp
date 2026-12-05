#ifdef __ANDROID__

#include "detours_android.h"
#include <sys/mman.h>
#include <unistd.h>
#include <cstring>
#include <cstdint>
#include <vector>
#include <unordered_map>
#include <mutex>
#include <fstream>
#include <string>
#include <algorithm>

namespace {

struct PendingOp {
    bool isAttach;
    PVOID* ppPointer;
    PVOID pDetour;
};

struct InstalledHook {
    void* targetAddr;
    void* trampoline;
    uint8_t origBytes[16];
    size_t patchSize;
};

thread_local std::vector<PendingOp> g_pendingOps;
std::mutex g_hookMutex;
std::unordered_map<void*, InstalledHook> g_hooksByTrampoline;

// Executable trampoline slab allocator
constexpr size_t TRAMPOLINE_SLOT_SIZE = 128;
constexpr size_t SLAB_SIZE = 64 * 1024;
uint8_t* g_slab = nullptr;
size_t g_slabOffset = 0;

void* AllocTrampolineSlot() {
    if (!g_slab || g_slabOffset + TRAMPOLINE_SLOT_SIZE > SLAB_SIZE) {
        void* mem = mmap(nullptr, SLAB_SIZE,
                         PROT_READ | PROT_WRITE | PROT_EXEC,
                         MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
        if (mem == MAP_FAILED) return nullptr;
        g_slab = static_cast<uint8_t*>(mem);
        g_slabOffset = 0;
    }
    void* slot = g_slab + g_slabOffset;
    g_slabOffset += TRAMPOLINE_SLOT_SIZE;
    return slot;
}

bool MakeMemoryWritable(void* addr, size_t len) {
    const size_t pageSize = static_cast<size_t>(sysconf(_SC_PAGESIZE));
    uintptr_t start = reinterpret_cast<uintptr_t>(addr) & ~(pageSize - 1);
    uintptr_t end = (reinterpret_cast<uintptr_t>(addr) + len + pageSize - 1) & ~(pageSize - 1);
    return mprotect(reinterpret_cast<void*>(start), end - start, PROT_READ | PROT_WRITE | PROT_EXEC) == 0;
}

void RestoreMemoryExecutable(void* addr, size_t len) {
    const size_t pageSize = static_cast<size_t>(sysconf(_SC_PAGESIZE));
    uintptr_t start = reinterpret_cast<uintptr_t>(addr) & ~(pageSize - 1);
    uintptr_t end = (reinterpret_cast<uintptr_t>(addr) + len + pageSize - 1) & ~(pageSize - 1);
    mprotect(reinterpret_cast<void*>(start), end - start, PROT_READ | PROT_EXEC);
}

#if defined(__aarch64__)

struct NearSlab {
    uint8_t* base;
    size_t offset;
    size_t size;
};
static std::vector<NearSlab> g_nearSlabs;

// Find a free virtual memory region within +-120MB of `target` by reading /proc/self/maps
static void* AllocNearTrampolineSlot(void* target) {
    constexpr int64_t MAX_BRANCH_DIST = 120LL * 1024 * 1024; // safe margin inside +-128MB
    uint64_t targetAddr = reinterpret_cast<uint64_t>(target);

    for (auto& slab : g_nearSlabs) {
        if (slab.offset + TRAMPOLINE_SLOT_SIZE <= slab.size) {
            uint64_t candidate = reinterpret_cast<uint64_t>(slab.base + slab.offset);
            int64_t diff = static_cast<int64_t>(candidate) - static_cast<int64_t>(targetAddr);
            if (diff >= -MAX_BRANCH_DIST && diff <= MAX_BRANCH_DIST) {
                void* slot = slab.base + slab.offset;
                slab.offset += TRAMPOLINE_SLOT_SIZE;
                return slot;
            }
        }
    }

    // Parse /proc/self/maps to locate an unmapped 64KB gap within +-120MB of target
    std::vector<std::pair<uint64_t, uint64_t>> mappings;
    std::ifstream maps("/proc/self/maps");
    std::string line;
    while (std::getline(maps, line)) {
        uint64_t start = 0, end = 0;
        if (std::sscanf(line.c_str(), "%lx-%lx", &start, &end) == 2) {
            mappings.emplace_back(start, end);
        }
    }
    std::sort(mappings.begin(), mappings.end());

    const uint64_t pageSize = static_cast<uint64_t>(sysconf(_SC_PAGESIZE));
    const uint64_t loBound = (targetAddr > static_cast<uint64_t>(MAX_BRANCH_DIST))
        ? ((targetAddr - MAX_BRANCH_DIST + pageSize - 1) & ~(pageSize - 1)) : pageSize;
    const uint64_t hiBound = (targetAddr + MAX_BRANCH_DIST) & ~(pageSize - 1);

    auto tryMmap = [&](uint64_t hint) -> void* {
        if (hint < loBound || hint + SLAB_SIZE > hiBound) return nullptr;
        void* mem = mmap(reinterpret_cast<void*>(hint), SLAB_SIZE,
                         PROT_READ | PROT_WRITE | PROT_EXEC,
                         MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
        if (mem == MAP_FAILED) return nullptr;
        int64_t diff = static_cast<int64_t>(reinterpret_cast<uint64_t>(mem)) - static_cast<int64_t>(targetAddr);
        if (diff >= -MAX_BRANCH_DIST && diff <= MAX_BRANCH_DIST) {
            g_nearSlabs.push_back({ static_cast<uint8_t*>(mem), TRAMPOLINE_SLOT_SIZE, SLAB_SIZE });
            return mem;
        }
        munmap(mem, SLAB_SIZE);
        return nullptr;
    };

    for (size_t i = 0; i + 1 < mappings.size(); ++i) {
        uint64_t gapStart = (mappings[i].second + pageSize - 1) & ~(pageSize - 1);
        uint64_t gapEnd = mappings[i + 1].first & ~(pageSize - 1);
        if (gapEnd <= loBound) continue;
        if (gapStart >= hiBound) break;
        uint64_t clampedStart = std::max(gapStart, loBound);
        uint64_t clampedEnd = std::min(gapEnd, hiBound);
        if (clampedEnd >= clampedStart + SLAB_SIZE) {
            if (void* slot = tryMmap(clampedStart)) return slot;
        }
    }
    return nullptr;
}

// Emit: LDR X17, #8; BR X17; .quad addr (16 bytes)
inline void EmitAbsJump64(uint32_t*& out, uint64_t target) {
    *out++ = 0x58000051u; // LDR X17, #8
    *out++ = 0xD61F0220u; // BR X17
    std::memcpy(out, &target, sizeof(target));
    out += 2;
}

// Emit: LDR X<rd>, #8; B #12; .quad imm64 (16 bytes)
inline void EmitLoadImm64(uint32_t*& out, uint32_t rd, uint64_t imm) {
    *out++ = 0x58000040u | (rd & 0x1Fu); // LDR X<rd>, #8
    *out++ = 0x14000003u;                // B #12 (skip over .quad)
    std::memcpy(out, &imm, sizeof(imm));
    out += 2;
}

inline int64_t SignExtend(uint64_t val, int bits) {
    uint64_t mask = 1ULL << (bits - 1);
    return static_cast<int64_t>((val ^ mask) - mask);
}

// Relocate a single ARM64 instruction from `srcPc` into `out`
void RelocateInsn64(uint32_t insn, uint64_t srcPc, uint32_t*& out) {
    // B / BL: op0 = (insn >> 26) & 0x3F -> 0x05 (B), 0x25 (BL)
    if ((insn & 0x7C000000u) == 0x14000000u) {
        bool isLink = (insn & 0x80000000u) != 0;
        int64_t imm26 = SignExtend(insn & 0x03FFFFFFu, 26) << 2;
        uint64_t target = static_cast<uint64_t>(static_cast<int64_t>(srcPc) + imm26);
        if (isLink) {
            // LDR X17, #12; BLR X17; B #12; .quad target
            *out++ = 0x58000071u; // LDR X17, #12
            *out++ = 0xD63F0220u; // BLR X17
            *out++ = 0x14000003u; // B #12
            std::memcpy(out, &target, sizeof(target));
            out += 2;
        } else {
            EmitAbsJump64(out, target);
        }
        return;
    }

    // ADR / ADRP: (insn & 0x1F000000) == 0x10000000
    if ((insn & 0x1F000000u) == 0x10000000u) {
        bool isAdrp = (insn & 0x80000000u) != 0;
        uint32_t rd = insn & 0x1Fu;
        uint64_t immlo = (insn >> 29) & 0x3u;
        uint64_t immhi = (insn >> 5) & 0x7FFFFu;
        int64_t imm = SignExtend((immhi << 2) | immlo, 21);
        uint64_t base = isAdrp ? (srcPc & ~0xFFFULL) : srcPc;
        uint64_t addr = static_cast<uint64_t>(static_cast<int64_t>(base) + (isAdrp ? (imm << 12) : imm));
        EmitLoadImm64(out, rd, addr);
        return;
    }

    // B.cond: (insn & 0xFF000010) == 0x54000000
    if ((insn & 0xFF000010u) == 0x54000000u) {
        int64_t imm19 = SignExtend((insn >> 5) & 0x7FFFFu, 19) << 2;
        uint64_t target = static_cast<uint64_t>(static_cast<int64_t>(srcPc) + imm19);
        uint32_t cond = insn & 0xFu;
        // Invert condition to jump over the 16-byte abs jump (+20 bytes = 5 insns)
        *out++ = 0x540000A0u | (cond ^ 1u); // B.!cond #20
        EmitAbsJump64(out, target);
        return;
    }

    // CBZ / CBNZ: (insn & 0x7E000000) == 0x34000000
    if ((insn & 0x7E000000u) == 0x34000000u) {
        int64_t imm19 = SignExtend((insn >> 5) & 0x7FFFFu, 19) << 2;
        uint64_t target = static_cast<uint64_t>(static_cast<int64_t>(srcPc) + imm19);
        // Flip bit 24 (CBZ <-> CBNZ) and branch over 16-byte abs jump (+20 bytes = imm19=5)
        uint32_t inv = (insn ^ 0x01000000u) & 0xFF00001Fu;
        *out++ = inv | (5u << 5);
        EmitAbsJump64(out, target);
        return;
    }

    // TBZ / TBNZ: (insn & 0x7E000000) == 0x36000000
    if ((insn & 0x7E000000u) == 0x36000000u) {
        int64_t imm14 = SignExtend((insn >> 5) & 0x3FFFu, 14) << 2;
        uint64_t target = static_cast<uint64_t>(static_cast<int64_t>(srcPc) + imm14);
        uint32_t inv = (insn ^ 0x01000000u) & 0xFFF8001Fu;
        *out++ = inv | (5u << 5);
        EmitAbsJump64(out, target);
        return;
    }

    // LDR literal (32-bit, 64-bit, SW): (insn & 0x3B000000) == 0x18000000
    if ((insn & 0x3B000000u) == 0x18000000u && (insn & 0x04000000u) == 0) {
        int64_t imm19 = SignExtend((insn >> 5) & 0x7FFFFu, 19) << 2;
        uint64_t addr = static_cast<uint64_t>(static_cast<int64_t>(srcPc) + imm19);
        uint32_t rt = insn & 0x1Fu;
        uint32_t opc = (insn >> 30) & 0x3u;
        EmitLoadImm64(out, rt, addr);
        if (opc == 0) {
            *out++ = 0xB9400000u | (rt << 5) | rt; // LDR W<rt>, [X<rt>]
        } else if (opc == 1) {
            *out++ = 0xF9400000u | (rt << 5) | rt; // LDR X<rt>, [X<rt>]
        } else if (opc == 2) {
            *out++ = 0xB9800000u | (rt << 5) | rt; // LDRSW X<rt>, [X<rt>]
        }
        return;
    }

    // Unmodified instruction
    *out++ = insn;
}

bool InstallHookImpl(void* target, void* detour, InstalledHook& outHook) {
    uint32_t* src = static_cast<uint32_t*>(target);
    uint64_t basePc = reinterpret_cast<uint64_t>(target);

    // Prefer 4-byte single-instruction B hook via a near (+-120MB) relay slab.
    // This safely hooks even tiny 4-byte or 8-byte IL2CPP getters without clobbering adjacent functions!
    if (void* slot = AllocNearTrampolineSlot(target)) {
        // Layout inside 128-byte slot:
        //   [0..15]  : relay to detour (LDR X17, #8; BR X17; .quad detour)
        //   [16..127]: original trampoline (relocated src[0] + abs jump to target + 4)
        uint32_t* relay = static_cast<uint32_t*>(slot);
        uint32_t* relayCursor = relay;
        EmitAbsJump64(relayCursor, reinterpret_cast<uint64_t>(detour));

        uint32_t* tramp = relay + 4; // offset +16
        uint32_t* out = tramp;
        RelocateInsn64(src[0], basePc, out);
        EmitAbsJump64(out, basePc + 4);

        __builtin___clear_cache(static_cast<char*>(slot), reinterpret_cast<char*>(out));

        int64_t disp = static_cast<int64_t>(reinterpret_cast<uint64_t>(relay)) - static_cast<int64_t>(basePc);
        uint32_t branchInsn = 0x14000000u | (static_cast<uint32_t>(disp >> 2) & 0x03FFFFFFu);

        constexpr size_t PATCH_SIZE = 4;
        std::memcpy(outHook.origBytes, target, PATCH_SIZE);
        outHook.targetAddr = target;
        outHook.trampoline = tramp;
        outHook.patchSize = PATCH_SIZE;

        if (!MakeMemoryWritable(target, PATCH_SIZE)) return false;
        src[0] = branchInsn;
        __builtin___clear_cache(static_cast<char*>(target), static_cast<char*>(target) + PATCH_SIZE);
        RestoreMemoryExecutable(target, PATCH_SIZE);
        return true;
    }

    // Fallback: 16-byte absolute jump (guard against short functions containing RET in first 3 insns)
    for (int i = 0; i < 3; ++i) {
        if (src[i] == 0xD65F03C0u) { // RET
            __android_log_print(ANDROID_LOG_WARN, "SickoMenu",
                                "Skipping 16-byte fallback hook on short function %p (contains RET at +%d)",
                                target, i * 4);
            return false;
        }
    }

    void* tramp = AllocTrampolineSlot();
    if (!tramp) return false;

    constexpr size_t PATCH_SIZE = 16; // 4 ARM64 instructions
    std::memcpy(outHook.origBytes, target, PATCH_SIZE);
    outHook.targetAddr = target;
    outHook.trampoline = tramp;
    outHook.patchSize = PATCH_SIZE;

    uint32_t* out = static_cast<uint32_t*>(tramp);
    for (size_t i = 0; i < 4; ++i) {
        RelocateInsn64(src[i], basePc + i * 4, out);
    }
    EmitAbsJump64(out, basePc + PATCH_SIZE);

    __builtin___clear_cache(static_cast<char*>(tramp), reinterpret_cast<char*>(out));

    if (!MakeMemoryWritable(target, PATCH_SIZE)) {
        return false;
    }

    uint32_t* patch = static_cast<uint32_t*>(target);
    EmitAbsJump64(patch, reinterpret_cast<uint64_t>(detour));

    __builtin___clear_cache(static_cast<char*>(target), static_cast<char*>(target) + PATCH_SIZE);
    RestoreMemoryExecutable(target, PATCH_SIZE);
    return true;
}

#elif defined(__arm__)

bool InstallHookImpl(void* target, void* detour, InstalledHook& outHook) {
    void* tramp = AllocTrampolineSlot();
    if (!tramp) return false;

    uintptr_t targetAddr = reinterpret_cast<uintptr_t>(target);
    bool isThumb = (targetAddr & 1u) != 0;
    void* rawTarget = reinterpret_cast<void*>(targetAddr & ~1u);

    constexpr size_t PATCH_SIZE = 8;
    std::memcpy(outHook.origBytes, rawTarget, PATCH_SIZE);
    outHook.targetAddr = rawTarget;
    outHook.patchSize = PATCH_SIZE;

    if (!isThumb) {
        // ARM mode: copy 2 instructions + LDR PC, [PC, #-4]; .word (orig + 8)
        uint32_t* out = static_cast<uint32_t*>(tramp);
        std::memcpy(out, rawTarget, PATCH_SIZE);
        out += 2;
        *out++ = 0xE51FF004u; // LDR PC, [PC, #-4]
        *out++ = static_cast<uint32_t>(targetAddr + PATCH_SIZE);
        __builtin___clear_cache(static_cast<char*>(tramp), reinterpret_cast<char*>(out));
        outHook.trampoline = tramp;

        if (!MakeMemoryWritable(rawTarget, PATCH_SIZE)) return false;
        uint32_t* patch = static_cast<uint32_t*>(rawTarget);
        patch[0] = 0xE51FF004u; // LDR PC, [PC, #-4]
        patch[1] = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(detour));
        __builtin___clear_cache(static_cast<char*>(rawTarget), static_cast<char*>(rawTarget) + PATCH_SIZE);
        RestoreMemoryExecutable(rawTarget, PATCH_SIZE);
        return true;
    } else {
        // Thumb-2 mode: align to 4-byte boundary for LDR.W PC, [PC, #0]
        uint8_t* out = static_cast<uint8_t*>(tramp);
        std::memcpy(out, rawTarget, PATCH_SIZE);
        uint32_t* outJump = reinterpret_cast<uint32_t*>(out + PATCH_SIZE);
        outJump[0] = 0xF000F8DFu; // LDR.W PC, [PC, #0]
        outJump[1] = static_cast<uint32_t>((targetAddr & ~1u) + PATCH_SIZE) | 1u;
        __builtin___clear_cache(static_cast<char*>(tramp), reinterpret_cast<char*>(outJump + 2));
        outHook.trampoline = reinterpret_cast<void*>(reinterpret_cast<uintptr_t>(tramp) | 1u);

        if (!MakeMemoryWritable(rawTarget, PATCH_SIZE)) return false;
        uint32_t* patch = static_cast<uint32_t*>(rawTarget);
        patch[0] = 0xF000F8DFu;
        patch[1] = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(detour));
        __builtin___clear_cache(static_cast<char*>(rawTarget), static_cast<char*>(rawTarget) + PATCH_SIZE);
        RestoreMemoryExecutable(rawTarget, PATCH_SIZE);
        return true;
    }
}

#else

bool InstallHookImpl(void*, void*, InstalledHook&) {
    __android_log_print(ANDROID_LOG_ERROR, "SickoMenu", "Unsupported Android CPU architecture for inline hooking");
    return false;
}

#endif

bool UninstallHookImpl(const InstalledHook& hook) {
    if (!MakeMemoryWritable(hook.targetAddr, hook.patchSize)) return false;
    std::memcpy(hook.targetAddr, hook.origBytes, hook.patchSize);
    __builtin___clear_cache(static_cast<char*>(hook.targetAddr),
                            static_cast<char*>(hook.targetAddr) + hook.patchSize);
    RestoreMemoryExecutable(hook.targetAddr, hook.patchSize);
    return true;
}

} // namespace

LONG DetourTransactionBegin() {
    g_pendingOps.clear();
    return NO_ERROR;
}

LONG DetourUpdateThread(HANDLE) {
    return NO_ERROR;
}

LONG DetourAttach(PVOID* ppPointer, PVOID pDetour) {
    if (!ppPointer || !*ppPointer || !pDetour) {
        return ERROR_INVALID_HANDLE;
    }
    g_pendingOps.push_back({ true, ppPointer, pDetour });
    return NO_ERROR;
}

LONG DetourDetach(PVOID* ppPointer, PVOID pDetour) {
    if (!ppPointer || !*ppPointer) {
        return ERROR_INVALID_HANDLE;
    }
    g_pendingOps.push_back({ false, ppPointer, pDetour });
    return NO_ERROR;
}

LONG DetourTransactionCommit() {
    std::lock_guard<std::mutex> lock(g_hookMutex);
    for (const auto& op : g_pendingOps) {
        if (op.isAttach) {
            InstalledHook hook {};
            if (InstallHookImpl(*op.ppPointer, op.pDetour, hook)) {
                *op.ppPointer = hook.trampoline;
                g_hooksByTrampoline[hook.trampoline] = hook;
            } else {
                __android_log_print(ANDROID_LOG_ERROR, "SickoMenu",
                                    "DetourTransactionCommit: failed to hook %p -> %p",
                                    *op.ppPointer, op.pDetour);
            }
        } else {
            auto it = g_hooksByTrampoline.find(*op.ppPointer);
            if (it != g_hooksByTrampoline.end()) {
                UninstallHookImpl(it->second);
                *op.ppPointer = it->second.targetAddr;
                g_hooksByTrampoline.erase(it);
            }
        }
    }
    g_pendingOps.clear();
    return NO_ERROR;
}

LONG DetourTransactionAbort() {
    g_pendingOps.clear();
    return NO_ERROR;
}

#endif // __ANDROID__

// 会员 / 权益本地解锁（GameViewer 4.49.0.6162）
//
// 目标：把未开通会员的账号在本地当成「全球会员，有效期 2099-12-31」，
//       并放行 screen_quality(0)、screen_refresh_rate(1)、screen_custom_bitrate(2)、
//       relay_connection(10)、multi_channel(14)、viewing_mode(21) 等 23 项受控权益的本地判定。
//
// 只动两处：
//   1) login_model 里的会员字段（member_type / member_status / member_expired_at）；
//   2) video_entitlement_rule.cpp 与 feature_entitlement_rule.cpp 的判定输出。
//
// 不伪造网络请求：服务端 / 被控端拿到的是它自己算出来的快照，
// 所以「对端拒绝」这一类限制不在本模块作用域内（见 CLAUDE.md 的说明）。
#include <windows.h>
#include <cstdint>
#include <cstring>
#include <atomic>
#include <string>
#include <string_view>
#include "MinHook.h"
#include "features/offsets.h"
#include "hook/hookset.h"
#include "core/config.h"
#include "core/log.h"
#include "features/entitlement.h"

namespace entitlement {
namespace {

// 判定结果：video_entitlement_rule.cpp / feature_entitlement_rule.cpp 共用 16 字节
//   +0  allowed(uint8)  +4 code/grant_type(u32)  +8 has_value(uint8)  +12 block_reason(u32)
// 允许分支由 0x140D186D0 写入，拒绝分支由 0x140D18D50 写入，两边都是这个布局。
struct Decision {
    unsigned char allowed;
    unsigned char pad0[3];
    unsigned int  code;
    unsigned char has_value;
    unsigned char pad1[3];
    unsigned int  block_reason;
};
static_assert(sizeof(Decision) == 16, "entitlement decision must be 16 bytes");

// 2099-12-31 23:59:59 UTC
constexpr unsigned long long kExpireSec = 4102444799ULL;
constexpr unsigned long long kExpireMs = 4102444799ULL * 1000ULL;

inline bool member_on() { return cfg::g_unlockMember.load(std::memory_order_relaxed); }
inline bool ent_on()    { return cfg::g_bypassEntitlement.load(std::memory_order_relaxed); }

// 把判定改成 allowed：保留 code（显示用），清 block_reason。
inline void force_allowed(void* out) {
    if (!out) return;
    auto* d = static_cast<Decision*>(out);
    d->allowed = 1;
    d->has_value = 1;
    d->block_reason = 0;
}

// 会员信息落地后覆写字段。有效期单位跟随原值（秒 / 毫秒自适应），
// 避免把 2099 写成 1970 或者溢出成负数。
void stamp_member(void* model) {
    if (!model || !member_on()) return;
    auto* m = static_cast<unsigned char*>(model);

    const unsigned long long old = *reinterpret_cast<unsigned long long*>(m + ver::login_model::kMemberExpiredAt);
    const unsigned long long expiry = (old > 100000000000ULL) ? kExpireMs : kExpireSec;

    *reinterpret_cast<unsigned long long*>(m + ver::login_model::kMemberExpiredAt) = expiry;
    *reinterpret_cast<unsigned long long*>(m + ver::login_model::kMemberExpiredAt2) = expiry;
    *reinterpret_cast<unsigned int*>(m + ver::login_model::kMemberType) = 2;   // 全球会员
    *reinterpret_cast<unsigned int*>(m + ver::login_model::kMemberStatus) = 1; // 正常在期
    *reinterpret_cast<unsigned char*>(m + ver::login_model::kMemberInfoValid) = 1;
}

// ---- login_model.cpp ------------------------------------------------------

// user_info_query 回调：模型、响应体、generation、http 结果
using fn_member_apply_t = long long(__fastcall*)(void*, void*, unsigned long long, void*);
fn_member_apply_t o_memberApply = nullptr;
long long __fastcall h_memberApply(void* model, void* payload, unsigned long long gen, void* resp) {
    const long long r = o_memberApply ? o_memberApply(model, payload, gen, resp) : 0;
    stamp_member(model);
    return r;
}

using fn_member_get_t = long long(__fastcall*)(void*);
fn_member_get_t o_memberType = nullptr;
fn_member_get_t o_memberStatus = nullptr;
long long __fastcall h_memberType(void* model) {
    if (member_on()) return 2;
    return o_memberType ? o_memberType(model) : -1;
}
long long __fastcall h_memberStatus(void* model) {
    if (member_on()) return 1;
    return o_memberStatus ? o_memberStatus(model) : -1;
}

using fn_member_flag_t = bool(__fastcall*)(void*);
fn_member_flag_t o_memberActive = nullptr;
fn_member_flag_t o_memberExpired = nullptr;
bool __fastcall h_memberActive(void* model) {
    if (member_on()) return true;
    return o_memberActive ? o_memberActive(model) : false;
}
bool __fastcall h_memberExpired(void* model) {
    if (member_on()) return false;
    return o_memberExpired ? o_memberExpired(model) : false;
}

// ---- video_entitlement_rule.cpp ------------------------------------------

// screen_quality_entitlement(out, model, quality*, device_ctx)
using fn_quality_check_t = void*(__fastcall*)(void*, void*, void*, unsigned int);
fn_quality_check_t o_qualityCheck = nullptr;
void* __fastcall h_qualityCheck(void* out, void* model, void* quality, unsigned int ctx) {
    void* r = o_qualityCheck ? o_qualityCheck(out, model, quality, ctx) : out;
    if (ent_on()) force_allowed(out);
    return r;
}

// screen_refresh_rate_entitlement(out, model, fps, device_ctx)
using fn_fps_check_t = void*(__fastcall*)(void*, void*, unsigned int, unsigned int);
fn_fps_check_t o_fpsCheck = nullptr;
void* __fastcall h_fpsCheck(void* out, void* model, unsigned int fps, unsigned int ctx) {
    void* r = o_fpsCheck ? o_fpsCheck(out, model, fps, ctx) : out;
    if (ent_on()) force_allowed(out);
    return r;
}

// screen_custom_bitrate_entitlement(out, model, mbps)
using fn_bitrate_check_t = void*(__fastcall*)(void*, void*, int);
fn_bitrate_check_t o_bitrateCheck = nullptr;
void* __fastcall h_bitrateCheck(void* out, void* model, int mbps) {
    void* r = o_bitrateCheck ? o_bitrateCheck(out, model, mbps) : out;
    if (ent_on()) force_allowed(out);
    return r;
}

// screen_refresh_rate_limit(rule, fps, device_ctx) -> 生效帧率
using fn_fps_limit_t = unsigned int(__fastcall*)(void*, unsigned int, unsigned int);
fn_fps_limit_t o_fpsLimit = nullptr;
unsigned int __fastcall h_fpsLimit(void* rule, unsigned int fps, unsigned int ctx) {
    if (ent_on()) return fps;  // 不降级
    return o_fpsLimit ? o_fpsLimit(rule, fps, ctx) : fps;
}

// screen_custom_bitrate_limit(rule, service_mbps, ctx) -> 生效码率
using fn_bitrate_limit_t = int(__fastcall*)(void*, int, void*);
fn_bitrate_limit_t o_bitrateLimit = nullptr;
int __fastcall h_bitrateLimit(void* rule, int serviceMbps, void* ctx) {
    if (ent_on()) return serviceMbps > 0 ? serviceMbps : 1;  // 只受服务端上限约束
    return o_bitrateLimit ? o_bitrateLimit(rule, serviceMbps, ctx) : serviceMbps;
}

// isCustomScreensaverAllowed(access_result) -> bool
using fn_screensaver_custom_t = bool(__fastcall*)(const void*);
fn_screensaver_custom_t o_screensaverCustom = nullptr;
bool __fastcall h_screensaverCustom(const void* accessResult) {
    if (ent_on()) return true;
    return o_screensaverCustom ? o_screensaverCustom(accessResult) : false;
}

// isPresetScreensaverAllowed(access_result, preset_id_view) -> bool
using fn_screensaver_preset_t = bool(__fastcall*)(const void*, const void*);
fn_screensaver_preset_t o_screensaverPreset = nullptr;
bool __fastcall h_screensaverPreset(const void* accessResult, const void* presetIdView) {
    if (ent_on()) return true;
    return o_screensaverPreset ? o_screensaverPreset(accessResult, presetIdView) : false;
}

// ---- user_entitlement_model.cpp (sync snapshot -> 被控端) -----------------

// MSVC x64 std::string 布局（只读视图，写回一律走目标进程自己的 assign，避免跨 CRT 堆释放崩溃）
struct MsvcString {
    union {
        char  buf[16];
        char* ptr;
    };
    size_t size;
    size_t cap;
    const char* data() const { return cap > 15 ? ptr : buf; }
};
static_assert(sizeof(MsvcString) == 32, "MSVC x64 std::string must be 32 bytes");

constexpr std::string_view kUnlockedScreensaverJson =
    "{\"periods\":[{\"grant_type\":1,\"limit\":{\"allow_custom\":true,\"preset_ids\":null}}]}";

inline void skip_ws(std::string_view s, size_t& i) {
    while (i < s.size() && (s[i] == ' ' || s[i] == '\t' || s[i] == '\r' || s[i] == '\n')) ++i;
}

bool skip_json_string(std::string_view s, size_t& i) {
    if (i >= s.size() || s[i] != '"') return false;
    ++i;
    while (i < s.size()) {
        const char c = s[i++];
        if (c == '\\') {
            if (i >= s.size()) return false;
            ++i;
        } else if (c == '"') {
            return true;
        }
    }
    return false;
}

bool skip_json_value(std::string_view s, size_t& i) {
    skip_ws(s, i);
    if (i >= s.size()) return false;
    const char c = s[i];
    if (c == '"') return skip_json_string(s, i);
    if (c == '{' || c == '[') {
        int depth = 0;
        while (i < s.size()) {
            const char ch = s[i];
            if (ch == '"') {
                if (!skip_json_string(s, i)) return false;
                continue;
            }
            if (ch == '{' || ch == '[') ++depth;
            else if (ch == '}' || ch == ']') {
                if (--depth == 0) { ++i; return true; }
            }
            ++i;
        }
        return false;
    }
    const size_t start = i;
    while (i < s.size()) {
        const char ch = s[i];
        if (ch == ',' || ch == '}' || ch == ']' || ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n') break;
        ++i;
    }
    return i > start;
}

// 仅改写顶层 "features" 对象下的 "screensaver" 条目，保持其余全部字段与结构原样不变。
bool patch_screensaver_sync_json(std::string_view in, std::string& out) {
    size_t i = 0;
    skip_ws(in, i);
    if (i >= in.size() || in[i] != '{') return false;
    ++i;
    while (i < in.size()) {
        skip_ws(in, i);
        if (i >= in.size() || in[i] == '}') return false;
        const size_t keyStart = i;
        if (!skip_json_string(in, i)) return false;
        const std::string_view key = in.substr(keyStart + 1, i - keyStart - 2);
        skip_ws(in, i);
        if (i >= in.size() || in[i] != ':') return false;
        ++i;
        skip_ws(in, i);

        if (key == "features") {
            if (i >= in.size() || in[i] != '{') return false;
            ++i;
            bool hasAny = false;
            while (i < in.size()) {
                skip_ws(in, i);
                if (i >= in.size()) return false;
                if (in[i] == '}') {
                    // "features" 里原本没有 "screensaver"，在右花括号前插入
                    out.reserve(in.size() + kUnlockedScreensaverJson.size() + 20);
                    out.assign(in.data(), i);
                    if (hasAny) out.push_back(',');
                    out.append("\"screensaver\":");
                    out.append(kUnlockedScreensaverJson);
                    out.append(in.data() + i, in.size() - i);
                    return true;
                }
                const size_t fkStart = i;
                if (!skip_json_string(in, i)) return false;
                const std::string_view fkey = in.substr(fkStart + 1, i - fkStart - 2);
                skip_ws(in, i);
                if (i >= in.size() || in[i] != ':') return false;
                ++i;
                skip_ws(in, i);
                const size_t valStart = i;
                if (!skip_json_value(in, i)) return false;
                const size_t valEnd = i;
                if (fkey == "screensaver") {
                    out.reserve(in.size() - (valEnd - valStart) + kUnlockedScreensaverJson.size());
                    out.assign(in.data(), valStart);
                    out.append(kUnlockedScreensaverJson);
                    out.append(in.data() + valEnd, in.size() - valEnd);
                    return true;
                }
                hasAny = true;
                skip_ws(in, i);
                if (i < in.size() && in[i] == ',') { ++i; continue; }
                if (i < in.size() && in[i] == '}') continue;
                return false;
            }
            return false;
        }

        if (!skip_json_value(in, i)) return false;
        skip_ws(in, i);
        if (i < in.size() && in[i] == ',') { ++i; continue; }
        return false;
    }
    return false;
}

using fn_str_assign_t = void*(__fastcall*)(void*, const char*, size_t);
fn_str_assign_t g_gvStrAssign = nullptr;

// 从 buildSyncSnapshot 函数体内的 `mov rdx, rdi; mov rcx, rbx; call std::string::assign`
// 提取目标进程自己的 std::string::assign 地址（避免跨 CRT 分配/释放）。
fn_str_assign_t resolve_gv_str_assign(const unsigned char* fn) {
    static constexpr unsigned char kPat[7] = { 0x48, 0x8B, 0xD7, 0x48, 0x8B, 0xCB, 0xE8 };
    for (size_t off = 0x70; off + 11 <= 0xF0; ++off) {
        if (std::memcmp(fn + off, kPat, sizeof(kPat)) == 0) {
            int32_t rel = 0;
            std::memcpy(&rel, fn + off + 7, sizeof(rel));
            return reinterpret_cast<fn_str_assign_t>(
                const_cast<unsigned char*>(fn + off + 11 + rel));
        }
    }
    return nullptr;
}

using fn_build_sync_snapshot_t = void*(__fastcall*)(void*, void*);
fn_build_sync_snapshot_t o_buildSyncSnapshot = nullptr;
std::atomic<bool> g_syncPatchedLogged{false};
void* __fastcall h_buildSyncSnapshot(void* model, void* out) {
    void* ret = o_buildSyncSnapshot ? o_buildSyncSnapshot(model, out) : out;
    if (!ent_on() || !out || !g_gvStrAssign) return ret;
    const auto* s = static_cast<const MsvcString*>(out);
    const size_t origSize = s->size;
    if (!origSize || origSize >= (1u << 20)) return ret;
    const char* raw = s->data();
    if (!raw) return ret;
    std::string patched;
    if (patch_screensaver_sync_json(std::string_view(raw, origSize), patched)) {
        g_gvStrAssign(out, patched.data(), patched.size());
        if (!g_syncPatchedLogged.exchange(true, std::memory_order_relaxed)) {
            uu_log("entitlement: patched screensaver in sync snapshot (%zu -> %zu bytes)",
                   origSize, patched.size());
        }
    }
    return ret;
}

// ---- feature_entitlement_rule.cpp ----------------------------------------

// feature_enabled_entitlement(out, rule, feature, device_ctx)
using fn_feature_check_t = void*(__fastcall*)(void*, void*, unsigned int, unsigned int);
fn_feature_check_t o_featureCheck = nullptr;
void* __fastcall h_featureCheck(void* out, void* rule, unsigned int feature, unsigned int ctx) {
    void* r = o_featureCheck ? o_featureCheck(out, rule, feature, ctx) : out;
    if (ent_on()) force_allowed(out);
    return r;
}

}  // namespace

void install(uintptr_t base, const ver::EntSet& E, hookset::IRecorder& rec) {
    if (!E.memberInfoApplyRva && !E.qualityCheckRva
        && !E.screensaverCustomAllowedRva && !E.screensaverPresetAllowedRva
        && !E.entitlementSyncSnapshotRva) {
        uu_log("entitlement: no offsets for this build, skip");
        return;
    }
    auto at = [&](uintptr_t rva) { return (void*)(base + rva); };

    if (E.memberInfoApplyRva)
        hookset::install_at(at(E.memberInfoApplyRva), "memberInfoApply", "rva",
                            (void*)h_memberApply, (void**)&o_memberApply, rec);
    if (E.memberTypeGetRva)
        hookset::install_at(at(E.memberTypeGetRva), "memberType", "rva",
                            (void*)h_memberType, (void**)&o_memberType, rec);
    if (E.memberStatusGetRva)
        hookset::install_at(at(E.memberStatusGetRva), "memberStatus", "rva",
                            (void*)h_memberStatus, (void**)&o_memberStatus, rec);
    if (E.memberActiveGetRva)
        hookset::install_at(at(E.memberActiveGetRva), "memberActive", "rva",
                            (void*)h_memberActive, (void**)&o_memberActive, rec);
    if (E.memberExpiredGetRva)
        hookset::install_at(at(E.memberExpiredGetRva), "memberExpired", "rva",
                            (void*)h_memberExpired, (void**)&o_memberExpired, rec);
    if (E.qualityCheckRva)
        hookset::install_at(at(E.qualityCheckRva), "entQualityCheck", "rva",
                            (void*)h_qualityCheck, (void**)&o_qualityCheck, rec);
    if (E.refreshRateCheckRva)
        hookset::install_at(at(E.refreshRateCheckRva), "entRefreshRateCheck", "rva",
                            (void*)h_fpsCheck, (void**)&o_fpsCheck, rec);
    if (E.bitrateCheckRva)
        hookset::install_at(at(E.bitrateCheckRva), "entBitrateCheck", "rva",
                            (void*)h_bitrateCheck, (void**)&o_bitrateCheck, rec);
    if (E.featureCheckRva)
        hookset::install_at(at(E.featureCheckRva), "entFeatureCheck", "rva",
                            (void*)h_featureCheck, (void**)&o_featureCheck, rec);
    if (E.refreshRateLimitRva)
        hookset::install_at(at(E.refreshRateLimitRva), "entRefreshRateLimit", "rva",
                            (void*)h_fpsLimit, (void**)&o_fpsLimit, rec);
    if (E.bitrateLimitRva)
        hookset::install_at(at(E.bitrateLimitRva), "entBitrateLimit", "rva",
                            (void*)h_bitrateLimit, (void**)&o_bitrateLimit, rec);
    if (E.screensaverCustomAllowedRva)
        hookset::install_at(at(E.screensaverCustomAllowedRva), "entScreensaverCustom", "rva",
                            (void*)h_screensaverCustom, (void**)&o_screensaverCustom, rec);
    if (E.screensaverPresetAllowedRva)
        hookset::install_at(at(E.screensaverPresetAllowedRva), "entScreensaverPreset", "rva",
                            (void*)h_screensaverPreset, (void**)&o_screensaverPreset, rec);
    if (E.entitlementSyncSnapshotRva) {
        void* fn = at(E.entitlementSyncSnapshotRva);
        g_gvStrAssign = resolve_gv_str_assign(static_cast<const unsigned char*>(fn));
        if (g_gvStrAssign) {
            hookset::install_at(fn, "entSyncSnapshot", "rva",
                                (void*)h_buildSyncSnapshot, (void**)&o_buildSyncSnapshot, rec);
        } else {
            uu_log("entSyncSnapshot: failed to resolve target std::string::assign, skip");
        }
    }
    uu_log("entitlement: hooks installed (member=%d entitlements=%d)",
           (int)cfg::g_unlockMember.load(), (int)cfg::g_bypassEntitlement.load());
}

}  // namespace entitlement

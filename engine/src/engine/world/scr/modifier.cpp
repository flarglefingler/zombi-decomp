#include "scr/modifier.h"

#include <cstdlib>
#include <vector>
#include "big/archive.h"
#include "core/log.h"
#include "wor/objects.h"

namespace scr {

Modifier::Modifier(const big::Library& library, wor::Objects& world,
                   u32 instanceKey, u32 worldKey)
    : obj::Modifier(0, instanceKey, worldKey),
      program_(Program::load(library, instanceKey)), host_(world) {
    host_.setScriptModifier(this);
}

void Modifier::init() {
    if (!runtime_) runtime_ = std::make_unique<Runtime>(program_, &host_);
    else runtime_->reset();
    runtime_->setSectionInactive([this](u16 sector) { return host_.sectionInactive(sector); });
    stopped_ = false;
    lastResult_ = {};
}

void Modifier::apply(f32 dt) {
    if (!applied() || !runtime_ || stopped_) return;
    std::vector<u32> previous;
    if (std::getenv("ZD_SCR_TRACE"))
        for (const auto& state : runtime_->rules().entries()) previous.push_back(state.flags);
    lastResult_ = runtime_->tick(dt);
    if (!previous.empty()) {
        const auto& states = runtime_->rules().entries();
        for (size_t index = 0; index < states.size(); ++index)
            if ((previous[index] ^ states[index].flags) & 3u)
                LOG_INFO("SCR %08X rule %s flags %X -> %X", fileKey(),
                         states[index].rule->name.c_str(), previous[index], states[index].flags);
    }
    if (!lastResult_.ok()) {
        stopped_ = true;
        LOG_WARN("SCR %08X (%s) stopped at word %zu, opcode %08X: %s", fileKey(),
                 lastResult_.context.c_str(), lastResult_.evaluation.nextWord,
                 lastResult_.evaluation.opcode, lastResult_.evaluation.reason.c_str());
    }
}

void Modifier::zd_Reinit() {
    if (runtime_) runtime_->reinitWorld();
}

void Modifier::zd_ReinitInit() {}  // 0xC902D0 +0xCC: generic no-op, not 0x6178A0.

}  // namespace scr

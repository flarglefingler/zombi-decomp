#include "Rabbids/Save/SaveManager/save_manager.h"

#include <algorithm>

#include "Gear/Logging/Log.h"
#include "Rabbids/Flow/GameFlow/GameFlow.h"
#include "Rabbids/Flow/Universe.h"
#include "Rabbids/Library/Interfaces.h"
#include "Rabbids/Save/Records/Records.h"

namespace Rabbids {
namespace {
constexpr i32 kOperationStates[] = {0x11, 0xA, 0xB, 0xC, 0xD, 0xE, 0xF, 0x10};

void saving(bool on) {
    if (Universe* universe = Universe::instance()) universe->gameFlow().savingTextSet(on);
}

std::string slotFile(const char* type, u32 slot) { return std::string("ZombiU_") + type + "_" + std::to_string(slot); }
}  // namespace

void SaveManager::machineBuild() {
    // 0x101BBC70: the same hierarchical states and transition registration order.
    machine_.stateAdd(4, -1);
    machine_.stateAdd(5, 4);
    machine_.stateAdd(6, 4);
    machine_.transitionAdd(5, 6, 6);
    machine_.stateAdd(7, 6, [this](f32) { operationEnter(7); }, [this](f32) { operationExit(7); });
    machine_.transitionAdd(7, 8, 7, [this] { return globalLoaded_; });  // 0x101BCE50
    machine_.transitionAdd(7, 5, 7);
    machine_.transitionAdd(7, 7, 8, {}, [this](f32) { jobSuccess(); });
    machine_.transitionAdd(7, 7, 9, {}, [this](f32) { jobFailure(); });
    machine_.stateAdd(8, 6);
    machine_.stateAdd(9, 8);
    for (size_t i = 0; i < std::size(kOperationStates); ++i) {
        machine_.transitionAdd(9, kOperationStates[i], 2, [this, i] { return requests_[i] != 0; });
    }

    for (i32 state = 10; state <= 17; ++state) {
        machine_.stateAdd(
            state, 8, [this, state](f32) { operationEnter(state); }, [this, state](f32) { operationExit(state); });
        if (state != 17) {
            machine_.transitionAdd(state, state, 8, {}, [this](f32) { jobSuccess(); });
            machine_.transitionAdd(state, state, 9, {}, [this](f32) { jobFailure(); });
        }

        machine_.transitionAdd(state, state == 17 ? 5 : 9, 7);
    }
}

void SaveManager::init() {
    // 0x101BCE60. A user activation (event 6) starts the global read/list sequence.
    machine_.reset();
    requests_.fill(0);
    jobsClear();
    infoBuffer_.clear();
    profileBuffer_.clear();
    listedFiles_.clear();
    slotInfos_ = {};
    slot_ = 0;
    globalLoaded_ = false;
    versusPresent_ = false;
    listed_ = false;
    hasProfile_ = false;
    saving(false);
    machine_.start();
}

bool SaveManager::busy() const {
    // 0x101BD0E0: EC4 is not included; ECC is added twice in the original.
    const u32 pending =
        requests_[0] + requests_[1] + requests_[2] + requests_[4] + requests_[5] * 2 + requests_[6] + requests_[7];
    return (active() && (pending != 0 || !machine_.currentIs(9))) ||
           (g_savegame_SaveInterface && g_savegame_SaveInterface->busy());
}

void SaveManager::queue(Job::Kind kind, i32 id, const char* name, std::vector<u8>* buffer) {
    Job job{kind};
    job.id = id;
    job.name = name;
    job.destination = buffer;
    if (kind == Job::kWrite && buffer) job.payload = *buffer;
    jobs_.push_back(std::move(job));
}

void SaveManager::jobsClear() {
    // 0x101BB5A0: delete both the pending list and the current job.
    jobs_.clear();
    currentJob_.reset();
}

void SaveManager::queueGlobalWrite(i32 firstId) {
    profileBuffer_ = g_reflx_IdentifiableServicesInterface->write(global_, global_.hash, 1, 0xFF);
    queue(Job::kDelay, firstId);
    queue(Job::kBegin, firstId + 1);
    queue(Job::kWrite, firstId + 2, "ZombiU_global", &profileBuffer_);
    queue(Job::kCommit, firstId + 3);
    saving(true);
}

void SaveManager::operationEnter(i32 state) {
    switch (state) {
        case 7:  // 0x101BEF80
            queue(Job::kSelect, 0);
            listed_ = false;
            break;
        case 0xA:  // 0x101BED50
            profileBuffer_ = g_reflx_IdentifiableServicesInterface->write(global_, global_.hash, 1, 0xFF);
            queue(Job::kDelay, -1);
            queue(Job::kConfigure, -1);  // 0x101BB890: this PC job's three virtual bodies are no-ops/success
            queue(Job::kBegin, 0);
            queue(Job::kWrite, 1, "ZombiU_global", &profileBuffer_);
            queue(Job::kCommit, 2);
            requests_[1] = 0;
            saving(true);

            break;
        case 0xB:  // 0x101BEA60
            queue(Job::kEnumerate, -1);
            break;
        case 0xC:  // 0x101BEAE0
            queue(Job::kDelay, -1);
            queue(Job::kConfigure, -1);
            queue(Job::kBegin, 0);
            queue(Job::kDelete, 1, slotFile("info", slot_).c_str());
            queue(Job::kDelete, 2, slotFile("data", slot_).c_str());
            queue(Job::kCommit, 3);
            saving(true);

            break;
        case 0xD:  // 0x101BF100: serialize at entry, before the delay or any file job.
            profileFilesPrepare();
            queue(Job::kDelay, -1);
            queue(Job::kConfigure, -1);
            queue(Job::kBegin, 0);
            queue(Job::kWrite, 1, slotFile("data", slot_).c_str(), &profileBuffer_);
            queue(Job::kWrite, 2, slotFile("info", slot_).c_str(), &infoBuffer_);
            queue(Job::kCommit, 3);
            requests_[4] = 0;
            saving(true);

            break;
        case 0xE:  // 0x101BF010
            queue(Job::kConfigure, -1);
            queue(Job::kRead, 0, slotFile("data", slot_).c_str(), &profileBuffer_);
            break;
        case 0xF:  // 0x101BF5B0
            profileBuffer_ = g_reflx_IdentifiableServicesInterface->write(versus_, versus_.hash, 1, 0xFF);
            queue(Job::kDelay, -1);
            queue(Job::kBegin, 0);
            queue(Job::kWrite, 1, "ZombiU_versus", &profileBuffer_);
            queue(Job::kCommit, 2);
            versusPresent_ = true;
            requests_[6] = 0;
            saving(true);

            break;
        case 0x10:  // 0x101BF500
            queue(Job::kRead, 0, "ZombiU_versus", &profileBuffer_);
            versusLoaded_ = true;
            requests_[7] = 0;
            break;
        case 0x11:  // 0x101BF480
            queue(Job::kReset, 0);
            listed_ = false;
            requests_[0] = 0;
            break;
    }
}

void SaveManager::operationExit(i32 state) {
    switch (state) {
        case 7:  // 0x101BF930
            saving(false);
            listedFiles_.clear();
            profileBuffer_.clear();
            jobsClear();
            globalApply();
            listed_ = true;
            if (globalLoaded_) ++requests_[2];

            break;
        case 0xA:
        case 0xF:  // 0x101BF900
            saving(false);
            profileBuffer_.clear();
            break;
        case 0xB:  // 0x101BF890
            listedFiles_.clear();
            infoBuffer_.clear();
            jobsClear();
            requests_[2] = 0;

            break;
        case 0xC:  // 0x101BF8D0
            saving(false);
            jobsClear();
            requests_[3] = 0;
            break;
        case 0xD:  // 0x101BFA10
            saving(false);
            infoBuffer_.clear();
            profileBuffer_.clear();
            jobsClear();

            break;
        case 0xE:  // 0x101BF9E0
            profileBuffer_.clear();
            jobsClear();
            requests_[5] = 0;
            break;
        case 0x10:  // 0x101BFA60
            profileBuffer_.clear();
            jobsClear();
            break;
    }
}

void SaveManager::jobSuccess() {
    const i32 id = currentJob_->id;
    switch (machine_.leaf()) {
        case 7:  // 0x101BD830
            if (id == 0) {
                queue(Job::kEnumerate, 1);
            } else if (id == 1) {
                auto present = [this](const char* name) {
                    return std::find(listedFiles_.begin(), listedFiles_.end(), name) != listedFiles_.end();
                };

                versusPresent_ = present("ZombiU_versus");
                globalLoaded_ = present("ZombiU_global");
                if (globalLoaded_)
                    queue(Job::kRead, 2, "ZombiU_global", &profileBuffer_);
                else {
                    globalDefaults();
                    queueGlobalWrite(3);
                }
            } else if (id == 2) {
                global_ = rabbids_save::recordRead(profileBuffer_, "rabbids_save::Global");
                globalLoaded_ = true;
            } else if (id == 6) {
                saving(false);
                globalLoaded_ = true;
            }

            break;
        case 0xA:  // 0x101BD660
            if (jobs_.empty()) globalLoaded_ = true;
            break;
        case 0xB:  // 0x101BD410: a slot needs both its data file and its info file.
            if (id == -1) {
                for (u32 slot = 0; slot < 2; ++slot) {
                    const auto info = slotFile("info", slot);
                    const auto data = slotFile("data", slot);
                    const bool present =
                        std::find(listedFiles_.begin(), listedFiles_.end(), info) != listedFiles_.end() &&
                        std::find(listedFiles_.begin(), listedFiles_.end(), data) != listedFiles_.end();

                    slotInfos_[slot].present = present;
                    if (present) queue(Job::kRead, i32(slot), info.c_str(), &infoBuffer_);
                }
            } else if (id != -2) {
                slotRead(u32(id), infoBuffer_);
            }

            break;
        case 0xC:  // 0x101BD630
            if (id > 0) slotInfos_[slot_].present = false;
            break;
        case 0xD:  // 0x101BDD30
            if (jobs_.empty()) slotRead(slot_, infoBuffer_);
            break;
        case 0xE:  // 0x101BDCF0
            if (id != -1) profileRead(profileBuffer_);
            break;
        case 0x10:  // 0x101BDD80
            versus_ = rabbids_save::recordRead(profileBuffer_, "rabbids_save::Versus");
            break;
    }
}

void SaveManager::jobFailure() {
    const i32 id = currentJob_->id;
    const u32 result = currentJob_->result;
    switch (machine_.leaf()) {
        case 7:  // 0x101BD680
            if (id == 2 && (result == 2 || result == 3)) {
                globalDefaults();
                queueGlobalWrite(3);
                return;
            }

            if (id == 4 || id == 5 || id == 6) {
                saving(false);
                jobsClear();
            }

            if (id != -1) globalLoaded_ = false;
            break;
        case 0xA:  // 0x101BD650
            globalLoaded_ = false;
            jobsClear();
            break;
        case 0xB:  // 0x101BD3D0
            if (id == -1) {
                for (auto& info : slotInfos_) info.present = false;
            } else if (id != -2 && id >= 0 && id < 2) {
                slotInfos_[id].present = false;
            }

            break;
        case 0xC:  // 0x101BD610: only begin-work failure aborts the remaining jobs.
            if (id == 0) jobsClear();
            break;
        case 0xD:
        case 0xF:  // 0x101BDDC0
            jobsClear();
            break;
        case 0xE:  // 0x101BDCA0: replace a failed profile with the default, refill its torch.
            profileReadFailure();
            slotInfos_[slot_].present = false;
            break;
    }
}

void SaveManager::jobsUpdate() {
    // 0x101C02E0: start at most one job, finish it, dispatch success/error, then
    // dispatch queue-empty. A completion callback may append more jobs.
    auto& files = *g_savegame_SaveInterface;

    if (!currentJob_ && !jobs_.empty()) {
        currentJob_ = std::move(jobs_.front());
        jobs_.pop_front();
        const Job& job = *currentJob_;
        switch (job.kind) {
            case Job::kBegin:
                files.beginWork();
                break;
            case Job::kCommit:
                files.commitWork();
                break;
            case Job::kWrite:
                files.saveStart(job.name.c_str(), job.payload);
                break;
            case Job::kRead:
                files.loadStart(job.name.c_str());
                break;
            case Job::kEnumerate:
                files.enumerate();
                break;
            case Job::kDelete:
                files.deleteFiles({job.name});
                break;
            case Job::kReset:
                files.reset();
                break;
            default:
                break;  // delay, select and configure have no start body in this PC DLL
        }
    }

    if (currentJob_) {
        Job& job = *currentJob_;
        bool finished = false;
        if (job.kind == Job::kDelay)
            finished = job.remaining-- <= 0;  // 0x101C02C0
        else if (job.kind == Job::kConfigure)
            finished = true;       // 0x1000E5E0
        else if (!files.busy()) {
            finished = true;
            job.result = files.result();                        // 0x101C0240
        }

        if (finished) {
            if (job.result == 0) {
                if (job.kind == Job::kRead) {
                    if (job.destination) *job.destination = files.readBuffer();  // 0x101BF830
                    files.readBufferRelease();
                } else if (job.kind == Job::kEnumerate) {
                    listedFiles_ = files.fileList();             // 0x101BF7A0
                }
            }

            try {
                machine_.dispatch(job.result == 0 ? 8 : 9);
            } catch (const Gear::LoadError& error) {
                // Malformed reflection is a failed read on the native host.
                Gear::logCoded("Rabbids", Gear::Severity::Warning, 9004, "save: %s", error.what());
                if (currentJob_) {
                    currentJob_->result = 2;
                    machine_.dispatch(9);
                }
            }

            currentJob_.reset();
        }
    }

    if (!currentJob_ && jobs_.empty()) machine_.dispatch(7);
}

void SaveManager::update() {
    // 0x101C0280: state machine first, file jobs second.
    machine_.tick(g_AIFunctionTable->TIME_GetDT());
    jobsUpdate();
}

}  // namespace Rabbids

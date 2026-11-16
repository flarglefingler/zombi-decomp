#include "Sound/SLib/Resources/Set.h"

#include <algorithm>

namespace LyN::Sound {

namespace {

// One insert's data (each class's Load is at its vtable + 8). Unknown types throw: their size
// can't be skipped.
Insert readInsert(LyN::Resource::Reader& r, const LyN::Resource::Resource& resource, u16 type, u16 version) {
    auto key = [&] {
        const size_t at = r.pos();
        return resource.keyAt(at, r.readU32());
    };

    Insert in;
    in.type = type;
    in.version = version;
    auto skipU32 = [&](size_t n) { r.skip(n * 4); };
    switch (type) {
        case Insert::kPitch:  // 0x5FCB10, resource +0xC / +0x10 / +0x14
            in.pitchRatio = r.readF32();
            in.pitchMax = r.readF32();
            in.pitchMin = r.readF32();
            break;
        case Insert::kDoppler:  // 0x5FC450
            in.dopplerFactor = r.readF32();
            in.dopplerMax = r.readF32();
            if (version) {
                in.dopplerMin = r.readF32();
                in.dopplerVolumeCurve = key();
                in.dopplerCurve = key();
            }

            break;
        case Insert::kFadeIn:   // curve key + duration (In_FastExp.crv, 2 s)
        case Insert::kFadeOut:  // (Out_FastExp.crv)
            in.curveKey = key();
            if (version) in.duration = r.readF32();
            break;
        case Insert::kPan: {  // 0x5FB740
            if (version < 0x1000) throw Gear::LoadError(Gear::format("pan insert version %#x", version));
            in.flags = r.readU32();
            in.flags &= ~0xB0000u; // 0x5FB740 rebuilds these from the channel flags.
            const u32 n = version < 0x1004 ? r.readU32() : 8;
            for (int k = 0; k < 2; k++) {
                for (u32 i = 0; i < n; i++) {
                    const f32 value = r.readF32();
                    if (i < 8) in.pan.positions[k][i] = value;
                }

                for (f32& value : in.pan.bounds[k]) value = r.readF32();
            }

            for (f32& value : in.pan.distanceBounds) value = r.readF32();
            if (version > 0x1000) {
                if (version < 0x1004) skipU32(1);
                for (u32 i = 0; i < n; i++) {
                    const u32 value = r.readU32();
                    if (i < 8) {
                        in.pan.channelFlags[i] = value;

                        // 0x5FB740 accumulates these per-channel bits in the insert flag.
                        in.flags |= value & 0xB0000u;
                    }
                }

                if (version > 0x1001) {
                    if (version == 0x1002) {
                        skipU32(size_t(n) * 12);
                    } else {
                        if (version < 0x1006) skipU32(size_t(n) * 5);
                        if (version > 0x1004)
                            for (f32& value : in.pan.spread) value = r.readF32();
                    }
                }
            }

            break;
        }
        case Insert::kVolume3d: {  // 0x5FBEE0
            Volume3d& v = in.volume3d;
            v.flags = in.flags = r.readU32();
            for (auto& axis : v.range) {
                for (f32& d : axis) d = r.readF32();
            }

            v.boxSize = r.readF32();
            for (f32& x : v.rolloff) x = r.readF32();
            for (f32& x : v.slope) x = r.readF32();
            for (f32& x : v.gainMid) x = r.readF32();
            if (version) {
                if (version < 2) {
                    r.skip(4);
                } else {
                    v.mask = r.readU32();
                    if (version > 2) {
                        for (u32& c : v.curves) c = key();  // 0x5FBEE0: a key per axis, 0 for none
                    }
                }
            }

            break;
        }
        case 7:
        case 28:
            skipU32(1);
            break;
        case 24:  // filter (0x5FC690): low / high pass with occlusion
            if (version == 0 || version >= 6) throw Gear::LoadError(Gear::format("filter insert version %u", version));
            if (version < 4) {
                in.lowFrequencyCut = r.readU32();
                if (in.lowFrequencyCut == 0) in.lowFrequencyCut = 20000;
            } else {
                const u32 filterVersion = r.readU32();  // 0x5FE8D0
                if (filterVersion != 0)
                    throw Gear::LoadError(Gear::format("filter parameters version %u", filterVersion));
                for (u32& frequency : in.filterFrequencies) frequency = r.readU32();
                in.lowFrequencyCut = in.filterFrequencies[1];
            }

            in.curveKey = key();
            if (version > 1) {
                in.insertFlag = r.readU32();
                in.occlusionFrequency = r.readU32();
            }

            if (version > 4) in.highCurveKey = key();
            break;
        case 25:
            skipU32(1);
            if (version) skipU32(2);
            break;
        case Insert::kCone:  // cone / orientation (0x5FC770)
            r.skip(8);
            in.coneInner = r.readF32();
            in.coneOuter = r.readF32();
            in.coneVolumeCurve = key();
            in.coneFilterCurve = key();
            for (f32& component : in.coneOrientation) component = r.readF32();  // mt_Orientation
            skipU32(1);  // mask (u16 + u16 before version 2)

            break;
        case Insert::kMicAngle:  // 0xC8D990: no data (its curves are the micros', micro_config.h)
            break;
        case Insert::kSignal:  // 0x5FCBC0: the signal tracks' mask (+0xC), then the signal's id (+0x10)
            in.signalTracks = r.readU32();
            in.signalId = r.readU32();
            break;
        default:
            if (type >= 8 && type < 24) {  // user insert (0x5E6310): a game parameter through a curve
                if (version > 0x1005) throw Gear::LoadError(Gear::format("user insert version %#x", version));
                in.flags = r.readU32();
                in.curveKey = key();
                if (version >= 0x1000) {
                    in.rate = r.readF32();  // +0x14
                    in.goal = r.readF32();  // +0x18
                }

                if (version >= 0x1001) {
                    r.skip(4 + 0x200);
                    in.flags &= 0xF9FFFFFFu;
                }

                // Version 0x1001 converted older per-channel targets into mu_InsertFlag bits (and
                // a per-channel pitch into a per-channel volume); every shipped user insert is
                // 0x1005, so that branch isn't reproduced.
                if (version >= 0x1003) {
                    in.insertFlag = r.readU32();  // mu_InsertFlag

                    // Distance (0x33) always clamps; otherwise clamping is the default when no
                    // out-of-range behaviour is set.
                    if ((in.flags & 0xFF) == 0x33)
                        in.flags = (in.flags & 0xFF8FFFFFu) | Insert::kUserClamp;
                    else if (!(in.flags & 0xF00000))
                        in.flags |= Insert::kUserClamp;
                }

                if (version > 0x1003) in.smooth = r.readF32();  // mf_SmoothFactor
                break;
            }

            throw Gear::LoadError(Gear::format("unknown insert type %u", type));
    }

    return in;
}

}  // namespace

const Insert* SoundSet::insert(u16 type) const {
    for (const Insert& i : inserts) {
        if (i.type == type) return &i;
    }

    return nullptr;
}

bool SoundSet::loops() const {
    return std::any_of(fileDescs.begin(), fileDescs.end(), [](const FileDesc& f) { return f.loop(); });
}

SoundSet parseSet(const LyN::Resource::Resource& resource) {
    resource.expectTag("SET_");
    LyN::Resource::Reader r(resource.data());
    SoundSet s;
    s.version = r.readU32();
    if (s.version < 8 || s.version > 0x16)
        throw Gear::LoadError(Gear::format("set version %u not supported", s.version));
    auto fileDesc = [&](u32 slot) -> FileDesc& {
        if (slot >= s.fileDescs.size()) s.fileDescs.resize(slot + 1);
        return s.fileDescs[slot];
    };
    for (;;) {
        const u16 tag = r.readU16();
        if (tag == 0) break;
        if (tag < 32) s.overrideMask |= 1u << tag;
        switch (tag) {
            case 1:    // u_IndexAndVersionTag + FileDesc
            case 23: {  // u_FileIdxAndVersionTag + FileDesc
                FileDesc& f = fileDesc(r.readU32() & 0xFFFF);
                f.blankDuration = r.readF32();
                f.chance = r.readF32();
                f.delay = r.readF32();
                f.deltaDelay = r.readF32();
                f.volume = r.readF32();
                f.flags = r.readU32();

                break;
            }
            case 2:
                s.volume = Millibel(r.readU32());
                break;
            case 4:
                s.group = r.readU32();
                break;
            case 5: {
                const size_t at = r.pos();
                s.parentKey = resource.keyAt(at, r.readU32());
                break;
            }
            case 6:
                s.fileCount = r.readU32();

                break;
            case 7:
                s.playMode = r.readU32();
                if (s.playMode == 8) s.playMode = 0;
                break;
            case 8:
                s.loopBegin = r.readU32();
                break;
            case 9:
                s.loopEnd = r.readU32();
                break;
            case 10:
                s.loopCount = i32(r.readU32());

                break;
            case 11:
                s.modeFlags = r.readU32();
                break;
            case 12:
                s.volRandomMax = Millibel(r.readU32());
                break;
            case 13:
                s.volRandomMin = Millibel(r.readU32());
                break;
            case 14:
                s.priorityScale = r.readF32();
                break;
            case 15:
                s.priority = r.readU16();

                break;
            case 16:
                s.playingMax = r.readU16();
                break;
            case 17:
                s.playingLimitation = r.readU32();
                break;
            case 18: {
                const u32 v = r.readU32();
                const u16 type = u16(v & 0xFFFF), version = u16(v >> 16);
                if (s.version < 0x16 && type == 0x1E) {  // legacy insert, dropped by the loader
                    if (r.readU32() & 1) r.skip(4);
                    r.skip(8 * 4 * 4);
                    break;
                }

                s.inserts.push_back(readInsert(r, resource, type, version));
                break;
            }
            case 19:
                r.skip(4);
                break;  // u_Tag
            case 20: {  // aux send (reverb / echo), 0x5E9E27
                // u_TagSlotAndVersion: the slot in the low 16 bits (the version above: below 1 the
                // set's flag 0x40), then the send (0x5F6EA0): version, flags, level, curve
                const u32 slot = r.readU32() & 0xFFFF;
                const u32 version = r.readU32();
                u32 flags = r.readU32();

                if (version == 0) flags = u32(flags & 2 ? 1 : 0) | u32(flags & 0x20 ? 2 : 0);
                const Millibel level = Millibel(r.readU32());
                if (version < 2) r.skip(4);
                const size_t curveAt = r.pos();
                const u32 curve = resource.keyAt(curveAt, r.readU32());
                if (version < 2) r.skip(4);
                if (slot < s.auxSends.size()) {
                    s.auxSends[slot] = {true, flags & ~4u, level, curve};
                    s.auxSendsOwn |= u16(1u << slot);  // +0x188
                }

                break;
            }
            case 21: {  // u_TagSlotAndVersion: no send on the slot, the parent's neither (0x5E9EA4: +0x18A)
                const u32 slot = r.readU32() & 0xFFFF;
                if (slot < 16) s.auxSendsRemoved |= u16(1u << slot);
                break;
            }
            case 22:
                s.flags = r.readU16() & 0x3F9C;
                break;
            case 24:
                s.category = r.readU32();
                break;
            case 25:
                s.xfade = r.readU32();

                break;
            case 26:
                s.curveKey = r.readU32();
                break;
            case 27:
                s.microMask = r.readU32();
                break;
            case 28:
                r.skip(8);
                break;  // mai_MicroSend[id]
            default:
                throw Gear::LoadError(Gear::format("unknown set tag %u at %#zx", tag, r.pos() - 2));
        }
    }

    // Files come from the reference table, not the tag stream (0x5E9560): every reference
    // the loader resolves whose role (its SLib type) isn't 3 is the next file slot.
    for (const LyN::Resource::Ref& ref : resource.refs()) {
        if (!ref.resolvedByLoader() || ref.role == 3) continue;
        s.files.push_back(ref.key);
        s.fileTypes.push_back(ref.role);
    }

    if (s.fileDescs.size() < s.fileCount) s.fileDescs.resize(s.fileCount);
    return s;
}

void inheritSet(SoundSet& c, const SoundSet& p) {
    const u32 missing = ~c.overrideMask;
    auto from = [&](u32 tag) { return (missing >> tag) & 1; };
    if (from(22)) c.flags = p.flags;
    if (from(7)) c.playMode = p.playMode;
    if (from(8)) c.loopBegin = p.loopBegin;
    if (from(9)) c.loopEnd = p.loopEnd;
    if (from(10)) c.loopCount = p.loopCount;
    if (from(11)) c.modeFlags = p.modeFlags;
    if (from(2)) c.volume = p.volume;
    if (from(12)) c.volRandomMax = p.volRandomMax;
    if (from(13)) c.volRandomMin = p.volRandomMin;
    if (from(14)) c.priorityScale = p.priorityScale;
    if (from(15)) c.priority = p.priority;
    if (from(16)) c.playingMax = p.playingMax;
    if (from(17)) c.playingLimitation = p.playingLimitation;
    if (from(4)) c.group = p.group;
    if (from(27)) c.microMask = p.microMask;
    if (from(24)) c.category = p.category;
    if (from(25)) c.xfade = p.xfade;
    if (from(26)) c.curveKey = p.curveKey;
    for (const Insert& in : p.inserts) {
        if (!c.insert(in.type)) c.inserts.push_back(in);
    }

    // The aux sends (+0xD4..+0xE0): a slot without the child's own send takes the parent's copy
    // unless tag 21 removed it, which leaves none (0x5E9040: 0x5E1130 / 0x5E1050)
    for (size_t slot = 0; slot < c.auxSends.size(); slot++) {
        const u16 bit = u16(1u << slot);
        if (c.auxSendsOwn & bit) continue;
        c.auxSends[slot] = (c.auxSendsRemoved & bit) ? SoundSet::AuxSend{} : p.auxSends[slot];
    }
}

}  // namespace LyN::Sound

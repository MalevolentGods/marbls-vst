// SPDX-License-Identifier: AGPL-3.0-only
#include "SnapshotBroker.h"
namespace marbls::state {
std::optional<std::uint64_t> IntentJournal::accept(Command command,std::uint64_t bytes) noexcept {
    const auto tail=accepted.load(std::memory_order_relaxed);
    if(nextRevision==std::numeric_limits<std::uint64_t>::max() || tail-retired>=commandCapacity ||
       bytes<64 || baseBytes>maxSaveBytes || reservedBytes>maxSaveBytes-baseBytes ||
       bytes>maxSaveBytes-baseBytes-reservedBytes || command.kind>CommandKind::RelinkAsset) return {};
    if(command.kind==CommandKind::SetParameter && !plugin::toNormalized(command.parameter,command.value)) return {};
    command.revision=++nextRevision;
    entries[tail%commandCapacity]={command,bytes};reservedBytes+=bytes;
    accepted.store(tail+1,std::memory_order_release);return command.revision;
}
std::optional<std::uint64_t> IntentJournal::reserveSafetyRevision() noexcept {
    if(nextRevision==UINT64_MAX)return {};return ++nextRevision;
}
void IntentJournal::cancelReservationsThrough(std::uint64_t revision) noexcept {
    // Only the coordinator writes reservation bytes; audio only reads Command.
    for(auto cursor=retired;cursor<accepted.load(std::memory_order_relaxed);++cursor){
        auto& entry=entries[cursor%commandCapacity];if(entry.command.revision>revision)break;
        reservedBytes-=entry.bytes;entry.bytes=0;
    }
}
bool IntentJournal::consume(Command& destination) noexcept {
    const auto head=consumed.load(std::memory_order_relaxed);
    if(head==accepted.load(std::memory_order_acquire)) return false;
    destination=entries[head%commandCapacity].command;
    consumed.store(head+1,std::memory_order_release);return true;
}
bool IntentJournal::acknowledge(std::uint64_t revision) noexcept {
    if(revision<=retiredRevision) return false;
    return acknowledgeAndRebase(revision,baseBytes);
}
bool IntentJournal::consumedThrough(std::uint64_t revision) const noexcept {
    if(revision<retiredRevision || revision>nextRevision)return false;
    const auto head=consumed.load(std::memory_order_acquire);
    return head==accepted.load(std::memory_order_relaxed) || entries[head%commandCapacity].command.revision>revision;
}
bool IntentJournal::acknowledgeAndRebase(std::uint64_t revision,std::uint64_t base) noexcept {
    if(!consumedThrough(revision) || base>maxSaveBytes)return false;
    const auto consumedEnd=consumed.load(std::memory_order_acquire),acceptedEnd=accepted.load(std::memory_order_relaxed);
    auto end=retired;
    while(end<consumedEnd && entries[end%commandCapacity].command.revision<=revision)++end;
    if(end<acceptedEnd && entries[end%commandCapacity].command.revision<=revision)return false;
    auto remaining=reservedBytes;
    for(auto cursor=retired;cursor<end;++cursor)remaining-=entries[cursor%commandCapacity].bytes;
    if(remaining>maxSaveBytes-base)return false;
    retired=end;retiredRevision=revision;reservedBytes=remaining;baseBytes=base;return true;
}
bool IntentJournal::rebase(std::uint64_t base) noexcept {
    if(base>maxSaveBytes || reservedBytes>maxSaveBytes-base)return false;
    baseBytes=base;return true;
}
std::optional<Command> IntentJournal::pendingAt(std::size_t offset) const noexcept {
    if(offset>=count())return {};
    return entries[(retired+offset)%commandCapacity].command;
}
bool IntentJournal::stageContinuous(plugin::ParamId id,double value) noexcept {
    const auto* descriptor=plugin::findParameter(id);
    if(!descriptor || descriptor->choiceCount || !plugin::toNormalized(id,value) ||
       (staged && staged->parameter!=id)) return false;
    Command command;command.parameter=id;command.value=value;staged=command;return true;
}
std::optional<std::uint64_t> IntentJournal::acceptStaged(std::uint64_t bytes) noexcept {
    if(!staged) return {};
    const auto revision=accept(*staged,bytes);if(revision) staged.reset();return revision;
}
std::uint64_t IntentJournal::count() const noexcept {return accepted.load(std::memory_order_relaxed)-retired;}
std::uint64_t IntentJournal::saveBytes() const noexcept {return baseBytes+reservedBytes;}
void SafetyLatches::request(std::uint32_t requested) noexcept {
    flags.fetch_or(requested&(Stop|Bypass|Panic),std::memory_order_release);
}
std::uint32_t SafetyLatches::take() noexcept {return flags.exchange(0,std::memory_order_acq_rel);}
bool SafetyLatches::requestReset(sample::Generation target) noexcept {
    if(!target || target.epoch>(std::numeric_limits<std::uint64_t>::max()>>1)) return false;
    resetTarget.store((target.epoch<<1)|target.slot,std::memory_order_release);return true;
}
std::optional<sample::Generation> SafetyLatches::takeReset() noexcept {
    const auto target=resetTarget.exchange(0,std::memory_order_acq_rel);
    if(!target) return {};
    return sample::Generation{std::uint8_t(target&1),target>>1};
}
}

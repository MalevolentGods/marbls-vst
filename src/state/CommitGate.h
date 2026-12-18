// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
namespace marbls::state {
// Optional worker/control publication barrier. Filesystem work and fault hooks
// finish before entry; only the bounded state/result commit occurs inside it.
struct CommitGate {
    void* context=nullptr;
    bool (*enter)(void*) noexcept=nullptr;
    void (*leave)(void*,bool committed) noexcept=nullptr;
};
class CommitScope {
    CommitGate gate;bool entered,committed=false;
public:
    explicit CommitScope(CommitGate g):gate(g),entered(!g.enter || g.enter(g.context)){}
    CommitScope(const CommitScope&)=delete;
    CommitScope& operator=(const CommitScope&)=delete;
    ~CommitScope(){if(entered && gate.leave)gate.leave(gate.context,committed);}
    explicit operator bool() const noexcept{return entered;}
    void accept() noexcept{committed=true;}
};
}

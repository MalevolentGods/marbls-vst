// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "StateCoordinator.h"
#include "CommitGate.h"
#include "plugin/InstanceServices.h"
#include <string>
namespace marbls::state {
enum class CollectionError {None,InvalidRoot,Containment,NoSample,IO,Cancelled,ChangedSource,Verify,Busy};
enum class CollectionStage {Root,Create,Write,Verify,FileSync,Publish,DirectorySync,ReferenceCommit};
struct CollectionOptions {
    void* context=nullptr;
    // Worker-only test/fault seam: return an errno to fail the following operation.
    int (*checkpoint)(void*,CollectionStage,std::string_view,std::uint64_t)=nullptr;
    bool (*cancelled)(void*)=nullptr;
    CommitGate commit;
};
struct CollectionResult {
    CollectionError error=CollectionError::None;
    int systemError=0;
    std::string path;
    bool published=false,reused=false,fileSynced=false,directorySynced=false,referenceCommitted=false;
    explicit operator bool() const noexcept {return error==CollectionError::None && referenceCommitted;}
};
// Run only on the serialized instance worker. The matching immutable generation
// is leased for the transaction; no decoded buffer is copied or allocated.
class ProjectCollector {
    plugin::InstanceServices& assets;
    StateCoordinator& coordinator;
    CollectionOptions options;
public:
    ProjectCollector(plugin::InstanceServices& a,StateCoordinator& c,CollectionOptions o={}):assets(a),coordinator(c),options(o){}
    CollectionResult collect(std::string_view explicitRoot,sample::Generation);
};
}

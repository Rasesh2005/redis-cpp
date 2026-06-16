#include "handler.hpp"

namespace Commands {

void registerGeneric();
void registerString();
void registerList();
void registerStream();
void registerTransaction();
void registerReplication();
void registerPubSub();

void initAll() {
    registerGeneric();
    registerString();
    registerList();
    registerStream();
    registerTransaction();
    registerReplication();
    registerPubSub();
}

}

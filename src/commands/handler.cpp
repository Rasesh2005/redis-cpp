#include "handler.hpp"

namespace Commands {

void registerGeneric();
void registerString();
void registerList();
void registerStream();
void registerTransaction();
void registerReplication();
void registerPubSub();
void registerZSet();
void registerGeo();
void registerAuth();

void initAll() {
    registerGeneric();
    registerAuth();
    registerString();
    registerList();
    registerStream();
    registerTransaction();
    registerReplication();
    registerPubSub();
    registerZSet();
    registerGeo();
}

}

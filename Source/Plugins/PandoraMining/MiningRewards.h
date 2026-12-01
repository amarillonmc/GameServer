#pragma once
#include "MiningWire.h"
namespace MiningRewards {
using MiningWire::BatchId;
using MiningWire::Line;
bool NewId(BatchId& id);
bool Enqueue(const BatchId& id,const char* account,const char* name,const Line* lines,unsigned int lineCount);
void Tick();
void Receive(const unsigned char* packet,int length);
}

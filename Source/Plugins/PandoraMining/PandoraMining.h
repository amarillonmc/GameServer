#pragma once
namespace PandoraMining {
bool Load(const char* settingsPath);
void Shutdown();
void Tick();
bool Talk(int index,int npc);
void WindowRequest(int index,unsigned int action,unsigned int revision,unsigned int requestId);
void Leave(int index);
void NpcRemoved(int index);
}

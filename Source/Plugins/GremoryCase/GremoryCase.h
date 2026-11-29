#pragma once
namespace GremoryCase {
bool Load(const char* settingsPath);
void Tick();
void BloodCastleWinner(int index, int questSerial);
bool HandleCommand(int index, const char* text);
void OpenWindow(int index, unsigned int page, unsigned int requestId);
void ClaimFromWindow(int index, unsigned int rewardId, unsigned int requestId);
void Receive(const unsigned char* packet, int length);
bool SendCharacterRequest(const void* original, unsigned int length);
}

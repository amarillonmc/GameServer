#pragma once

namespace PluginWindow {
enum Panel { Rewards = 1, Calendar = 2 };
void Request(int index, const unsigned char* packet, int length);
void Begin(int index, Panel panel, unsigned int page, bool hasNext, unsigned int requestId);
void Row(int index, Panel panel, unsigned int id, const char* english, const char* chineseUtf8, unsigned int requestId);
void End(int index, Panel panel, unsigned int requestId);
void Status(int index, Panel panel, const char* english, const char* chineseUtf8, unsigned int requestId);
void RewardDelivered(int index, unsigned int rewardId, unsigned int requestId);
void RewardUnavailable(int index, unsigned int rewardId, unsigned int requestId);
}

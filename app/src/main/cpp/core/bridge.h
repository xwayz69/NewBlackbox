#pragma once

#include <string>
#include <vector>

namespace core {

constexpr int BRIDGE_PORT = 27052;

void SendBridgeLog(const std::string& msg);
void EnsureBridgeConnected();
bool IsBridgeConnected();
void BridgeSendLine(const std::string& line);
void QueueBridgeLines(const std::vector<std::string>& lines);
void WaitAndFlushBridgeQueue(long waitMs, int activeHooks, size_t activePatches);

} // namespace core

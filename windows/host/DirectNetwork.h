#pragma once
#include <cstdint>
#include "Json.h"
#include <string>
#include <string_view>
#include <vector>

namespace tv {

struct DirectConfig {
    static constexpr uint16_t kDefaultPort = 7444;
    // M2: 默认 STUN 服务器(host:port)，settings directNetwork.stunServer 可覆盖。
    static constexpr const char* kDefaultStunServer = "stun.l.google.com:19302";
    bool enabled = false;
    uint16_t port = kDefaultPort;
    std::string token;
    // M2: ID 短别名(如 kehu-A)，manifest.json 登记与 Panel/CLI 展示用；空=回退计算机名。
    std::string alias;
    // M2: STUN 服务器清单 CSV("host:port" 或 "host:port,host2:port2")，传给 tailrtc_set_stun_servers。
    std::string stunServer = kDefaultStunServer;
};

struct DirectInterface {
    std::string name;
    std::string address;
    std::string label;
};

bool isValidDirectPort(int port);
std::string generateDirectToken(std::string* err = nullptr);
bool isShortDirectToken(std::string_view token);
std::string normalizeShortDirectCandidate(std::string_view candidate);
bool directTokenMatches(std::string_view candidate, std::string_view expected);
bool constantTimeEqual(std::string_view a, std::string_view b);

DirectConfig loadDirectConfig();
bool saveDirectConfig(const DirectConfig& cfg, std::string* err = nullptr);

bool isExcludedDirectIPv4(std::string_view ip);
int directInterfaceRank(const DirectInterface& item, uint32_t ifType, bool isHardware, bool hasGateway);

std::vector<DirectInterface> listDirectInterfaces();
std::string resolveDirectHostIP(const std::string& hostHeader, const std::string& clientIP);
std::string directBaseURL(const std::string& ip, uint16_t port);
std::string directShareURL(const std::string& ip, uint16_t port, const std::string& token);
std::string directQRURL(const std::string& ip, uint16_t port, const std::string& token);

// ---- M2: ID 别名 / STUN / manifest ----
// ID 别名归一：仅保留 [A-Za-z0-9-]，其余字符折叠为 '-'，去首尾 '-'，上限 32 字符。
std::string normalizeDirectAlias(std::string_view raw);
// 生效 ID：cfg.alias 优先，空/全非法时回退计算机名(经归一)。
std::string effectiveDirectAlias(const DirectConfig& cfg);
// STUN CSV 拆分(分隔符 , ; 空白)，逐项 trim，丢弃空项。
std::vector<std::string> parseStunServerList(std::string_view csv);
// manifest URL 归一：缺 scheme 自动补 http://(已有 http:// / https:// 原样保留)。
std::string normalizeManifestURL(std::string_view url);
// 写 manifest.json 文档 {hosts:[{alias,url,updated}]}：自身条目 + 可选 %ProgramData%\TailRemote\manifest.json 静态条目，alias 大小写不敏感去重(自身优先)、按 alias 小写排序。
void writeHostManifest(MutJsonVal root, const DirectConfig& cfg);

void writeDirectStatus(MutJsonVal out, const DirectConfig& cfg, const std::string& error, bool includeToken);
MutJsonDoc directStatusDoc(const DirectConfig& cfg, const std::string& error, bool includeToken);

} // namespace tv
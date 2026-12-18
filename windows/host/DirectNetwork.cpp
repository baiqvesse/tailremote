#include "DirectNetwork.h"
#include "I18n.h"
#include "SettingsStore.h"
#include "SmallContainers.h"
#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
#include <windows.h>
#include <bcrypt.h>
#include <array>
#include <cstdio>

namespace tv {
namespace {

inline std::string wideToUtf8(std::wstring_view w) { return i18n::toUtf8(w); }

std::string toLower(std::string s) {
    for (auto& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

bool parseIPv4(const std::string& ip, std::array<int, 4>& out) {
    int a = 0, b = 0, c = 0, d = 0;
    char extra = 0;
    if (std::sscanf(ip.c_str(), "%d.%d.%d.%d%c", &a, &b, &c, &d, &extra) != 4) return false;
    if (a < 0 || a > 255 || b < 0 || b > 255 || c < 0 || c > 255 || d < 0 || d > 255) return false;
    out = {a, b, c, d};
    return true;
}

std::string stripPort(const std::string& authority) {
    if (authority.empty()) return {};
    if (authority.front() == '[') {
        auto end = authority.find(']');
        return end != std::string::npos ? authority.substr(1, end - 1) : authority;
    }
    auto colon = authority.rfind(':');
    return colon != std::string::npos ? authority.substr(0, colon) : authority;
}

std::string classifyInterface(const std::string& ip, const std::string& friendlyName, ULONG ifType) {
    std::array<int, 4> parts{};
    const auto lowerName = toLower(friendlyName);
    const bool looksVpn = ifType == IF_TYPE_TUNNEL ||
                          lowerName.find("tailscale") != std::string::npos ||
                          lowerName.find("wireguard") != std::string::npos ||
                          lowerName.find("zerotier") != std::string::npos ||
                          lowerName.find("vpn") != std::string::npos ||
                          lowerName.starts_with("utun") ||
                          lowerName.starts_with("wg") ||
                          lowerName.starts_with("zt");
    if (parseIPv4(ip, parts)) {
        if (parts[0] == 100 && parts[1] >= 64 && parts[1] <= 127) return "VPN";
        if (looksVpn) return "VPN";
        if (parts[0] == 192 && parts[1] == 168) return "LAN";
        if (parts[0] == 10 || (parts[0] == 172 && parts[1] >= 16 && parts[1] <= 31)) {
            if (ifType == IF_TYPE_ETHERNET_CSMACD || ifType == IF_TYPE_IEEE80211) return "LAN";
            return "Private";
        }
    }
    return friendlyName.empty() ? "Network" : friendlyName;
}

} // namespace

bool isExcludedDirectIPv4(std::string_view ip) {
    return ip.starts_with("127.") ||
           ip.starts_with("169.254.") ||
           ip.starts_with("198.18.") ||
           ip.starts_with("198.19.");
}

int directInterfaceRank(const DirectInterface& item, uint32_t ifType, bool isHardware, bool hasGateway) {
    const bool physicalLan = isHardware &&
                             (ifType == IF_TYPE_ETHERNET_CSMACD || ifType == IF_TYPE_IEEE80211);
    if (item.label.starts_with("LAN")) {
        if (physicalLan) return hasGateway ? 0 : 1;
        return hasGateway ? 2 : 3;
    }
    if (item.label.starts_with("VPN")) return 4;
    if (item.label.starts_with("Private")) return 5;
    return 6;
}

bool isValidDirectPort(int port) {
    return port >= 1024 && port <= 65535 && port != 7443 && port != 17581;
}

static constexpr char kCrockfordAlphabet[] = "0123456789ABCDEFGHJKMNPQRSTVWXYZ";
static constexpr size_t kShortDirectTokenLen = 6;

std::string generateDirectToken(std::string* err) {
    uint8_t bytes[kShortDirectTokenLen]{};
    if (BCryptGenRandom(nullptr, bytes, sizeof(bytes), BCRYPT_USE_SYSTEM_PREFERRED_RNG) != 0) {
        if (err) *err = "Failed to generate random token";
        return {};
    }
    std::string out;
    out.reserve(kShortDirectTokenLen);
    for (uint8_t b : bytes) {
        out.push_back(kCrockfordAlphabet[b & 31]);
    }
    return out;
}

bool isShortDirectToken(std::string_view token) {
    if (token.size() != kShortDirectTokenLen) return false;
    for (char c : token) {
        bool found = false;
        for (size_t i = 0; i < 32; ++i) {
            if (kCrockfordAlphabet[i] == c) {
                found = true;
                break;
            }
        }
        if (!found) return false;
    }
    return true;
}

std::string normalizeShortDirectCandidate(std::string_view candidate) {
    std::string out;
    out.reserve(candidate.size());
    for (unsigned char raw : candidate) {
        if (raw == ' ' || raw == '\t' || raw == '\r' || raw == '\n' || raw == '-') continue;
        unsigned char c = raw;
        if (c >= 'a' && c <= 'z') c = static_cast<unsigned char>(c - 32);
        if (c == 'O') c = '0';
        else if (c == 'I' || c == 'L') c = '1';
        out.push_back(static_cast<char>(c));
    }
    return out;
}

bool directTokenMatches(std::string_view candidate, std::string_view expected) {
    if (isShortDirectToken(expected)) {
        return constantTimeEqual(normalizeShortDirectCandidate(candidate), expected);
    }
    return constantTimeEqual(candidate, expected);
}

bool constantTimeEqual(std::string_view a, std::string_view b) {
    if (a.empty() || a.size() != b.size()) return false;
    unsigned char diff = 0;
    for (size_t i = 0; i < a.size(); ++i)
        diff |= static_cast<unsigned char>(a[i]) ^ static_cast<unsigned char>(b[i]);
    return diff == 0;
}

DirectConfig loadDirectConfig() {
    DirectConfig cfg;
    auto doc = settings::read();
    auto sub = doc["directNetwork"];
    if (!sub.isObject()) return cfg;
    cfg.enabled = sub.boolean("enabled", false);
    int port = sub.i32("port", int(DirectConfig::kDefaultPort));
    cfg.port = isValidDirectPort(port) ? static_cast<uint16_t>(port) : DirectConfig::kDefaultPort;
    cfg.token = sub.str("token");
    cfg.alias = normalizeDirectAlias(sub.str("alias"));
    cfg.stunServer = sub.str("stunServer");
    if (cfg.stunServer.empty()) cfg.stunServer = DirectConfig::kDefaultStunServer;
    return cfg;
}

bool saveDirectConfig(const DirectConfig& cfg, std::string* err) {
    return settings::update([&](MutJsonVal root) {
        auto sub = root.addObj("directNetwork");
        sub.set("enabled", cfg.enabled)
           .set("port", cfg.port)
           .set("token", cfg.token)
           .set("alias", cfg.alias)
           .set("stunServer", cfg.stunServer);
           .set("token", cfg.token);
    }, err);

std::vector<DirectInterface> listDirectInterfaces() {
    ULONG flags = GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST |
                  GAA_FLAG_SKIP_DNS_SERVER | GAA_FLAG_INCLUDE_GATEWAYS;
    ULONG size = 16384;
    std::vector<uint8_t> buf(size);
    ULONG ret = GetAdaptersAddresses(AF_INET, flags, nullptr,
                                     reinterpret_cast<PIP_ADAPTER_ADDRESSES>(buf.data()), &size);
    if (ret == ERROR_BUFFER_OVERFLOW) {
        buf.resize(size);
        ret = GetAdaptersAddresses(AF_INET, flags, nullptr,
                                   reinterpret_cast<PIP_ADAPTER_ADDRESSES>(buf.data()), &size);
    }
    if (ret != NO_ERROR) return {};

    struct Ranked {
        DirectInterface iface;
        int rank;
    };
    std::vector<Ranked> items;
    std::vector<std::string> seen;

    for (auto* adapter = reinterpret_cast<PIP_ADAPTER_ADDRESSES>(buf.data());
         adapter != nullptr;
         adapter = adapter->Next) {
        if (adapter->OperStatus != IfOperStatusUp) continue;
        if (adapter->IfType == IF_TYPE_SOFTWARE_LOOPBACK) continue;

        const bool hasGateway = adapter->FirstGatewayAddress != nullptr;
        bool isHardware = false;
        if (adapter->IfType == IF_TYPE_ETHERNET_CSMACD || adapter->IfType == IF_TYPE_IEEE80211) {
            MIB_IF_ROW2 row{};
            row.InterfaceLuid = adapter->Luid;
            if (GetIfEntry2(&row) == NO_ERROR) {
                isHardware = row.InterfaceAndOperStatusFlags.HardwareInterface != 0;
            }
        }

        std::string friendly = adapter->FriendlyName ? wideToUtf8(adapter->FriendlyName) : "";
        for (auto* ua = adapter->FirstUnicastAddress; ua != nullptr; ua = ua->Next) {
            if (!ua->Address.lpSockaddr || ua->Address.lpSockaddr->sa_family != AF_INET) continue;
            auto* sin = reinterpret_cast<const sockaddr_in*>(ua->Address.lpSockaddr);
            char ipBuf[INET_ADDRSTRLEN]{};
            if (!InetNtopA(AF_INET, &sin->sin_addr, ipBuf, sizeof(ipBuf))) continue;
            std::string ip(ipBuf);
            if (isExcludedDirectIPv4(ip) || !insertUnique(seen, ip)) continue;

            std::string kind = classifyInterface(ip, friendly, adapter->IfType);
            DirectInterface entry{friendly.empty() ? ip : friendly, ip, kind + " \xC2\xB7 " + ip};
            int rank = directInterfaceRank(entry, adapter->IfType, isHardware, hasGateway);
            items.push_back({std::move(entry), rank});
        }
    }

    insertionSort(items.begin(), items.end(), [](const Ranked& a, const Ranked& b) {
        if (a.rank != b.rank) return a.rank < b.rank;
        if (a.iface.name != b.iface.name) return a.iface.name < b.iface.name;
        return a.iface.address < b.iface.address;
    });

    std::vector<DirectInterface> out;
    out.reserve(items.size());
    for (auto& item : items) out.push_back(std::move(item.iface));
    return out;
}

std::string resolveDirectHostIP(const std::string& hostHeader, const std::string& clientIP) {
    auto active = listDirectInterfaces();
    if (active.empty()) return {};

    if (!hostHeader.empty()) {
        std::string host = stripPort(hostHeader);
        for (const auto& iface : active) {
            if (iface.address == host) return iface.address;
        }
    }
    std::array<int, 4> clientParts{};
    if (!clientIP.empty() && parseIPv4(clientIP, clientParts)) {
        std::string prefix24 = std::to_string(clientParts[0]) + "." +
                               std::to_string(clientParts[1]) + "." +
                               std::to_string(clientParts[2]) + ".";
        for (const auto& iface : active) {
            if (iface.address.starts_with(prefix24)) return iface.address;
        }
        std::string prefix16 = std::to_string(clientParts[0]) + "." +
                               std::to_string(clientParts[1]) + ".";
        for (const auto& iface : active) {
            if (iface.address.starts_with(prefix16)) return iface.address;
        }
    }
    return active.front().address;
}

std::string directBaseURL(const std::string& ip, uint16_t port) {
    return "http://" + ip + ":" + std::to_string(port);
}

std::string directShareURL(const std::string& ip, uint16_t port, const std::string& token) {
    if (isShortDirectToken(token)) {
        return "http://" + ip + ":" + std::to_string(port) + "/t/" + token;
    }
    return "http://" + ip + ":" + std::to_string(port) + "/?token=" + token;
}

std::string directQRURL(const std::string& ip, uint16_t port, const std::string& token) {
    if (isShortDirectToken(token)) {
        return "HTTP://" + ip + ":" + std::to_string(port) + "/T/" + token;
    }
    return directShareURL(ip, port, token);
}

// ---- M2: ID 别名 / STUN / manifest ----
namespace {

// 当前 UTC 时间 ISO-8601("2026-12-18T09:00:00Z")，manifest updated 字段用。
std::string currentIso8601Utc() {
    FILETIME ft{};
    GetSystemTimePreciseAsFileTime(&ft);
    ULONGLONG ticks = (static_cast<ULONGLONG>(ft.dwHighDateTime) << 32) | ft.dwLowDateTime;
    constexpr ULONGLONG k1601To1970 = 116444736000000000ULL;
    if (ticks < k1601To1970) ticks = k1601To1970;
    const ULONGLONG secs = (ticks - k1601To1970) / 10000000ULL;
    const ULONGLONG days = secs / 86400ULL;
    const ULONGLONG rem = secs % 86400ULL;
    // Howard Hinnant civil-from-days。
    const ULONGLONG z = days + 719468ULL;
    const ULONGLONG era = z / 146097ULL;
    const ULONGLONG doe = z - era * 146097ULL;
    const ULONGLONG yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365ULL;
    const ULONGLONG y = yoe + era * 400ULL;
    const ULONGLONG doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    const ULONGLONG mp = (5 * doy + 2) / 153ULL;
    const ULONGLONG d = doy - (153 * mp + 2) / 5 + 1;
    const ULONGLONG m = mp < 10 ? mp + 3 : mp - 9;
    const ULONGLONG year = m <= 2 ? y + 1 : y;
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%04llu-%02llu-%02lluT%02llu:%02llu:%02lluZ",
                  year, m, d, rem / 3600, (rem / 60) % 60, rem % 60);
    return buf;
}

// 可选静态登记表：%ProgramData%\TailRemote\manifest.json(预置其它客户机条目)。
std::string readStaticManifestText() {
    wchar_t dir[MAX_PATH]{};
    const DWORD len = GetEnvironmentVariableW(L"ProgramData", dir, MAX_PATH);
    if (len == 0 || len >= MAX_PATH) return {};
    const std::wstring path = std::wstring(dir) + L"\\TailRemote\\manifest.json";
    const HANDLE f = CreateFileW(path.c_str(), GENERIC_READ,
                                 FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                 nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE) return {};
    std::string out;
    char buf[4096];
    DWORD got = 0;
    while (out.size() < 64 * 1024 && ReadFile(f, buf, sizeof(buf), &got, nullptr) && got > 0)
        out.append(buf, got);
    CloseHandle(f);
    return out;
}

} // namespace

std::string normalizeDirectAlias(std::string_view raw) {
    std::string out;
    for (unsigned char c : raw) {
        if (out.size() >= 32) break;
        const bool allowed = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9');
        if (allowed) {
            out.push_back(static_cast<char>(c));
        } else if (!out.empty() && out.back() != '-') {
            out.push_back('-');
        }
    }
    while (!out.empty() && out.back() == '-') out.pop_back();
    return out;
}

std::string effectiveDirectAlias(const DirectConfig& cfg) {
    const std::string alias = normalizeDirectAlias(cfg.alias);
    if (!alias.empty()) return alias;
    wchar_t name[MAX_PATH]{};
    DWORD len = MAX_PATH;
    if (GetComputerNameW(name, &len) && len > 0 && len < MAX_PATH)
        return normalizeDirectAlias(wideToUtf8(name));
    return {};
}

std::vector<std::string> parseStunServerList(std::string_view csv) {
    std::vector<std::string> out;
    size_t start = 0;
    while (start <= csv.size()) {
        size_t end = csv.find_first_of(",; \t\r\n", start);
        if (end == std::string_view::npos) end = csv.size();
        std::string_view item = csv.substr(start, end - start);
        while (!item.empty() && (item.front() == ' ' || item.front() == '\t')) item.remove_prefix(1);
        while (!item.empty() && (item.back() == ' ' || item.back() == '\t')) item.remove_suffix(1);
        if (!item.empty()) out.emplace_back(item);
        if (end == csv.size()) break;
        start = end + 1;
    }
    return out;
}

std::string normalizeManifestURL(std::string_view url) {
    std::string_view t = url;
    while (!t.empty() && (t.front() == ' ' || t.front() == '\t')) t.remove_prefix(1);
    while (!t.empty() && (t.back() == ' ' || t.back() == '\t')) t.remove_suffix(1);
    if (t.empty()) return {};
    if (t.size() >= 7 && toLower(std::string(t.substr(0, 7))) == "http://") return std::string(t);
    if (t.size() >= 8 && toLower(std::string(t.substr(0, 8))) == "https://") return std::string(t);
    return "http://" + std::string(t);
}

void writeHostManifest(MutJsonVal root, const DirectConfig& cfg) {
    struct Entry {
        std::string alias;
        std::string url;
        std::string updated;
    };
    std::vector<Entry> entries;
    // 1) 静态登记表条目(可选)。
    if (const std::string text = readStaticManifestText(); !text.empty()) {
        if (auto doc = JsonDoc::parse(text); doc.isObject()) {
            doc["hosts"].forEachArray([&](JsonVal h) {
                if (!h.isObject()) return;
                Entry e;
                e.alias = normalizeDirectAlias(h.str("alias"));
                e.url = normalizeManifestURL(h.str("url"));
                e.updated = h.str("updated");
                if (!e.alias.empty() && !e.url.empty()) entries.push_back(std::move(e));
            });
        }
    }
    // 2) 自身条目(同 alias 冲突时优先)。
    const std::string selfIp = resolveDirectHostIP("", "");
    if (!selfIp.empty()) {
        Entry self;
        self.alias = effectiveDirectAlias(cfg);
        self.url = cfg.token.empty()
                         ? normalizeManifestURL(directBaseURL(selfIp, cfg.port))
                         : normalizeManifestURL(directShareURL(selfIp, cfg.port, cfg.token));
        self.updated = currentIso8601Utc();
        if (!self.alias.empty() && !self.url.empty()) entries.insert(entries.begin(), std::move(self));
    }
    // 3) alias 大小写不敏感去重(自身先入为优)＋按 alias 小写排序。
    std::vector<Entry> deduped;
    for (auto& e : entries) {
        const std::string key = toLower(e.alias);
        bool dup = false;
        for (const auto& kept : deduped)
            if (toLower(kept.alias) == key) { dup = true; break; }
        if (!dup) deduped.push_back(std::move(e));
    }
    insertionSort(deduped.begin(), deduped.end(), [](const Entry& a, const Entry& b) {
        return toLower(a.alias) < toLower(b.alias);
    });
    // 4) 输出。
    auto hosts = root.addArr("hosts");
    for (const auto& e : deduped) {
        auto row = hosts.pushObj();
        row.set("alias", e.alias).set("url", e.url).set("updated", e.updated);
    }
}

void writeDirectStatus(MutJsonVal payload, const DirectConfig& cfg, const std::string& error, bool includeToken) {
    auto ifaces = listDirectInterfaces();
    payload.set("enabled", cfg.enabled).set("port", cfg.port);
    // M2: ID 别名＋STUN 服务器——/api/status、/api/direct 与 C(M3) app.js 预填依赖。
    payload.set("alias", effectiveDirectAlias(cfg)).set("stunServer", cfg.stunServer);
    auto addresses = payload.addArr("addresses");
    std::vector<std::string> shareUrls;
    for (const auto& iface : ifaces) {
        auto row = addresses.pushObj();
        row.set("interface", iface.name)
           .set("address", iface.address)
           .set("label", iface.label)
           .set("url", directBaseURL(iface.address, cfg.port));
        if (includeToken && !cfg.token.empty()) {
            auto share = directShareURL(iface.address, cfg.port, cfg.token);
            row.set("shareUrl", share);
            row.set("qrUrl", directQRURL(iface.address, cfg.port, cfg.token));
            shareUrls.push_back(std::move(share));
        }
    }
    if (!error.empty()) payload.set("error", error);
    if (includeToken && !cfg.token.empty()) {
        payload.set("token", cfg.token);
        auto urls = payload.addArr("urls");
        for (const auto& u : shareUrls) urls.push(u);
    }
}

MutJsonDoc directStatusDoc(const DirectConfig& cfg, const std::string& error, bool includeToken) {
    auto doc = MutJsonDoc::object();
    writeDirectStatus(doc.root(), cfg, error, includeToken);
    return doc;
}

} // namespace tv
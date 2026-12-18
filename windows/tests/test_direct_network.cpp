#include "DirectNetwork.h"
#include <winsock2.h>
#include <iphlpapi.h>
#include <cstdio>

using namespace tv;

#define CHECK(cond)                                                          \
    do {                                                                     \
        if (!(cond)) {                                                       \
            std::fprintf(stderr, "FAIL: %s (%s:%d)\n", #cond, __FILE__, __LINE__); \
            return 1;                                                        \
        }                                                                    \
    } while (0)

int main() {
    // 1. Excluded IPv4 ranges (loopback, link-local, RFC 2544 benchmark/proxy TUN 198.18.0.0/15)
    CHECK(isExcludedDirectIPv4("127.0.0.1"));
    CHECK(isExcludedDirectIPv4("169.254.1.2"));
    CHECK(isExcludedDirectIPv4("198.18.0.1"));
    CHECK(isExcludedDirectIPv4("198.19.255.254"));

    CHECK(!isExcludedDirectIPv4("198.17.255.254"));
    CHECK(!isExcludedDirectIPv4("198.20.0.1"));
    CHECK(!isExcludedDirectIPv4("198.180.1.1"));
    CHECK(!isExcludedDirectIPv4("192.168.1.10"));
    CHECK(!isExcludedDirectIPv4("100.64.0.1"));

    // 2. Physical LAN ranks ahead of virtual Ethernet (VMnet1/VMnet8) and VPN
    DirectInterface vmnet1{"VMware Network Adapter VMnet1", "192.168.152.1", "LAN \xC2\xB7 192.168.152.1"};
    DirectInterface vmnet8{"VMware Network Adapter VMnet8", "192.168.248.1", "LAN \xC2\xB7 192.168.248.1"};
    DirectInterface vEthernet{"vEthernet (External)", "192.168.1.50", "LAN \xC2\xB7 192.168.1.50"};
    DirectInterface wlan{"WLAN", "192.168.1.20", "LAN \xC2\xB7 192.168.1.20"};
    DirectInterface isolatedEth{"Ethernet", "192.168.10.2", "LAN \xC2\xB7 192.168.10.2"};
    DirectInterface tailscale{"Tailscale", "100.64.0.1", "VPN \xC2\xB7 100.64.0.1"};
    DirectInterface priv{"Custom", "10.0.0.5", "Private \xC2\xB7 10.0.0.5"};
    DirectInterface other{"Other", "203.0.113.5", "Other \xC2\xB7 203.0.113.5"};

    int rWlanGw = directInterfaceRank(wlan, IF_TYPE_IEEE80211, true, true);
    int rEthNoGw = directInterfaceRank(isolatedEth, IF_TYPE_ETHERNET_CSMACD, true, false);
    int rVethGw = directInterfaceRank(vEthernet, IF_TYPE_ETHERNET_CSMACD, false, true);
    int rVmnet1 = directInterfaceRank(vmnet1, IF_TYPE_ETHERNET_CSMACD, false, false);
    int rVmnet8 = directInterfaceRank(vmnet8, IF_TYPE_ETHERNET_CSMACD, false, false);
    int rVpn = directInterfaceRank(tailscale, IF_TYPE_TUNNEL, false, false);
    int rPriv = directInterfaceRank(priv, IF_TYPE_OTHER, false, false);
    int rOther = directInterfaceRank(other, IF_TYPE_OTHER, false, false);

    CHECK(rWlanGw == 0);
    CHECK(rEthNoGw == 1);
    CHECK(rVethGw == 2);
    CHECK(rVmnet1 == 3);
    CHECK(rVmnet8 == 3);
    CHECK(rVpn == 4);
    CHECK(rPriv == 5);
    CHECK(rOther == 6);

    // Physical LAN with gateway < physical LAN without gateway < virtual LAN with gateway < VMnet < VPN < Private < Other
    CHECK(rWlanGw < rEthNoGw);
    CHECK(rEthNoGw < rVethGw);
    CHECK(rVethGw < rVmnet1);
    CHECK(rVmnet1 < rVpn);
    CHECK(rVpn < rPriv);
    CHECK(rPriv < rOther);

    // 3. M2: ID 别名归一 / STUN CSV 拆分 / manifest URL 补全 / 生效 ID
    CHECK(normalizeDirectAlias("kehu-A") == "kehu-A");
    CHECK(normalizeDirectAlias("  KehU_A!!  ") == "KehU-A");
    CHECK(normalizeDirectAlias("a--b") == "a-b");
    CHECK(normalizeDirectAlias("---").empty());
    CHECK(normalizeDirectAlias("").empty());
    CHECK(normalizeDirectAlias(std::string(40, 'x')) == std::string(32, 'x'));
    {
        DirectConfig cfg;
        cfg.alias = " KehU A ";
        CHECK(effectiveDirectAlias(cfg) == "KehU-A");
        CHECK(effectiveDirectAlias(DirectConfig{}).size() <= 32);
    }
    {
        const auto stun1 = parseStunServerList("stun.l.google.com:19302");
        CHECK(stun1.size() == 1 && stun1[0] == "stun.l.google.com:19302");
        const auto stun2 = parseStunServerList("a:3478, b:5349;c:3479");
        CHECK(stun2.size() == 3);
        CHECK(stun2[0] == "a:3478" && stun2[1] == "b:5349" && stun2[2] == "c:3479");
        CHECK(parseStunServerList("").empty());
        CHECK(parseStunServerList(" ,; ").empty());
    }
    CHECK(normalizeManifestURL("router.fanoyi.com:7444") == "http://router.fanoyi.com:7444");
    CHECK(normalizeManifestURL("https://x.example.com") == "https://x.example.com");
    CHECK(normalizeManifestURL("HTTP://X") == "HTTP://X");
    CHECK(normalizeManifestURL("  a:1  ") == "http://a:1");
    CHECK(normalizeManifestURL("").empty());
    std::puts("test_direct_network: ALL PASSED");
    return 0;
}
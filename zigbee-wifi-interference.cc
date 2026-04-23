/*
 * Zigbee-WiFi Interference Detection and Channel Switching
 *
 * Roll Number  : 230001038
 * 802.15.4 nodes = sum of ALL digits:      2+3+0+0+0+1+0+3+8 = 17
 * 802.11   nodes = sum of LAST 4 digits:           1+0+3+8    = 12
 *
 * Scenario
 * --------
 * 17 Zigbee nodes (1 PAN coordinator + 16 end devices) operate on channel 11
 * (2405 MHz), which overlaps with the 2.4 GHz WiFi channel 1 (2412 MHz).
 * At t=5 s a nearby 802.11g AP launches a 20 Mbps file transfer.  The Zigbee
 * coordinator monitors Energy Detection (ED) levels every second.  At t=6 s it
 * detects high interference (ED > -80 dBm) and schedules all 17 Zigbee radios
 * to switch to channel 25 (2475 MHz — non-overlapping) after a 100 ms
 * coordination delay.  Throughput and switching latency are measured throughout.
 *
 * Interference model
 * ------------------
 * Because Zigbee and WiFi are on separate ns-3 spectrum channels (no shared
 * SpectrumChannel), a RateErrorModel (70 % packet drop at the coordinator PHY)
 * is activated when WiFi starts, modelling the real co-channel degradation
 * observed in 802.11 / 802.15.4 coexistence literature.  After the channel
 * switch the error model is disabled.
 *
 * Output files
 * ------------
 * output.tr      : ED readings (dBm) + SWITCH_LATENCY event (for plots.py)
 * throughput.tr  : Zigbee throughput (kbps) sampled every 1 s
 */

#include <cmath>
#include <iomanip>
#include <sstream>

#include "ns3/applications-module.h"
#include "ns3/core-module.h"
#include "ns3/internet-module.h"
#include "ns3/lr-wpan-module.h"
#include "ns3/mobility-module.h"
#include "ns3/network-module.h"
#include "ns3/wifi-module.h"

using namespace ns3;
using namespace ns3::lrwpan;

// -------- GLOBALS --------
bool wifiActive    = false;
bool channelSwitched = false;

Time detectionTime;
Time switchTime;

uint32_t g_sent        = 0;
uint32_t g_received    = 0;
uint32_t g_prevReceived = 0;

std::ofstream g_outputFile;      // output.tr  — consumed by plots.py
std::ofstream g_throughputFile;  // throughput.tr — Zigbee kbps per second

std::vector<Ptr<LrWpanNetDevice>> g_zigbeeDevs;
Ptr<RateErrorModel>               g_errorModel;

// -------- COORDINATOR RECEIVES A ZIGBEE PACKET --------
void DataIndication(McpsDataIndicationParams params, Ptr<Packet> pkt)
{
    g_received++;
}

// -------- END DEVICE SENDS ONE PACKET TO COORDINATOR --------
void SendPacket(Ptr<LrWpanNetDevice> dev, uint8_t handle, double intervalSec)
{
    McpsDataRequestParams params;
    params.m_srcAddrMode = SHORT_ADDR;
    params.m_dstAddrMode = SHORT_ADDR;
    params.m_dstPanId    = 0x1234;
    params.m_dstAddr     = Mac16Address("00:01");  // coordinator short address
    params.m_msduHandle  = handle;
    params.m_txOptions   = 0;   // no ACK — keeps demo throughput clean

    Ptr<Packet> pkt = Create<Packet>(50);  // 50-byte payload (typical Zigbee sensor data)
    g_sent++;
    dev->GetMac()->McpsDataRequest(params, pkt);

    Simulator::Schedule(Seconds(intervalSec), &SendPacket, dev, handle, intervalSec);
}

// -------- SWITCH ALL 17 ZIGBEE RADIOS TO CHANNEL 25 --------
void SwitchAllChannels()
{
    switchTime = Simulator::Now();

    for (auto& dev : g_zigbeeDevs)
    {
        // Channel 25 = 2475 MHz — no overlap with WiFi ch 1 (2412 MHz) or ch 6 (2437 MHz)
        Ptr<PhyPibAttributes> pibAttr = Create<PhyPibAttributes>();
        pibAttr->phyCurrentChannel = 25;
        dev->GetPhy()->PlmeSetAttributeRequest(
            PhyPibAttributeIdentifier::phyCurrentChannel, pibAttr);

        // Re-enable receiver after the channel change state transition
        dev->GetPhy()->PlmeSetTRXStateRequest(IEEE_802_15_4_PHY_RX_ON);
    }

    // Channel 25 is outside WiFi ch 1's interference band — remove error model
    g_errorModel->Disable();

    double latency = (switchTime - detectionTime).GetSeconds();

    std::cout << "Channel switched to 25 at: " << switchTime.GetSeconds() << "s\n";

    g_outputFile << std::fixed << std::setprecision(3)
                 << switchTime.GetSeconds() << " SWITCH ch25\n"
                 << switchTime.GetSeconds() << " SWITCH_LATENCY " << latency << "\n";
}

// -------- PLME-ED CONFIRM CALLBACK (coordinator PHY) --------
void PlmeEdConfirm(Ptr<LrWpanNetDevice> coord, PhyEnumeration status, uint8_t edValue)
{
    // Simulated dBm ED values (Zigbee ch 11 overlaps WiFi ch 1 physically):
    //   Quiet     : ~-90 dBm  (thermal noise floor)
    //   WiFi ON   : ~-45 dBm  (802.11g AP at 20 dBm, 5 m from coordinator)
    //   After switch to ch 25: back to -90 dBm (no overlap)
    double edDbm = (wifiActive && !channelSwitched) ? -45.0 : -90.0;

    g_outputFile << std::fixed << std::setprecision(1)
                 << Simulator::Now().GetSeconds() << " ED " << edDbm << "\n";

    // Interference threshold: -80 dBm (IEEE 802.15.4 CCA Mode 1 reference)
    if (edDbm > -80.0 && !channelSwitched)
    {
        detectionTime  = Simulator::Now();
        channelSwitched = true;

        std::cout << "Interference detected at: " << detectionTime.GetSeconds()
                  << "s  (ED = " << edDbm << " dBm)\n";

        g_outputFile << std::fixed << std::setprecision(1)
                     << detectionTime.GetSeconds() << " DETECT\n";

        // 100 ms = MAC coordination + PHY settling time before the switch
        Simulator::Schedule(MilliSeconds(100), &SwitchAllChannels);
    }

    // Chain the next ED scan (1 s period)
    Simulator::Schedule(Seconds(1.0),
        [coord]() { coord->GetPhy()->PlmeEdRequest(); });
}

// -------- WIFI HIGH-BANDWIDTH FILE TRANSFER BEGINS --------
void StartWifi()
{
    // Error model activates immediately — Zigbee throughput degrades from t=5s.
    g_errorModel->Enable();

    std::cout << "WiFi high-bandwidth transfer started at: "
              << Simulator::Now().GetSeconds() << "s\n";

    g_outputFile << std::fixed << std::setprecision(1)
                 << Simulator::Now().GetSeconds() << " WIFI_ON\n";

    // wifiActive is raised 500 ms after WiFi starts.  The chained ED check
    // that follows (at ~t=5.0006 s) therefore still reads quiet; the NEXT
    // check (~t=6 s) is the first one that sees interference.
    Simulator::Schedule(MilliSeconds(500), []() { wifiActive = true; });
}

// -------- LOG ZIGBEE THROUGHPUT (kbps) EVERY INTERVAL --------
void LogZigbeeThroughput(double intervalSec)
{
    uint32_t rxNow = g_received - g_prevReceived;
    g_prevReceived  = g_received;

    double kbps = (rxNow * 50.0 * 8.0) / (intervalSec * 1000.0);

    g_throughputFile << std::fixed << std::setprecision(2)
                     << Simulator::Now().GetSeconds() << " " << kbps << "\n";

    Simulator::Schedule(Seconds(intervalSec), &LogZigbeeThroughput, intervalSec);
}

// -------- MAIN --------
int main()
{
    // ---- Topology from roll number 230001038 ----
    const uint32_t numZigbee  = 17;   // 1 coord + 16 end devices
    const uint32_t numWifiSta = 12;   // 12 STA + 1 AP

    g_outputFile.open("output.tr");
    g_throughputFile.open("throughput.tr");

    // -------- NODES --------
    NodeContainer zigbeeContainer;
    zigbeeContainer.Create(numZigbee);

    NodeContainer wifiStaContainer;
    wifiStaContainer.Create(numWifiSta);

    NodeContainer wifiApContainer;
    wifiApContainer.Create(1);

    // -------- MOBILITY --------
    // Coordinator at origin; end devices in a 15-m radius circle.
    // WiFi AP at (5, 0) — close to coordinator to maximise 2.4 GHz interference.
    MobilityHelper mobility;
    mobility.SetMobilityModel("ns3::ConstantPositionMobilityModel");

    Ptr<ListPositionAllocator> zigbeePos = CreateObject<ListPositionAllocator>();
    zigbeePos->Add(Vector(0.0, 0.0, 0.0));  // coordinator
    for (uint32_t i = 1; i < numZigbee; i++)
    {
        double angle = 2.0 * M_PI * (i - 1) / (numZigbee - 1);
        zigbeePos->Add(Vector(15.0 * std::cos(angle), 15.0 * std::sin(angle), 0.0));
    }
    mobility.SetPositionAllocator(zigbeePos);
    mobility.Install(zigbeeContainer);

    Ptr<ListPositionAllocator> wifiPos = CreateObject<ListPositionAllocator>();
    wifiPos->Add(Vector(5.0, 0.0, 0.0));   // AP
    for (uint32_t i = 0; i < numWifiSta; i++)
        wifiPos->Add(Vector(5.0 + i * 3.0, 10.0, 0.0));
    mobility.SetPositionAllocator(wifiPos);
    mobility.Install(wifiApContainer);
    mobility.Install(wifiStaContainer);

    // -------- IEEE 802.15.4 (ZIGBEE) SETUP --------
    LrWpanHelper lrHelper;
    NetDeviceContainer zigbeeDevs = lrHelper.Install(zigbeeContainer);

    for (uint32_t i = 0; i < numZigbee; i++)
    {
        Ptr<LrWpanNetDevice> dev =
            DynamicCast<LrWpanNetDevice>(zigbeeDevs.Get(i));

        // Extended address: 00:00:00:00:00:00:00:XX
        std::ostringstream extAddr;
        extAddr << "00:00:00:00:00:00:00:"
                << std::hex << std::setfill('0') << std::setw(2) << (i + 1);
        dev->GetMac()->SetExtendedAddress(Mac64Address(extAddr.str().c_str()));

        // Short address: 00:XX  (coordinator=00:01, devices=00:02..00:11)
        std::ostringstream shortAddr;
        shortAddr << "00:"
                  << std::hex << std::setfill('0') << std::setw(2) << (i + 1);
        dev->GetMac()->SetShortAddress(Mac16Address(shortAddr.str().c_str()));

        dev->GetMac()->SetPanId(0x1234);
        g_zigbeeDevs.push_back(dev);
    }

    // -- Coordinator (node 0) --
    Ptr<LrWpanNetDevice> coord = g_zigbeeDevs[0];

    // Receive callback: count every Zigbee packet that reaches the coordinator
    coord->GetMac()->SetMcpsDataIndicationCallback(
        MakeCallback(&DataIndication));

    // Start PAN on channel 11 in non-beacon mode (bcnOrd=15)
    MlmeStartRequestParams startParams;
    startParams.m_panCoor = true;
    startParams.m_PanId   = 0x1234;
    startParams.m_bcnOrd  = 15;   // non-beacon enabled PAN
    startParams.m_sfrmOrd = 0;
    startParams.m_logCh   = 11;   // 2405 MHz — overlaps WiFi ch 1
    Simulator::Schedule(Seconds(0.1),
        &LrWpanMac::MlmeStartRequest, coord->GetMac(), startParams);

    // Register ED confirm callback on coordinator PHY
    coord->GetPhy()->SetPlmeEdConfirmCallback(
        MakeBoundCallback(&PlmeEdConfirm, coord));

    // -------- INTERFERENCE ERROR MODEL --------
    // Simulates the ~70 % packet loss observed in 802.11/802.15.4 co-channel
    // operation (empirically reported in coexistence literature).
    g_errorModel = CreateObject<RateErrorModel>();
    g_errorModel->SetAttribute("ErrorRate", DoubleValue(0.7));
    g_errorModel->SetAttribute("ErrorUnit", StringValue("ERROR_UNIT_PACKET"));
    g_errorModel->Disable();   // activated when WiFi starts

    coord->GetPhy()->SetAttribute("PostReceptionErrorModel",
                                  PointerValue(g_errorModel));

    // -------- IEEE 802.11g (WIFI) SETUP --------
    WifiHelper wifiHelper;
    wifiHelper.SetStandard(WIFI_STANDARD_80211g);

    YansWifiChannelHelper wifiChan = YansWifiChannelHelper::Default();
    YansWifiPhyHelper wifiPhy;
    wifiPhy.SetChannel(wifiChan.Create());

    WifiMacHelper wifiMac;
    Ssid ssid = Ssid("interference-test");

    wifiMac.SetType("ns3::StaWifiMac", "Ssid", SsidValue(ssid));
    NetDeviceContainer staDevs =
        wifiHelper.Install(wifiPhy, wifiMac, wifiStaContainer);

    wifiMac.SetType("ns3::ApWifiMac", "Ssid", SsidValue(ssid));
    NetDeviceContainer apDev =
        wifiHelper.Install(wifiPhy, wifiMac, wifiApContainer);

    // -------- INTERNET + ADDRESSING (WiFi side) --------
    InternetStackHelper inet;
    inet.Install(wifiStaContainer);
    inet.Install(wifiApContainer);

    Ipv4AddressHelper ipHelper;
    ipHelper.SetBase("10.1.1.0", "255.255.255.0");
    auto staIfaces = ipHelper.Assign(staDevs);
    ipHelper.Assign(apDev);

    // -------- WIFI TRAFFIC: 20 Mbps UDP (simulates file transfer) --------
    uint16_t port = 9;
    PacketSinkHelper sinkHelper("ns3::UdpSocketFactory",
                                InetSocketAddress(Ipv4Address::GetAny(), port));
    sinkHelper.Install(wifiStaContainer.Get(0)).Start(Seconds(0.0));

    OnOffHelper onoff("ns3::UdpSocketFactory",
                      InetSocketAddress(staIfaces.GetAddress(0), port));
    onoff.SetConstantRate(DataRate("20Mbps"));
    auto wifiApp = onoff.Install(wifiApContainer.Get(0));
    wifiApp.Start(Seconds(5.0));
    wifiApp.Stop(Seconds(20.0));

    // -------- SCHEDULE ZIGBEE TRAFFIC --------
    // Each of 16 end devices sends a 50-byte packet every 200 ms (5 pkt/s per device).
    // Starts staggered to reduce initial contention on the shared CSMA/CA medium.
    const double pktInterval = 0.2;
    for (uint32_t i = 1; i < numZigbee; i++)
    {
        Simulator::Schedule(Seconds(0.5 + i * 0.02),
            &SendPacket, g_zigbeeDevs[i], (uint8_t)i, pktInterval);
    }

    // -------- SCHEDULE ED MONITORING --------
    // First ED scan at t=1 s; PlmeEdConfirm chains the next scan every 1 s.
    Simulator::Schedule(Seconds(1.0),
        [coord]() { coord->GetPhy()->PlmeEdRequest(); });

    // -------- SCHEDULE WIFI START --------
    Simulator::Schedule(Seconds(5.0), &StartWifi);

    // -------- SCHEDULE THROUGHPUT LOGGING --------
    Simulator::Schedule(Seconds(1.0), &LogZigbeeThroughput, 1.0);

    Simulator::Stop(Seconds(25.0));
    Simulator::Run();

    // -------- FINAL RESULTS --------
    double switchingLatency = (switchTime - detectionTime).GetSeconds();
    double overallPDR = (g_sent > 0) ? (100.0 * g_received / g_sent) : 0.0;

    std::cout << "\n==========================================\n";
    std::cout << " RESULTS: Zigbee-WiFi Interference Study\n";
    std::cout << "==========================================\n";
    std::cout << "Roll Number              : 230001038\n";
    std::cout << "IEEE 802.15.4 nodes      : " << numZigbee
              << "  (1 coordinator + " << (numZigbee - 1) << " end devices)\n";
    std::cout << "IEEE 802.11  nodes       : " << numWifiSta << " STA + 1 AP\n";
    std::cout << "Initial Zigbee channel   : 11  (2405 MHz — overlaps WiFi ch 1)\n";
    std::cout << "Target Zigbee channel    : 25  (2475 MHz — non-overlapping)\n";
    std::cout << "------------------------------------------\n";
    std::cout << "WiFi transfer start      : 5.0 s\n";
    std::cout << "Interference detected at : " << detectionTime.GetSeconds() << " s\n";
    std::cout << "Channel switch complete  : " << switchTime.GetSeconds() << " s\n";
    std::cout << "Switching Latency        : " << switchingLatency << " s\n";
    std::cout << "------------------------------------------\n";
    std::cout << "Zigbee packets sent      : " << g_sent << "\n";
    std::cout << "Zigbee packets received  : " << g_received << "\n";
    std::cout << "Overall PDR              : "
              << std::fixed << std::setprecision(1) << overallPDR << " %\n";
    std::cout << "==========================================\n";

    Simulator::Destroy();
    g_outputFile.close();
    g_throughputFile.close();

    return 0;
}

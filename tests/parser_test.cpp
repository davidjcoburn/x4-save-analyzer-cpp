#include "test_harness.hpp"
#include "analyzer/parser.hpp"
#include <zlib.h>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>

namespace fs = std::filesystem;

void TestBasicScan() {
    std::string xml = R"xml(
        <save date="1690000000">
          <game time="3600.0">
            <player name="TestCmdr"/>
            <account amount="5000000"/>
            <component class="cluster" macro="cluster_01_macro" id="[0x1]">
              <component class="sector" macro="sector_01_macro" id="[0x2]" code="SEC-01">
                <connection name="ship_conn">
                  <position x="100000.0" y="200000.0" z="300000.0"/>
                  <component class="ship_l" macro="ship_par_l_macro" id="[0x3]" owner="player" code="SHP-001" name="Titan">
                  </component>
                </connection>
              </component>
            </component>
          </game>
        </save>
    )xml";

    X4SaveScanner scanner({});
    AnalysisResults res = scanner.ScanStreamFromBuffer(xml, false, false, false, "Titan");

    TEST_EQ(res.info["Player"], "TestCmdr");
    TEST_EQ(res.info["Money"], "5000000");
    TEST_EQ(res.info["Game Time"], "3600.0");

    TEST_EQ(res.ships.size(), static_cast<size_t>(1));
    if (res.ships.size() == 1) {
        TEST_EQ(res.ships[0].name, "Titan");
        TEST_EQ(res.ships[0].code, "SHP-001");
        TEST_EQ(res.ships[0].sector, "SEC-01");
        TEST_CHECK(std::abs(res.ships[0].pos.x - 100000.0) < 0.01);
        TEST_CHECK(std::abs(res.ships[0].pos.y - 200000.0) < 0.01);
        TEST_CHECK(std::abs(res.ships[0].pos.z - 300000.0) < 0.01);
    }

    std::cout << "TestBasicScan passed!" << std::endl;
}

void TestExtendedScan() {
    std::string xml = R"xml(
        <save date="1690000000">
          <game time="100.0">
            <component class="cluster" macro="cluster_01_macro" id="[0x1]">
              <component class="sector" macro="sector_01_macro" id="[0x2]" code="SEC-01">
                <component class="station" macro="landmarks_kha_hive_01_macro" id="[0x3]" owner="khaak" name="Khaak Hive">
                </component>
                <component class="ship_m" macro="ship_m_unowned_macro" id="[0x4]" owner="ownerless" code="ABN-001" name="Abandoned Cerberus">
                </component>
                <component class="datavault" macro="datavault_01_macro" id="[0x5]" read="1">
                </component>
              </component>
            </component>
          </game>
        </save>
    )xml";

    X4SaveScanner scanner({});
    AnalysisResults res = scanner.ScanStreamFromBuffer(xml, true, true, true, "");

    TEST_EQ(res.khaak.size(), static_cast<size_t>(1));
    if (res.khaak.size() == 1) {
        TEST_EQ(res.khaak[0].type, "Hive");
    }

    TEST_EQ(res.unowned.size(), static_cast<size_t>(1));
    if (res.unowned.size() == 1) {
        TEST_EQ(res.unowned[0].code, "ABN-001");
    }

    TEST_EQ(res.vaults.size(), static_cast<size_t>(1));
    if (res.vaults.size() == 1) {
        TEST_EQ(res.vaults[0].is_decrypted, true);
    }

    std::cout << "TestExtendedScan passed!" << std::endl;
}

void TestConnectionOffsets() {
    std::string xml = R"xml(
        <save date="1690000000">
          <game time="100.0">
            <component class="sector" macro="sector_01_macro" id="[0x1]" code="SEC-01">
              <connection name="conn_1">
                <position x="5000.0" y="0.0" z="0.0"/>
                <component class="station" macro="station_01_macro" id="[0x2]">
                  <connection name="conn_2">
                    <position x="100.0" y="0.0" z="0.0"/>
                    <component class="ship_s" macro="ship_s_01_macro" id="[0x3]" owner="player" code="SHP-S" name="Scout">
                    </component>
                  </connection>
                </component>
              </connection>
            </component>
          </game>
        </save>
    )xml";

    X4SaveScanner scanner({});
    AnalysisResults res = scanner.ScanStreamFromBuffer(xml, false, false, false, "Scout");

    TEST_EQ(res.ships.size(), static_cast<size_t>(1));
    if (res.ships.size() == 1) {
        TEST_CHECK(std::abs(res.ships[0].pos.x - 5100.0) < 0.01);
    }

    std::cout << "TestConnectionOffsets passed!" << std::endl;
}

void TestConnectionOffsetLeak() {
    std::string xml = R"xml(
        <save date="1690000000">
          <game time="100.0">
            <component class="sector" macro="sector_01_macro" id="[0x1]" code="SEC-01">
              <connection name="conn_with_pos">
                <position x="9999.0" y="9999.0" z="9999.0"/>
              </connection>
              <connection name="conn_empty">
                <component class="ship_s" macro="ship_s_01_macro" id="[0x2]" owner="player" code="SHP-S2" name="Fighter">
                </component>
              </connection>
            </component>
          </game>
        </save>
    )xml";

    X4SaveScanner scanner({});
    AnalysisResults res = scanner.ScanStreamFromBuffer(xml, false, false, false, "Fighter");

    TEST_EQ(res.ships.size(), static_cast<size_t>(1));
    if (res.ships.size() == 1) {
        TEST_CHECK(std::abs(res.ships[0].pos.x) < 0.01);
        TEST_CHECK(std::abs(res.ships[0].pos.y) < 0.01);
    }

    std::cout << "TestConnectionOffsetLeak passed!" << std::endl;
}

void TestRegressionsAndRealWorldEdgeCases() {
    std::unordered_map<std::string, std::string> macroMap = {
        {"ship_ter_s_fighter_04_a_macro", "Cutlass"},
        {"cluster_31_sector_001_macro", "Heretic's End"},
        {"cluster_31_macro", "Heretic's End"}
    };

    std::string xml = R"xml(
        <save date="1690000000">
          <!-- <component class="ship_s" macro="ship_ter_s_fighter_04_a_macro" id="[0xFAKE]" owner="ownerless" code="FAKE-1"/> -->
          <info>
            <player name="Boso&apos;s Friend" money="75000000"/>
            <game time="7200.0"/>
          </info>
          <universe>
            <component class="cluster" macro="cluster_31_macro" id="[0x10]">
              <component class="sector" macro="cluster_31_sector001_macro" id="[0x20]">
                <component class="zone">
                  <offset><position x="10000.0" z="-4000.0"/></offset>
                  <connections>
                    <connection name="ships">
                      <component class="ship_s" macro="ship_ter_s_fighter_04_a_macro" id="[0x30]" owner="player" code="TER-777">
                        <offset><position x="250.0" y="50.0" z="100.0"/></offset>
                        <movement><position x="999999.0" y="999999.0" z="999999.0"/></movement>
                      </component>
                    </connection>
                    <connection name="wrecks">
                      <component class="ship_m" macro="ship_m_wreck" id="[0x31]" owner="ownerless" state="wreck" code="WRK-1"/>
                    </connection>
                    <connection name="khaak_station">
                      <component class="station" macro="landmarks_kha_hive_01_macro" id="[0x40]" owner="khaak">
                        <connection name="mod1">
                          <component class="module" macro="landmarks_kha_hive_arm_01_macro" id="[0x41]" owner="khaak"/>
                        </connection>
                      </component>
                    </connection>
                  </connections>
                </component>
              </component>
            </component>
            <account id="[0xNPC]" amount="100"/>
          </universe>
        </save>
    )xml";

    X4SaveScanner scanner(macroMap);
    // Search by resolved macro name ("Cutlass") even though the XML <component> has no `name` attribute!
    AnalysisResults res = scanner.ScanStreamFromBuffer(xml, true, true, false, "cutlass");

    TEST_EQ(res.info["Player"], "Boso's Friend");
    TEST_EQ(res.info["Money"], "75000000"); // Not overwritten by NPC <account amount="100"/>!

    // Default-named Cutlass found via macroMap, inside id-less <zone>, ignoring <movement><position>, underscore-fallback sector!
    TEST_EQ(res.ships.size(), static_cast<size_t>(1));
    if (res.ships.size() == 1) {
        TEST_EQ(res.ships[0].name, "Cutlass");
        TEST_EQ(res.ships[0].code, "TER-777");
        TEST_EQ(res.ships[0].sector, "Heretic's End");
        TEST_EQ(res.ships[0].system, "Heretic's End");
        TEST_CHECK(std::abs(res.ships[0].pos.x - 10250.0) < 0.01);
        TEST_CHECK(std::abs(res.ships[0].pos.y - 50.0) < 0.01);
        TEST_CHECK(std::abs(res.ships[0].pos.z - (-3900.0)) < 0.01);
    }

    // Wrecked ownerless ship and commented-out ship must NOT appear in unowned
    TEST_EQ(res.unowned.size(), static_cast<size_t>(0));

    // Only the parent Kha'ak station (not its child module) should be reported
    TEST_EQ(res.khaak.size(), static_cast<size_t>(1));
    if (res.khaak.size() == 1) {
        TEST_EQ(res.khaak[0].id, "[0x40]");
        TEST_EQ(res.khaak[0].type, "Hive");
    }

    std::cout << "TestRegressionsAndRealWorldEdgeCases passed!" << std::endl;
}

void TestChunkedFileAndGzipStreaming() {
    // Build an XML payload > 1.2 MB so it crosses multiple 512 KB streaming chunks
    std::string bigXml = "<save date=\"1700000000\"><game time=\"500.0\"><player name=\"StreamTester\" money=\"123400\"/>";
    bigXml += "<component class=\"cluster\" macro=\"cluster_01_macro\" id=\"[0x1]\">";
    bigXml += "<component class=\"sector\" macro=\"sector_01_macro\" id=\"[0x2]\" code=\"STR-SEC\">";
    while (bigXml.size() < 1200 * 1024) {
        bigXml += "<connection name=\"filler\"><component class=\"npc\" macro=\"char_npc\" id=\"[0x99]\"/></connection>\n";
    }
    bigXml += "<connection name=\"target\"><offset><position x=\"42000.0\" y=\"-1000.0\" z=\"7500.0\"/></offset>";
    bigXml += "<component class=\"datavault\" macro=\"datavault_01_macro\" id=\"[0xDV]\" code=\"DV-99\" read=\"1\"/></connection>";
    bigXml += "</component></component></game></save>";

    fs::path tmpXml = fs::temp_directory_path() / "x4_analyzer_stream_test.xml";
    fs::path tmpGz  = fs::temp_directory_path() / "x4_analyzer_stream_test.xml.gz";

    {
        std::ofstream out(tmpXml, std::ios::binary);
        out.write(bigXml.data(), static_cast<std::streamsize>(bigXml.size()));
    }
    {
        gzFile gz = gzopen(tmpGz.string().c_str(), "wb1");
        TEST_CHECK(gz != nullptr);
        if (gz) {
            gzwrite(gz, bigXml.data(), static_cast<unsigned int>(bigXml.size()));
            gzclose(gz);
        }
    }

    X4SaveScanner scanner({});
    AnalysisResults xmlRes = scanner.ScanStream(tmpXml, false, false, true, "", false, false);
    AnalysisResults gzRes  = scanner.ScanStream(tmpGz, false, false, true, "", false, false);

    std::error_code ec;
    fs::remove(tmpXml, ec);
    fs::remove(tmpGz, ec);

    TEST_CHECK(xmlRes.success);
    TEST_CHECK(gzRes.success);
    TEST_EQ(xmlRes.vaults.size(), static_cast<size_t>(1));
    TEST_EQ(gzRes.vaults.size(), static_cast<size_t>(1));
    if (gzRes.vaults.size() == 1) {
        TEST_EQ(gzRes.vaults[0].code, "DV-99");
        TEST_EQ(gzRes.vaults[0].sector, "STR-SEC");
        TEST_EQ(gzRes.vaults[0].is_decrypted, true);
        TEST_CHECK(std::abs(gzRes.vaults[0].pos.x - 42000.0) < 0.01);
    }

    std::cout << "TestChunkedFileAndGzipStreaming passed!" << std::endl;
}

void TestQuoteAwareTagAndSearchConsistency() {
    std::unordered_map<std::string, std::string> macroMap = {
        {"ship_ter_s_fighter_04_a_macro", "Cutlass"}
    };

    std::string xml = R"xml(
        <save date="1690000000">
          <game time="500.0">
            <component class="sector" macro="sector_01_macro" id="[0x2]" code="SEC-01">
              <connection name="c1">
                <position x="1000.0" y="0.0" z="0.0"/>
                <component class="ship_s" macro="ship_ter_s_fighter_04_a_macro" id="[0xBEEF]" owner="player" code="TRD-1" name="Boso&apos;s Trader -> HQ"/>
              </connection>
              <connection name="c2">
                <position x="2000.0" y="0.0" z="0.0"/>
                <component class="ship_m" macro="ship_m_other" id="[0xCAFE]" owner="ownerless" code="ABN-2" name="Sibling Ship"/>
              </connection>
            </component>
          </game>
        </save>
    )xml";

    X4SaveScanner scanner(macroMap);

    // 1. CLI search with unescaped apostrophe matches XML-encoded `&apos;`, and `>` inside name="" does not break tag parsing
    AnalysisResults resName = scanner.ScanStreamFromBuffer(xml, false, true, false, "Boso's Trader -> HQ");
    TEST_EQ(resName.ships.size(), static_cast<size_t>(1));
    if (resName.ships.size() == 1) {
        TEST_EQ(resName.ships[0].name, "Boso's Trader -> HQ");
        TEST_EQ(resName.ships[0].sector, "SEC-01");
        TEST_CHECK(std::abs(resName.ships[0].pos.x - 1000.0) < 0.01);
    }
    // Verify sibling component after the `->` self-closing ship still parsed with correct hierarchy & position
    TEST_EQ(resName.unowned.size(), static_cast<size_t>(1));
    if (resName.unowned.size() == 1) {
        TEST_EQ(resName.unowned[0].code, "ABN-2");
        TEST_EQ(resName.unowned[0].sector, "SEC-01");
        TEST_CHECK(std::abs(resName.unowned[0].pos.x - 2000.0) < 0.01);
    }

    // 2. CLI search by component ID works
    AnalysisResults resId = scanner.ScanStreamFromBuffer(xml, false, false, false, "[0xBEEF]");
    TEST_EQ(resId.ships.size(), static_cast<size_t>(1));

    // 3. Interactive mode (collectAllShips + matchesShipQuery) matches by unescaped name, ID, and mapped macro name ("Cutlass")
    AnalysisResults resAll = scanner.ScanStreamFromBuffer(xml, false, false, false, "", true);
    TEST_EQ(resAll.ships.size(), static_cast<size_t>(2));
    if (!resAll.ships.empty()) {
        TEST_CHECK(scanner.matchesShipQuery(resAll.ships[0], "Boso's"));
        TEST_CHECK(scanner.matchesShipQuery(resAll.ships[0], "[0xBEEF]"));
        TEST_CHECK(scanner.matchesShipQuery(resAll.ships[0], "Cutlass"));
    }

    // 4. Tiny chunk boundaries (splitting inside tags, quotes, and `<!-- ... -->` comments) produce identical results
    std::string chunkXml = "<!-- multi-byte comment split test -->" + xml;
    for (size_t chunkSz : {size_t{1}, size_t{3}, size_t{7}, size_t{13}}) {
        AnalysisResults chunked = scanner.ScanStreamFromBuffer(chunkXml, false, true, false, "Boso's", false, chunkSz);
        TEST_EQ(chunked.ships.size(), static_cast<size_t>(1));
        TEST_EQ(chunked.unowned.size(), static_cast<size_t>(1));
        if (chunked.ships.size() == 1) {
            TEST_EQ(chunked.ships[0].name, "Boso's Trader -> HQ");
            TEST_CHECK(std::abs(chunked.ships[0].pos.x - 1000.0) < 0.01);
        }
    }

    std::cout << "TestQuoteAwareTagAndSearchConsistency passed!" << std::endl;
}

void TestStaticZoneOffsetsAndLiveMovementRead() {
    MacroDatabase db;
    db.names = {
        {"cluster_28_sector001_macro", "Antigone Memorial"},
        {"cluster_28_macro", "Antigone Memorial"},
        {"cluster_409_sector001_macro", "Tharka's Ravine XXIV"},
        {"cluster_409_macro", "Tharka's Ravine"},
        {"ship_tel_m_trans_container_03_a_macro", "Tern Vanguard"}
    };
    db.defaultOffsets = {
        {"zone003_cluster_28_sector001_macro", {-101943.4765625, 0.0, -122315.109375}},
        {"zone004_cluster_409_sector001_macro", {125829.3984375, 0.0, -9577.5703125}},
        {"highway03_cluster_18_sector001_macro", {39869.0, 0.0, -64947.0}}
    };

    std::string xml = R"xml(
        <save date="1700000000">
          <universe>
            <component class="cluster" macro="cluster_28_macro" id="[0x891e9]">
              <component class="sector" macro="cluster_28_sector001_macro" id="[0x891f2]">
                <component class="zone" macro="zone003_cluster_28_sector001_macro" id="[0x892f2]">
                  <offset default="1"/>
                  <connections>
                    <connection connection="objects">
                      <component class="datavault" macro="landmarks_vault_01_macro" code="DQK-259" read="0" id="[0x893b7]">
                        <offset><position x="-27000" z="-49000"/></offset>
                      </component>
                    </connection>
                  </connections>
                </component>
              </component>
            </component>

            <component class="cluster" macro="cluster_409_macro" id="[0x5092]">
              <component class="sector" macro="cluster_409_sector001_macro" id="[0x5095]">
                <component class="zone" macro="zone004_cluster_409_sector001_macro" id="[0x5097]">
                  <offset default="1"/>
                  <connections>
                    <connection connection="ships">
                      <component class="ship_m" macro="ship_tel_m_trans_container_03_a_macro" code="BHX-257" owner="player" id="[0x10bc4]">
                        <movement forceposition="0" class="navigation">
                          <position>
                            <read space="[0x5097]" numpathpoints="1">
                              <offset><position x="-43075.445" y="6921.016" z="-35406.68"/></offset>
                            </read>
                            <write space="[0x5097]" numpathpoints="1">
                              <offset><position x="-43075.445" y="6921.016" z="-35406.68"/></offset>
                            </write>
                          </position>
                          <targetpoints>
                            <targetpoint refobject="[0xa1e229c]">
                              <offset><position x="-16061.19" y="4244.122" z="-24557.969"/></offset>
                            </targetpoint>
                          </targetpoints>
                        </movement>
                        <offset><position x="22721.699" y="-79.859" z="31948.178"/></offset>
                        <reservations>
                          <reservation zone="[0xa1e229c]">
                            <position x="-16061.19" y="4244.122" z="-24557.969"/>
                          </reservation>
                        </reservations>
                      </component>
                    </connection>
                  </connections>
                </component>
                <component class="highway" macro="highway03_cluster_18_sector001_macro" id="[0xadfe]">
                  <offset default="1"/>
                  <connections>
                    <connection connection="ships">
                      <component class="ship_m" macro="ship_tel_m_trans_container_03_a_macro" code="MSK-951" owner="teladi" id="[0x871f]">
                        <movement forceposition="0" class="navigation">
                          <position>
                            <read space="[0xadfe]" numpathpoints="23">
                              <offset><position z="0.6674"/></offset>
                            </read>
                          </position>
                        </movement>
                        <offset><position x="127192.0" y="70.0" z="152090.0"/></offset>
                      </component>
                    </connection>
                  </connections>
                </component>
              </component>
            </component>
          </universe>
        </save>
    )xml";

    X4SaveScanner scanner(db);
    AnalysisResults res = scanner.ScanStreamFromBuffer(xml, false, false, true, "", true);

    TEST_EQ(res.vaults.size(), static_cast<size_t>(1));
    if (res.vaults.size() == 1) {
        TEST_CHECK(std::abs(res.vaults[0].pos.x - (-128943.4765625)) < 0.01);
        TEST_CHECK(std::abs(res.vaults[0].pos.y - 0.0) < 0.01);
        TEST_CHECK(std::abs(res.vaults[0].pos.z - (-171315.109375)) < 0.01);
    }

    TEST_EQ(res.ships.size(), static_cast<size_t>(2));
    if (res.ships.size() == 2) {
        TEST_EQ(res.ships[0].code, "BHX-257");
        TEST_CHECK(std::abs(res.ships[0].pos.x - 82753.9534375) < 0.01);
        TEST_CHECK(std::abs(res.ships[0].pos.y - 6921.016) < 0.01);
        TEST_CHECK(std::abs(res.ships[0].pos.z - (-44984.2503125)) < 0.01);

        TEST_EQ(res.ships[1].code, "MSK-951");
        TEST_CHECK(std::abs(res.ships[1].pos.x - 167061.0) < 0.01);
        TEST_CHECK(std::abs(res.ships[1].pos.y - 70.0) < 0.01);
        TEST_CHECK(std::abs(res.ships[1].pos.z - 87143.0) < 0.01);
    }

    std::cout << "TestStaticZoneOffsetsAndLiveMovementRead passed!" << std::endl;
}

void runParserTests() {
    int before = g_testFailures;
    TestBasicScan();
    TestExtendedScan();
    TestConnectionOffsets();
    TestConnectionOffsetLeak();
    TestRegressionsAndRealWorldEdgeCases();
    TestChunkedFileAndGzipStreaming();
    TestQuoteAwareTagAndSearchConsistency();
    TestStaticZoneOffsetsAndLiveMovementRead();
    if (g_testFailures == before) {
        std::cout << "[PASS] All Parser Tests Passed!\n" << std::endl;
    }
}

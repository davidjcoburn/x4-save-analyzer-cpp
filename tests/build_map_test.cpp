#include "test_harness.hpp"
#include "analyzer/build_map.hpp"
#include <filesystem>
#include <fstream>
#include <iostream>

namespace fs = std::filesystem;

void testResolveTextTagSubstitution() {
    std::unordered_map<std::string, std::unordered_map<std::string, std::string>> allTrans;
    allTrans["20001"]["101"] = "Argon Prime";

    std::string resolved = resolveText("{20001, 101}", allTrans);
    TEST_EQ(resolved, "Argon Prime");
    std::cout << "testResolveTextTagSubstitution passed!" << std::endl;
}

void testResolveTextRecursive() {
    std::unordered_map<std::string, std::unordered_map<std::string, std::string>> allTrans;
    allTrans["20001"]["101"] = "{20001, 102}";
    allTrans["20001"]["102"] = "Sol";

    std::string resolved = resolveText("{20001, 101}", allTrans);
    TEST_EQ(resolved, "Sol");
    std::cout << "testResolveTextRecursive passed!" << std::endl;
}

void testResolveTextParenthesesCleaning() {
    std::unordered_map<std::string, std::unordered_map<std::string, std::string>> allTrans;
    allTrans["20101"]["11101"] = "Magnetar";
    allTrans["20111"]["3101"]  = R"(\(Mineral\))";
    allTrans["20111"]["1101"]  = "Vanguard";
    allTrans["20005"]["9015"]  = "Heretic's End(voice: emphasis on first syllable)";

    TEST_EQ(resolveText("Argon One (voice: English)", allTrans), "Argon One");
    TEST_EQ(resolveText("(comment: internal description) Heretics End", allTrans), "Heretics End");
    TEST_EQ(
        resolveText(R"((Magnetar \(Mineral\) Vanguard){20101,11101} {20111,3101} {20111,1101})", allTrans),
        "Magnetar (Mineral) Vanguard"
    );
    TEST_EQ(resolveText("{20005,9015}(Heretic's End)", allTrans), "Heretic's End");
    std::cout << "testResolveTextParenthesesCleaning passed!" << std::endl;
}

void testResolveTextUnescaping() {
    std::unordered_map<std::string, std::unordered_map<std::string, std::string>> allTrans;
    TEST_EQ(resolveText(R"(\(Test\))", allTrans), "(Test)");
    std::cout << "testResolveTextUnescaping passed!" << std::endl;
}

void testBuildAndLoadMacroMapEndToEnd() {
    fs::path tmpRoot = fs::temp_directory_path() / "x4_analyzer_build_map_test";
    std::error_code ec;
    fs::remove_all(tmpRoot, ec);

    fs::create_directories(tmpRoot / "main" / "t", ec);
    fs::create_directories(tmpRoot / "main" / "assets", ec);
    fs::create_directories(tmpRoot / "dlc_one" / "t", ec);
    fs::create_directories(tmpRoot / "mod_fallback" / "t", ec);

    {
        std::ofstream f(tmpRoot / "main" / "t" / "0001-l044.xml", std::ios::binary);
        f << R"xml(<?xml version="1.0" encoding="UTF-8"?>
<language id="44">
  <page voiceid="999" id="20001">
    <t id="101">Small &amp; Medium Ship Showroom</t>
    <!-- </page> -->
    <t id="102">Base Sector Name</t>
    <t id="103">Main Base Value</t>
  </page>
  <page
    id='20002'>
    <t id='201'>Boso&apos;s Lab</t>
  </page>
</language>)xml";
    }
    {
        std::ofstream f(tmpRoot / "dlc_one" / "t" / "0001-l044.xml", std::ios::binary);
        f << R"xml(<language id="44"><page id="20001"><t id="103">DLC Override Value</t></page></language>)xml";
    }
    {
        std::ofstream f(tmpRoot / "mod_fallback" / "t" / "0001.xml", std::ios::binary);
        f << R"xml(<language><page id="20001"><t id="103">Should Not Overwrite L044</t><t id="104">Fallback Only</t></page></language>)xml";
    }
    {
        std::ofstream f(tmpRoot / "main" / "assets" / "macros.xml", std::ios::binary);
        f << R"xml(<macros>
  <!-- <macro name="commented_macro"><properties><identification name="{20001,101}"/></properties></macro> -->
  <macro name="dockarea_test_macro">
    <properties>
      <identification name="{20001,101}"/>
    </properties>
  </macro>
  <dataset macro="cluster_99_sector_001_macro">
    <properties>
      <identification name="{20001,102}"/>
    </properties>
  </dataset>
  <macro name="override_test_macro">
    <properties>
      <identification name="{20001,103}"/>
    </properties>
  </macro>
  <macro name="fallback_test_macro">
    <properties>
      <identification name="{20001,104}"/>
    </properties>
  </macro>
  <macro name="single_quote_page_macro">
    <properties>
      <identification name="{20002,201}"/>
    </properties>
  </macro>
  <macro name="Cluster_28_Sector001_macro" class="sector">
    <component ref="standardsector"/>
    <connections>
      <connection name="Zone003_Cluster_28_Sector001_connection" ref="zones">
        <offset>
          <position x="-101943.5" y="0" z="-122315.25"/>
        </offset>
        <macro ref="Zone003_Cluster_28_Sector001_macro" connection="sector"/>
      </connection>
      <connection name="Highway03_Cluster_18_Sector001_connection" ref="zonehighways">
        <offset>
          <position x="39869.0" y="0" z="-64947.0"/>
        </offset>
        <macro ref="Highway03_Cluster_18_Sector001_macro" connection="sector">
          <connections/>
        </macro>
      </connection>
    </connections>
  </macro>
</macros>)xml";
    }

    fs::path outJson = tmpRoot / "macro_map_out.json";
    bool ok = buildMacroMap(tmpRoot, outJson);
    TEST_CHECK(ok);

    auto loaded = loadMacroMap(outJson);
    TEST_EQ(loaded["dockarea_test_macro"], "Small & Medium Ship Showroom");
    TEST_EQ(loaded["cluster_99_sector_001_macro"], "Base Sector Name");
    TEST_EQ(loaded["cluster_99_sector001_macro"], "Base Sector Name");
    TEST_EQ(loaded["override_test_macro"], "DLC Override Value");
    TEST_EQ(loaded["fallback_test_macro"], "Fallback Only");
    TEST_EQ(loaded["single_quote_page_macro"], "Boso's Lab");
    TEST_CHECK(!loaded.contains("commented_macro"));
    TEST_EQ(loaded["ship_par_l_expeditionary_01_euh_macro"], "Trinity");

    auto db = loadMacroDatabase(outJson);
    TEST_CHECK(db.defaultOffsets.contains("zone003_cluster_28_sector001_macro"));
    TEST_EQ(db.defaultOffsets["zone003_cluster_28_sector001_macro"].x, -101943.5);
    TEST_EQ(db.defaultOffsets["zone003_cluster_28_sector001_macro"].z, -122315.25);
    TEST_CHECK(db.defaultOffsets.contains("highway03_cluster_18_sector001_macro"));
    TEST_EQ(db.defaultOffsets["highway03_cluster_18_sector001_macro"].x, 39869.0);

    fs::remove_all(tmpRoot, ec);
    std::cout << "testBuildAndLoadMacroMapEndToEnd passed!" << std::endl;
}

void runBuildMapTests() {
    int before = g_testFailures;
    testResolveTextTagSubstitution();
    testResolveTextRecursive();
    testResolveTextParenthesesCleaning();
    testResolveTextUnescaping();
    testBuildAndLoadMacroMapEndToEnd();
    if (g_testFailures == before) {
        std::cout << "[PASS] All Build Map Tests Passed!\n" << std::endl;
    }
}

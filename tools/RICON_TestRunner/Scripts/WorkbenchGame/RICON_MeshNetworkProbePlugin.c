//! TOOL_ONLY: проверка тактической сети Mesh/MANET (Ф-12), самовосстановления/АКБ (Ф-13) и гибридных магистралей (Ф-14).
[WorkbenchPluginAttribute(name: "RICON: сеть Mesh Ф-12/Ф-13/Ф-14", description: "Проверка multi-hop обхода горы, самовосстановления, кластеров, АКБ и ВОЛС/SatCom мостов", wbModules: {"ScriptEditor"})]
class RICON_MeshNetworkProbePlugin : WorkbenchPlugin
{
	override void RunCommandline()
	{
		Print("[RICON_MESH_PROBE] start");
		bool ok = RICON_MeshNetworkFixtures.RunAll();
		PrintFormat("[RICON_MESH_PROBE] checks=%1 failures=%2 firstFailure=%3",
			RICON_MeshNetworkFixtures.m_iChecks,
			RICON_MeshNetworkFixtures.m_iFailures,
			RICON_MeshNetworkFixtures.m_sFirstFailure);
		if (ok)
		{
			Print("[RICON_MESH_PROBE] done: PASS");
			Workbench.Exit(0);
		}
		else
		{
			Print("[RICON_MESH_PROBE] done: FAIL");
			Workbench.Exit(5);
		}
	}
}

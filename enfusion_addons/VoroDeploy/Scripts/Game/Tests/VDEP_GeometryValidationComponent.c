// Runner. Attach to any entity in a test world, or call
// VDEP_CoreContractTestSuite.RunAll() directly from a Workbench script.
//
// The world-free suites need no world, so this runs at OnPostInit rather than
// waiting for a game mode: the earlier it fails, the less log there is to read
// past. Loaded-world cases run one tick later, once the owner's other
// components have had a chance to initialize.

[ComponentEditorProps(category: "GameScripted/VoroDeploy/Validation", description: "Runs VoroDeploy's world-free and loaded-world geometry fixtures once when initialized")]
class VDEP_GeometryValidationComponentClass : ScriptComponentClass
{
}

class VDEP_GeometryValidationComponent : ScriptComponent
{
	protected static bool s_bRanInProcess;
	protected IEntity m_Owner;

	[Attribute("1", UIWidgets.CheckBox, "Run the solver fixtures once in this process.", category: "VoroDeploy/Validation")]
	protected bool m_bRunOnInit;

	override protected void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		m_Owner = owner;

		if (!m_bRunOnInit || s_bRanInProcess)
			return;

		s_bRanInProcess = true;
		bool geometryPassed = VDEP_CoreContractTestSuite.RunAll();
		bool teamSpawnAreasPassed = VDEP_TeamSpawnAreaTestSuite.RunAll();
		bool playerSpawnPassed =
			VDEP_PlayerSpawnFinalizationTestSuite.RunAll();
		LogLevel completionLevel = LogLevel.NORMAL;
		if (!geometryPassed || !teamSpawnAreasPassed || !playerSpawnPassed)
			completionLevel = LogLevel.ERROR;
		PrintFormat(
			"VDEP_TEST event=all_world_free_complete result=%1 geometry=%2 teamSpawnAreas=%3 playerSpawn=%4",
			geometryPassed && teamSpawnAreasPassed && playerSpawnPassed,
			geometryPassed,
			teamSpawnAreasPassed,
			playerSpawnPassed,
			level: completionLevel
		);
		if (GetGame())
		{
			GetGame().GetCallqueue().CallLater(
				RunLoadedWorldCases,
				100,
				false
			);
		}
	}

	override void OnDelete(IEntity owner)
	{
		if (GetGame())
			GetGame().GetCallqueue().Remove(RunLoadedWorldCases);
		m_Owner = null;
		super.OnDelete(owner);
	}

	protected int m_iLoadedWorldReadinessAttempts;

	protected void RunLoadedWorldCases()
	{
		// The spawn service initializes asynchronously; on a fast world load a
		// fixed delay can land before service_ready and every OpenSession in
		// the loaded-world suites fails. Wait for readiness, bounded.
		VDEP_SpawnServiceComponent service;
		if (m_Owner)
		{
			service = VDEP_SpawnServiceComponent.Cast(
				m_Owner.FindComponent(VDEP_SpawnServiceComponent)
			);
		}
		if (service && !service.IsReady()
			&& m_iLoadedWorldReadinessAttempts < 100 && GetGame())
		{
			m_iLoadedWorldReadinessAttempts++;
			GetGame().GetCallqueue().CallLater(
				RunLoadedWorldCases,
				100,
				false
			);
			return;
		}
		VDEP_PlayerSpawnFinalizationTestSuite.RunLoadedWorld(m_Owner);
		VDEP_StructuredSpawnWorldTestSuite.RunAll(m_Owner);
		VDEP_SpawnHardeningTestSuite.RunAll(m_Owner);
	}
}

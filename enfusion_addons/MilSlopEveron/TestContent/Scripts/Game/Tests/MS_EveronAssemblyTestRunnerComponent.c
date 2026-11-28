// Runner for the world-free Everon assembly fixtures. Attach it to any entity
// in a validation copy of a world, or call
// MS_EveronAssemblyCompilerTestSuite.RunAll() directly from a Workbench script.
//
// The fixtures need no world and no game mode, so this runs at OnPostInit. It
// is deliberately not authored on any shipping prefab, and it never selects a
// play zone or otherwise touches a running match: loaded-world behaviour is
// established by hosting the scenario, not by a fixture.

[ComponentEditorProps(category: "GameScripted/Mil Slop/Validation", description: "Runs the world-free Everon assembly fixtures once when initialized.")]
class MS_EveronAssemblyTestRunnerComponentClass : ScriptComponentClass
{
}

class MS_EveronAssemblyTestRunnerComponent : ScriptComponent
{
	protected static bool s_bRanInProcess;

	[Attribute("1", UIWidgets.CheckBox, "Run the Everon assembly fixtures once in this process.", category: "Mil Slop/Validation")]
	protected bool m_bRunOnInit;

	override protected void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		if (!m_bRunOnInit || s_bRanInProcess)
			return;

		s_bRanInProcess = true;
		// RunAll logs its own passed/failed completion line, which is also the
		// proof that this runner fired at all.
		MS_EveronAssemblyCompilerTestSuite.RunAll();
	}
}

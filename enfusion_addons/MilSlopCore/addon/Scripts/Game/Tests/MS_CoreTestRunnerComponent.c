// Runner for the world-free Core fixtures. Attach it to any entity in a
// validation copy of a world, or call MS_CoreTestSuite.RunAll() directly from a
// Workbench script.
//
// The fixtures need no world and no game mode, so this runs at OnPostInit: the
// earlier it fails, the less log there is to read past. It is deliberately not
// authored on any shipping prefab, and it never reads or mutates host state.

[ComponentEditorProps(category: "GameScripted/Mil Slop/Validation", description: "Runs the world-free Mil Slop Core fixtures once when initialized.")]
class MS_CoreTestRunnerComponentClass : ScriptComponentClass
{
}

class MS_CoreTestRunnerComponent : ScriptComponent
{
	protected static bool s_bRanInProcess;

	[Attribute("1", UIWidgets.CheckBox, "Run the Core fixtures once in this process.", category: "Mil Slop/Validation")]
	protected bool m_bRunOnInit;

	override protected void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		if (!m_bRunOnInit || s_bRanInProcess)
			return;

		s_bRanInProcess = true;
		// RunAll logs its own passed/failed completion line, which is also the
		// proof that this runner fired at all.
		MS_CoreTestSuite.RunAll();
	}
}

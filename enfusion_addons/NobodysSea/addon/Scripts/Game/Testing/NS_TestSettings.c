[BaseContainerProps(configRoot: true)]
class NS_TestSettings
{
	static const ResourceName DEFAULT_RESOURCE = "{7F1D8A3C9042B601}Configs/Testing/NS_TestSettings.conf";
	protected static ref NS_TestSettings s_Settings;
	protected static BaseWorld s_World;

	[Attribute("0", UIWidgets.CheckBox, "Workbench Playground only: let Material Editor saves control the ocean during Play.", category: "Test selection")]
	bool m_bLiveMaterialTuning;
	[Attribute("-1", UIWidgets.EditBox, "Playground only: sea code applied when Play starts; -1 keeps the rig's initial code. Turn off Live Material Tuning.", params: "-1 9 1", category: "Playground sea")]
	int m_iPlaygroundSeaStart;
	[Attribute("-1", UIWidgets.EditBox, "Playground only: sea code the rig then transitions to; -1 runs no transition.", params: "-1 9 1", category: "Playground sea")]
	int m_iPlaygroundSeaTarget;
	[Attribute("-1", UIWidgets.EditBox, "Seconds for the playground transition; -1 uses the target template's time.", params: "-1 3600 1", category: "Playground sea")]
	float m_fPlaygroundSeaSeconds;
	[Attribute("-1", UIWidgets.EditBox, "Playground only: replaces the rig's Flash Height Step, in metres of wave height; -1 keeps it.", category: "Playground sea")]
	float m_fPlaygroundFlashHeightStep;

	static NS_TestSettings Get()
	{
		BaseWorld world = GetGame().GetWorld();
		if (s_Settings && s_World == world)
			return s_Settings;
		s_World = world;
		s_Settings = null;
		ResourceName path = DEFAULT_RESOURCE;
		if (FileIO.FileExists("$profile:NS_TestSettings.conf"))
			path = "{E5BC06F2158E49B3}$profile:NS_TestSettings.conf";
		Resource resource = BaseContainerTools.LoadContainer(path);
		if (resource && resource.IsValid())
			s_Settings = NS_TestSettings.Cast(BaseContainerTools.CreateInstanceFromContainer(resource.GetResource().ToBaseContainer()));
		if (!s_Settings)
		{
			Print("NS_TEST event=error reason=settings_load_failed", LogLevel.ERROR);
			s_Settings = new NS_TestSettings();
		}
		return s_Settings;
	}

	static void Reset(NS_TestSettings settings)
	{
		s_Settings = settings;
		s_World = GetGame().GetWorld();
		// Automated runners supply isolated profile settings on both host and client.
		if (FileIO.FileExists("$profile:NS_TestSettings.conf"))
			s_Settings = null;
	}

	//! NobodysSeaTestContent adds the automated suites.
	bool IsAutomated() { return false; }
}

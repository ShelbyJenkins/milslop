enum NS_ETestSuite
{
	SeaState = 0,
	CurrentIntegration = 1,
	Transition = 2,
	CurrentNetwork = 3,
	CurrentPerformance = 4,
	CurrentOnly = 5,
	FloatingProps = 7,
	WeatherModeIndependent = 11,
	WeatherModeIndependentWeatherDirection = 12,
	WeatherModeWeatherDrivesSea = 13,
	WindCoupling = 14,
	CurrentWetRoster = 15,
	CurrentPopulationPerformance = 18,
	CurrentSpherePerformance = 19,
	SwimmerParity = 20,
	RiverNetwork = 21,
	RiverMotion = 22,
	RiverSwimmerParity = 23,
	Multiplayer = 24,
	RiverElevation = 25,
	RiverRapidMotion = 26,
	FlashSteps = 27
}

[BaseContainerProps(configRoot: true)]
class NS_TestSettings
{
	static const ResourceName DEFAULT_RESOURCE = "{7F1D8A3C9042B601}Configs/Testing/NS_TestSettings.conf";
	protected static ref NS_TestSettings s_Settings;
	protected static BaseWorld s_World;

	[Attribute("0", UIWidgets.ComboBox, "Playground leaves the player, camera and current controls free. Automated runs the selected checks.", enums: {new ParamEnum("Playground", "0"), new ParamEnum("Automated", "1")}, category: "Test selection")]
	int m_iMode;
	[Attribute("0", UIWidgets.ComboBox, "CurrentWetRoster and river suites use NS_RiverTest; other suites use NS_OceanTest. Population benchmarks use collision proxies and production cadence; sphere benchmarks bypass client current.", enums: ParamEnumArray.FromEnum(NS_ETestSuite), category: "Test selection")]
	NS_ETestSuite m_eSuite;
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
	[Attribute("", UIWidgets.EditBox, "Optional name for captured wave series and screenshots; empty generates a timestamp.", category: "Capture")]
	string m_sRunId;
	[Attribute("0", UIWidgets.CheckBox, "Capture before/after views during the connected current trial.", category: "Capture")]
	bool m_bNetworkShots;
	[Attribute("0", UIWidgets.CheckBox, "Capture wind-coupling phases on the client.", category: "Capture")]
	bool m_bCouplingCapture;
	[Attribute("0", UIWidgets.CheckBox, "Measure wave height during wind-coupling phases.", category: "Capture")]
	bool m_bCouplingMeasureWaves;

	[Attribute("-1", UIWidgets.EditBox, "First captured sea code; -1 uses the controller's authored initial code.", params: "-1 9 1", category: "Sea capture")]
	int m_iSeaFirst;
	[Attribute("-1", UIWidgets.EditBox, "Last captured sea code; -1 ends at code 9 when a first code is set. Both -1 hold the authored initial code.", params: "-1 9 1", category: "Sea capture")]
	int m_iSeaLast;
	[Attribute("30", UIWidgets.EditBox, "Wave sampling duration after 30 seconds settling. Use 180 or 300 seconds for height calibration and disable Quick Height. The live HUD reports whether the sample is stable.", params: "30 1200 1", category: "Sea capture")]
	float m_fSeaSampleSeconds;
	[Attribute("0", UIWidgets.CheckBox, "Use 60-second states for the wave-period sweep.", category: "Sea capture")]
	bool m_bSeaPeriodSweep;
	[Attribute("1", UIWidgets.CheckBox, "Use a 20-second hold with a 15-second wave-height screening sample. Disable to use Sea Sample Seconds; choose 180 or 300 for height calibration.", category: "Sea capture")]
	bool m_bSeaQuickHeight;
	[Attribute("0", UIWidgets.CheckBox, "Use 20-second visual-only holds.", category: "Sea capture")]
	bool m_bSeaVisualOnly;
	[Attribute("25", UIWidgets.EditBox, "Survey camera height in metres.", params: "2 100 1", category: "Sea capture")]
	float m_fSeaCameraHeight;
	[Attribute("12", UIWidgets.EditBox, "Time of day for sea captures.", params: "0 23.99 0.1", category: "Sea capture")]
	float m_fSeaHour;
	[Attribute("Clear", UIWidgets.EditBox, "Weather preset used by sea captures.", category: "Sea capture")]
	string m_sSeaWeather;
	[Attribute("", UIWidgets.EditBox, "Optional experimental ocean surface material parameter.", category: "Material experiment")]
	string m_sSeaSurfaceParam;
	[Attribute("0", UIWidgets.EditBox, "Value of the selected surface parameter.", category: "Material experiment")]
	float m_fSeaSurfaceValue;
	[Attribute("", UIWidgets.EditBox, "Optional experimental ocean simulation float parameter.", category: "Material experiment")]
	string m_sSeaSimParam;
	[Attribute("0", UIWidgets.EditBox, "Value of the selected simulation parameter.", category: "Material experiment")]
	float m_fSeaSimValue;
	[Attribute("0", UIWidgets.CheckBox, "Use shorter performance sampling phases.", category: "Performance")]
	bool m_bPerfQuick;
	[Attribute("0", UIWidgets.CheckBox, "Run current response tuning phases.", category: "Performance")]
	bool m_bPerfTune;
	[Attribute("0", UIWidgets.CheckBox, "Measure without waiting for a connected client.", category: "Performance")]
	bool m_bPerfServerOnly;
	[Attribute("0", UIWidgets.CheckBox, "Place a pilot in the performance scene.", category: "Performance")]
	bool m_bPerfPilot;
	[Attribute("20", UIWidgets.EditBox, "Seconds to settle before each performance sample.", params: "20 180 1", category: "Performance")]
	float m_fPerfSettleSeconds;
	[Attribute("0", UIWidgets.EditBox, "Force one physics cadence in steps; zero keeps production cadence.", params: "0 60 1", category: "Performance")]
	int m_iPerfPeriod;
	[Attribute("", UIWidgets.Auto, "Cadence steps to compare with the production 16-step baseline. Empty disables the sweep.", category: "Performance")]
	ref array<int> m_aPerfCadence;
	[Attribute("0", UIWidgets.CheckBox, "Compare enabled and bypassed client current code.", category: "Performance")]
	bool m_bPerfClientScript;
	[Attribute("0", UIWidgets.CheckBox, "Bypass client current for the entire performance trial.", category: "Performance")]
	bool m_bPerfBypassClientCurrent;
	[Attribute("0", UIWidgets.CheckBox, "Sweep native proxy simulation/collision states.", category: "Performance")]
	bool m_bPerfNativeProxy;
	[Attribute("0", UIWidgets.ComboBox, "Optional native proxy state override.", enums: {new ParamEnum("Default", "0"), new ParamEnum("Simulation", "1"), new ParamEnum("Collision", "2")}, category: "Performance")]
	int m_iPerfSphereClientPhysics;
	[Attribute("0", UIWidgets.CheckBox, "Sweep the visible client population.", category: "Performance")]
	bool m_bPerfPopulation;
	[Attribute("-1", UIWidgets.ComboBox, "Fixed client population; Default keeps the suite layout.", enums: {new ParamEnum("Default", "-1"), new ParamEnum("0", "0"), new ParamEnum("111", "111"), new ParamEnum("333", "333")}, category: "Performance")]
	int m_iPerfClientPopulation;
	[Attribute("0", UIWidgets.CheckBox, "Move the observer through the streaming boundary.", category: "Performance")]
	bool m_bPerfStreaming;
	[Attribute("100", UIWidgets.EditBox, "Observer movement per streaming phase in metres.", params: "1 2200 1", category: "Performance")]
	int m_iPerfStreamingStep;
	[Attribute("2200", UIWidgets.EditBox, "Observer starting distance for streaming phases.", params: "1 10000 1", category: "Performance")]
	int m_iPerfStreamingStart;
	[Attribute("0", UIWidgets.CheckBox, "Sweep client-current range limits.", category: "Performance")]
	bool m_bPerfRange;
	[Attribute("200", UIWidgets.ComboBox, "Observed performance layout group radius in metres.", enums: {new ParamEnum("100", "100"), new ParamEnum("200", "200"), new ParamEnum("500", "500")}, category: "Performance")]
	int m_iPerfLayoutRadius;
	[Attribute("0", UIWidgets.EditBox, "Fixed client-current radius; zero uses the full population.", params: "0 10000 1", category: "Performance")]
	int m_iPerfClientCurrentRadius;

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
		s_Settings.NormalizePerformance();
		return s_Settings;
	}

	protected void NormalizePerformance()
	{
		if (!IsPerformance())
			return;
		if (m_eSuite == NS_ETestSuite.CurrentPopulationPerformance)
		{
			m_bPerfNativeProxy = false;
			m_bPerfRange = false;
			m_bPerfClientScript = false;
			if (!m_bPerfStreaming && m_iPerfClientPopulation < 0)
				m_bPerfPopulation = true;
			m_iPerfSphereClientPhysics = 2;
			m_iPerfLayoutRadius = 500;
			m_bPerfServerOnly = false;
			m_iPerfClientCurrentRadius = 0;
			m_iPerfPeriod = 0;
			m_aPerfCadence = null;
		}
		if (m_eSuite == NS_ETestSuite.CurrentSpherePerformance && m_iPerfSphereClientPhysics == 0)
			m_bPerfNativeProxy = true;
		if (m_eSuite == NS_ETestSuite.CurrentSpherePerformance || m_eSuite == NS_ETestSuite.CurrentPopulationPerformance)
			m_bPerfBypassClientCurrent = true;
	}

	static void Reset(NS_TestSettings settings)
	{
		s_Settings = settings;
		s_World = GetGame().GetWorld();
		// Automated runners supply isolated profile settings on both host and client.
		if (FileIO.FileExists("$profile:NS_TestSettings.conf"))
			s_Settings = null;
		if (s_Settings)
			s_Settings.NormalizePerformance();
	}

	bool IsAutomated() { return m_iMode == 1; }
	bool IsPerformance()
	{
		return IsAutomated() && (m_eSuite == NS_ETestSuite.CurrentPerformance || m_eSuite == NS_ETestSuite.CurrentPopulationPerformance || m_eSuite == NS_ETestSuite.CurrentSpherePerformance);
	}
	bool HasCadenceSweep() { return m_aPerfCadence && !m_aPerfCadence.IsEmpty(); }
	string SuiteName()
	{
		return SCR_Enum.GetEnumName(NS_ETestSuite, m_eSuite);
	}
}

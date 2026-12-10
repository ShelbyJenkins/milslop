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
modded class NS_TestSettings
{
	[Attribute("0", UIWidgets.ComboBox, "Playground leaves the player, camera and current controls free. Automated runs the selected checks.", enums: {new ParamEnum("Playground", "0"), new ParamEnum("Automated", "1")}, category: "Test selection")]
	int m_iMode;
	[Attribute("0", UIWidgets.ComboBox, "CurrentWetRoster and river suites use NS_RiverTest; other suites use NS_OceanTest. Population benchmarks use collision proxies and production cadence; sphere benchmarks bypass client current.", enums: ParamEnumArray.FromEnum(NS_ETestSuite), category: "Test selection")]
	NS_ETestSuite m_eSuite;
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

	override static NS_TestSettings Get()
	{
		NS_TestSettings settings = super.Get();
		settings.NormalizePerformance();
		return settings;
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

	override bool IsAutomated() { return m_iMode == 1; }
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

modded class NS_TestConfiguratorEntity
{
	override protected ResourceName FixturePrefab(NS_TestSettings settings)
	{
		if (!settings.IsAutomated())
			return super.FixturePrefab(settings);
		string suite = settings.SuiteName();
		bool riverSuite = suite == "RiverNetwork" || suite == "RiverMotion" || suite == "RiverSwimmerParity" || suite == "RiverElevation" || suite == "RiverRapidMotion" || suite == "CurrentWetRoster";
		if (riverSuite != m_bRiver)
		{
			Print("NS_TEST event=error reason=suite_requires_other_world suite=" + suite, LogLevel.ERROR);
			return string.Empty;
		}
		switch (suite)
		{
			case "CurrentIntegration": return "{0F08CD6E0DA24478}Prefabs/Testing/Fixtures/NS_CurrentIntegration.et";
			case "CurrentNetwork": return "{F38A5A8C12F94FB8}Prefabs/Testing/Fixtures/NS_CurrentNetwork.et";
			case "CurrentOnly": return "{2CC7E2544C4F44E0}Prefabs/Testing/Fixtures/NS_CurrentOnly.et";
			case "CurrentPerformance": return "{3809D1FEDBA54916}Prefabs/Testing/Fixtures/NS_CurrentPerformance.et";
			case "CurrentPopulationPerformance": return "{91E2D000FD934458}Prefabs/Testing/Fixtures/NS_CurrentPopulationPerformance.et";
			case "CurrentSpherePerformance": return "{D2DFBBDCBD1343A5}Prefabs/Testing/Fixtures/NS_CurrentSpherePerformance.et";
			case "CurrentWetRoster": return "{C681E38FB8294730}Prefabs/Testing/Fixtures/NS_CurrentWetRoster.et";
			case "FlashSteps": return "{DFE2EB994ABD4A73}Prefabs/Testing/Fixtures/NS_FlashSteps.et";
			case "FloatingProps": return "{D0ECAB388CA54FB1}Prefabs/Testing/Fixtures/NS_FloatingProps.et";
			case "Multiplayer": return "{DB5B0C468B6D4D10}Prefabs/Testing/Fixtures/NS_Multiplayer.et";
			case "RiverElevation": return "{C681E38FB8294740}Prefabs/Testing/Fixtures/NS_RiverElevation.et";
			case "RiverMotion": return "{C681E38FB8294710}Prefabs/Testing/Fixtures/NS_RiverPlayground.et";
			case "RiverNetwork": return "{C681E38FB8294700}Prefabs/Testing/Fixtures/NS_RiverNetwork.et";
			case "RiverRapidMotion": return "{9A412A1238D04E08}Prefabs/Testing/Fixtures/NS_RiverRapidMotion.et";
			case "RiverSwimmerParity": return "{C681E38FB8294720}Prefabs/Testing/Fixtures/NS_RiverSwimmerParity.et";
			case "SeaState": return "{737A2E7ACF65433F}Prefabs/Testing/Fixtures/NS_SeaState.et";
			case "SwimmerParity": return "{08B4EDC0EF224759}Prefabs/Testing/Fixtures/NS_SwimmerParity.et";
			case "Transition": return "{006BE96AEBAA407B}Prefabs/Testing/Fixtures/NS_Transition.et";
			case "WeatherModeIndependent": return "{AA32155B2F5B48DE}Prefabs/Testing/Fixtures/NS_WeatherModeIndependent.et";
			case "WeatherModeIndependentWeatherDirection": return "{99D9ADD1E5DF4AF4}Prefabs/Testing/Fixtures/NS_WeatherModeIndependentWeatherDirection.et";
			case "WeatherModeWeatherDrivesSea": return "{598DAD934B6A4254}Prefabs/Testing/Fixtures/NS_WeatherModeWeatherDrivesSea.et";
			case "WindCoupling": return "{CE5E5186C51D41F2}Prefabs/Testing/Fixtures/NS_WindCoupling.et";
		}
		Print("NS_TEST event=error reason=fixture_missing suite=" + suite, LogLevel.ERROR);
		return string.Empty;
	}
}

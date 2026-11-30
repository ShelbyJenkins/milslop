class TW_ValidationRainbowGeometry : RV_GeometryTestSuite
{
	static bool RunSmokeChecks()
	{
		RV_GeometryTestState state = new RV_GeometryTestState();
		TestSmokeEmitterLayout(state);
		return state.Failed == 0;
	}
}

[WorkbenchPluginAttribute(name: "Validate Rainbow Veil palette consumers", wbModules: {"ResourceManager"})]
class TW_RainbowPaletteValidationPlugin : ResourceManagerPlugin
{
	override void RunCommandline()
	{
		bool geometry = TW_ValidationRainbowGeometry.RunSmokeChecks();
		RV_CurtainRainbowSmokeConfiguration defaults = RV_CurtainRainbowSmokeConfiguration.CreateRuntimeDefaults();
		bool canonical = defaults.GetPaletteDefinition() == TW_StaticSmokePalette.DEFINITION_RESOURCE;
		if (!geometry || !canonical)
		{
			Print("TW_PALETTE_VALIDATION result=fail layout=" + geometry + " canonical=" + canonical, LogLevel.ERROR);
			Workbench.Exit(1);
			return;
		}
		Print("TW_PALETTE_VALIDATION result=pass");
		Workbench.Exit(0);
	}
}

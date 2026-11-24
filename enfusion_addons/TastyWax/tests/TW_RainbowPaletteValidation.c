// Optional native consumer checks, copied into the disposable test addon only.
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
class TW_RainbowPaletteValidationPlugin : TW_SmokePaletteGenerationValidationPlugin
{
	override protected void CheckConsumerIntegration()
	{
		Check(TW_ValidationRainbowGeometry.RunSmokeChecks(), "existing_rainbow_smoke_geometry_checks");
		RV_CurtainRainbowSmokeConfiguration defaults = RV_CurtainRainbowSmokeConfiguration.CreateRuntimeDefaults();
		Check(defaults.GetPaletteDefinition() == TW_StaticSmokePalette.DEFINITION_RESOURCE,
			"rainbow_runtime_defaults_preserve_palette");
	}
}

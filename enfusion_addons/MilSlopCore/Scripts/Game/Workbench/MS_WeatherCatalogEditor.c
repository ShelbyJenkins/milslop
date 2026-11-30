#ifdef WORKBENCH
// Publication can recreate the manager. Keep the pending callback across that
// replacement, without adding a helper entity to the saved world.
modded class TimeAndWeatherManagerEntity
{
	static ref ScriptInvoker s_MSWeatherCatalogStep;

	override int _WB_GetAfterWorldUpdateSpecs(IEntitySource src)
	{
		return super._WB_GetAfterWorldUpdateSpecs(src) | EEntityFrameUpdateSpecs.CALL_ALWAYS;
	}

	override void _WB_AfterWorldUpdate(float timeSlice)
	{
		super._WB_AfterWorldUpdate(timeSlice);
		if (s_MSWeatherCatalogStep) s_MSWeatherCatalogStep.Invoke();
	}
}
#endif

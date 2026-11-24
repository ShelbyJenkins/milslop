// Starts Play at night in the one world whose game mode carries it, so night
// lighting can be reviewed without touching the time of the parent world or the
// shared settings. It sets the clock once, at the same point the retail
// time-and-weather handler applies its starting hour.
[ComponentEditorProps(category: "GameScripted/RainbowVeil", description: "Starts Play at night in this world only.")]
class RV_AuthoringNightComponentClass : SCR_BaseGameModeComponentClass
{
}

class RV_AuthoringNightComponent : SCR_BaseGameModeComponent
{
	[Attribute("0", desc: "Start Play at 23:30 in this world. Restart Play after changing it.")]
	protected bool m_bStartAtNight;

	protected static const float NIGHT_START_HOUR = 23.5;

	override void OnWorldPostProcess(World world)
	{
		super.OnWorldPostProcess(world);
		if (!m_bStartAtNight || !Replication.IsServer() || !GetGame().InPlayMode())
			return;

		ChimeraWorld chimeraWorld = ChimeraWorld.CastFrom(world);
		if (!chimeraWorld)
			return;
		TimeAndWeatherManagerEntity timeManager = chimeraWorld.GetTimeAndWeatherManager();
		if (!timeManager)
			return;

		timeManager.SetTimeOfTheDay(NIGHT_START_HOUR, true);
		PrintFormat("RV_AUTHORING event=night_start hour=%1", timeManager.GetTimeOfTheDay());
	}
}

//! One world and two clients: independent ships run the helicopter, jeep and car checks concurrently.
class CBMC_DeckHelicoptersCheck : CBMC_Check
{
	protected ref array<ref CBMC_Check> m_aChecks = {};
	protected CBMC_Check m_Jeep;
	protected CBMC_Check m_Car;
	protected bool m_bStarted;

	override bool RunsOnClients() { return true; }
	override bool RunsOnThisClient() { return true; }

	override void Frame(IEntity gameMode, float timeSlice)
	{
		if (m_bFinished)
			return;
		if (!m_bStarted)
		{
			if (Replication.IsClient() && !CBM_DeckViewRecorderComponent.PlayersReady())
				return;
			m_bStarted = true;
			m_World = gameMode.GetWorld();
			CBM_DeckTestComponent suite = DeckSettings();
			if (!suite || !suite.ValidSettings())
			{
				Fail("invalid_helicopter_scenario");
				return;
			}
			set<int> modes = new set<int>();
			set<string> ships = new set<string>();
			foreach (string name : suite.m_aConcurrentScenarios)
			{
				IEntity entity = m_World.FindEntityByName(name);
				CBM_DeckTestComponent settings;
				if (entity)
					settings = CBM_DeckTestComponent.Cast(entity.FindComponent(CBM_DeckTestComponent));
				if (!settings || !settings.ValidSettings() || (settings.m_eCheck != CBM_DeckAcceptance.HELICOPTER && settings.m_eCheck != CBM_DeckAcceptance.HELICOPTER_BOTS && settings.m_eCheck != CBM_DeckAcceptance.LOADED && settings.m_eCheck != CBM_DeckAcceptance.JEEP && settings.m_eCheck != CBM_DeckAcceptance.CAR) || modes.Contains(settings.m_eCheck) || ships.Contains(settings.m_sShipPrefab))
				{
					Fail("invalid_concurrent_scenario name=" + name);
					return;
				}
				modes.Insert(settings.m_eCheck);
				ships.Insert(settings.m_sShipPrefab);
				CBMC_Check check = Create(settings.CheckName(), settings);
				if (Replication.IsClient() && !check.RunsOnThisClient())
					continue;
				m_aChecks.Insert(check);
				if (settings.m_eCheck == CBM_DeckAcceptance.JEEP)
					m_Jeep = check;
				if (settings.m_eCheck == CBM_DeckAcceptance.CAR)
					m_Car = check;
			}
			Log(string.Format("event=begin check=%1 concurrent_groups=%2", m_sName, m_aChecks.Count()));
		}

		bool finished = true;
		foreach (CBMC_Check active : m_aChecks)
		{
			// The second client drives the jeep first, then the car. The server runs the car's ship
			// from the start, so that client finds it at a steady turn.
			if (active == m_Car && Replication.IsClient() && m_Jeep && !m_Jeep.IsFinished())
			{
				finished = false;
				continue;
			}
			active.Frame(gameMode, timeSlice);
			finished = finished && active.IsFinished();
		}
		if (!finished)
			return;
		foreach (CBMC_Check result : m_aChecks)
			IncludeResult(result);
		Finish();
	}
}

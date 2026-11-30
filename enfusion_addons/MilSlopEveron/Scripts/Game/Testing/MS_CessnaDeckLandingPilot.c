class MS_CessnaDeckLandingTarget : MP_AircraftLandingTarget
{
	override bool HasWheelContact(IEntity aircraft)
	{
		MS_RaceDeckFinishEntity finish = MS_RaceDeckFinishEntity.Cast(m_Marker);
		return finish && finish.WheelsOnDeck(aircraft);
	}
}

// Mil Slop owns the stop-and-exit finish and CBM's moving-deck exit operation.
class MS_CessnaDeckLandingPilot
{
	MS_RaceDeckFinishEntity m_Finish;
	float m_fStoppedAt = -1;
	float m_fNextExit;

	void Begin(MS_CessnaRacePilot pilot, MS_RaceDeckFinishEntity finish, vector offset, float speed, float glideSlope)
	{
		m_Finish = finish;
		MS_CessnaDeckLandingTarget target = new MS_CessnaDeckLandingTarget();
		target.m_Marker = finish;
		pilot.m_Flight.Land(target, offset, speed, glideSlope);
		MP_VehicleGunfireComponent guns = MP_VehicleGunfireComponent.Cast(pilot.m_Plane.FindComponent(MP_VehicleGunfireComponent));
		if (guns) guns.SetBotPilot(null);
	}

	bool Update(MS_CessnaRacePilot pilot, float now)
	{
		if (!m_Finish)
			return false;
		if (!m_Finish.VehicleStopped(pilot.m_Plane))
		{
			m_fStoppedAt = -1;
			return false;
		}
		if (m_fStoppedAt < 0)
		{
			m_fStoppedAt = now;
			Print("MS_CESSNA_LANDING event=stopped");
		}
		if (now - m_fStoppedAt < m_Finish.m_fSettleSeconds)
			return false;
		if (m_Finish.OnFootOnDeck(pilot.m_Driver))
			return true;
		CompartmentAccessComponent access = CompartmentAccessComponent.Cast(pilot.m_Driver.FindComponent(CompartmentAccessComponent));
		if (access && access.IsInCompartment() && !access.IsGettingOut() && now >= m_fNextExit)
		{
			pilot.m_Lifecycle.SetSeatRequired(false);
			m_fNextExit = now + 3;
			CBM_DeckExitFrame frame = new CBM_DeckExitFrame(pilot.m_Plane);
			bool exiting = frame.ExitAtDeckSpeed(pilot.m_Driver, -1, ECloseDoorAfterActions.CLOSE_DOOR);
			frame.Restore();
			PrintFormat("MS_CESSNA_LANDING event=exit_requested accepted=%1", exiting);
		}
		return false;
	}
}

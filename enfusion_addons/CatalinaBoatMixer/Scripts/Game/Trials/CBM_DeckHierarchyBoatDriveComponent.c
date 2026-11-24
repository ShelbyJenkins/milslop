[ComponentEditorProps(category: "GameScripted/Catalina Boat Mixer", description: "Shared test deck: cruise straight ahead after the fleet settles; brake before the terrain or standalone world's edge.")]
class CBM_DeckHierarchyBoatDriveComponentClass : ScriptComponentClass
{
}

//! World-only cruise order for a boat's helm. The normal boat simulation supplies propulsion and
//! replication. A short delay lets the ship float and the player enter Play before it moves.
class CBM_DeckHierarchyBoatDriveComponent : ScriptComponent
{
	[Attribute("20", UIWidgets.Slider, "Seconds to let the fleet settle before driving. The standalone deck world uses 3 seconds.", "0 60 1")]
	protected float m_fStartDelaySeconds;
	[Attribute("3", UIWidgets.EditBox, "Target forward speed in metres per second.")]
	protected float m_fCruiseSpeed;
	[Attribute("20", UIWidgets.EditBox, "Cruise order for the multiplayer vehicle regression, in m/s. Above the ship's top speed keeps full throttle throughout the check.")]
	protected float m_fMultiplayerCheckSpeed;
	[Attribute("-1", UIWidgets.Slider, "Rudder during the multiplayer interaction and cargo recovery checks. Use -1 for port or 1 for starboard.", "-1 1 2")]
	protected float m_fMultiplayerCheckRudder;
	[Attribute("4", UIWidgets.EditBox, "Cargo recovery test impulse divided by cargo mass, in m/s. Must cause a visible slide before the deck holds it again.")]
	protected float m_fMultiplayerCargoKick;
	[Attribute("0", UIWidgets.Slider, "How fast the ordered speed rises toward the target, in metres a second each second, for a smooth start. 0 orders the target at once, a full-throttle start.", "0 1 0.01")]
	protected float m_fAcceleration;
	[Attribute("0 0 0", UIWidgets.EditBox, "Minimum operating corner in a world without terrain. Only X/Z are used; ocean world bounds often enclose only its authored objects.")]
	protected vector m_vOpenWaterMin;
	[Attribute("16000 0 16000", UIWidgets.EditBox, "Maximum operating corner in a world without terrain. Leave room for the 800 m braking lookahead and 200 m hull margin.")]
	protected vector m_vOpenWaterMax;
	static const int DRIVE_UPDATE_MILLISECONDS = 250;
	static const float EDGE_BRAKE_DISTANCE_METRES = 800;
	static const float EDGE_HULL_MARGIN_METRES = 200;
	static const float STOPPED_SPEED_METRES_PER_SECOND = 0.25;

	protected CBM_HelmComponent m_Helm;
	protected vector m_vTerrainMin;
	protected vector m_vTerrainMax;
	protected bool m_bBraking;
	protected bool m_bStopped;
	protected bool m_bPaused;
	//! The speed ordered now, rising toward the target at m_fAcceleration.
	protected float m_fOrderedSpeed;

	//------------------------------------------------------------------------------------------------
	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		if (SCR_Global.IsEditMode())
			return;

		SetEventMask(owner, EntityEvent.INIT);
	}

	//------------------------------------------------------------------------------------------------
	override void EOnInit(IEntity owner)
	{
		if (Replication.IsClient())
			return;

		m_Helm = CBM_HelmComponent.Cast(owner.FindComponent(CBM_HelmComponent));
		if (!m_Helm)
		{
			Print("CBM_DECK_HIERARCHY event=drive_unavailable reason=no_helm", LogLevel.ERROR);
			return;
		}

		GetGame().GetCallqueue().CallLater(BeginDriving, m_fStartDelaySeconds * 1000, false);
	}

	//------------------------------------------------------------------------------------------------
	protected void BeginDriving()
	{
		GenericWorldEntity worldEntity = GetGame().GetWorldEntity();
		GenericTerrainEntity terrain;
		if (worldEntity)
			terrain = worldEntity.GetTerrain(0, 0);

		if (terrain)
			terrain.GetTerrainBoundBox(m_vTerrainMin, m_vTerrainMax);
		else
		{
			m_vTerrainMin = m_vOpenWaterMin;
			m_vTerrainMax = m_vOpenWaterMax;
		}
		if (m_vTerrainMin[0] >= m_vTerrainMax[0] || m_vTerrainMin[2] >= m_vTerrainMax[2])
		{
			Print("CBM_DECK_HIERARCHY event=drive_unavailable reason=invalid_operating_bounds", LogLevel.ERROR);
			return;
		}
		KeepDriving();
		GetGame().GetCallqueue().CallLater(KeepDriving, DRIVE_UPDATE_MILLISECONDS, true);
		Print(string.Format("CBM_DECK_HIERARCHY event=drive_begin minimum_delay_seconds=%1 position=%2", m_fStartDelaySeconds, GetOwner().GetOrigin()), LogLevel.NORMAL);
	}

	//------------------------------------------------------------------------------------------------
	protected void KeepDriving()
	{
		if (m_bPaused)
			return;

		IEntity boat = GetOwner();
		if (!boat || !boat.GetPhysics() || !m_Helm.StartEngine())
			return;

		m_Helm.SetRudder(0);
		if (m_bStopped)
			return;

		vector transform[4];
		boat.GetTransform(transform);
		if (m_bBraking)
		{
			float speedAhead = vector.Dot(boat.GetPhysics().GetVelocity(), transform[2]);
			if (speedAhead > STOPPED_SPEED_METRES_PER_SECOND)
			{
				m_Helm.SetThrottle(-1);
				return;
			}

			m_Helm.SetThrottle(0);
			m_bStopped = true;
			Print(string.Format("CBM_DECK_HIERARCHY event=boundary_stop position=%1 speed_ahead=%2", boat.GetOrigin(), speedAhead), LogLevel.NORMAL);
			return;
		}

		vector origin = boat.GetOrigin();
		vector ahead = origin + transform[2] * EDGE_BRAKE_DISTANCE_METRES;
		if (ahead[0] <= m_vTerrainMin[0] + EDGE_HULL_MARGIN_METRES || ahead[0] >= m_vTerrainMax[0] - EDGE_HULL_MARGIN_METRES || ahead[2] <= m_vTerrainMin[2] + EDGE_HULL_MARGIN_METRES || ahead[2] >= m_vTerrainMax[2] - EDGE_HULL_MARGIN_METRES)
		{
			m_bBraking = true;
			m_Helm.SetThrottle(-1);
			Print(string.Format("CBM_DECK_HIERARCHY event=boundary_brake position=%1 terrain_min=%2 terrain_max=%3", origin, m_vTerrainMin, m_vTerrainMax), LogLevel.NORMAL);
			return;
		}

		if (m_fAcceleration > 0)
			m_fOrderedSpeed = Math.Min(m_fOrderedSpeed + m_fAcceleration * (DRIVE_UPDATE_MILLISECONDS / 1000.0), m_fCruiseSpeed);
		else
			m_fOrderedSpeed = m_fCruiseSpeed;

		float cruiseSpeedAhead = vector.Dot(boat.GetPhysics().GetVelocity(), transform[2]);
		m_Helm.SetThrottle(Math.Clamp((m_fOrderedSpeed - cruiseSpeedAhead) * 0.35, -1, 1));
	}

	//------------------------------------------------------------------------------------------------
	//! A new target forward speed, for a check that slows the ship and speeds it up again.
	void SetCruiseSpeed(float speed)
	{
		m_fCruiseSpeed = speed;
	}

	float GetMultiplayerCheckSpeed()
	{
		return m_fMultiplayerCheckSpeed;
	}

	float GetMultiplayerCheckRudder()
	{
		return m_fMultiplayerCheckRudder;
	}

	float GetMultiplayerCargoKick()
	{
		return m_fMultiplayerCargoKick;
	}

	//! Let an authored maneuver control the helm without competing cruise orders.
	void SetPaused(bool paused)
	{
		m_bPaused = paused;
	}

	//------------------------------------------------------------------------------------------------
	//! A new rise of the ordered speed, for a check that needs a full-throttle start.
	void SetAcceleration(float acceleration)
	{
		m_fAcceleration = acceleration;
	}

	//------------------------------------------------------------------------------------------------
	float GetCruiseSpeed()
	{
		return m_fCruiseSpeed;
	}

	//------------------------------------------------------------------------------------------------
	override void OnDelete(IEntity owner)
	{
		if (GetGame())
		{
			GetGame().GetCallqueue().Remove(BeginDriving);
			GetGame().GetCallqueue().Remove(KeepDriving);
		}

		super.OnDelete(owner);
	}
}

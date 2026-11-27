enum CBM_DeckAcceptance
{
	NONE,
	DRIVE,
	HOLD,
	LOADED,
	CAR,
	HELICOPTER,
	HELICOPTERS,
	HELICOPTER_BOTS,
	JEEP,
	ARRIVALS
}

[ComponentEditorProps(category: "GameScripted/Catalina Boat Mixer/Ship Acceptance", description: "Ship and fixture configuration shared by deck acceptance checks and recording. Each scenario entity in a world carries one, alongside the deck recorder; only the selected scenario runs.")]
class CBM_DeckTestComponentClass : ScriptComponentClass
{
}

//! A world can hold several scenario entities. A launcher selects one with -cbmcDeckScenario=<entity
//! name> on every peer; without it, the entity with Default Scenario ticked runs, as in Workbench Play.
class CBM_DeckTestComponent : ScriptComponent
{
	[Attribute("0", UIWidgets.CheckBox, "Run this scenario in Workbench Play, or whenever a launcher names none. Tick it on one scenario entity per world; launchers select the others by entity name.")]
	bool m_bDefaultScenario;
	[Attribute("", UIWidgets.ResourcePickerThumbnail, "Ship prefab to test. Exactly one matching flight deck must exist; inherited variants match too.", "et")]
	ResourceName m_sShipPrefab;
	[Attribute("0", UIWidgets.ComboBox, "Automatic acceptance sequence. None records the authored scene without driving a check.", enums: ParamEnumArray.FromEnum(CBM_DeckAcceptance))]
	CBM_DeckAcceptance m_eCheck;
	[Attribute(desc: "Scenario entities running player flight, bot occupants, loaded-deck flight, the jeep and the car concurrently, each with its own ship prefab.")]
	ref array<string> m_aConcurrentScenarios;
	[Attribute("-10 -5 -20", UIWidgets.EditBox, "Minimum model-space position for discovering deck bodies, in metres.")]
	vector m_vSearchMin;
	[Attribute("10 10 20", UIWidgets.EditBox, "Maximum model-space position for discovering deck bodies, in metres.")]
	vector m_vSearchMax;
	[Attribute("-10 -5 -20", UIWidgets.EditBox, "Minimum model-space position considered aboard by the drive and hold checks, including room above the deck for the lift test.")]
	vector m_vAboardMin;
	[Attribute("10 20 20", UIWidgets.EditBox, "Maximum model-space position considered aboard by the drive and hold checks.")]
	vector m_vAboardMax;
	[Attribute("-10 1 -20", UIWidgets.EditBox, "Minimum corner of the deck measurement envelope, in ship model space.")]
	vector m_vMeasureMin;
	[Attribute("10 1 20", UIWidgets.EditBox, "Maximum corner of the deck measurement envelope. Equal heights describe a flat deck.")]
	vector m_vMeasureMax;
	[Attribute(desc: "World entity names of the loaded-deck fixtures. Used on the server; recordings discover bodies within Search Min/Max on every peer.")]
	ref array<string> m_aBodies;
	[Attribute(desc: "Names from Bodies of helicopters the loaded-deck check should lift and land.")]
	ref array<string> m_aFlownBodies;
	[Attribute("", UIWidgets.EditBox, "World entity name of the cargo used by the multiplayer car acceptance check.")]
	string m_sCargoName;
	[Attribute("0 1 0", UIWidgets.EditBox, "Model-space car position for the multiplayer check.")]
	vector m_vCarSpot;
	[Attribute("0 1 10", UIWidgets.EditBox, "Model-space helicopter position for the multiplayer check.")]
	vector m_vHelicopterSpot;
	[Attribute("0 1 -20", UIWidgets.EditBox, "Model-space position of the car whose bot driver sits parked in the bot vehicle check; Car Spot is the car its bot drives slowly.")]
	vector m_vParkedCarSpot;
	[Attribute("0 1 20", UIWidgets.EditBox, "Model-space position of the helicopter whose bot pilot sits parked in the bot vehicle check; Helicopter Spot is the one its bot flies off the deck.")]
	vector m_vParkedHelicopterSpot;
	[Attribute("0 1 30", UIWidgets.EditBox, "Model-space point on clear deck where the arrivals check puts a player and bots. Leave 10 m clear to either side.")]
	vector m_vArrivalPoint;
	[Attribute("0 1 -10", UIWidgets.EditBox, "Model-space spawn point for the driven-car check. Leave a clear forward driving lane.")]
	vector m_vDrivePoint;
	[Attribute("0 1 -10", UIWidgets.EditBox, "Model-space spawn point for the hold-strength check.")]
	vector m_vHoldPoint;
	[Attribute("3", UIWidgets.EditBox, "Target ship speed for the driven-car check, in m/s.")]
	float m_fDriveSpeed;
	[Attribute("3", UIWidgets.EditBox, "Target ship speed for the hold-strength check, in m/s.")]
	float m_fHoldSpeed;
	[Attribute("60", UIWidgets.EditBox, "Maximum roll for the hold-strength diagnostic, in degrees.")]
	float m_fHoldRoll;
	[Attribute("0", UIWidgets.EditBox, "Heading of the hold-test body relative to the ship, in degrees.")]
	float m_fHoldYaw;
	[Attribute("{ADE1A1DE5CA10005}Prefabs/Testing/CBMC_DeckCargoContainer.et", UIWidgets.ResourcePickerThumbnail, "Body spawned by the hold-strength check. Select cargo, a car, or a heavy vehicle.", "et")]
	ResourceName m_sHoldBody;
	[Attribute("{F649585ABB3706C4}Prefabs/Vehicles/Wheeled/M151A2/M151A2.et", UIWidgets.ResourcePickerThumbnail, "Wheeled vehicle spawned by the driven-car check.", "et")]
	ResourceName m_sDriveVehicle;
	[Attribute("0", UIWidgets.CheckBox, "Maintenance control: disable holds during hold-strength or loaded-deck checks.")]
	bool m_bDisableHolds;
	[Attribute("0", UIWidgets.CheckBox, "Retain the authored waves during the hold-strength check.")]
	bool m_bHoldWaves;
	[Attribute("{A44F483060C647CF}Materials/SeaStates/NS_SeaState6_Simulation.emat", UIWidgets.ResourcePickerThumbnail, "Ocean simulation material used by the world; only checks requiring calm water modify it temporarily.", "emat")]
	ResourceName m_sOceanMaterial;
	[Attribute("0", UIWidgets.EditBox, "Wind speed while a check requests calm water.")]
	float m_fCalmWindSpeed;
	[Attribute("{26A9756790131354}Prefabs/Characters/Factions/BLUFOR/US_Army/Character_US_Rifleman.et", UIWidgets.ResourcePickerThumbnail, "Character spawned as the driven-car pilot.", "et")]
	ResourceName m_sCharacter;

	protected static ref array<CBM_DeckTestComponent> s_aSettings = {};
	protected static bool s_bSelectionQueued;

	static CBM_DeckTestComponent Find(World world)
	{
		foreach (CBM_DeckTestComponent settings : s_aSettings)
		{
			if (settings && settings.GetOwner() && settings.GetOwner().GetWorld() == world)
				return settings;
		}
		return null;
	}

	string CheckName()
	{
		switch (m_eCheck)
		{
			case CBM_DeckAcceptance.DRIVE: return "deck-drive";
			case CBM_DeckAcceptance.HOLD: return "deck-lock";
			case CBM_DeckAcceptance.LOADED: return "deck-world";
			case CBM_DeckAcceptance.CAR: return "deck-mp";
			case CBM_DeckAcceptance.HELICOPTER: return "deck-mp";
			case CBM_DeckAcceptance.HELICOPTERS: return "deck-helicopters";
			case CBM_DeckAcceptance.HELICOPTER_BOTS: return "deck-bots";
			case CBM_DeckAcceptance.JEEP: return "deck-bots";
			case CBM_DeckAcceptance.ARRIVALS: return "deck-arrivals";
		}
		return string.Empty;
	}

	bool IsAboard(vector local)
	{
		return local[0] > m_vAboardMin[0] && local[0] < m_vAboardMax[0] && local[1] > m_vAboardMin[1] && local[1] < m_vAboardMax[1] && local[2] > m_vAboardMin[2] && local[2] < m_vAboardMax[2];
	}

	bool ValidSettings()
	{
		if (m_sShipPrefab.IsEmpty() || m_eCheck < CBM_DeckAcceptance.NONE || m_eCheck > CBM_DeckAcceptance.ARRIVALS)
			return false;
		for (int axis = 0; axis < 3; axis++)
		{
			if (m_vSearchMin[axis] >= m_vSearchMax[axis] || m_vAboardMin[axis] >= m_vAboardMax[axis] || m_vMeasureMin[axis] > m_vMeasureMax[axis])
				return false;
		}
		if (m_vMeasureMin[0] == m_vMeasureMax[0] || m_vMeasureMin[2] == m_vMeasureMax[2])
			return false;
		if (m_eCheck == CBM_DeckAcceptance.HELICOPTERS)
			return m_aConcurrentScenarios && m_aConcurrentScenarios.Count() == 5;
		if (m_eCheck == CBM_DeckAcceptance.DRIVE)
			return m_fDriveSpeed > 0 && !m_sDriveVehicle.IsEmpty() && !m_sCharacter.IsEmpty();
		if (m_eCheck == CBM_DeckAcceptance.HOLD)
			return m_fHoldSpeed > 0 && m_fHoldRoll > 0 && m_fHoldRoll < 90 && !m_sHoldBody.IsEmpty();
		if (m_eCheck == CBM_DeckAcceptance.CAR)
			return !m_sCargoName.IsEmpty();
		if (m_eCheck != CBM_DeckAcceptance.LOADED)
			return true;
		if (!m_aBodies || m_aBodies.IsEmpty())
			return false;
		set<string> names = new set<string>();
		foreach (string name : m_aBodies)
		{
			if (name.IsEmpty() || names.Contains(name))
				return false;
			names.Insert(name);
		}
		if (m_aFlownBodies)
		{
			names.Clear();
			foreach (string flown : m_aFlownBodies)
			{
				if (!m_aBodies.Contains(flown) || names.Contains(flown))
					return false;
				names.Insert(flown);
			}
		}
		return true;
	}

	bool IsSelectedScenario()
	{
		string scenario;
		if (System.GetCLIParam("cbmcDeckScenario", scenario))
			return GetOwner().GetName() == scenario;
		return m_bDefaultScenario;
	}

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		if (SCR_Global.IsEditMode())
			return;
		if (!s_bSelectionQueued)
		{
			s_bSelectionQueued = true;
			GetGame().GetCallqueue().CallLater(RequireSelection, 0, false);
		}
		if (!IsSelectedScenario())
			return;
		if (Find(owner.GetWorld()) || !ValidSettings())
		{
			Print("CBM_DECK_VIEW event=record_settings_failed: require one selected, valid Deck Test scenario per world; tick Default Scenario on only one entity and check ship, bounds and selected fixtures", LogLevel.FATAL);
			GetGame().RequestClose();
			return;
		}
		s_aSettings.Insert(this);
	}

	//! Runs once the world has created every scenario entity.
	protected void RequireSelection()
	{
		s_bSelectionQueued = false;
		if (!GetOwner())
			return;
		CBM_DeckTestComponent selected = Find(GetOwner().GetWorld());
		if (selected)
		{
			selected.RemoveOtherShips();
			return;
		}
		string scenario;
		System.GetCLIParam("cbmcDeckScenario", scenario);
		Print(string.Format("CBM_DECK_VIEW event=record_settings_failed: no Deck Test scenario selected (requested '%1'); tick Default Scenario on one scenario entity, or name an existing entity", scenario), LogLevel.FATAL);
		GetGame().RequestClose();
	}

	//! The ship prefabs this scenario runs on: its own, then those of its concurrent groups.
	protected array<ResourceName> UsedShips()
	{
		array<ResourceName> used = {m_sShipPrefab};
		if (m_aConcurrentScenarios)
		{
			foreach (string name : m_aConcurrentScenarios)
			{
				IEntity entity = GetOwner().GetWorld().FindEntityByName(name);
				CBM_DeckTestComponent group;
				if (entity)
					group = CBM_DeckTestComponent.Cast(entity.FindComponent(CBM_DeckTestComponent));
				if (group)
					used.Insert(group.m_sShipPrefab);
			}
		}
		return used;
	}

	//! A world holds the ships of every scenario. The selected one runs with its own alone: the
	//! others leave the world with everything standing on them.
	protected void RemoveOtherShips()
	{
		if (Replication.IsClient())
			return;
		array<ResourceName> used = UsedShips();
		CBM_FlightDeckComponent.CBMC_RemoveShipsExcept(GetOwner().GetWorld(), used);
	}

	//! True for the ship of another concurrent group of this scenario.
	bool IsOtherGroupShip(IEntity ship)
	{
		if (CBMC_Check.InheritsPrefab(ship, m_sShipPrefab))
			return false;
		array<ResourceName> used = UsedShips();
		foreach (ResourceName prefab : used)
		{
			if (CBMC_Check.InheritsPrefab(ship, prefab))
				return true;
		}
		return false;
	}

	override void OnDelete(IEntity owner)
	{
		s_bSelectionQueued = false;
		s_aSettings.RemoveItem(this);
		super.OnDelete(owner);
	}
}

//! Players of a concurrent run spawn on the scenario's own ship: the spawn areas on its other
//! groups' ships are off.
modded class CBM_SpawnGroupEntity
{
	override bool IsEnabled()
	{
		if (!super.IsEnabled())
			return false;
		CBM_DeckTestComponent scenario = CBM_DeckTestComponent.Find(GetWorld());
		return !scenario || !scenario.IsOtherGroupShip(GetRootParent());
	}
}

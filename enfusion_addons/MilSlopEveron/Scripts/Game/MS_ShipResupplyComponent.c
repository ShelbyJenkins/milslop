[ComponentEditorProps(category: "GameScripted/Mil Slop/Everon", description: "Serves this captured prop's MotorPool respawning pads while it stands, and gives their vehicles its match lifetime and its team's paint color.")]
class MS_ShipResupplyComponentClass : ScriptComponentClass {}

class MS_ShipResupplyComponent : ScriptComponent
{
	protected MP_PadVehicleSpawnComponent m_Spawner;
	protected MS_MatchEntityRegistry m_Registry;

	override protected void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		if (!SCR_Global.IsEditMode() && Replication.IsServer())
			GetGame().GetCallqueue().CallLater(BeginResupply, 250, false);
	}

	protected void BeginResupply()
	{
		m_Registry = MS_MatchEntityRegistry.FindOwner(GetOwner());
		if (!m_Registry || !m_Registry.IsOpen()) return;
		m_Spawner = MP_PadVehicleSpawnComponent.GetInstance();
		if (!m_Spawner) return;
		if (!m_Spawner.AddPadRoot(GetOwner(), true))
		{
			m_Spawner = null;
			Print("MS_SHIP_RESUPPLY event=failed", LogLevel.ERROR);
			return;
		}
		m_Spawner.GetOnPadVehicleSpawned().Insert(OnVehicleSpawned);
	}

	// Every pad group's vehicles are announced; this prop adopts its own.
	protected void OnVehicleSpawned(string padKey, IEntity vehicle)
	{
		IEntity ancestor = m_Spawner.GetPadEntity(padKey);
		while (ancestor && ancestor != GetOwner())
			ancestor = ancestor.GetParent();
		if (!ancestor)
			return;
		m_Registry.Adopt(vehicle, "ship_resupply:" + padKey);
		PaintInTeamColor(padKey, vehicle);
	}

	protected void PaintInTeamColor(string padKey, IEntity vehicle)
	{
		MP_VehicleColorComponent paint = MP_VehicleColorComponent.Cast(vehicle.FindComponent(MP_VehicleColorComponent));
		FactionAffiliationComponent shipFaction = FactionAffiliationComponent.Cast(GetOwner().FindComponent(FactionAffiliationComponent));
		if (!paint || paint.GetColor() != 0 || !shipFaction || !shipFaction.GetDefaultAffiliatedFaction())
			return;

		string team = shipFaction.GetDefaultAffiliatedFaction().GetFactionKey();
		int color;
		SL_TeamSelectionComponent teams = SL_TeamSelectionComponent.GetInstance();
		if (!teams || !teams.TryGetTeamDisplayColor(team, color))
		{
			PrintFormat("MS_SHIP_RESUPPLY event=team_color_unavailable pad=%1 team=%2", padKey, team, level: LogLevel.WARNING);
			return;
		}
		paint.SetColor(color);
	}

	override void OnDelete(IEntity owner)
	{
		if (GetGame()) GetGame().GetCallqueue().Remove(BeginResupply);
		if (m_Spawner)
		{
			m_Spawner.GetOnPadVehicleSpawned().Remove(OnVehicleSpawned);
			m_Spawner.RemovePadRoot(owner);
			m_Spawner = null;
		}
		super.OnDelete(owner);
	}
}

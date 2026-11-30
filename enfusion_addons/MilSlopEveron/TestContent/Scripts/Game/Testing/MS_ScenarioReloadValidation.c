// TestContent only. The burn-in runner opts both peers into this observer.
modded class MS_HostComponent
{
	protected int m_iReloadEpoch;
	protected bool m_bValidateReload;
	// Entity handles are weak; retaining them must not keep the old world alive.
	protected static ref array<IEntity> s_aReloadEntities = {};

	override void OnGameModeStart()
	{
		string value;
		m_bValidateReload = System.IsCLIParam("msValidateScenarioReload");
		if (m_bValidateReload)
		{
			m_iReloadEpoch = 1;
			if (GameSessionStorage.s_Data.Find("MS_ScenarioReloadValidation_Epoch", value))
				m_iReloadEpoch = value.ToInt() + 1;
			GameSessionStorage.s_Data.Set("MS_ScenarioReloadValidation_Epoch", m_iReloadEpoch.ToString());
			int remaining;
			foreach (IEntity entity : s_aReloadEntities)
			{
				if (entity && !entity.IsDeleted()) remaining++;
			}
			PrintFormat("MS_RELOAD event=world_start epoch=%1 tick=%2 world_ms=%3 previous_entities=%4 remaining=%5 ownership_entries=%6 stale_authoring=%7",
				m_iReloadEpoch, System.GetTickCount(), GetGame().GetWorld().GetWorldTime(), s_aReloadEntities.Count(), remaining,
				MS_MatchEntityRegistry.MS_ReloadOwnerCount(), MS_AuthoringSemanticRegistry.MS_ReloadStaleCount());
			s_aReloadEntities.Clear();
		}
		super.OnGameModeStart();
		if (m_bValidateReload)
			GetGame().GetCallqueue().CallLater(ObserveReloadWorld, 100, true);
	}

	protected void ObserveReloadWorld()
	{
		MS_DeploymentStateComponent state = MS_DeploymentStateComponent.GetInstance();
		if (!state || state.GetMatchPhase() != MS_EMatchPhase.MS_MATCH_PHASE_LIVE)
			return;
		PlayerController controller = GetGame().GetPlayerController();
		if (m_bIsProxy && (!controller || !controller.GetControlledEntity()))
			return;
		GetGame().GetCallqueue().Remove(ObserveReloadWorld);
		vector mins, maxs;
		GetGame().GetWorld().GetBoundBox(mins, maxs);
		GetGame().GetWorld().QueryEntitiesByAABB(mins, maxs, CaptureReloadEntity, null, EQueryEntitiesFlags.ALL);
		PrintFormat("MS_RELOAD event=live epoch=%1 tick=%2 entities=%3 client_controlled=%4",
			m_iReloadEpoch, System.GetTickCount(), s_aReloadEntities.Count(), m_bIsProxy && controller && controller.GetControlledEntity());
	}

	protected bool CaptureReloadEntity(IEntity entity)
	{
		s_aReloadEntities.Insert(entity);
		return true;
	}

	override void OnGameEnd()
	{
		if (m_bValidateReload)
		{
			PrintFormat("MS_RELOAD event=world_end epoch=%1 tick=%2", m_iReloadEpoch, System.GetTickCount());
			GetGame().GetCallqueue().Remove(ObserveReloadWorld);
		}
		super.OnGameEnd();
	}

	override void OnDelete(IEntity owner)
	{
		if (GetGame() && m_bValidateReload) GetGame().GetCallqueue().Remove(ObserveReloadWorld);
		super.OnDelete(owner);
	}
}

modded class MS_MatchEntityRegistry
{
	static int MS_ReloadOwnerCount() { return s_Owners.Count(); }
}

modded class MS_AuthoringSemanticRegistry
{
	static int MS_ReloadStaleCount()
	{
		int stale;
		foreach (IEntity entity : s_aRuntimeEntities)
		{
			if (!entity || entity.IsDeleted() || entity.GetWorld() != GetGame().GetWorld()) stale++;
		}
		return stale;
	}
}

// Native possession keeps preload, replication ownership and vehicle seats intact.
class MS_BotTakeover
{
	IEntity m_Actor;
	SCR_PossessSpawnRequestComponent m_Request;
	PlayerController m_Controller;
	ref SCR_PossessSpawnData m_Data;
	int m_iPlayerId;
	int m_iSequence;
	string m_sIdentity;
	float m_fStartedAt;

	bool IsValid() { return false; }
	void Finish(bool succeeded) {}
}

modded class SCR_PossessSpawnData
{
	ref MS_HumanSpawnTransaction m_MSPlacement;

	static MS_HumanSpawnTransaction MS_GetPlacement(SCR_SpawnData data)
	{
		SCR_PossessSpawnData possession = SCR_PossessSpawnData.Cast(data);
		if (possession) return possession.m_MSPlacement;
		return null;
	}

	override vector GetPosition()
	{
		if (m_MSPlacement && m_MSPlacement.m_Entity && !m_MSPlacement.m_Entity.IsDeleted())
			return m_MSPlacement.m_Entity.GetOrigin();
		return super.GetPosition();
	}
}

modded class SCR_PossessSpawnRequestComponent
{
	protected ref MS_BotTakeover m_MSTakeover;
	MS_HumanSpawnTransaction m_MSResponsePlacement;

	bool MS_IsValidTakeoverFor(IEntity actor)
	{
		return actor && m_MSTakeover && m_MSTakeover.m_Actor == actor && m_MSTakeover.IsValid();
	}

	bool MS_CanRequestPossession()
	{
		SCR_SpawnLockComponent lock = GetLock();
		return !IsPreloading() && (!lock || (!lock.IsLocked(true) && !lock.IsLocked(false)));
	}

	void MS_RequestTakeover(MS_BotTakeover takeover)
	{
		if (m_MSTakeover || !MS_CanRequestPossession())
		{
			takeover.Finish(false);
			return;
		}
		m_MSTakeover = takeover;
		if (!GetRespawnComponent().RequestSpawn(takeover.m_Data) && m_MSTakeover == takeover)
		{
			m_MSTakeover = null;
			takeover.Finish(false);
		}
	}

	void MS_CancelTakeover()
	{
		if (!m_MSTakeover) return;
		GetGame().GetCallqueue().Remove(AwaitFinalization_S);
		SCR_ChimeraAIAgent agent = FindAIAgent(m_MSTakeover.m_Actor);
		if (agent) agent.SetPlayerPending_S(0);
		SendResponse_S(SCR_ESpawnResult.SPAWN_NOT_ALLOWED, m_MSTakeover.m_Data);
	}

	override protected bool DoRequestRespawn(SCR_SpawnData data)
	{
		if (!SCR_PossessSpawnData.MS_GetPlacement(data)) return super.DoRequestRespawn(data);
		// The server already owns this request. The native RPC would reconstruct it from only the body ID.
		if (IsProxy() || (GetLock() && GetLock().IsLocked(true))) return false;
		ProcessRequest_S(data);
		return true;
	}

	override protected bool CanFinalize_S(SCR_SpawnHandlerComponent handler, SCR_SpawnData data, IEntity spawnedEntity)
	{
		if (m_MSTakeover && !m_MSTakeover.IsValid()) return true;
		MS_HumanSpawnTransaction spawn = SCR_PossessSpawnData.MS_GetPlacement(data);
		if (spawn && (!spawn.IsRequestedFor(this, spawnedEntity) || spawn.PossessionTimedOut())) return true;
		return super.CanFinalize_S(handler, data, spawnedEntity);
	}

	override protected void FinalizeRequest_S(SCR_SpawnHandlerComponent handler, SCR_SpawnData data, IEntity spawnedEntity)
	{
		if (m_MSTakeover && !m_MSTakeover.IsValid())
		{
			MS_CancelTakeover();
			return;
		}
		super.FinalizeRequest_S(handler, data, spawnedEntity);
	}

	override protected void SendResponse_S(SCR_ESpawnResult response, SCR_SpawnData data)
	{
		MS_BotTakeover takeover = m_MSTakeover;
		m_MSTakeover = null;
		if (takeover) takeover.Finish(response == SCR_ESpawnResult.OK);
		// The native response delegate gives spawn logic the component and result only.
		MS_HumanSpawnTransaction previous = m_MSResponsePlacement;
		m_MSResponsePlacement = SCR_PossessSpawnData.MS_GetPlacement(data);
		super.SendResponse_S(response, data);
		m_MSResponsePlacement = previous;
	}
}

modded class SCR_PossessSpawnHandlerComponent
{
	override SCR_ESpawnResult FinalizeRequest_S(SCR_SpawnRequestComponent requestComponent, SCR_SpawnData data, IEntity entity)
	{
		MS_HumanSpawnTransaction spawn = SCR_PossessSpawnData.MS_GetPlacement(data);
		if (spawn && (!spawn.IsRequestedFor(requestComponent, entity)
			|| !spawn.m_Placement || !spawn.m_Placement.ValidatePlacementBeforePossession(spawn)))
			return SCR_ESpawnResult.CANNOT_ASSIGN;
		return super.FinalizeRequest_S(requestComponent, data, entity);
	}

	override protected bool ValidateData_S(SCR_SpawnRequestComponent requestComponent, SCR_SpawnData data)
	{
		// A late preload acknowledgement has no request ID. Let it drain before starting another preload.
		if (!data || requestComponent.IsPreloading()) return false;
		if (super.ValidateData_S(requestComponent, data)) return true;
		SCR_PossessSpawnRequestComponent request = SCR_PossessSpawnRequestComponent.Cast(requestComponent);
		if (!request || !data.IsValid() || SCR_Global.IsPositionWithinTerrainBounds(data.GetPosition(), 2.0)) return false;
		IEntity entity = GetEntity(data);
		if (!entity) return false;
		if (request.MS_IsValidTakeoverFor(entity)) return true;
		MS_HumanSpawnTransaction spawn = SCR_PossessSpawnData.MS_GetPlacement(data);
		if (!spawn || !spawn.IsRequestedFor(request, entity) || !spawn.m_Result) return false;
		VDEP_SpawnSurface surface = spawn.m_Result.m_Surface;
		return surface && surface.m_Vehicle && surface.IsAvailable();
	}

	// The base game moves a player to the faction their body's prefab names.
	// A team loadout's body has already joined the player's own faction.
	override void OnFinalizeDone_S(SCR_SpawnRequestComponent requestComponent, SCR_SpawnData data, IEntity entity)
	{
		SCR_ChimeraCharacter character = SCR_ChimeraCharacter.Cast(entity);
		SCR_PlayerFactionAffiliationComponent player = SCR_PlayerFactionAffiliationComponent.Cast(
			requestComponent.GetPlayerController().FindComponent(SCR_PlayerFactionAffiliationComponent));
		if (character && character.GetFaction() && character.GetFaction() == player.GetAffiliatedFaction())
			return;
		super.OnFinalizeDone_S(requestComponent, data, entity);
	}
}

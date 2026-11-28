// One native possession request. The bot remains a competitor until it succeeds.
class MS_SurvivorTakeover : MS_BotTakeover
{
	MS_SurvivorComponent m_Owner;
	ref MS_SurvivorBot m_Bot;
	override bool IsValid()
	{
		return m_Owner && m_Owner.CanCompleteTakeover(this);
	}

	override void Finish(bool succeeded) { m_Owner.OnTakeoverFinished(this, succeeded); }
}

// Keep native preload, ownership and seat handling; guard the delayed assignment.
// Ordinary possession requests never install this record and use the stock path.
modded class SCR_PossessSpawnRequestComponent
{
	override protected void UpdateObserverMP_S(IEntity entity)
	{
		// A cancelled preload may finish after Survivor has selected a spectator target.
		MS_SurvivorComponent survivor = MS_SurvivorComponent.Cast(GetGame().GetGameMode().FindComponent(MS_SurvivorComponent));
		if (survivor)
		{
			IEntity target = survivor.GetSpectatorStreamingTarget(GetPlayerController().GetPlayerId());
			if (target) entity = target;
		}
		super.UpdateObserverMP_S(entity);
	}
}

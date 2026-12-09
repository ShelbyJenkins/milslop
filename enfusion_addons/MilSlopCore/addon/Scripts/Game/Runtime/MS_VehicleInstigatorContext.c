modded class SCR_InstigatorContextData
{
	override void CreateInstigatorData(int victimPlayerID, IEntity victimEntity, IEntity killerEntity, notnull Instigator instigator, bool isDeleted = false)
	{
		IEntity source = killerEntity;
		if (!source) source = instigator.GetInstigatorEntity();
		bool matchRule = source && source == GetGame().GetGameMode();
		if (instigator.GetInstigatorType() != InstigatorType.INSTIGATOR_OTHER || isDeleted
			|| !ChimeraCharacter.Cast(victimEntity) || (!matchRule && !Vehicle.Cast(source))
			|| instigator.GetInstigatorPlayerID() > 0 || GetFaction(source, 0))
		{
			super.CreateInstigatorData(victimPlayerID, victimEntity, killerEntity, instigator, isDeleted);
			return;
		}

		// Native death notifications have no instigator type for a match rule
		// or a factionless vehicle. Neither cause earns a player kill.
		m_iVictimPlayerID = victimPlayerID;
		m_VictimEntity = victimEntity;
		m_KillerEntity = source;
		m_Instigator = instigator;
		m_iKillerPlayerID = instigator.GetInstigatorPlayerID();
		m_eKillerControlType = SCR_ECharacterControlType.UNKNOWN;
		SetPerceivedFaction(victimPlayerID, victimEntity, source, instigator, false);

		if (m_iVictimPlayerID <= 0)
			m_iVictimPlayerID = SCR_PossessingManagerComponent.GetPlayerIdFromControlledEntity(victimEntity);
		if (m_iVictimPlayerID <= 0)
			m_eVictimControlType = SCR_ECharacterControlType.AI;
		else
			m_eVictimControlType = SCR_CharacterHelper.GetCharacterControlType(victimEntity);

		if (matchRule)
			m_eVictimKillerRelation = SCR_ECharacterDeathStatusRelations.OTHER_DEATH;
		else if (GetFaction(victimEntity, m_iVictimPlayerID))
			m_eVictimKillerRelation = SCR_ECharacterDeathStatusRelations.KILLED_BY_NEUTRAL_OR_FACTIONLESS;
		else
			m_eVictimKillerRelation = SCR_ECharacterDeathStatusRelations.VICTIM_IS_NEUTRAL_OR_FACTIONLESS;
	}
}

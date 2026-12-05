modded class SCR_ExtendedCharacterIdentityComponent
{
	// Special bios apply names on every peer, including when a client streams the bot in.
	[RplProp()]
	protected bool m_bMSModelName;

	protected override void OverwriteCharacterName(string overwriteName, string overwriteAlias, string overwriteSurname)
	{
		if (!m_bMSModelName)
			super.OverwriteCharacterName(overwriteName, overwriteAlias, overwriteSurname);
	}

	void MS_SetBotName(notnull CharacterIdentityComponent component, string firstName, string surname)
	{
		Identity identity = component.GetIdentity();
		if (!m_bMSModelName)
		{
			m_bMSModelName = true;
			Replication.BumpMe();
		}
		if (identity.GetName() == firstName && identity.GetSurname() == surname && identity.GetAlias().IsEmpty())
			return;

		identity.SetName(firstName);
		identity.SetAlias("");
		identity.SetSurname(surname);
		component.SetIdentity(identity);
	}

	override void DelayedInit(IEntity owner)
	{
		super.DelayedInit(owner);
		if (!Replication.IsClient() && !m_bMSModelName)
			GetGame().GetCallqueue().CallLater(MS_GiveUniqueName, 0, false, owner);
	}

	protected void MS_GiveUniqueName(IEntity owner)
	{
		SCR_ChimeraCharacter character = SCR_ChimeraCharacter.Cast(owner);
		if (!character || m_bMSModelName)
			return;
		CharacterIdentityComponent identities = CharacterIdentityComponent.Cast(character.FindComponent(CharacterIdentityComponent));
		Faction faction = character.GetFaction();
		if (!identities || !identities.GetIdentity() || !faction || !faction.GetFactionIdentity())
			return;
		SCR_IdentityBioCharacterExtendedOverwrite bio = SCR_IdentityBioCharacterExtendedOverwrite.Cast(m_IdentityBio);
		string bioName, bioAlias, bioSurname;
		if (bio && bio.GetOverwriteNames(bioName, bioAlias, bioSurname))
			return;

		Identity identity = identities.GetIdentity();
		bool moved = character.m_pFactionComponent.GetDefaultAffiliatedFaction() != faction;
		set<string> taken = MS_OccupiedNames(character);
		if (!moved && !taken.Contains(identity.GetFullName()))
			return;
		SocialIdentity names = faction.GetFactionIdentity().GetSocialIdentities();
		if (!names)
			return;
		for (int attempt; attempt < 100; attempt++)
		{
			identity.SetName(names.GetRandomName());
			identity.SetSurname(names.GetRandomSurname());
			if (!taken.Contains(identity.GetFullName()))
				break;
		}
		identities.SetIdentity(identity);
	}

	// A fixed first name needs only the surnames already paired with it.
	static set<string> MS_OccupiedNames(IEntity owner, string firstName = "")
	{
		set<string> taken = new set<string>();
		foreach (SCR_ChimeraCharacter other : SCR_CharacterRegistrationComponent.GetChimeraCharacters())
		{
			if (!other || other == owner)
				continue;
			CharacterIdentityComponent identities = CharacterIdentityComponent.Cast(other.FindComponent(CharacterIdentityComponent));
			if (!identities) continue;
			Identity identity = identities.GetIdentity();
			if (!identity) continue;
			if (firstName.IsEmpty()) taken.Insert(identity.GetFullName());
			else if (identity.GetName() == firstName) taken.Insert(identity.GetSurname());
		}
		return taken;
	}
}

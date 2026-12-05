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

	override void DelayedInit(IEntity owner)
	{
		super.DelayedInit(owner);
		GetGame().GetCallqueue().CallLater(MS_GiveUniqueName, 0, false, "", "");
	}

	string MS_GiveUniqueName(string firstName, string surname)
	{
		SCR_ChimeraCharacter character = SCR_ChimeraCharacter.Cast(GetOwner());
		if (!character)
			return surname;
		CharacterIdentityComponent identities = CharacterIdentityComponent.Cast(character.FindComponent(CharacterIdentityComponent));
		Faction faction = character.GetFaction();
		if (!identities || !identities.GetIdentity() || !faction || !faction.GetFactionIdentity())
			return surname;
		Identity identity = identities.GetIdentity();
		SocialIdentity names = faction.GetFactionIdentity().GetSocialIdentities();
		if (!names)
			return surname;

		if (firstName.IsEmpty())
		{
			if (m_bMSModelName)
				return surname;
			SCR_IdentityBioCharacterExtendedOverwrite bio = SCR_IdentityBioCharacterExtendedOverwrite.Cast(m_IdentityBio);
			string bioName, bioAlias, bioSurname;
			if (bio && bio.GetOverwriteNames(bioName, bioAlias, bioSurname))
				return surname;
			bool moved = character.m_pFactionComponent.GetDefaultAffiliatedFaction() != faction;
			if (!moved && !MS_IsNameTaken(character, identity.GetFullName()))
				return surname;
		}
		else
		{
			if (m_bMSModelName && identity.GetName() == firstName && identity.GetSurname() == surname && identity.GetAlias().IsEmpty())
				return surname;
			identity.SetName(firstName);
			identity.SetAlias("");
			m_bMSModelName = true;
			Replication.BumpMe();
		}

		if (surname.IsEmpty())
		{
			for (int attempt; attempt < 100; attempt++)
			{
				if (firstName.IsEmpty())
					identity.SetName(names.GetRandomName());
				identity.SetSurname(names.GetRandomSurname());
				if (!MS_IsNameTaken(character, identity.GetFullName()))
					break;
			}
		}
		else
			identity.SetSurname(surname);
		identities.SetIdentity(identity);
		return identity.GetSurname();
	}

	protected static bool MS_IsNameTaken(SCR_ChimeraCharacter character, string name)
	{
		foreach (SCR_ChimeraCharacter other : SCR_CharacterRegistrationComponent.GetChimeraCharacters())
		{
			if (!other || other == character)
				continue;
			CharacterIdentityComponent identities = CharacterIdentityComponent.Cast(other.FindComponent(CharacterIdentityComponent));
			if (identities && identities.GetIdentity() && identities.GetIdentity().GetFullName() == name)
				return true;
		}
		return false;
	}
}

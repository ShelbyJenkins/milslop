// The engine picks first names and surnames independently at random, so names
// repeat. Clients name a character moved to another faction at spawn from the new
// faction's lists. A frame after DelayedInit, once bios have applied their names,
// the server re-picks from the current faction until the name is unique;
// SetIdentity replicates it. Bio names stay: every machine applies them itself.
modded class SCR_ExtendedCharacterIdentityComponent
{
	override void DelayedInit(IEntity owner)
	{
		super.DelayedInit(owner);
		GetGame().GetCallqueue().CallLater(MS_GiveUniqueName, 0, false, owner);
	}

	protected void MS_GiveUniqueName(IEntity owner)
	{
		SCR_ChimeraCharacter character = SCR_ChimeraCharacter.Cast(owner);
		if (!character)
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
		if (!moved && !MS_IsNameTaken(character, identity.GetFullName()))
			return;
		SocialIdentity names = faction.GetFactionIdentity().GetSocialIdentities();
		for (int attempt; attempt < 100; attempt++)
		{
			identity.SetName(names.GetRandomName());
			identity.SetSurname(names.GetRandomSurname());
			if (!MS_IsNameTaken(character, identity.GetFullName()))
				break;
		}
		identities.SetIdentity(identity);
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

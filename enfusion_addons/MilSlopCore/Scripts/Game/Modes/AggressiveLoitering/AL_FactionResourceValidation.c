// Validates the native resources used by the existing spawn paths. This does
// not select equipment or register a second loadout/faction catalog.
class AL_FactionResourceValidation
{
	static bool ValidateCharacter(
		Resource resource, string teamKey, out string failureReason)
	{
		failureReason = "";
		if (!resource || !resource.IsValid())
		{
			failureReason = "character_resource_invalid:" + teamKey;
			return false;
		}
		IEntityComponentSource affiliation = SCR_BaseContainerTools.FindComponentSource(
			resource, SCR_CharacterFactionAffiliationComponent);
		string authoredKey;
		if (!affiliation || !affiliation.Get("faction affiliation", authoredKey)
			|| authoredKey != teamKey)
		{
			failureReason = string.Format(
				"character_faction_mismatch:team=%1:authored=%2:prefab=%3",
				teamKey, authoredKey, resource.GetResource().GetResourceName());
			return false;
		}
		return true;
	}

	static bool ValidateHumanLoadouts(
		notnull array<ref SL_TeamDefinition> teams, out string failureReason)
	{
		return ValidateTeamLoadouts(teams, GetGame().GetFactionManager(), GetGame().GetLoadoutManager(), failureReason);
	}

	static bool ValidateTeamLoadouts(notnull array<ref SL_TeamDefinition> teams,
		FactionManager factions, SCR_LoadoutManager loadouts, out string failureReason)
	{
		failureReason = "";
		if (!factions || !loadouts)
		{
			failureReason = "native_faction_or_loadout_manager_unavailable";
			return false;
		}
		foreach (SL_TeamDefinition team : teams)
		{
			if (!team || !team.enabled)
				continue;
			Faction faction = factions.GetFactionByKey(team.teamKey);
			if (!faction)
			{
				failureReason = "native_faction_missing:" + team.teamKey;
				return false;
			}
			array<ref SCR_BasePlayerLoadout> candidates = {};
			if (loadouts.GetPlayerLoadoutsByFaction(faction, candidates) == 0)
			{
				failureReason = "native_faction_loadout_missing:" + team.teamKey;
				return false;
			}
			// The current random path may choose any of these entries. Validate
			// all of them, without making a random choice during preflight.
			foreach (SCR_BasePlayerLoadout candidate : candidates)
			{
				SCR_FactionPlayerLoadout factionLoadout = SCR_FactionPlayerLoadout.Cast(candidate);
				ResourceName prefab = factionLoadout.GetDefaultLoadoutResource();
				if (prefab.IsEmpty())
				{
					failureReason = "native_faction_loadout_empty:" + team.teamKey;
					return false;
				}
				Resource resource = Resource.Load(prefab);
				if (!ValidateLoadoutVariants(resource, team.teamKey, failureReason))
					return false;
			}
		}
		return true;
	}

	// Native GetLoadoutResource randomly chooses one editable variant. Inspect
	// that same one-level candidate set without consuming a random selection.
	protected static bool ValidateLoadoutVariants(
		Resource resource, string teamKey, out string failureReason)
	{
		if (!resource || !resource.IsValid())
			return ValidateCharacter(resource, teamKey, failureReason);
		IEntityComponentSource editable = SCR_EditableEntityComponentClass.GetEditableEntitySource(resource);
		SCR_EditableEntityVariantData variantData;
		if (editable)
			editable.Get("m_VariantData", variantData);
		array<SCR_EditableEntityVariant> variants = {};
		if (!variantData || variantData.GetVariants(variants) == 0)
			return ValidateCharacter(resource, teamKey, failureReason);

		int eligibleVariants = 0;
		foreach (SCR_EditableEntityVariant variant : variants)
		{
			Resource variantResource = Resource.Load(variant.m_sVariantPrefab);
			if (!variantResource || !variantResource.IsValid())
			{
				failureReason = "native_loadout_variant_invalid:" + teamKey + ":" + variant.m_sVariantPrefab;
				return false;
			}
			// Native selection excludes variants without an editable component.
			if (!SCR_EditableEntityComponentClass.GetEditableEntitySource(variantResource))
				continue;
			if (!ValidateCharacter(variantResource, teamKey, failureReason))
				return false;
			eligibleVariants++;
		}
		if (eligibleVariants == 0 || variantData.m_bRandomizeDefaultVariant)
			return ValidateCharacter(resource, teamKey, failureReason);
		failureReason = "";
		return true;
	}
}

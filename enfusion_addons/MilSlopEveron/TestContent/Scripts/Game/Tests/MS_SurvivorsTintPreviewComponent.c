// Attended material comparison, not a world-free fixture. All presets remain
// spawned simultaneously. Review through the ordinary native player camera.
[ComponentEditorProps(category: "GameScripted/Mil Slop/Testing", description: "Walkable side-by-side combat uniform tint review")]
class MS_SurvivorsTintPreviewComponentClass : SCR_BaseGameModeComponentClass
{
}

class MS_SurvivorsTintPreviewComponent : SCR_BaseGameModeComponent
{
	[Attribute("", UIWidgets.Object, "The same faction combat pool used by AL bots.")]
	protected ref AL_BotCharacterSettings m_Characters;
	protected ref array<ref Resource> m_aResources = {};
	protected ref array<IEntity> m_aBodies = {};
	protected ref array<string> m_aLabels = {};
	protected int m_iNextSpawn;
	protected int m_iAttempts;
	protected bool m_bStopped;

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		if (GetGame().InPlayMode() && Replication.IsServer())
			GetGame().GetCallqueue().CallLater(StartPreview, 1500, false);
	}

	protected void StartPreview()
	{
		if (m_bStopped)
			return;
		PlayerController observer = GetGame().GetPlayerController();
		if (!observer || !observer.GetControlledEntity())
		{
			if (++m_iAttempts < 60)
				GetGame().GetCallqueue().CallLater(StartPreview, 500, false);
			else
				Print("MS_TINT_PREVIEW event=observer_timeout", LogLevel.ERROR);
			return;
		}
		string reason;
		if (!m_Characters || !m_Characters.LoadResources(m_aResources, reason))
		{
			PrintFormat("MS_TINT_PREVIEW event=pool_invalid reason=%1", reason, level: LogLevel.ERROR);
			return;
		}
		foreach (Resource resource : m_aResources)
		{
			array<string> parts = {};
			resource.GetResource().GetResourceName().Split("/", parts, true);
			string label = parts[parts.Count() - 1];
			label.Replace("MS_Survivor_Character_", "");
			label.Replace(".et", "");
			label.Replace("_", " ");
			m_aLabels.Insert(label);
		}
		SpawnNextPair();
	}

	protected vector PairCentre(int index)
	{
		int row = index / 4;
		int column = index % 4;
		return Vector(122.6 + column * 3.6, 0, 128 + row * 12);
	}

	protected void SpawnNextPair()
	{
		if (m_bStopped)
			return;
		vector centre = PairCentre(m_iNextSpawn);
		for (int side = 0; side < 2; side++)
		{
			EntitySpawnParams params = new EntitySpawnParams();
			params.TransformMode = ETransformMode.WORLD;
			Math3D.AnglesToMatrix(Vector(180, 0, 0), params.Transform);
			float x = centre[0] - 0.7 + side * 1.4;
			params.Transform[3] = Vector(x, GetGame().GetWorld().GetSurfaceY(x, centre[2]) + 0.1, centre[2]);
			IEntity body = GetGame().SpawnEntityPrefab(m_aResources[m_iNextSpawn], GetGame().GetWorld(), params);
			m_aBodies.Insert(body);
			if (!body)
			{
				PrintFormat("MS_TINT_PREVIEW event=spawn_failed index=%1 side=%2", m_iNextSpawn, side, level: LogLevel.ERROR);
				continue;
			}
			// Both halves use the exact same Survivor preset and equipment. Only
			// the left copy's cosmetic component is disabled, not its affiliation.
			MS_UniformTintComponent tint = MS_UniformTintComponent.Cast(body.FindComponent(MS_UniformTintComponent));
			if (tint)
				tint.SetTintEnabled(side == 1);
		}
		m_iNextSpawn++;
		if (m_iNextSpawn < m_aResources.Count())
			GetGame().GetCallqueue().CallLater(SpawnNextPair, 100, false);
		else
			GetGame().GetCallqueue().CallLater(FinishLineup, 1500, false);
	}

	protected void FinishLineup()
	{
		if (m_bStopped)
			return;
		for (int i = 0; i < m_aBodies.Count(); i++)
		{
			IEntity body = m_aBodies[i];
			if (!body || body.IsDeleted())
				continue;
			MS_UniformTintComponent tint = MS_UniformTintComponent.Cast(body.FindComponent(MS_UniformTintComponent));
			SCR_CharacterFactionAffiliationComponent affiliation = SCR_CharacterFactionAffiliationComponent.Cast(body.FindComponent(SCR_CharacterFactionAffiliationComponent));
			string key;
			if (affiliation && affiliation.GetAffiliatedFaction())
				key = affiliation.GetAffiliatedFaction().GetFactionKey();
			BaseWeaponManagerComponent weapons = BaseWeaponManagerComponent.Cast(body.FindComponent(BaseWeaponManagerComponent));
			array<IEntity> carried = {};
			if (weapons)
				weapons.GetWeaponsList(carried);
			int tinted = -1;
			if (tint)
				tinted = tint.GetTintedUniformCount();
			PrintFormat("MS_TINT_PREVIEW event=body index=%1 side=%2 key=%3 garments=%4 weapons=%5 role=%6",
				i / 2 + 1, i % 2, key, tinted, carried.Count(), m_aLabels[i / 2]);
			if (key != m_Characters.m_sFactionKey || (i % 2 == 0 && tinted != 0)
				|| (i % 2 == 1 && tinted < 2) || carried.IsEmpty())
				PrintFormat("MS_TINT_PREVIEW event=content_mismatch body=%1", i, level: LogLevel.ERROR);
		}
		PrintFormat("MS_TINT_PREVIEW event=ready presets=%1 bodies=%2", m_aResources.Count(), m_aBodies.Count());
	}

	protected void Cleanup()
	{
		if (m_bStopped)
			return;
		m_bStopped = true;
		if (GetGame())
		{
			GetGame().GetCallqueue().Remove(StartPreview);
			GetGame().GetCallqueue().Remove(SpawnNextPair);
			GetGame().GetCallqueue().Remove(FinishLineup);
		}
		foreach (IEntity body : m_aBodies)
		{
			if (body && !body.IsDeleted())
				SCR_EntityHelper.DeleteEntityAndChildren(body);
		}
		m_aBodies.Clear();
	}

	override void OnGameModeEnd(SCR_GameModeEndData data)
	{
		Cleanup();
		super.OnGameModeEnd(data);
	}

	override void OnDelete(IEntity owner)
	{
		Cleanup();
		super.OnDelete(owner);
	}
}

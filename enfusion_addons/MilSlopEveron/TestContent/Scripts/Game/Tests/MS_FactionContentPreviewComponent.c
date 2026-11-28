// Attended, real-entity content preview. No connectors, bot population, or
// gameplay policies are authored here. Only this unpublished world uses it.
[ComponentEditorProps(category: "GameScripted/Mil Slop/Testing", description: "Cycles the Core faction character catalogs as live display subjects")]
class MS_FactionContentPreviewComponentClass : SCR_BaseGameModeComponentClass
{
}

class MS_FactionContentPreviewComponent : SCR_BaseGameModeComponent
{
	protected ref array<ResourceName> m_aPrefabs = {};
	protected ref array<string> m_aKeys = {};
	protected ref array<IEntity> m_aBodies = {};
	protected SCR_CameraBase m_Camera;
	protected int m_iNext;
	protected int m_iBatchStart;
	protected int m_iReadinessAttempts;
	protected bool m_bScheduled;
	protected bool m_bStopped;

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		if (!GetGame().InPlayMode() || !Replication.IsServer() || m_bScheduled)
			return;
		m_bScheduled = true;
		GetGame().GetCallqueue().CallLater(StartPreview, 1500, false);
	}

	protected void StartPreview()
	{
		if (m_bStopped)
			return;
		// Let the real local observer finish the native auto-spawn pipeline so
		// its loading screen and player camera have completed before our view.
		PlayerController observer = GetGame().GetPlayerController();
		if (!observer || !observer.GetControlledEntity())
		{
			if (++m_iReadinessAttempts < 60)
				GetGame().GetCallqueue().CallLater(StartPreview, 500, false);
			else
				Print("MS_FACTION_PREVIEW event=observer_spawn_timeout", LogLevel.ERROR);
			return;
		}
		// Lead with the three former factions, then Everon's two unarmed warm-up
		// outfits; Core's MILSLOP catalogs are empty.
		AddPrefab("{D14EA6357E35F474}Prefabs/Characters/Factions/Survivors/US/MS_Survivor_Character_US_Rifleman.et", "SURVIVORS");
		AddPrefab("{98EC4F5C83C601DE}Prefabs/Characters/Factions/Survivors/USSR/MS_Survivor_Character_USSR_Rifleman.et", "SURVIVORS");
		AddPrefab("{3DF81313E5B89ADA}Prefabs/Characters/Factions/Survivors/FIA/MS_Survivor_Character_FIA_Rifleman.et", "SURVIVORS");
		AddPrefab("{D1BC8B23F0EE3FA1}Prefabs/Characters/MS_Character_MilSlop_Women.et", "MILSLOP");
		AddPrefab("{B448D64887931DC6}Prefabs/Characters/MS_Character_MilSlop_Men.et", "MILSLOP");
		AddFactionCatalog("MILSLOP");
		AddFactionCatalog("SURVIVORS");
		CreateCamera();
		NextBatch();
	}

	protected void AddPrefab(ResourceName prefab, string key)
	{
		if (m_aPrefabs.Contains(prefab))
			return;
		m_aPrefabs.Insert(prefab);
		m_aKeys.Insert(key);
	}

	protected void AddFactionCatalog(string key)
	{
		SCR_Faction faction = SCR_Faction.Cast(GetGame().GetFactionManager().GetFactionByKey(key));
		if (!faction)
		{
			PrintFormat("MS_FACTION_PREVIEW event=missing_faction key=%1", key, level: LogLevel.ERROR);
			return;
		}
		array<EEntityCatalogType> types = {
			EEntityCatalogType.CHARACTER, EEntityCatalogType.ITEM,
			EEntityCatalogType.VEHICLE, EEntityCatalogType.GROUP,
			EEntityCatalogType.WEAPONS_TRIPOD
		};
		foreach (EEntityCatalogType type : types)
		{
			SCR_EntityCatalog catalog = faction.GetFactionEntityCatalogOfType(type);
			if (!catalog)
				continue;
			array<SCR_EntityCatalogEntry> entries = {};
			catalog.GetEntityList(entries);
			PrintFormat("MS_FACTION_PREVIEW event=catalog key=%1 type=%2 entries=%3", key, type, entries.Count());
			if (type != EEntityCatalogType.CHARACTER)
				continue;
			foreach (SCR_EntityCatalogEntry entry : entries)
				AddPrefab(entry.GetPrefab(), key);
		}
		SCR_LoadoutManager manager = GetGame().GetLoadoutManager();
		if (manager)
		{
			array<ref SCR_BasePlayerLoadout> loadouts = {};
			manager.GetPlayerLoadoutsByFaction(faction, loadouts);
			PrintFormat("MS_FACTION_PREVIEW event=loadouts key=%1 entries=%2", key, loadouts.Count());
		}
	}

	protected void CreateCamera()
	{
		if (System.IsConsoleApp())
			return;
		EntitySpawnParams params = new EntitySpawnParams();
		params.TransformMode = ETransformMode.WORLD;
		vector eye = Vector(128, GetGame().GetWorld().GetSurfaceY(128, 115) + 2.8, 115);
		vector target = Vector(128, GetGame().GetWorld().GetSurfaceY(128, 128) + 1, 128);
		vector forward = target - eye;
		forward.Normalize();
		Math3D.DirectionAndUpMatrix(forward, vector.Up, params.Transform);
		params.Transform[3] = eye;
		m_Camera = SCR_CameraBase.Cast(GetGame().SpawnEntity(SCR_CameraBase, GetGame().GetWorld(), params));
		if (m_Camera && !GetGame().GetCameraManager().SetCamera(m_Camera))
			Print("MS_FACTION_PREVIEW event=camera engaged=0", LogLevel.ERROR);
	}

	protected void NextBatch()
	{
		if (m_bStopped)
			return;
		ClearBodies();
		m_iBatchStart = m_iNext;
		for (int column = 0; column < 6 && m_iNext < m_aPrefabs.Count(); column++)
		{
			ResourceName prefab = m_aPrefabs[m_iNext++];
			Resource resource = Resource.Load(prefab);
			IEntity body = null;
			if (resource && resource.IsValid())
			{
				EntitySpawnParams params = new EntitySpawnParams();
				params.TransformMode = ETransformMode.WORLD;
				float x = 121.5 + column * 2.6;
				Math3D.AnglesToMatrix(Vector(180, 0, 0), params.Transform);
				params.Transform[3] = Vector(x, GetGame().GetWorld().GetSurfaceY(x, 128) + 0.1, 128);
				body = GetGame().SpawnEntityPrefab(resource, GetGame().GetWorld(), params);
			}
			m_aBodies.Insert(body);
			if (!body)
				PrintFormat("MS_FACTION_PREVIEW event=spawn_failed prefab=%1", prefab, level: LogLevel.ERROR);
		}
		GetGame().GetCallqueue().CallLater(ObserveBatch, 1200, false);
	}

	protected void ObserveBatch()
	{
		if (m_bStopped)
			return;
		for (int index = 0; index < m_aBodies.Count(); index++)
		{
			IEntity body = m_aBodies[index];
			if (!body || body.IsDeleted())
				continue;
			SCR_CharacterFactionAffiliationComponent affiliation = SCR_CharacterFactionAffiliationComponent.Cast(body.FindComponent(SCR_CharacterFactionAffiliationComponent));
			string actualKey;
			if (affiliation && affiliation.GetAffiliatedFaction())
				actualKey = affiliation.GetAffiliatedFaction().GetFactionKey();
			CharacterIdentityComponent identity = CharacterIdentityComponent.Cast(body.FindComponent(CharacterIdentityComponent));
			string fullName;
			if (identity && identity.GetIdentity())
				fullName = identity.GetIdentity().GetName() + " " + identity.GetIdentity().GetSurname();
			BaseWeaponManagerComponent weapons = BaseWeaponManagerComponent.Cast(body.FindComponent(BaseWeaponManagerComponent));
			array<IEntity> carried = {};
			if (weapons)
				weapons.GetWeaponsList(carried);
			int ordinal = m_iBatchStart + index;
			PrintFormat("MS_FACTION_PREVIEW event=body index=%1 expected=%2 actual=%3 weapons=%4 name='%5' prefab=%6",
				ordinal + 1, m_aKeys[ordinal], actualKey, carried.Count(), fullName, m_aPrefabs[ordinal]);
			if (actualKey != m_aKeys[ordinal] || (actualKey == "MILSLOP" && !carried.IsEmpty()))
				PrintFormat("MS_FACTION_PREVIEW event=content_mismatch index=%1", ordinal + 1, level: LogLevel.ERROR);
		}
		if (m_iNext >= m_aPrefabs.Count())
		{
			PrintFormat("MS_FACTION_PREVIEW event=complete subjects=%1", m_aPrefabs.Count());
			return;
		}
		int delay = 6800;
		if (m_iNext <= 6)
			delay = 18800;
		GetGame().GetCallqueue().CallLater(NextBatch, delay, false);
	}

	protected void ClearBodies()
	{
		foreach (IEntity body : m_aBodies)
		{
			if (body && !body.IsDeleted())
				SCR_EntityHelper.DeleteEntityAndChildren(body);
		}
		m_aBodies.Clear();
	}

	protected void Cleanup()
	{
		if (m_bStopped)
			return;
		m_bStopped = true;
		if (GetGame())
		{
			GetGame().GetCallqueue().Remove(StartPreview);
			GetGame().GetCallqueue().Remove(NextBatch);
			GetGame().GetCallqueue().Remove(ObserveBatch);
			if (m_Camera && GetGame().GetCameraManager().CurrentCamera() == m_Camera)
				GetGame().GetCameraManager().SetCamera(null);
		}
		ClearBodies();
		if (m_Camera && !m_Camera.IsDeleted())
			SCR_EntityHelper.DeleteEntityAndChildren(m_Camera);
		m_Camera = null;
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

enum MS_EMacGuffinWinRule
{
	CAPTURE = 0,
	DESTROY,
	CAPTURE_OR_DESTROY
}

[EntityEditorProps(category: "GameScripted/Mil Slop/Authoring", description: "Spawns one MacGuffin here and holds its rules: its effects, whether defenders may carry it, and whether capturing or destroying it settles play. Every MacGuffin capture zone in the world applies to it.", color: "255 155 70 255", style: "box")]
class MS_MacGuffinConfiguratorEntityClass : GenericEntityClass {}

class MS_MacGuffinConfiguratorEntity : GenericEntity
{
	[Attribute("{2340AE2AA4B26804}Prefabs/Items/MacGuffin/MS_MacGuffin.et", UIWidgets.ResourceNamePicker, "Item carried as the MacGuffin. Its own health decides how much damage destroys it.", "et", category: "MacGuffin")]
	protected ResourceName m_sMacGuffin;

	[Attribute("1", UIWidgets.CheckBox, "Play the carried effect while a character carries the MacGuffin.", category: "MacGuffin")]
	protected bool m_bCarriedEffectEnabled;

	[Attribute("{4491FAD13036DFA8}Particles/MacGuffin/MS_MacGuffinCarriedSmoke.ptc", UIWidgets.ResourceNamePicker, "Effect while a character carries the MacGuffin.", "ptc", category: "MacGuffin")]
	protected ResourceName m_sCarriedEffect;

	[Attribute("1", UIWidgets.CheckBox, "Play the ground effect while nobody carries the MacGuffin.", category: "MacGuffin")]
	protected bool m_bGroundEffectEnabled;

	[Attribute("{1B19E696380675FD}Particles/MacGuffin/MS_MacGuffinGlow.ptc", UIWidgets.ResourceNamePicker, "Effect while nobody carries the MacGuffin.", "ptc", category: "MacGuffin")]
	protected ResourceName m_sGroundEffect;

	[Attribute("{8C7E46C05E4740BA}Particles/MacGuffin/MS_MacGuffinGroundSmoke.ptc", UIWidgets.ResourceNamePicker, "Additional smoke effect while nobody carries the MacGuffin. Clear to disable.", "ptc", category: "MacGuffin")]
	protected ResourceName m_sGroundSmokeEffect;

	[Attribute("0", UIWidgets.ComboBox, "Capture: a carrier who is not a defender enters a capture zone. Destroy: the MacGuffin's health runs out. It takes no damage under Capture.", "", ParamEnumArray.FromEnum(MS_EMacGuffinWinRule), category: "MacGuffin rules")]
	protected MS_EMacGuffinWinRule m_eWinRule;

	[Attribute("", UIWidgets.EditBox, "Faction key of the defending team. Empty means nobody defends.", category: "MacGuffin rules")]
	protected FactionKey m_sDefendingFaction;

	[Attribute("0", UIWidgets.CheckBox, "Defenders may pick the MacGuffin up. They never capture it.", category: "MacGuffin rules")]
	protected bool m_bDefendersCanPickUp;

	protected MS_MacGuffinComponent m_MacGuffin;
	protected SCR_DamageManagerComponent m_Damage;
	protected bool m_bSettled;

	void MS_MacGuffinConfiguratorEntity(IEntitySource src, IEntity parent)
	{
		SetEventMask(EntityEvent.INIT);
	}

	//! Server only. True once the MacGuffin has been captured or destroyed under the win rule.
	bool IsSettled()
	{
		return m_bSettled;
	}

	//! Server only. Which team defends can change between matches.
	void SetDefendingFaction(FactionKey faction)
	{
		m_sDefendingFaction = faction;
		ConfigureMacGuffin();
	}

	override void EOnInit(IEntity owner)
	{
		// A match modifier starts it when its round goes live.
		if (GetGame().InPlayMode() && Replication.IsServer() && !FindComponent(AL_MatchModifierComponent))
			Start();
	}

	//! Server only. Spawns a fresh MacGuffin here and returns it.
	IEntity Start()
	{
		m_bSettled = false;
		string problem = Spawn();
		if (!problem.IsEmpty())
		{
			Print("MS_MacGuffinConfiguratorEntity " + GetName() + ": " + problem, LogLevel.ERROR);
			return null;
		}

		return m_MacGuffin.GetOwner();
	}

	void ValidateStartup(MS_StartupContext context, MS_ArenaEntity arena)
	{
		string owner = "MacGuffin " + GetName();
		Resource prefab = Resource.Load(m_sMacGuffin);
		if (!prefab || !prefab.IsValid() || !SCR_BaseContainerTools.FindComponentSource(prefab, MS_MacGuffinComponent))
			context.Fail(owner + " needs an item prefab with MS_MacGuffinComponent: " + m_sMacGuffin);
		else if (m_eWinRule != MS_EMacGuffinWinRule.CAPTURE && !SCR_BaseContainerTools.FindComponentSource(prefab, SCR_DamageManagerComponent))
			context.Fail(owner + " needs health on its destructible item: " + m_sMacGuffin);
		if (!m_sGroundSmokeEffect.IsEmpty())
		{
			Resource smoke = Resource.Load(m_sGroundSmokeEffect);
			if (!smoke || !smoke.IsValid())
				context.Fail(owner + " cannot load its ground smoke effect: " + m_sGroundSmokeEffect);
		}
		if (m_eWinRule == MS_EMacGuffinWinRule.DESTROY) return;
		foreach (MS_MacGuffinCaptureZoneEntity zone : MS_MacGuffinCaptureZoneEntity.s_Zones)
		{
			if (!zone || zone.GetWorld() != context.m_World) continue;
			MS_ArenaEntity zoneArena = MS_ArenaEntity.FindOwningArena(zone);
			if (!zoneArena || zoneArena == arena) return;
			MS_ArenaAutoContentComponent settings = zoneArena.MS_GetAutoContentSettings();
			if (!settings || !settings.IsEnabled()) return;
		}
		MS_ArenaContentDefinition content = context.m_Compiled.m_mArenaContent.Get(arena.GetZoneId());
		if (content)
		{
			foreach (MS_ArenaPrefabPlacement placement : content.m_aPlacements)
			{
				Resource placed = Resource.Load(placement.m_rPrefab);
				if (placed && placed.IsValid() && ContainsCaptureZone(placed.GetResource().ToEntitySource())) return;
			}
		}
		context.Fail(owner + " needs a capture zone available in its arena");
	}

	protected static bool ContainsCaptureZone(IEntitySource source)
	{
		if (!source) return false;
		typename type = source.GetClassName().ToType();
		if (type && type.IsInherited(MS_MacGuffinCaptureZoneEntity)) return true;
		for (int i; i < source.GetNumChildren(); i++)
		{
			if (ContainsCaptureZone(source.GetChild(i))) return true;
		}
		return false;
	}

	protected string Spawn()
	{
		m_MacGuffin = null;
		bool capturable = m_eWinRule != MS_EMacGuffinWinRule.DESTROY;
		if (capturable && MS_MacGuffinCaptureZoneEntity.s_Zones.IsEmpty())
			return "a capture rule needs a MacGuffin capture zone in the world";

		EntitySpawnParams params = new EntitySpawnParams();
		params.TransformMode = ETransformMode.WORLD;
		GetWorldTransform(params.Transform);
		Resource prefab = Resource.Load(m_sMacGuffin);
		if (!prefab || !prefab.IsValid()) return "cannot load " + m_sMacGuffin;
		IEntity item = GetGame().SpawnEntityPrefab(prefab, GetWorld(), params);
		if (!item) return "could not spawn " + m_sMacGuffin;
		MS_MacGuffinComponent objective = MS_MacGuffinComponent.Cast(item.FindComponent(MS_MacGuffinComponent));
		SCR_DamageManagerComponent damage = SCR_DamageManagerComponent.Cast(item.FindComponent(SCR_DamageManagerComponent));
		if (!objective || (m_eWinRule != MS_EMacGuffinWinRule.CAPTURE && !damage))
		{
			SCR_EntityHelper.DeleteEntityAndChildren(item);
			return "spawned item lacks the components required by its win rule: " + m_sMacGuffin;
		}

		m_MacGuffin = objective;
		m_Damage = damage;
		ConfigureMacGuffin();
		m_MacGuffin.Simulate();

		if (m_eWinRule == MS_EMacGuffinWinRule.CAPTURE)
		{
			if (m_Damage)
				m_Damage.EnableDamageHandling(false);
		}
		else
			m_Damage.GetOnDamageStateChanged().Insert(OnDamageStateChanged);

		if (capturable)
			SetEventMask(EntityEvent.FRAME);

		return string.Empty;
	}

	protected void ConfigureMacGuffin()
	{
		if (!m_MacGuffin)
			return;

		ResourceName carried;
		if (m_bCarriedEffectEnabled)
			carried = m_sCarriedEffect;

		ResourceName ground;
		if (m_bGroundEffectEnabled)
			ground = m_sGroundEffect;

		m_MacGuffin.Configure(carried, ground, m_sDefendingFaction, m_bDefendersCanPickUp, m_sGroundSmokeEffect);
	}

	override void EOnFrame(IEntity owner, float timeSlice)
	{
		if (!m_MacGuffin)
		{
			ClearEventMask(EntityEvent.FRAME);
			return;
		}

		IEntity carrier = m_MacGuffin.GetCarrier();
		if (!carrier || m_MacGuffin.IsDefender(carrier))
			return;

		vector position = carrier.GetOrigin();
		foreach (MS_MacGuffinCaptureZoneEntity zone : MS_MacGuffinCaptureZoneEntity.s_Zones)
		{
			if (zone.Contains(position))
			{
				Settle("CAPTURED");
				return;
			}
		}
	}

	protected void OnDamageStateChanged(EDamageState state)
	{
		if (state == EDamageState.DESTROYED)
			Settle("DESTROYED");
	}

	protected void Settle(string outcome)
	{
		ClearEventMask(EntityEvent.FRAME);
		if (m_Damage)
			m_Damage.GetOnDamageStateChanged().Remove(OnDamageStateChanged);

		m_bSettled = true;
		Print("MS_MacGuffinConfiguratorEntity " + GetName() + ": " + outcome);
	}
}

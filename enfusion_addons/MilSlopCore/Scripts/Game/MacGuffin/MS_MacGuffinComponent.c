// The worn slot that only a MacGuffin fits. Core's Character_Base override
// gives every character one, so carrying it never displaces other clothing.
class MS_LoadoutMacGuffinArea : LoadoutAreaType
{
}

[ComponentEditorProps(category: "GameScripted/Mil Slop", description: "Objective item that players equip and drop through the stock inventory. Hidden while carried and dropped when its carrier dies. Its MacGuffin configurator sets the effects and who may carry it.")]
class MS_MacGuffinComponentClass : ScriptComponentClass
{
}

class MS_MacGuffinComponent : ScriptComponent
{
	[Attribute("{78385216B8A14437}Particles/MacGuffin/MS_MacGuffinLight.ptc", UIWidgets.ResourceNamePicker, "Effect that casts light while the MacGuffin is on the ground or carried.", "ptc", category: "MacGuffin light")]
	protected ResourceName m_sLightEffect;

	// Replicated rather than authored here: a client builds a spawned item from
	// its prefab, so only replicated state can differ between two MacGuffins.
	[RplProp(onRplName: "RefreshEffect")]
	protected ResourceName m_sCarriedEffect;

	[RplProp(onRplName: "RefreshEffect")]
	protected ResourceName m_sGroundEffect;

	[RplProp(onRplName: "RefreshEffect")]
	protected ResourceName m_sGroundSmokeEffect;

	[RplProp()]
	protected FactionKey m_sDefendingFaction;

	[RplProp()]
	protected bool m_bDefendersCanPickUp = true;

	protected InventoryItemComponent m_Item;
	protected ParticleEffectEntity m_Effect;
	protected ParticleEffectEntity m_LightEffect;
	protected ParticleEffectEntity m_GroundSmokeEffect;
	protected SCR_CharacterControllerComponent m_Carrier;
	protected bool m_bCarried;
	protected ResourceName m_sMesh;

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		if (!GetGame().InPlayMode())
			return;

		m_Item = InventoryItemComponent.Cast(owner.FindComponent(InventoryItemComponent));
		if (!m_Item)
		{
			Print("MS_MacGuffinComponent requires an InventoryItemComponent: " + owner.GetPrefabData().GetPrefabName(), LogLevel.ERROR);
			return;
		}

		m_sMesh = owner.GetVObject().GetResourceName();
		m_Item.m_OnParentSlotChangedInvoker.Insert(OnSlotChanged);
		OnSlotChanged(null, m_Item.GetParentSlot());
	}

	override void OnDelete(IEntity owner)
	{
		StopEffect();
		WatchCarrier(null);
		GetGame().GetCallqueue().Remove(Simulate);
		GetGame().GetCallqueue().Remove(RefreshEffect);
		super.OnDelete(owner);
	}

	//! Server only. An empty effect plays nothing and an empty faction defends nothing.
	void Configure(ResourceName carriedEffect, ResourceName groundEffect, FactionKey defendingFaction, bool defendersCanPickUp, ResourceName groundSmokeEffect = "")
	{
		m_sCarriedEffect = carriedEffect;
		m_sGroundEffect = groundEffect;
		m_sGroundSmokeEffect = groundSmokeEffect;
		m_sDefendingFaction = defendingFaction;
		m_bDefendersCanPickUp = defendersCanPickUp;
		Replication.BumpMe();
		RefreshEffect();
	}

	//! The character carrying the MacGuffin, or null while it is on the ground.
	IEntity GetCarrier()
	{
		return FindCharacter(GetOwner().GetParent());
	}

	bool IsDefender(IEntity character)
	{
		FactionAffiliationComponent affiliation = FactionAffiliationComponent.Cast(character.FindComponent(FactionAffiliationComponent));
		return affiliation && !m_sDefendingFaction.IsEmpty() && affiliation.GetAffiliatedFactionKey() == m_sDefendingFaction;
	}

	bool CanBeCarriedBy(IEntity character)
	{
		return m_bDefendersCanPickUp || !IsDefender(character);
	}

	protected IEntity FindCharacter(IEntity entity)
	{
		while (entity && !ChimeraCharacter.Cast(entity))
			entity = entity.GetParent();

		return entity;
	}

	protected void OnSlotChanged(InventoryStorageSlot oldSlot, InventoryStorageSlot newSlot)
	{
		// Hidden by taking its mesh away: the engine shows a hidden item again when its carrier boards a vehicle.
		if (m_bCarried != (newSlot != null))
		{
			m_bCarried = newSlot != null;
			if (m_bCarried)
				GetOwner().SetObject(null, "");
			else
				GetOwner().SetObject(Resource.Load(m_sMesh).GetResource().ToVObject(), "");
		}

		// Attach effects after the inventory finishes moving the item.
		StopEffect();
		GetGame().GetCallqueue().CallLater(RefreshEffect);

		if (!Replication.IsServer())
			return;

		IEntity carrier;
		if (newSlot)
			carrier = FindCharacter(newSlot.GetOwner());

		WatchCarrier(carrier);

		// The engine freezes a dropped item while it places it, so wake it once that is over.
		if (oldSlot && !newSlot)
			GetGame().GetCallqueue().CallLater(Simulate);
	}

	//! Server only. Frozen in place, it would hang in the air or lie on the seabed. Simulated, it falls and floats.
	void Simulate()
	{
		if (m_bCarried)
			return;

		m_Item.EnablePhysics();
		GetOwner().GetPhysics().SetActive(ActiveState.ACTIVE);
	}

	protected void WatchCarrier(IEntity carrier)
	{
		if (m_Carrier)
			m_Carrier.GetOnPlayerDeath().Remove(DropFromDeadCarrier);

		m_Carrier = null;
		if (carrier)
			m_Carrier = SCR_CharacterControllerComponent.Cast(carrier.FindComponent(SCR_CharacterControllerComponent));

		if (m_Carrier)
			m_Carrier.GetOnPlayerDeath().Insert(DropFromDeadCarrier);
	}

	// A body keeps what it wears, so the objective would leave play with it.
	protected void DropFromDeadCarrier()
	{
		InventoryStorageSlot slot = m_Item.GetParentSlot();
		InventoryStorageManagerComponent inventory = InventoryStorageManagerComponent.Cast(m_Carrier.GetOwner().FindComponent(InventoryStorageManagerComponent));
		if (!slot || !inventory || !inventory.TryRemoveItemFromStorage(GetOwner(), slot.GetStorage()))
			Print("MS_MacGuffinComponent could not drop from its dead carrier", LogLevel.ERROR);
	}

	protected void RefreshEffect()
	{
		StopEffect();
		if (!m_Item || System.IsConsoleApp())
			return;

		ResourceName effect = m_sGroundEffect;
		if (m_bCarried)
			effect = m_sCarriedEffect;

		m_LightEffect = SpawnEffect(m_sLightEffect);
		m_Effect = SpawnEffect(effect);
		if (!m_bCarried)
			m_GroundSmokeEffect = SpawnEffect(m_sGroundSmokeEffect);
	}

	protected ParticleEffectEntity SpawnEffect(ResourceName effect)
	{
		if (effect.IsEmpty())
			return null;

		ParticleEffectEntitySpawnParams params = new ParticleEffectEntitySpawnParams();
		params.TargetWorld = GetOwner().GetWorld();
		params.FollowParent = GetOwner();
		params.UseFrameEvent = true;
		params.UseParentAsVelocitySource = false;
		ParticleEffectEntity entity = ParticleEffectEntity.SpawnParticleEffect(effect, params);
		if (!entity)
			Print("MS_MacGuffinComponent could not play " + effect, LogLevel.ERROR);
		return entity;
	}

	protected void StopEffect()
	{
		if (m_Effect)
			SCR_EntityHelper.DeleteEntityAndChildren(m_Effect);

		if (m_LightEffect)
			SCR_EntityHelper.DeleteEntityAndChildren(m_LightEffect);

		if (m_GroundSmokeEffect)
			SCR_EntityHelper.DeleteEntityAndChildren(m_GroundSmokeEffect);

		m_Effect = null;
		m_LightEffect = null;
		m_GroundSmokeEffect = null;
	}
}

// One refusal for the Equip prompt and the inventory screen alike.
modded class SCR_CharacterInventoryStorageComponent
{
	override bool CanStoreItem(IEntity item, int slotID)
	{
		MS_MacGuffinComponent macGuffin = MS_MacGuffinComponent.Cast(item.FindComponent(MS_MacGuffinComponent));
		if (macGuffin && !macGuffin.CanBeCarriedBy(GetOwner()))
			return false;

		return super.CanStoreItem(item, slotID);
	}
}

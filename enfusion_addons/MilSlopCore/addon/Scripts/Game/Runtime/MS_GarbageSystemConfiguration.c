// Mil Slop configures Reforger's existing garbage collector once per
// loaded host. The engine continues to decide which entities are eligible,
// track their remaining lifetime, apply proximity resets, and delete them.

[ComponentEditorProps(category: "GameScripted/Mil Slop", description: "Special item: preserve this item and its holder from native and MotorPool overflow cleanup until match teardown.")]
class MS_SpecialItemComponentClass : ScriptComponentClass
{
}

class MS_SpecialItemComponent : ScriptComponent
{
}

[BaseContainerProps()]
class MS_GarbagePolicy : JsonApiStruct
{
	float m_fCorpseLifetimeSeconds;
	float m_fLooseItemLifetimeSeconds;
	float m_fVehicleLifetimeSeconds;

	void MS_GarbagePolicy()
	{
		RegV("m_fCorpseLifetimeSeconds");
		RegV("m_fLooseItemLifetimeSeconds");
		RegV("m_fVehicleLifetimeSeconds");
	}

	bool IsValid(out string rejectionReason)
	{
		rejectionReason = "";
		if (m_fCorpseLifetimeSeconds <= 0
			|| m_fLooseItemLifetimeSeconds <= 0
			|| m_fVehicleLifetimeSeconds <= 0)
		{
			rejectionReason =
				"garbage lifetimes must all be greater than zero seconds";
			return false;
		}

		if (m_fCorpseLifetimeSeconds > 604800
			|| m_fLooseItemLifetimeSeconds > 604800
			|| m_fVehicleLifetimeSeconds > 604800)
		{
			rejectionReason =
				"garbage lifetimes must not exceed seven days";
			return false;
		}
		return true;
	}

	MS_GarbagePolicy Copy()
	{
		MS_GarbagePolicy copy = new MS_GarbagePolicy();
		copy.m_fCorpseLifetimeSeconds = m_fCorpseLifetimeSeconds;
		copy.m_fLooseItemLifetimeSeconds = m_fLooseItemLifetimeSeconds;
		copy.m_fVehicleLifetimeSeconds = m_fVehicleLifetimeSeconds;
		return copy;
	}
}

class MS_GarbageSystemConfiguration
{
	protected static ref MS_GarbagePolicy s_Policy;

	static bool Configure(
		MS_GarbagePolicy policy,
		out string rejectionReason)
	{
		rejectionReason = "";
		if (!policy)
		{
			s_Policy = null;
			return true;
		}
		if (!policy.IsValid(rejectionReason))
			return false;

		s_Policy = policy.Copy();
		PrintFormat(
			"MS_GARBAGE event=configured corpseLifetimeSeconds=%1 looseItemLifetimeSeconds=%2 vehicleLifetimeSeconds=%3",
			s_Policy.m_fCorpseLifetimeSeconds,
			s_Policy.m_fLooseItemLifetimeSeconds,
			s_Policy.m_fVehicleLifetimeSeconds,
			level: LogLevel.DEBUG
		);
		return true;
	}

	static void Clear()
	{
		s_Policy = null;
	}

	static float ResolveLifetime(IEntity entity, float fallbackLifetime)
	{
		if (!entity)
			return fallbackLifetime;
		// Item protection is independent of optional world lifetime overrides.
		if (entity.FindComponent(MS_SpecialItemComponent))
			return -1;
		if (!s_Policy)
			return fallbackLifetime;

		ChimeraCharacter character = ChimeraCharacter.Cast(entity);
		if (character)
		{
			// The corpse budget answers for corpses only, which is all the
			// authored field claims. A living character reaches the garbage
			// system when a host deliberately hands its population over at
			// teardown, and that caller's requested lifetime is the considered
			// one; replacing it with the corpse budget would silently retime a
			// disposal that was asked for explicitly. A character whose
			// controller cannot be read keeps the old behaviour.
			CharacterControllerComponent controller =
				character.GetCharacterController();
			if (controller && !controller.IsDead())
				return fallbackLifetime;

			return s_Policy.m_fCorpseLifetimeSeconds;
		}

		if (Vehicle.Cast(entity))
			return s_Policy.m_fVehicleLifetimeSeconds;

		// Reforger gives deployed inventory objects a higher-priority rule with
		// its own distance safeguard. Keep that rule distinct from ordinary
		// loose inventory rather than broadening this host policy implicitly.
		if (entity.FindComponent(
			SCR_DeployableInventoryItemInventoryComponent
		))
		{
			return fallbackLifetime;
		}

		if (entity.FindComponent(InventoryItemComponent))
			return s_Policy.m_fLooseItemLifetimeSeconds;

		return fallbackLifetime;
	}

	// Preserve the holder too, so cleanup cannot delete a special item with it.
	static bool HoldsSpecialItem(IEntity entity)
	{
		if (!entity || entity.IsDeleted())
			return false;
		if (entity.FindComponent(MS_SpecialItemComponent))
			return true;

		InventoryStorageManagerComponent inventory = InventoryStorageManagerComponent.Cast(
			entity.FindComponent(InventoryStorageManagerComponent)
		);
		array<typename> specialItem = {MS_SpecialItemComponent};
		if (inventory && inventory.FindItemWithComponents(specialItem, EStoragePurpose.PURPOSE_ANY))
			return true;
		BaseCompartmentManagerComponent compartments = BaseCompartmentManagerComponent.Cast(entity.FindComponent(BaseCompartmentManagerComponent));
		array<BaseCompartmentSlot> slots = {};
		if (compartments)
			compartments.GetCompartments(slots);
		foreach (BaseCompartmentSlot slot : slots)
		{
			if (slot && HoldsSpecialItem(slot.GetOccupant()))
				return true;
		}
		for (IEntity child = entity.GetChildren(); child; child = child.GetSibling())
		{
			if (HoldsSpecialItem(child))
				return true;
		}
		return false;
	}
}

modded class MP_VehicleCleanup
{
	override bool CanDelete(IEntity vehicle)
	{
		return !MS_GarbageSystemConfiguration.HoldsSpecialItem(vehicle) && super.CanDelete(vehicle);
	}
}

// SCR_GarbageSystem receives a positive lifetime after its native class and
// component rules have accepted an entity. Substitute only the world policy's
// three broad categories, then preserve Reforger's supply-aware adjustment.
modded class SCR_GarbageSystem
{
	override protected float OnInsertRequested(
		IEntity entity,
		float lifetime)
	{
		return super.OnInsertRequested(
			entity,
			MS_GarbageSystemConfiguration.ResolveLifetime(entity, lifetime)
		);
	}

	override protected bool OnBeforeDelete(IEntity entity)
	{
		if (MS_GarbageSystemConfiguration.HoldsSpecialItem(entity))
			return false;
		return super.OnBeforeDelete(entity);
	}
}

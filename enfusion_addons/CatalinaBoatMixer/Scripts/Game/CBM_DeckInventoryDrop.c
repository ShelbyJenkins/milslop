modded class SCR_InventoryStorageManagerComponent
{
	override protected void OnItemRemoved(BaseInventoryStorageComponent storageOwner, IEntity item)
	{
		super.OnItemRemoved(storageOwner, item);
		ChimeraCharacter character = ChimeraCharacter.Cast(GetOwner());
		if (!character || character.IsInVehicle() || !item || item.IsDeleted())
			return;

		CharacterAnimationComponent animation = character.GetAnimationComponent();
		if (!animation || !animation.PhysicsIsLinked() || animation.IsRagdollActive())
			return;
		CBM_HelmComponent helm = CBM_HelmComponent.Find(animation.GetLinkedEntity());
		if (!helm)
			return;
		InventoryItemComponent inventory = InventoryItemComponent.Cast(item.FindComponent(InventoryItemComponent));
		if (!inventory || inventory.GetParentSlot() || !CBM_DeckInventoryDrop.Begin(character, inventory, item, helm.GetOwner()))
			return;
		if (Replication.IsServer())
		{
			RplId id = SCR_EntityHelper.EntityToRplId(item);
			if (id.IsValid())
				Rpc(CBM_NotifyDeckDrop, id, SCR_EntityHelper.EntityToRplId(helm.GetOwner()));
		}
	}

	// A bystander can stream the loose item without ever seeing the dropper's inventory.
	[RplRpc(RplChannel.Reliable, RplRcver.Broadcast)]
	protected void CBM_NotifyDeckDrop(RplId id, RplId shipId)
	{
		ChimeraCharacter observer = ChimeraCharacter.Cast(SCR_PlayerController.GetLocalControlledEntity());
		if (!observer || observer == GetOwner() || observer.IsInVehicle())
			return;
		IEntity ship = CBM_HelmComponent.BoatUnder(observer);
		if (ship && ship == SCR_EntityHelper.RplIdToEntity(shipId))
			CBM_ProtectStreamedDrop(observer, id, ship, 16);
	}

	protected void CBM_ProtectStreamedDrop(ChimeraCharacter observer, RplId id, IEntity ship, int retryMs)
	{
		if (!observer || observer.IsDeleted() || !ship)
			return;
		IEntity item = SCR_EntityHelper.RplIdToEntity(id);
		if (item && !item.IsDeleted())
		{
			InventoryItemComponent inventory = InventoryItemComponent.Cast(item.FindComponent(InventoryItemComponent));
			if (inventory && !inventory.GetParentSlot() && CBM_DeckInventoryDrop.Begin(observer, inventory, item, ship, true))
				return;
		}
		if (retryMs <= 512)
			GetGame().GetCallqueue().CallLater(CBM_ProtectStreamedDrop, retryMs, false, observer, id, ship, retryMs * 2);
	}
}

//! Inventory placement can enable a collider at the dropper's feet before the next physics step.
class CBM_DeckInventoryDrop
{
	protected static const int CHARACTER_LAYERS = EPhysicsLayerDefs.Character | EPhysicsLayerDefs.CharacterAI;
	protected static const int MIN_CHECK_MS = 100;
	protected static const int MAX_CHECK_MS = 800;
	protected InventoryItemComponent m_Item;
	protected ChimeraCharacter m_Character;
	protected IEntity m_Part;
	protected string m_sBodyIdentity;
	protected int m_ReplacementLayer;
	protected int m_CheckInterval = MIN_CHECK_MS;
	protected ref TraceBox m_Nearby = new TraceBox();
	protected ref array<int> m_ChangedBits = {};
	protected ref array<string> m_Names = {};

	static bool Begin(ChimeraCharacter character, InventoryItemComponent inventory, IEntity part, IEntity ship, bool streamed = false)
	{
		bool guarded;
		for (IEntity child = part.GetChildren(); child; child = child.GetSibling())
		{
			if (Begin(character, inventory, child, ship, streamed))
				guarded = true;
		}

		Physics body = part.GetPhysics();
		if (!body || body == character.GetPhysics() || !body.HasInteractionEnabled(CHARACTER_LAYERS) || !body.GetNumGeoms())
			return guarded;
		if (part.GetParent() && part.GetParent().GetPhysics() == body)
			return guarded;
		CBM_DeckInventoryDrop drop = new CBM_DeckInventoryDrop();
		drop.m_Item = inventory;
		drop.m_Character = character;
		drop.m_Part = part;
		drop.m_sBodyIdentity = body.ToString();
		drop.m_Nearby.TargetLayers = CHARACTER_LAYERS | EPhysicsLayerDefs.CharCollide;
		drop.m_Nearby.Flags = TraceFlags.ENTS;
		if (!drop.FilterContact(body, streamed || vector.DistanceSq(character.GetOrigin(), part.GetOrigin()) <= 0.25))
			return guarded;
		// A replicated item can arrive ahead of the displayed deck.
		CBM_ShipPlaybackComponent playback = CBM_ShipPlaybackComponent.Cast(ship.FindComponent(CBM_ShipPlaybackComponent));
		if (playback && Replication.IsClient())
		{
			WorldTimestamp now = ChimeraWorld.CastFrom(ship.GetWorld()).GetServerTimestamp();
			drop.m_CheckInterval = Math.Clamp(MIN_CHECK_MS + now.DiffMilliseconds(playback.ShownMoment()), MIN_CHECK_MS, MAX_CHECK_MS);
		}
		inventory.m_OnParentSlotChangedInvoker.Insert(drop.SlotChanged);
		GetGame().GetCallqueue().CallLater(CheckClearance, drop.m_CheckInterval, false, drop);
		return true;
	}

	protected static bool IsCharacter(notnull IEntity entity, vector start, vector direction)
	{
		return ChimeraCharacter.Cast(entity) != null;
	}

	protected bool OverlapsCharacter(Physics body, int geom)
	{
		vector low, high;
		body.GetGeomWorldBounds(geom, low, high);
		// Deck playback can put the visible feet ahead of the physical capsule.
		if (m_Character)
		{
			vector feet = m_Character.GetOrigin();
			if (Math3D.IntersectionBoxBox(low, high, feet - "0.45 0.2 0.45", feet + "0.45 0.5 0.45"))
				return true;
		}
		m_Nearby.Start = (low + high) * 0.5;
		m_Nearby.Mins = low - m_Nearby.Start - "0.2 0.2 0.2";
		m_Nearby.Maxs = high - m_Nearby.Start + "0.2 0.2 0.2";
		return m_Part.GetWorld().TracePosition(m_Nearby, IsCharacter) < 0;
	}

	protected bool FilterContact(Physics body, bool nearFeet)
	{
		array<int> originals = {};
		for (int i = 0, count = body.GetNumGeoms(); i < count; i++)
		{
			originals.Insert(body.GetGeomInteractionLayer(i));
			if (!nearFeet)
				nearFeet = OverlapsCharacter(body, i);
		}
		if (!nearFeet)
			return false;
		// Query the loaded world's collision matrix synchronously, then restore each shape's other layers.
		int contacts;
		int originalLayers = body.GetInteractionLayer();
		int used = originalLayers | EPhysicsLayerDefs.CharNoCollide;
		body.SetInteractionLayer(CHARACTER_LAYERS);
		for (int bit = 0; bit < 32; bit++)
		{
			int layer = 1 << bit;
			if ((used & layer) && body.HasInteractionEnabled(layer))
				contacts |= layer;
		}
		m_ReplacementLayer = EPhysicsLayerDefs.CharNoCollide & ~contacts;
		foreach (int index, int original : originals)
		{
			int filtered = original;
			if (original & contacts)
				filtered = (original & ~contacts) | m_ReplacementLayer;
			body.SetGeomInteractionLayer(index, filtered);
			m_ChangedBits.Insert(original ^ filtered);
			m_Names.Insert(body.GetGeomName(index));
		}
		return (originalLayers & contacts) != 0;
	}

	protected static void CheckClearance(CBM_DeckInventoryDrop drop)
	{
		Physics body = drop.GetOriginalBody();
		if (body && drop.m_Item && !drop.m_Item.GetParentSlot())
		{
			for (int i = 0, count = drop.m_ChangedBits.Count(); i < count; i++)
			{
				int geom = drop.ContactGeom(body, i);
				if (geom < 0 || !drop.OverlapsCharacter(body, geom))
					continue;
				drop.m_CheckInterval = Math.Min(drop.m_CheckInterval * 2, MAX_CHECK_MS);
				GetGame().GetCallqueue().CallLater(CheckClearance, drop.m_CheckInterval, false, drop);
				return;
			}
		}
		drop.End();
	}

	protected void SlotChanged(InventoryStorageSlot oldSlot, InventoryStorageSlot newSlot)
	{
		if (newSlot)
			End();
	}

	protected Physics GetOriginalBody()
	{
		if (!m_Part || m_Part.IsDeleted())
			return null;
		Physics body = m_Part.GetPhysics();
		if (!body || body.ToString() != m_sBodyIdentity)
			return null;
		return body;
	}

	protected int ContactGeom(Physics body, int index)
	{
		if (!m_ChangedBits[index])
			return -1;
		string name = m_Names[index];
		if (index < body.GetNumGeoms() && body.GetGeomName(index) == name)
			return index;
		if (name.IsEmpty())
			return -1;
		return body.GetGeom(name);
	}

	protected void End()
	{
		if (m_Item)
		{
			m_Item.m_OnParentSlotChangedInvoker.Remove(SlotChanged);
			m_Item = null;
		}
		Physics body = GetOriginalBody();
		if (!body)
			return;
		foreach (int i, int changed : m_ChangedBits)
		{
			int geom = ContactGeom(body, i);
			if (geom < 0)
				continue;
			// Only the replacement bit could have been added. Restore our delta while preserving other edits.
			int current = body.GetGeomInteractionLayer(geom);
			if ((current & changed) == (m_ReplacementLayer & changed))
				body.SetGeomInteractionLayer(geom, current ^ changed);
		}
		m_Part = null;
	}
}

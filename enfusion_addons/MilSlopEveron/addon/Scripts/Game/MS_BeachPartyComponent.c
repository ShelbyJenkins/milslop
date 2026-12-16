enum MS_BeachPartyPose
{
	STANDING,
	SITTING,
	LYING
}

[ComponentEditorProps(category: "GameScripted/Mil Slop/Everon", description: "Random party guests and independent breakable props")]
class MS_BeachPartyComponentClass : ScriptComponentClass {}

class MS_BeachPartyComponent : ScriptComponent
{
	protected ref array<IEntity> m_aReleased = {};

	override void OnPostInit(IEntity owner)
	{
		if (!SCR_Global.IsEditMode(owner))
			GetGame().GetCallqueue().CallLater(InitializeParty, 250);
	}

	protected void InitializeParty()
	{
		OPZO_BodyIdentityCatalog catalog;
		if (!Replication.IsClient())
		{
			Resource resource = Resource.Load("{B54D325FC0492911}Configs/OPZO_BodyIdentityCatalog.conf");
			catalog = OPZO_BodyIdentityCatalog.Cast(BaseContainerTools.CreateInstanceFromContainer(resource.GetResource().ToBaseContainer()));
		}
		float hue = Math.RandomFloat(0, 360);
		ReleaseChildren(GetOwner(), catalog, hue);
	}

	protected void ReleaseChildren(IEntity parent, OPZO_BodyIdentityCatalog catalog, inout float hue)
	{
		IEntity child = parent.GetChildren();
		while (child)
		{
			IEntity next = child.GetSibling();
			MS_PartyBoatGuestComponent guest = MS_PartyBoatGuestComponent.Cast(child.FindComponent(MS_PartyBoatGuestComponent));
			if (!guest)
				ReleaseChildren(child, catalog, hue);
			if (guest || child.FindComponent(NwkPhysicsMovementComponent))
			{
				// Detach contents before their furniture so each body moves independently.
				m_aReleased.Insert(child);
				parent.RemoveChild(child, true);
				Physics body = child.GetPhysics();
				if (guest)
				{
					if (catalog)
						guest.InitializeBeachGuest(parent, catalog, hue);
				}
				// A client copy left simulating keeps its own velocity, so it jitters
				// against the server's replicated pose and shoves its neighbours.
				else if (body && Replication.IsClient())
				{
					body.ChangeSimulationState(SimulationState.COLLISION);
					SCR_PhysicsHelper.RemapInteractionLayer(body, EPhysicsLayerDefs.Dynamic, EPhysicsLayerDefs.CharCollide);
				}
				else if (body)
					body.SetActive(ActiveState.ACTIVE);
			}
			child = next;
		}
	}

	override void OnDelete(IEntity owner)
	{
		if (GetGame())
			GetGame().GetCallqueue().Remove(InitializeParty);
		if (Replication.IsClient())
			return;

		foreach (IEntity entity : m_aReleased)
		{
			if (entity && !entity.IsDeleted())
				RplComponent.DeleteRplEntity(entity, false);
		}
	}
}

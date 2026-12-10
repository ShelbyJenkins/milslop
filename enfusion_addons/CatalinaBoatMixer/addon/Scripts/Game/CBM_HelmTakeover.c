modded class CBM_HelmGetInUserAction
{
	override bool CanBePerformedScript(IEntity user)
	{
		CBM_HelmComponent helm = CBM_HelmComponent.Find(GetOwner());
		if (helm && helm.CanTakePilotSeat(user, GetRelevantDoorIndex(user))) return true;
		return super.CanBePerformedScript(user);
	}

	override void PerformAction(IEntity pOwnerEntity, IEntity pUserEntity)
	{
		CBM_HelmComponent helm = CBM_HelmComponent.Find(pOwnerEntity);
		int door = GetRelevantDoorIndex(pUserEntity);
		if (helm && helm.CanTakePilotSeat(pUserEntity, door))
		{
			SCR_PlayerController player = SCR_PlayerController.Cast(GetGame().GetPlayerController());
			if (player && player.GetControlledEntity() == pUserEntity) player.CBM_RequestPilotSeat(helm.GetOwner(), door);
			return;
		}
		super.PerformAction(pOwnerEntity, pUserEntity);
	}
}

modded class SCR_PlayerController
{
	void CBM_RequestPilotSeat(IEntity boat, int door)
	{
		RplComponent rpl = RplComponent.Cast(boat.FindComponent(RplComponent));
		if (!rpl) return;
		if (Replication.IsClient()) Rpc(CBM_RpcAsk_PilotSeat, rpl.Id(), door);
		else CBM_RpcAsk_PilotSeat(rpl.Id(), door);
	}

	[RplRpc(RplChannel.Reliable, RplRcver.Server)]
	protected void CBM_RpcAsk_PilotSeat(RplId boatId, int door)
	{
		RplComponent rpl = RplComponent.Cast(Replication.FindItem(boatId));
		if (!rpl) return;
		CBM_HelmComponent helm = CBM_HelmComponent.Find(rpl.GetEntity());
		IEntity character = GetControlledEntity();
		if (!character) return;
		RplComponent body = RplComponent.Cast(character.FindComponent(RplComponent));
		if (!body || !helm || !helm.TakePilotSeat(character, door)) return;
		if (this == GetGame().GetPlayerController())
			CBM_RpcDo_PilotSeat(boatId, body.Id(), door);
		else
			Rpc(CBM_RpcDo_PilotSeat, boatId, body.Id(), door);
	}

	[RplRpc(RplChannel.Reliable, RplRcver.Owner)]
	protected void CBM_RpcDo_PilotSeat(RplId boatId, RplId bodyId, int door)
	{
		CBM_EnterPilotSeat(boatId, bodyId, door, 20);
	}

	protected void CBM_EnterPilotSeat(RplId boatId, RplId bodyId, int door, int attempts)
	{
		if (this != GetGame().GetPlayerController()) return;
		RplComponent boat = RplComponent.Cast(Replication.FindItem(boatId));
		RplComponent body = RplComponent.Cast(Replication.FindItem(bodyId));
		if (!boat || !body || body.GetEntity() != GetControlledEntity()) return;
		IEntity character = body.GetEntity();
		if (!MP_VehicleCrew.IsConscious(character)) return;
		BaseCompartmentSlot seat = MP_VehicleCrew.PilotSeat(boat.GetEntity());
		if (!seat || MP_VehicleCrew.IsPlayer(seat.GetOccupant())) return;
		CBM_HelmComponent helm = CBM_HelmComponent.Find(boat.GetEntity());
		if (!helm || helm.EnterPilotSeat(character, door)) return;
		// The acknowledgement can arrive before the old AI occupant disappears locally.
		if (attempts > 0)
			GetGame().GetCallqueue().CallLater(CBM_EnterPilotSeat, 100, false, boatId, bodyId, door, attempts - 1);
		else
			Print(string.Format("CBM helm takeover: could not seat the captain on %1 through door %2", boat.GetEntity().GetPrefabData().GetPrefabName(), door), LogLevel.WARNING);
	}
}

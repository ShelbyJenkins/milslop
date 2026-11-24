//! A driver whose car a flight deck holds reports the use of its controls through their own player
//! controller, the one entity of theirs a client may call the server through. The server reads the
//! player from that controller, never from the call. A pilot reports its flight beside a deck the
//! same way.
modded class SCR_PlayerController
{
	//------------------------------------------------------------------------------------------------
	void CBM_ReportDeckFlight(IEntity ship, IEntity vehicle, WorldTimestamp moment, array<float> state)
	{
		RplComponent shipReplication = RplComponent.Cast(ship.FindComponent(RplComponent));
		RplComponent replication = RplComponent.Cast(vehicle.FindComponent(RplComponent));
		if (shipReplication && replication)
			Rpc(CBM_RpcDeckFlight, shipReplication.Id(), replication.Id(), moment, state);
	}

	//------------------------------------------------------------------------------------------------
	[RplRpc(RplChannel.Unreliable, RplRcver.Server)]
	protected void CBM_RpcDeckFlight(RplId shipId, RplId vehicleId, WorldTimestamp moment, array<float> state)
	{
		RplComponent ship = RplComponent.Cast(Replication.FindItem(shipId));
		RplComponent vehicle = RplComponent.Cast(Replication.FindItem(vehicleId));
		if (ship && vehicle)
			CBM_FlightDeckComponent.ReceiveFlight(ship.GetEntity(), vehicle.GetEntity(), GetPlayerId(), moment, state);
	}

	//------------------------------------------------------------------------------------------------
	void CBM_ReportDeckLanding(IEntity ship, IEntity vehicle, array<float> pose)
	{
		RplComponent shipReplication = RplComponent.Cast(ship.FindComponent(RplComponent));
		RplComponent replication = RplComponent.Cast(vehicle.FindComponent(RplComponent));
		ChimeraWorld clock = ChimeraWorld.CastFrom(ship.GetWorld());
		if (shipReplication && replication)
			Rpc(CBM_RpcDeckLanding, shipReplication.Id(), replication.Id(), pose, clock.GetServerTimestamp());
	}

	//------------------------------------------------------------------------------------------------
	[RplRpc(RplChannel.Reliable, RplRcver.Server)]
	protected void CBM_RpcDeckLanding(RplId shipId, RplId vehicleId, array<float> pose, WorldTimestamp stamp)
	{
		RplComponent ship = RplComponent.Cast(Replication.FindItem(shipId));
		RplComponent vehicle = RplComponent.Cast(Replication.FindItem(vehicleId));
		if (ship && vehicle)
			CBM_FlightDeckComponent.ReceiveLanding(ship.GetEntity(), vehicle.GetEntity(), GetPlayerId(), pose, stamp);
	}

	//------------------------------------------------------------------------------------------------
	void CBM_ReportDeckDriving(IEntity vehicle)
	{
		RplComponent replication = RplComponent.Cast(vehicle.FindComponent(RplComponent));
		if (replication)
			Rpc(CBM_RpcDeckDriving, replication.Id());
	}

	//------------------------------------------------------------------------------------------------
	[RplRpc(RplChannel.Reliable, RplRcver.Server)]
	protected void CBM_RpcDeckDriving(RplId vehicleId)
	{
		RplComponent replication = RplComponent.Cast(Replication.FindItem(vehicleId));
		if (replication)
			CBM_FlightDeckComponent.FreeForDriver(replication.GetEntity(), GetPlayerId());
	}
}

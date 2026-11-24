//! Entity events cannot bracket native vehicle systems, and remote ships miss step events.
//! Extend systems present in base world configs; preserve their existing update points.
modded class FuelConsumptionSystem
{
	protected int m_iCBMPhysicsStep;
	int CBM_PhysicsStep() { return m_iCBMPhysicsStep; }

	override static void InitInfo(WorldSystemInfo outInfo)
	{
		super.InitInfo(outInfo);
		outInfo.AddPoint(WorldSystemPoint.SimulatePhysics);
		outInfo.AddExecuteBefore(VehicleSimulationSystem, WorldSystemPoint.SimulatePhysics);
		outInfo.AddExecuteBefore(VehiclePostSimulationSystem, WorldSystemPoint.SimulatePhysics);
		outInfo.AddPoint(WorldSystemPoint.PostSimulatePhysics);
		outInfo.AddExecuteBefore(HandleRagdollSystem, WorldSystemPoint.PostSimulatePhysics);
	}

	protected override void OnUpdatePoint(WorldUpdatePointArgs args)
	{
		if (args.GetPoint() == WorldSystemPoint.SimulatePhysics)
		{
			// One callback keeps hull motion and carry ordered regardless of script load order.
			m_iCBMPhysicsStep++;
			CBM_FlightDeckComponent.CountStep(args.GetTimeSliceSeconds());
			CBM_DeckPlacement.StartWorld(GetWorld());
			CBM_ShipMotionComponent.StepAll(GetWorld(), m_iCBMPhysicsStep, args.GetTimeSliceSeconds());
			CBM_FlightDeckComponent.TakeCarryShifts(GetWorld());
			return;
		}

		if (args.GetPoint() == WorldSystemPoint.PostSimulatePhysics)
		{
			CBM_ShipMotionComponent.ClearRestVelocity(GetWorld());
			CBM_FlightDeckComponent.StepProxyDecks(GetWorld(), args.GetTimeSliceSeconds());
			CBM_DeckRagdoll.AfterStep(GetWorld());
			return;
		}

		super.OnUpdatePoint(args);
	}
}

//! Restore carry before integration; coordinate ship playback and held-body presentation.
modded class FireDamageSystem
{
	override static void InitInfo(WorldSystemInfo outInfo)
	{
		super.InitInfo(outInfo);
		outInfo.AddPoint(WorldSystemPoint.SimulatePhysics);
		outInfo.AddExecuteAfter(VehicleSimulationSystem, WorldSystemPoint.SimulatePhysics);
		outInfo.AddExecuteAfter(VehiclePostSimulationSystem, WorldSystemPoint.SimulatePhysics);
		outInfo.AddExecuteAfter(HandleRagdollSystem, WorldSystemPoint.SimulatePhysics);
		outInfo.AddPoint(WorldSystemPoint.PostFrame);
		outInfo.AddPoint(WorldSystemPoint.FrameStart);
		outInfo.AddPoint(WorldSystemPoint.BeforeFixedFrame);
		outInfo.AddPoint(WorldSystemPoint.BeforePhysics);
	}

	protected override void OnUpdatePoint(WorldUpdatePointArgs args)
	{
		if (args.GetPoint() == WorldSystemPoint.SimulatePhysics)
		{
			CBM_FlightDeckComponent.RestoreProxyCarry(GetWorld(), args.GetTimeSliceSeconds());
			CBM_DeckRagdoll.BeforeStep(GetWorld());
			return;
		}

		if (args.GetPoint() == WorldSystemPoint.PostFrame)
		{
			CBM_FlightDeckComponent.UpdatePiloted(GetWorld());
			// Native prediction can move the captain's copy after the frame-start placement.
			CBM_ShipPlaybackComponent.FinishOwnerPlayback(GetWorld());
			CBM_FlightDeckComponent.UpdateClientDecks(GetWorld(), true);
			SCR_CompartmentAccessComponent.CBM_UpdateDeckCharacters(GetWorld());
			CBM_ShipPlaybackComponent.SendAll(GetWorld(), args.GetTimeSliceSeconds());
			return;
		}

		if (args.GetPoint() == WorldSystemPoint.BeforeFixedFrame)
		{
			CBM_DeckRagdoll.DropEnded();
			if (CBM_ShipPlaybackComponent.FinishRecoveryAll(GetWorld()))
				CBM_FlightDeckComponent.UpdateClientDecks(GetWorld());
			CBM_FlightDeckComponent.SetClientContactParents(GetWorld(), true);
			SCR_CompartmentAccessComponent.CBM_UpdateDeckCharacters(GetWorld(), false, true);
			return;
		}

		if (args.GetPoint() == WorldSystemPoint.BeforePhysics)
		{
			CBM_DeckRagdoll.DropEnded();
			CBM_FlightDeckComponent.SetClientContactParents(GetWorld(), false);
			SCR_CompartmentAccessComponent.CBM_UpdateDeckCharacters(GetWorld(), true, true);
			return;
		}

		if (args.GetPoint() == WorldSystemPoint.FrameStart)
		{
			CBM_FlightDeckComponent.CountFrame(args.GetTimeSliceSeconds());
			CBM_ShipPlaybackComponent.PlayAll(GetWorld(), args.GetTimeSliceSeconds());
			CBM_FlightDeckComponent.UpdateClientDecks(GetWorld());
			CBM_DeckRagdoll.Frame(GetWorld(), args.GetTimeSliceSeconds());
			SCR_CompartmentAccessComponent.CBM_UpdateDeckCharacters(GetWorld(), false);
			return;
		}

		super.OnUpdatePoint(args);
	}
}

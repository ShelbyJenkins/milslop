// The server simulates floating props; clients follow native movement replication.
[ComponentEditorProps(category: "GameScripted/Nobody's Sea", description: "Starts native replicated motion for a floating sphere")]
class NS_FloatingSphereComponentClass : ScriptComponentClass {}

class NS_FloatingSphereComponent : ScriptComponent
{
	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		if (!SCR_Global.IsEditMode())
			SetEventMask(owner, EntityEvent.INIT);
	}

	override void EOnInit(IEntity owner)
	{
		GetGame().GetCallqueue().Call(StartSimulation);
	}

	override void OnDelete(IEntity owner)
	{
		GetGame().GetCallqueue().Remove(StartSimulation);
		super.OnDelete(owner);
	}

	protected void StartSimulation()
	{
		IEntity owner = GetOwner();
		owner.SetFlags(EntityFlags.ACTIVE);
		RplComponent rpl = RplComponent.Cast(owner.FindComponent(RplComponent));
		bool authority = !rpl || !rpl.IsProxy();
		NwkMovementComponent movement = NwkMovementComponent.Cast(owner.FindComponent(NwkMovementComponent));
		if (movement)
		{
			movement.EnableSimulation(authority);
			movement.EnableInterpolation(!authority);
		}
		Physics body = owner.GetPhysics();
		if (body)
		{
			if (authority)
			{
				body.ChangeSimulationState(SimulationState.SIMULATION);
				// Starting simulation does not wake a body launched at near-zero speed.
				body.SetActive(ActiveState.ACTIVE);
			}
			else
				body.ChangeSimulationState(SimulationState.COLLISION);
		}
		NS_BeachBallComponent ball = NS_BeachBallComponent.Cast(owner.FindComponent(NS_BeachBallComponent));
		if (ball)
			ball.InitializeSimulation(authority);
	}
}

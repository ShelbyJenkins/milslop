[ComponentEditorProps(category: "GameScripted/Montique", description: "Turns Montique's cabin wheel with its boat steering input.")]
class MTQ_SteeringWheelComponentClass : ScriptGameComponentClass
{
}

//! The wheel is a separate child at its shaft pivot. The CBM boat simulation
//! replicates steering; each rendering client applies the same local turn.
class MTQ_SteeringWheelComponent : ScriptGameComponent
{
	[Attribute("2", UIWidgets.EditBox, "Full-lock wheel angle in radians, matching the Arma 2 source.", params: "0 8 0.01")]
	protected float m_fFullLockRadians;

	protected VehicleWheeledSimulation m_Simulation;
	protected vector m_vRest[4];

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		if (SCR_Global.IsEditMode() || System.IsConsoleApp())
			return;

		SetEventMask(owner, EntityEvent.FRAME);
		owner.SetFlags(EntityFlags.ACTIVE);
	}

	override bool OnTicksOnRemoteProxy()
	{
		return true;
	}

	override void EOnFrame(IEntity owner, float timeSlice)
	{
		if (!m_Simulation)
		{
			// Slot attachment follows component initialisation.
			IEntity parent = owner.GetParent();
			if (!parent)
				return;

			CBM_HelmComponent helm = CBM_HelmComponent.Find(parent);
			if (helm)
				m_Simulation = VehicleWheeledSimulation.Cast(helm.GetOwner().FindComponent(VehicleWheeledSimulation));

			if (!m_Simulation)
			{
				Print("MTQ_SteeringWheelComponent on " + owner.GetPrefabData().GetPrefabName() + " finds no boat helm with a VehicleWheeledSimulation", LogLevel.ERROR);
				ClearEventMask(owner, EntityEvent.FRAME);
				return;
			}

			owner.GetLocalTransform(m_vRest);
		}

		float turn = Math.Clamp(m_Simulation.GetSteering(), -1, 1) * m_fFullLockRadians;
		float cosine = Math.Cos(turn);
		float sine = Math.Sin(turn);
		vector turned[4];
		turned[0] = m_vRest[0] * cosine - m_vRest[1] * sine;
		turned[1] = m_vRest[0] * sine + m_vRest[1] * cosine;
		turned[2] = m_vRest[2];
		turned[3] = m_vRest[3];
		owner.SetLocalTransform(turned);
	}
}

[ComponentEditorProps(category: "GameScripted/Lift, Boost, Race", description: "Wheel boost with separate body thrust in water.")]
class LBR_AmphibiousBoostComponentClass : LBR_SiroccoBoostComponentClass {}

class LBR_AmphibiousBoostComponent : LBR_SiroccoBoostComponent
{
	[Attribute("4", UIWidgets.EditBox, "Acceleration in water at full boost, forward or reverse.\n[m/s2]", "0 100 0.1")]
	protected float m_fWaterAcceleration;

	[Attribute("0", UIWidgets.EditBox, "Forward thrust angle above the horizontal in water. Reverse thrust stays horizontal.\n[deg]", "-45 45 1")]
	protected float m_fWaterForwardPitch;

	protected BuoyancyComponent m_Buoyancy;
	protected bool m_bHeldThroughRecharge;

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		m_Buoyancy = BuoyancyComponent.Cast(owner.FindComponent(BuoyancyComponent));
	}

	override void SetHeld(IEntity driver, bool held, int driveDirection = 0, EVehicleDrivingAssistanceMode assistance = EVehicleDrivingAssistanceMode.FULL)
	{
		if (!held || driver != m_Driver) m_bHeldThroughRecharge = false;
		super.SetHeld(driver, held, driveDirection, assistance);
	}

	override protected void OnBoostStateReplicated()
	{
		// Local charge can fill before the first running snapshot, which has already spent charge.
		if (m_bHeldThroughRecharge && m_bServerRunning && m_fBoostAge == 0)
			m_fBoostAge = m_fServerBoostAge;
		if (m_bServerRunning || m_bServerWaitingForRecharge)
			m_bHeldThroughRecharge = m_bHeld && m_bServerWaitingForRecharge;
		super.OnBoostStateReplicated();
	}

	override protected void SimulateDriveBoost(VehicleWheeledSimulation simulation, Physics body, float timeSlice, float efficiency, bool requested)
	{
		if (!m_Buoyancy || !m_Buoyancy.IsInWater())
		{
			super.SimulateDriveBoost(simulation, body, timeSlice, efficiency, requested);
			return;
		}

		RestoreEngine();
		vector pose[4];
		body.GetWorldTransform(pose);
		vector forward = pose[2];
		forward[1] = 0;
		int gear = simulation.GetGear();
		bool inGear = m_eAssistance != EVehicleDrivingAssistanceMode.NONE || (gear >= EVehicleGearboxGear.REVERSE && gear != EVehicleGearboxGear.NEUTRAL);
		float activeTime = AdvanceBoost(timeSlice, requested && inGear && m_fWaterAcceleration > 0 && forward.LengthSq() > 0.01);
		if (activeTime <= 0) return;

		forward.Normalize();
		vector direction = -forward;
		if (GetDriveDirection(simulation) > 0)
		{
			float pitch = m_fWaterForwardPitch * Math.DEG2RAD;
			direction = forward * Math.Cos(pitch) + vector.Up * Math.Sin(pitch);
		}
		float deltaSpeed = m_fWaterAcceleration * efficiency * GetBoostEnvelope(m_ForwardBoostCurve) * activeTime;
		body.ApplyImpulse(direction * (body.GetMass() * deltaSpeed));
	}
}

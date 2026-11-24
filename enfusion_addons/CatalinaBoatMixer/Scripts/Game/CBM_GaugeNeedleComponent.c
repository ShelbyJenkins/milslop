enum CBM_EGaugeReading
{
	FUEL,
	RPM
}

[ComponentEditorProps(category: "GameScripted/Catalina Boat Mixer", description: "Animates a slotted gauge needle from the boat's fuel level or engine RPM.")]
class CBM_GaugeNeedleComponentClass : ScriptGameComponentClass
{
}

class CBM_GaugeNeedleComponent : ScriptGameComponent
{
	[Attribute("0", UIWidgets.ComboBox, "Boat reading shown by this needle.", enums: ParamEnumArray.FromEnum(CBM_EGaugeReading))]
	protected CBM_EGaugeReading m_eReading;

	[Attribute("-135", UIWidgets.EditBox, "Needle angle at empty or zero RPM, in degrees from local +Z.")]
	protected float m_fMinimumAngle;

	[Attribute("135", UIWidgets.EditBox, "Needle angle at full or maximum displayed RPM. Travel follows this signed sweep.")]
	protected float m_fMaximumAngle;

	[Attribute("", UIWidgets.EditBox, "Optional angles at equally spaced readings, from minimum to maximum. Use for dial artwork with uneven tick spacing.")]
	protected ref array<float> m_aScaleAngles;

	[Attribute("3000", UIWidgets.EditBox, "RPM at the end of the printed dial scale.", params: "1 20000")]
	protected float m_fMaximumRPM;

	[Attribute("0.35", UIWidgets.EditBox, "Needle settling time in seconds. Zero follows instantly.", params: "0 5")]
	protected float m_fSettlingSeconds;

	protected VehicleWheeledSimulation m_Simulation;
	protected FuelManagerComponent m_Fuel;
	protected vector m_vRest[4];
	protected float m_fShownAngle;
	protected bool m_bInitialised;

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		if (!SCR_Global.IsEditMode() && !System.IsConsoleApp())
		{
			SetEventMask(owner, EntityEvent.FRAME);
			owner.SetFlags(EntityFlags.ACTIVE);
		}
	}

	override bool OnTicksOnRemoteProxy()
	{
		return true;
	}

	override void EOnFrame(IEntity owner, float timeSlice)
	{
		if (!m_bInitialised)
		{
			CBM_HelmComponent helm = CBM_HelmComponent.Find(owner.GetParent());
			if (!helm)
				return;

			IEntity boat = helm.GetOwner();
			m_Simulation = VehicleWheeledSimulation.Cast(boat.FindComponent(VehicleWheeledSimulation));
			m_Fuel = FuelManagerComponent.Cast(boat.FindComponent(FuelManagerComponent));
			owner.GetLocalTransform(m_vRest);
			m_fShownAngle = m_fMinimumAngle;
			m_bInitialised = true;
		}

		float fraction;
		if (m_eReading == CBM_EGaugeReading.FUEL && m_Fuel && m_Fuel.GetTotalMaxFuel() > 0)
			fraction = m_Fuel.GetTotalFuel() / m_Fuel.GetTotalMaxFuel();
		else if (m_eReading == CBM_EGaugeReading.RPM && m_Simulation && m_Simulation.EngineIsOn())
			fraction = m_Simulation.EngineGetRPM() / Math.Max(1, m_fMaximumRPM);

		float target = Math.Lerp(m_fMinimumAngle, m_fMaximumAngle, Math.Clamp(fraction, 0, 1));
		if (m_aScaleAngles && m_aScaleAngles.Count() > 1)
		{
			float tick = Math.Clamp(fraction, 0, 1) * (m_aScaleAngles.Count() - 1);
			int lower = Math.Min(Math.Floor(tick), m_aScaleAngles.Count() - 2);
			target = Math.Lerp(m_aScaleAngles[lower], m_aScaleAngles[lower + 1], tick - lower);
		}
		float follow = 1;
		if (m_fSettlingSeconds > 0)
			follow = 1 - Math.Pow(2.718281828, -Math.Max(0, timeSlice) / m_fSettlingSeconds);
		// Follow the dial's sweep, never the shorter path across its unmarked gap.
		m_fShownAngle = Math.Lerp(m_fShownAngle, target, follow);

		float radians = m_fShownAngle * Math.DEG2RAD;
		float cosine = Math.Cos(radians);
		float sine = Math.Sin(radians);
		vector rotated[4];
		rotated[0] = m_vRest[0] * cosine - m_vRest[2] * sine;
		rotated[1] = m_vRest[1];
		rotated[2] = m_vRest[0] * sine + m_vRest[2] * cosine;
		rotated[3] = m_vRest[3];
		owner.SetLocalTransform(rotated);
	}
}

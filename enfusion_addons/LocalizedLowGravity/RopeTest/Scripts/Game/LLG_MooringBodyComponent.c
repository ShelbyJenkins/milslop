[ComponentEditorProps(category: "GameScripted/Localized Low Gravity", description: "Runs registered moorings on this dynamic body's native simulation step. Add alongside LLG_GravityBodyComponent for authored floating props. No transform or velocity clamps.")]
class LLG_MooringBodyComponentClass : ScriptComponentClass {}

class LLG_MooringBodyComponent : ScriptComponent
{
	[Attribute("1", UIWidgets.CheckBox), RplProp()]
	protected bool m_bEnabled;
	[Attribute("8", UIWidgets.EditBox, "Maximum SUM of mooring impulse magnitudes per mass and second, m/s^2. Safety envelope, not break strength. Clamped to 0.1..20.", params: "0.1 20 0.1"), RplProp()]
	protected float m_fMaxRestraintAcceleration;
	[Attribute("0.75", UIWidgets.EditBox, "Seconds to blend restraint in after initialization or an ownership transition. Rest length is never recaptured. Minimum 0.05 s.", params: "0.05 5 0.05"), RplProp()]
	protected float m_fHandoffBlendTime;
	protected ref array<LLG_MooringComponent> m_Lines = {};
	protected float m_BlendAge;
	protected bool m_bOwnerKnown;
	protected bool m_bLastOwner;
	protected float m_PeakAppliedAcceleration;
	protected ref LLG_MooringSimulationExtension m_SimulationExtension;
	float GetPeakAppliedAcceleration() { return m_PeakAppliedAcceleration; }
	LLG_MooringSimulationExtension GetSimulationExtension() { return m_SimulationExtension; }
	void SetSimulationExtension(LLG_MooringSimulationExtension simulationExtension)
	{
		m_SimulationExtension = simulationExtension;
		if (m_SimulationExtension)
			SetEventMask(GetOwner(), EntityEvent.FRAME);
		else
			ClearEventMask(GetOwner(), EntityEvent.FRAME);
	}

	bool IsEnabled() { return m_bEnabled; }
	void Register(LLG_MooringComponent line)
	{
		if (line && !m_Lines.Contains(line))
			m_Lines.Insert(line);
	}
	void Unregister(LLG_MooringComponent line) { m_Lines.RemoveItem(line); }

	override void OnPostInit(IEntity owner)
	{
		SetEventMask(owner, EntityEvent.SIMULATE | EntityEvent.FIXEDFRAME);
		owner.SetFlags(EntityFlags.ACTIVE);
	}
	override void EOnFixedFrame(IEntity owner, float timeSlice)
	{
		if (m_SimulationExtension)
			m_SimulationExtension.Fixed(timeSlice);
		if (!m_bEnabled || SCR_Global.IsEditMode() || !LLG_PhysicsAuthority.CanSimulate(owner))
			return;
		Physics physics = owner.GetPhysics();
		if (!physics || !physics.IsDynamic() || physics.IsActive())
			return;
		foreach (LLG_MooringComponent line : m_Lines)
		{
			if (line && line.NeedsSimulation())
			{
				physics.SetActive(ActiveState.ACTIVE);
				return;
			}
		}
	}
	private bool RplGiven(ScriptBitReader reader)
	{
		if (m_SimulationExtension)
			m_SimulationExtension.Given(GetOwner());
		m_BlendAge = 0;
		m_bOwnerKnown = false;
		return true;
	}
	override void EOnSimulate(IEntity owner, float timeSlice)
	{
		if (m_SimulationExtension)
			m_SimulationExtension.Begin(owner, timeSlice, m_Lines.Count());
		if (!m_bEnabled || SCR_Global.IsEditMode() || timeSlice <= 0 || !LLG_PhysicsAuthority.CanSimulate(owner))
			return;
		RplComponent rpl = RplComponent.Cast(owner.FindComponent(RplComponent));
		bool localOwner = !rpl || rpl.IsOwner();
		if (!m_bOwnerKnown || localOwner != m_bLastOwner)
		{
			m_BlendAge = 0;
			m_bOwnerKnown = true;
			m_bLastOwner = localOwner;
		}
		m_BlendAge += timeSlice;
		Physics physics = owner.GetPhysics();
		if (!physics || !physics.IsDynamic())
			return;
		float totalLoad;
		foreach (LLG_MooringComponent line : m_Lines)
		{
			if (line)
			{
				line.SimulateMooring(timeSlice, true);
				totalLoad += line.GetAppliedLoad();
			}
		}
		// Scale every line equally when saturated: registration order must not
		// choose a different winning anchor on the predicting client.
		float scale = 1;
		float forceBudget = physics.GetMass() * Math.Clamp(m_fMaxRestraintAcceleration, 0.1, 20);
		if (totalLoad > forceBudget)
			scale = forceBudget / totalLoad;
		scale *= Math.Clamp(m_BlendAge / Math.Max(0.05, m_fHandoffBlendTime), 0, 1);
		if (m_SimulationExtension)
			m_SimulationExtension.Budget(owner, m_BlendAge, totalLoad, scale, physics.GetMass());
		if (physics.GetMass() > 0)
			m_PeakAppliedAcceleration = Math.Max(m_PeakAppliedAcceleration, totalLoad * scale / physics.GetMass());
		foreach (LLG_MooringComponent line : m_Lines)
		{
			if (line)
				line.ApplyPreparedImpulse(timeSlice, scale);
		}
	}
	override void EOnFrame(IEntity owner, float timeSlice)
	{
		if (m_SimulationExtension)
			m_SimulationExtension.Frame(owner, timeSlice, m_Lines.Count(), m_BlendAge);
	}
	override void OnDelete(IEntity owner)
	{
		m_Lines.Clear();
		m_SimulationExtension = null;
		super.OnDelete(owner);
	}
}

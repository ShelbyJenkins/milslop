[ComponentEditorProps(category: "GameScripted/Nobody's Sea", description: "Current for one referenced native river. World discovery uses the largest per-step budgets and shortest census interval across sources.")]
class NS_RiverCurrentComponentClass : NS_CurrentComponentClass {}

class NS_RiverCurrentComponent : NS_CurrentComponent
{
	protected static ref array<NS_RiverCurrentComponent> s_Controllers = {};

	[Attribute("", UIWidgets.EditBox, "Unique world entity name of the native RiverEntity to affect. Empty or invalid references apply no current.", category: "River current")]
	protected string m_sRiverEntityName;

	[Attribute("0", UIWidgets.CheckBox, "Reverse the authored current to run against the river spline's point order. Elevation does not choose direction.", category: "River current")]
	protected bool m_bReverseFlow;

	[Attribute("0.6", UIWidgets.EditBox, "Authored target speed in metres per second. With Scale With Elevation, the speed where the river falls at its average rate. Independent of width, depth, wind, and ocean current.", category: "River current")]
	protected float m_fRiverSpeed;

	[Attribute("0", UIWidgets.CheckBox, "Vary speed along the river with its fall: each spline span runs at River Speed times the square root of its fall over the river's average fall, held between the minimum and maximum. A river whose ends are at the same height stops the game at load.", category: "River current")]
	protected bool m_bScaleWithElevation;

	[Attribute("0", UIWidgets.EditBox, "Lowest speed with Scale With Elevation, metres per second. Spans that are level or rise against the river's fall run at this speed.", category: "River current")]
	protected float m_fMinimumRiverSpeed;

	[Attribute("3", UIWidgets.EditBox, "Highest speed with Scale With Elevation, metres per second.", category: "River current")]
	protected float m_fMaximumRiverSpeed;

	[RplProp()]
	protected float m_fEffectiveRiverSpeed = -1;
	[RplProp()]
	protected bool m_bEffectiveReverseFlow;
	[RplProp()]
	protected bool m_bEffectiveEnabled;
	protected ref NS_RiverCurrentField m_RiverField;
	protected RiverEntity m_ReferencedRiver;
	protected bool m_bGeometryStarted;

	float GetRiverSpeed() { return m_fEffectiveRiverSpeed; }
	bool IsFlowReversed() { return m_bEffectiveReverseFlow; }
	bool IsRiverEnabled() { return m_bEffectiveEnabled; }
	RiverEntity GetReferencedRiver() { return m_ReferencedRiver; }
	int GetRiverCount()
	{
		if (!m_RiverField)
			return 0;
		return m_RiverField.RiverCount();
	}

	bool IsRiverGeometryReady() { return m_RiverField && m_RiverField.IsReady(); }

	override void OnPostInit(IEntity owner)
	{
		s_Controllers.Insert(this);
		super.OnPostInit(owner);
	}

	override void OnDelete(IEntity owner)
	{
		s_Controllers.RemoveItem(this);
		super.OnDelete(owner);
	}

	// Disabled defaults still need geometry and replication so a match can enable them.
	override protected bool ShouldInitialize() { return true; }

	static NS_RiverCurrentComponent FindByRiverName(BaseWorld world, string riverName, out string reason)
	{
		reason = "";
		NS_RiverCurrentComponent selected;
		foreach (NS_RiverCurrentComponent controller : s_Controllers)
		{
			if (!controller || controller.GetOwner().GetWorld() != world || controller.m_sRiverEntityName != riverName)
				continue;
			if (selected)
			{
				reason = "multiple river current controllers for " + riverName;
				return null;
			}
			selected = controller;
		}
		if (riverName.IsEmpty() || !selected || !RiverEntity.Cast(world.FindEntityByName(riverName))
			|| !selected.GetOwner().FindComponent(RplComponent))
		{
			reason = "river needs a named RiverEntity and one replicated current controller: " + riverName;
			return null;
		}
		return selected;
	}

	bool SetRiverCurrent(bool enabled, float speed, bool reverse)
	{
		if (Replication.IsClient() || !(speed >= 0))
			return false;
		m_bEffectiveEnabled = enabled;
		m_fEffectiveRiverSpeed = speed;
		m_bEffectiveReverseFlow = reverse;
		Replication.BumpMe();
		return true;
	}

	void RestoreRiverCurrent()
	{
		SetRiverCurrent(m_bEnabled, m_fRiverSpeed, m_bReverseFlow);
	}

	bool SetRiverSpeed(float speed)
	{
		if (Replication.IsClient())
			return false;
		m_fEffectiveRiverSpeed = Math.Max(speed, 0);
		Replication.BumpMe();
		return true;
	}

	bool SetReverseFlow(bool reverse)
	{
		if (Replication.IsClient())
			return false;
		m_bEffectiveReverseFlow = reverse;
		Replication.BumpMe();
		return true;
	}

	override protected string InvalidAttributes()
	{
		string invalid = Require(super.InvalidAttributes(), m_fRiverSpeed >= 0, "River Speed >= 0");
		invalid = Require(invalid, m_fMinimumRiverSpeed >= 0, "Minimum River Speed >= 0");
		invalid = Require(invalid, m_fMaximumRiverSpeed >= 0, "Maximum River Speed >= 0");
		return Require(invalid, !m_bScaleWithElevation || m_fMinimumRiverSpeed <= m_fMaximumRiverSpeed, "Minimum River Speed <= Maximum River Speed");
	}

	override protected bool InitializeCurrentSource(IEntity owner)
	{
		m_RiverField = new NS_RiverCurrentField();
		if (m_fEffectiveRiverSpeed < 0)
		{
			m_fEffectiveRiverSpeed = m_fRiverSpeed;
			m_bEffectiveReverseFlow = m_bReverseFlow;
			m_bEffectiveEnabled = m_bEnabled;
		}
		if (m_sRiverEntityName.IsEmpty())
		{
			Print("NS_RIVER has no River Entity Name; this prefab applies no current", LogLevel.WARNING);
			return false;
		}
		return true;
	}

	override protected void PrepareCurrentSource()
	{
		if (m_bGeometryStarted)
			return;
		m_bGeometryStarted = true;
		m_ReferencedRiver = RiverEntity.Cast(GetOwner().GetWorld().FindEntityByName(m_sRiverEntityName));
		foreach (NS_CurrentComponent source : m_World.Sources)
		{
			NS_RiverCurrentComponent other = NS_RiverCurrentComponent.Cast(source);
			if (other && other != this && other.m_ReferencedRiver && other.m_ReferencedRiver == m_ReferencedRiver)
			{
				Print("NS_RIVER duplicate reference disabled: " + m_sRiverEntityName, LogLevel.WARNING);
				m_ReferencedRiver = null;
				break;
			}
		}
		m_RiverField.Build(m_ReferencedRiver);
		if (!m_ReferencedRiver)
			Print("NS_RIVER unresolved RiverEntity reference: " + m_sRiverEntityName, LogLevel.WARNING);
		else if (m_RiverField.RiverCount() == 0)
			Print("NS_RIVER cannot read the course of river '" + m_sRiverEntityName + "'; this controller applies no current", LogLevel.WARNING);
		else if (m_bScaleWithElevation && m_RiverField.IsLevel())
		{
			Print(string.Format("NS_RIVER Scale With Elevation needs a river that falls, but both ends of '%1' are at the same height", m_sRiverEntityName), LogLevel.FATAL);
			m_ReferencedRiver = null;
			GetGame().RequestClose();
		}
	}

	override protected vector GetSchedulingCurrent()
	{
		if (!m_bEffectiveEnabled || !m_ReferencedRiver || m_ReferencedRiver.IsDeleted() || !IsRiverGeometryReady() || m_RiverField.RiverCount() == 0)
			return vector.Zero;
		// This magnitude, at the river's fastest span, only switches the
		// current on and off. Every impulse uses the sampled local river
		// direction and speed, never this reference axis.
		return Vector(LocalRiverSpeed(SpeedScale(m_RiverField.MaximumSlopeRatio())), 0, 0);
	}

	// Channel speed follows the square root of slope.
	protected float SpeedScale(float slopeRatio)
	{
		if (!m_bScaleWithElevation)
			return 1;
		return Math.Sqrt(Math.Max(slopeRatio, 0));
	}

	// River Speed 0 still switches the current off, whatever the minimum.
	protected float LocalRiverSpeed(float speedScale)
	{
		if (!m_bScaleWithElevation || m_fEffectiveRiverSpeed < 0.001)
			return m_fEffectiveRiverSpeed;
		return Math.Clamp(m_fEffectiveRiverSpeed * speedScale, m_fMinimumRiverSpeed, m_fMaximumRiverSpeed);
	}

	override float WaterCheckDistanceSq(bool swimmer) { return 1; }
	override float WaterCheckInterval(bool swimmer) { return 0.5; }
	override string GetSourceKey() { return m_sRiverEntityName; }
	// A river's calm surface is read at each half-second water check.
	override bool SamplesOceanDepth() { return false; }

	override bool SampleDirection(vector surface, EWaterSurfaceType surfaceType, out vector direction, out float speedScale)
	{
		speedScale = 1;
		if (surfaceType != EWaterSurfaceType.WST_RIVER || !m_ReferencedRiver || m_ReferencedRiver.IsDeleted() || !IsRiverGeometryReady())
			return false;
		float slopeRatio;
		if (!m_RiverField.GetFlow(surface, direction, slopeRatio))
			return false;
		speedScale = SpeedScale(slopeRatio);
		return true;
	}

	override vector GetFlowVelocity(vector sampledDirection, float speedScale)
	{
		if (!m_bEffectiveEnabled)
			return vector.Zero;
		if (m_bEffectiveReverseFlow)
			sampledDirection = -sampledDirection;
		return sampledDirection * LocalRiverSpeed(speedScale);
	}

	bool SampleRiverVelocity(vector position, out vector velocity)
	{
		if (!m_World)
			return false;
		float speedScale;
		float surfaceY;
		if (m_World.QuerySource(position, velocity, speedScale, surfaceY) != this)
			return false;
		velocity = GetFlowVelocity(velocity, speedScale);
		return true;
	}
}

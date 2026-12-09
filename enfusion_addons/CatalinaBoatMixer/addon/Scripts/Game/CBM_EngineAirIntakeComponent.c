[ComponentEditorProps(category: "GameScripted/Catalina Boat Mixer", description: "Engine air opening on the boat. Move Offset with the Workbench gizmo. Any dry opening supplies air.")]
class CBM_EngineAirIntakePointComponentClass : CBM_RegionEditorComponentClass {}

class CBM_EngineAirIntakePointComponent : CBM_RegionEditorComponent
{
	[Attribute("1", UIWidgets.CheckBox, "Include this intake when the boat starts.")]
	protected bool m_bEnabled;

	[Attribute("0 0 0", UIWidgets.Coords, "Air opening in boat-local metres. Select Offset to preview this intake.", params: "inf inf 0 purpose=coords space=custom")]
	protected vector m_vOffset;

	bool IsIntakeEnabled() { return m_bEnabled; }
	vector GetOffset() { return m_vOffset; }

#ifdef WORKBENCH
	override protected void DrawEditorPreview(IEntity owner)
	{
		int color = Color.FromRGBA(80, 235, 210, 255).PackToInt();
		if (!m_bEnabled)
			color = Color.FromRGBA(140, 140, 140, 255).PackToInt();
		vector transform[4];
		owner.GetWorldTransform(transform);
		transform[3] = owner.CoordToParent(m_vOffset);
		Shape marker = Shape.Create(ShapeType.BBOX, color, ShapeFlags.VISIBLE | ShapeFlags.WIREFRAME | ShapeFlags.NOZBUFFER | ShapeFlags.ONCE, "-0.4 -0.4 -0.4", "0.4 0.4 0.4");
		marker.SetMatrix(transform);
	}
#endif
}

[ComponentEditorProps(category: "GameScripted/Catalina Boat Mixer", description: "Native engine drowning from intake point components on the boat. All intakes must be submerged to drown the engine. Any dry intake releases this source after its grace period; engine-room flooding must also clear before restarting. Do not also author native AirIntakes on this boat.")]
class CBM_EngineAirIntakeComponentClass : ScriptComponentClass {}

//! Authority samples water independently of mechanical damage and room flooding.
//! All peers apply the combined replicated sources to native engine drowning, including HUD observers.
class CBM_EngineAirIntakeComponent : ScriptComponent
{
	static const float WATER_SAMPLE_SECONDS = 0.2;
	static const float WATER_PROBE_DEPTH = 20;

	[Attribute("2", UIWidgets.EditBox, "Continuous seconds with every intake underwater before setting native engine drowning. Brief waves reset this timer when any intake is dry.", params: "0 inf", category: "Air intake")]
	protected float m_fSubmergedGrace;
	[Attribute("2", UIWidgets.EditBox, "Continuous seconds with at least one dry intake before releasing air starvation. Native drowning clears only when engine-room flooding has also cleared. This does not repair damage, drain compartments or automatically start the engine.", params: "0 inf", category: "Air intake")]
	protected float m_fDryGrace;

	//! Replicate resolved boat-local points so world-instance intake edits reach runtime proxies.
	[RplProp(onRplName: "OnAirStateChanged")]
	protected ref array<vector> m_aIntakePoints = {};
	[RplProp(onRplName: "OnAirStateChanged")]
	protected int m_iResolvedIntakeCount;
	[RplProp(onRplName: "OnAirStateChanged")]
	protected bool m_bConfigurationReady;
	[RplProp(onRplName: "OnAirStateChanged")]
	protected bool m_bAirStarved;

	protected RplComponent m_Rpl;
	protected VehicleControllerComponent m_Controller;
	protected bool m_bComponentsReady;
	protected bool m_bReady;
	protected float m_fSampleTime;
	protected float m_fSubmergedTime;
	protected float m_fDryTime;
	//! A flat-patch reading puts the surface at sea level over an intake down in a trough; a
	//! sample with such a reading and no intake clear decides nothing and both timers hold.
	protected ref CBM_OceanReadingGuard m_Guard = new CBM_OceanReadingGuard();

	bool IsReady() { return m_bReady; }
	bool IsAirStarved() { return m_bReady && m_bAirStarved; }
	int GetIntakeCount() { return m_aIntakePoints.Count(); }
	//! The point is in the owning boat's local space, including authored offsets.
	vector GetIntakePoint(int index)
	{
		if (index < 0 || index >= m_aIntakePoints.Count())
			return vector.Zero;
		return m_aIntakePoints[index];
	}

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		if (SCR_Global.IsEditMode())
			return;
		SetEventMask(owner, EntityEvent.INIT | EntityEvent.FIXEDFRAME | EntityEvent.SIMULATE);
		owner.SetFlags(EntityFlags.ACTIVE);
	}

	override void EOnInit(IEntity owner)
	{
		GetGame().GetCallqueue().CallLater(InitializeIntakes, 0, false);
	}

	protected void InitializeIntakes()
	{
		IEntity owner = GetOwner();
		if (!owner)
			return;
		m_Rpl = RplComponent.Cast(owner.FindComponent(RplComponent));
		m_Controller = VehicleControllerComponent.Cast(owner.FindComponent(VehicleControllerComponent));
		m_bComponentsReady = true;
		if (CanChangeState())
		{
			m_aIntakePoints.Clear();
			array<Managed> intakes = {};
			owner.FindComponents(CBM_EngineAirIntakePointComponent, intakes);
			foreach (Managed component : intakes)
			{
				CBM_EngineAirIntakePointComponent intake = CBM_EngineAirIntakePointComponent.Cast(component);
				if (intake.IsIntakeEnabled())
					m_aIntakePoints.Insert(intake.GetOffset());
			}
			m_iResolvedIntakeCount = m_aIntakePoints.Count();
			m_bConfigurationReady = true;
			Replication.BumpMe();
		}
		TryFinishInitialization();
		UpdateEngineDrowning();
	}

	protected void TryFinishInitialization()
	{
		if (!m_bComponentsReady || !m_bConfigurationReady || m_iResolvedIntakeCount != m_aIntakePoints.Count())
			return;
		m_bReady = true;
	}

	protected bool CanChangeState()
	{
		return !Replication.IsClient() && (!m_Rpl || !m_Rpl.IsProxy());
	}

	//! Use the same native water query and wave-aware ocean fallback as compartment overtopping.
	//! \return 1 with the point under the water, 0 clear of it, -1 on a flat-patch reading
	protected int PointSubmersion(vector point)
	{
		BaseWorld world = GetOwner().GetWorld();
		vector probe = Vector(point[0], Math.Min(world.GetOceanBaseHeight(), point[1]) - WATER_PROBE_DEPTH, point[2]);
		vector surface;
		EWaterSurfaceType surfaceType;
		vector waterTransform[4];
		vector extents;
		float height;
		if (ChimeraWorldUtils.TryGetWaterSurface(world, probe, surface, surfaceType, waterTransform, extents))
			height = surface[1];
		else if (world.IsOcean())
			height = world.GetOceanHeight(point[0], point[2]);
		else
			return 0;

		if (m_Guard.Suspect(world, height))
			return -1;
		if (height >= point[1])
			return 1;
		return 0;
	}

	override void EOnFixedFrame(IEntity owner, float timeSlice)
	{
		UpdateEngineDrowning();
		if (!m_bReady || !CanChangeState() || GetIntakeCount() == 0 || timeSlice <= 0)
			return;
		m_fSampleTime += timeSlice;
		if (m_fSampleTime < WATER_SAMPLE_SECONDS)
			return;
		float elapsed = m_fSampleTime;
		m_fSampleTime = 0;
		// Any intake clear of the water supplies air whatever the others read; with none clear and
		// one unreadable the sample is dropped and both timers hold, so the time under the water
		// on either side of a patch adds up, as it does when the patch spikes in a real burial.
		bool allSubmerged = true;
		bool unreadable;
		foreach (vector point : m_aIntakePoints)
		{
			int submersion = PointSubmersion(owner.CoordToParent(point));
			if (submersion == 0)
			{
				allSubmerged = false;
				break;
			}
			if (submersion < 0)
				unreadable = true;
		}

		if (allSubmerged && unreadable)
		{
			UpdateEngineDrowning();
			return;
		}

		bool starved = m_bAirStarved;
		if (allSubmerged)
		{
			m_fDryTime = 0;
			m_fSubmergedTime += elapsed;
			if (m_fSubmergedTime >= Math.Max(0, m_fSubmergedGrace))
				starved = true;
		}
		else
		{
			m_fSubmergedTime = 0;
			m_fDryTime += elapsed;
			if (m_fDryTime >= Math.Max(0, m_fDryGrace))
				starved = false;
		}
		if (starved != m_bAirStarved)
		{
			m_bAirStarved = starved;
			Replication.BumpMe();
		}
		UpdateEngineDrowning();
	}

	void UpdateEngineDrowning()
	{
		if (m_bReady && m_Controller)
			m_Controller.CBM_UpdateEngineDrowning();
	}

	protected void OnAirStateChanged()
	{
		TryFinishInitialization();
		UpdateEngineDrowning();
	}

	override void EOnSimulate(IEntity owner, float timeSlice)
	{
		UpdateEngineDrowning();
	}

	override void OnDelete(IEntity owner)
	{
		if (GetGame())
			GetGame().GetCallqueue().Remove(InitializeIntakes);
		super.OnDelete(owner);
	}
}

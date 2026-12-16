[BaseContainerProps()]
class CBM_ReserveStation
{
	[Attribute("0 0 0", UIWidgets.EditBox, "Model-space point where the calm waterline crosses the hull's centre line at this station: x 0, the calm waterline's height, the station's z.")]
	vector m_vWaterline;

	[Attribute("0", UIWidgets.EditBox, "Length of hull this station stands for, m: half way to each neighbouring station, or to the end of the hull.", params: "0 1000 0.001", precision: 3)]
	float m_fLength;

	[Attribute("0", UIWidgets.EditBox, "Height above the calm waterline at which the hull begins here, m: 0 for a station whose section is in the water, more for one under an overhanging bow.", params: "0 100 0.001", precision: 3)]
	float m_fRise;

	[Attribute("0", UIWidgets.EditBox, "Width of the section where the hull begins, m: at the calm waterline, or at the rise.", params: "0 1000 0.001", precision: 3)]
	float m_fBeam;

	[Attribute("0", UIWidgets.EditBox, "How much wider the section grows per metre of height, m/m: its flare.", params: "-100 100 0.001", precision: 3)]
	float m_fFlare;

	[Attribute("0", UIWidgets.EditBox, "Height of the hull's side above the calm waterline here, m. Above it the sea comes aboard and the section adds no more volume.", params: "0 100 0.001", precision: 3)]
	float m_fFreeboard;

	//------------------------------------------------------------------------------------------------
	//! The volume this station adds with the water the given height above its calm waterline, m3:
	//! the section's area from where the hull begins up to the water, and no higher than the hull's
	//! side, over the station's length.
	//! \param immersion height of the water above the station's calm waterline, m
	float AddedVolume(float immersion)
	{
		float height = Math.Clamp(immersion, m_fRise, m_fFreeboard) - m_fRise;
		return (m_fBeam * height + 0.5 * m_fFlare * height * height) * m_fLength;
	}
}

[ComponentEditorProps(category: "GameScripted/Catalina Boat Mixer", description: "The hull's reserve buoyancy above its calm waterline: the lift the native lift points leave out as a bow or a stern buries in a wave. Also measures the native lift and drag against the moving water.")]
class CBM_ReserveBuoyancyComponentClass : ScriptComponentClass
{
}

//! Capped reserve lift follows immersed hull volume and velocity relative to sampled water.
//! Flooding removes the intact share. Optional water-motion correction also works without stations.
class CBM_ReserveBuoyancyComponent : ScriptComponent
{
	[Attribute("", UIWidgets.Object, "Stations along the hull above its calm waterline. Every boat prefab authors its own and the shared boat prefab none, since a list of objects adds up across prefabs rather than being replaced.")]
	protected ref array<ref CBM_ReserveStation> m_aStations;

	[Attribute("0", UIWidgets.EditBox, "Volume the hull displaces afloat at its calm waterline, m3, below the stations' waterline points. A station lifts by the boat's weight times its added volume over this, the hull's own reserve whatever the rigid body's mass. 0 turns the lift off.", params: "0 1000000 0.001", precision: 3)]
	protected float m_fDisplacement;

	[Attribute("0", UIWidgets.EditBox, "Optional scripted lift. 0 uses native buoyancy alone; 1 adds the hull stations' reserve. Enable only after native-only trials establish a need.", params: "0 10 0.01"), RplProp()]
	protected float m_fGain;

	[Attribute("0.5", UIWidgets.EditBox, "Vertical damping, s/m. Scales an immersed station's lift by its speed relative to the water: more lift the faster the hull enters, less the faster it rises out, down to none. Water never pulls the hull down. The lift is limited by the station cap.", params: "0 10 0.01")]
	protected float m_fDamping;

	[Attribute("0.5", UIWidgets.Slider, "Maximum lift from one station, as a share of the boat's weight.", params: "0 2 0.01")]
	protected float m_fStationCap;

	[Attribute("0", UIWidgets.Slider, "Optional scripted correction for the water's rise and fall. 0 uses the native component alone; 1 measures its damping against moving water. A destroyed or fully flooded boat gets none. Enable only after native-only trials establish a need.", params: "0 1 0.01")]
	protected float m_fWaterMotion;

	[Attribute("1", UIWidgets.CheckBox, "Read the water the native buoyancy lifts on over the whole waterplane: a plane fitted to the water on a grid across the box its six lift points span, as a hull's length and beam average out waves shorter than it. The native lift at each point is given back on the plane's water, so chop shorter than the hull averages out along it: a long hull rides the swell, not the chop. A flat-patch fault in the engine's ocean query, under one point or the whole hull, no longer lifts or drops it. Off reads the water at the six points alone, as the native component does. Needs Water Motion above 0.")]
	protected bool m_bWaterPlane;

	protected ref CBM_WaterMotion m_WaterMotion;

	//! Change of the water height at a station between two steps, m, above which the boat has been
	//! moved rather than carried there, so the station's damping waits a step.
	static const float WATER_JUMP = 5;
	//! Water height of a station that has none sampled yet.
	static const float NO_WATER = -float.MAX;

	protected CBM_FloodingComponent m_Flooding;
	protected SCR_DamageManagerComponent m_DamageManager;
	//! Water height last sampled over each station, for the water's rise under it.
	protected ref array<float> m_aLastWater;
	//! Leaves out the engine's flat-patch readings, which would lift every station as if 7 m under.
	protected ref CBM_OceanReadingGuard m_Guard = new CBM_OceanReadingGuard();
	//! Net vertical force in the last physics step as a share of weight.
	protected float m_fLiftShare;

	float GetLiftShare() { return m_fLiftShare; }

	//! The native lift and drag's give-back against the moving water, null with Water Motion at 0.
	CBM_WaterMotion GetWaterMotion() { return m_WaterMotion; }

	//------------------------------------------------------------------------------------------------
	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		if (SCR_Global.IsEditMode())
			return;
		if (m_fWaterMotion <= 0 && (m_fGain <= 0 || m_fDisplacement <= 0))
			return;

		m_Flooding = CBM_FloodingComponent.Cast(owner.FindComponent(CBM_FloodingComponent));
		m_DamageManager = SCR_DamageManagerComponent.Cast(owner.FindComponent(SCR_DamageManagerComponent));
		if (m_fWaterMotion > 0)
		{
			m_WaterMotion = new CBM_WaterMotion();
			string problem = m_WaterMotion.Read(owner, m_bWaterPlane);
			if (!problem.IsEmpty())
			{
				Print(string.Format("CBM_ReserveBuoyancyComponent: %1 %2; its water motion cannot follow the native buoyancy. Fix the buoyancy component or set Water Motion to 0.", owner.GetName(), problem), LogLevel.ERROR);
				m_WaterMotion = null;
			}
		}

		if (m_fDisplacement > 0 && (!m_aStations || m_aStations.IsEmpty()))
			Print(string.Format("CBM_ReserveBuoyancyComponent: %1 has a displacement and no stations, so it lifts nothing", owner.GetName()), LogLevel.WARNING);
	}

	//------------------------------------------------------------------------------------------------
	//! Height of the water over a world point: the water surface there, lake, river or sea, or the
	//! ocean's height where no surface is found.
	//! \return false where the world has no water there
	protected bool WaterHeight(BaseWorld world, vector point, out float height)
	{
		vector surface;
		EWaterSurfaceType surfaceType;
		vector surfaceTransform[4];
		vector surfaceExtents;
		if (ChimeraWorldUtils.TryGetWaterSurface(world, point, surface, surfaceType, surfaceTransform, surfaceExtents))
		{
			height = surface[1];
			return true;
		}

		if (world.IsOcean())
		{
			height = world.GetOceanHeight(point[0], point[2]);
			return true;
		}

		return false;
	}

	//------------------------------------------------------------------------------------------------
	void ContributeMotion(CBM_VesselStep step)
	{
		m_fLiftShare = 0;
		if (m_fWaterMotion <= 0 && (m_fGain <= 0 || m_fDisplacement <= 0))
			return;
		if (m_DamageManager && m_DamageManager.IsDestroyed())
			return;

		IEntity owner = GetOwner();
		float timeSlice = step.Seconds;
		float gravity = -step.Gravity[1];
		float intact = 1;
		if (m_Flooding && m_Flooding.IsReady())
			intact = Math.Clamp(1 - m_Flooding.GetTotalFlooding(), 0, 1);

		if (m_WaterMotion) m_WaterMotion.Apply(owner, step, m_fWaterMotion * intact);

		if (m_fDisplacement <= 0 || m_fGain <= 0 || !m_aStations || m_aStations.IsEmpty())
			return;

		if (!m_aLastWater || m_aLastWater.Count() != m_aStations.Count())
		{
			m_aLastWater = {};
			for (int index = 0; index < m_aStations.Count(); index++)
				m_aLastWater.Insert(NO_WATER);
		}

		BaseWorld world = owner.GetWorld();
		float weight = gravity * step.Mass;
		float liftShare;
		foreach (int index, CBM_ReserveStation station : m_aStations)
		{
			vector offset = station.m_vWaterline - step.Center;
			vector point = step.Pose[3] + step.Pose[0] * offset[0] + step.Pose[1] * offset[1] + step.Pose[2] * offset[2];
			float water;
			if (!WaterHeight(world, point, water) || m_Guard.Suspect(world, water))
			{
				m_aLastWater[index] = NO_WATER;
				continue;
			}

			float last = m_aLastWater[index];
			m_aLastWater[index] = water;
			float share = m_fGain * station.AddedVolume(water - point[1]) / m_fDisplacement;
			if (share <= 0)
				continue;

			if (m_fDamping > 0 && last != NO_WATER && Math.AbsFloat(water - last) < WATER_JUMP)
			{
				// The station's speed out of the water: negative as the hull enters, when the water
				// resists being pushed aside and the lift grows; positive as it rises out, when the
				// water left behind does not follow and the lift falls, to nothing at 1/damping m/s.
				float rising = step.VelocityAt(point)[1] - (water - last) / timeSlice;
				share *= Math.Max(0, 1 - m_fDamping * rising);
			}

			share = Math.Min(share * intact, m_fStationCap);

			step.AddImpulseAt(point, Vector(0, share * weight * timeSlice, 0));
			liftShare += share;
		}

		m_fLiftShare = liftShare;
	}
}

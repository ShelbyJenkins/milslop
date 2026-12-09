[ComponentEditorProps(category: "GameScripted/Catalina Boat Mixer", description: "Directional hull mist, subtle waves and a persistent foam mat.")]
class CBM_HullWaterEffectsComponentClass : ScriptGameComponentClass
{
}

//! A point on the outside of the hull on the waterline, and the way out from the hull there.
//! measure_hull.py measures both from the hull collider.
[BaseContainerProps()]
class CBM_BowPoint
{
	[Attribute("0 0 0", UIWidgets.EditBox, "Model-space point on the outside of the hull, on the waterline.")]
	vector m_vOffset;

	[Attribute("0 1 0", UIWidgets.EditBox, "Model-space direction out from the hull at the point. Its level part sets which way the mist and the waves stand off the hull, the side the mist throws to, and the waves' outward frame; one pointing inward or straight up is replaced by the point's side. The mist's own direction comes from Mist Spray Angle and Mist Spray Elevation.")]
	vector m_vSprayDirection;
}

//! The lowest interior position of one portion of the boat along its length; the foam mat is
//! released below it.
[BaseContainerProps()]
class CBM_InteriorPoint
{
	[Attribute("0 0 0", UIWidgets.Coords, "Model-space point at the lowest interior position of this portion of the boat, such as one end of a cabin floor. Selecting the boat shows every point; editing this one shows a move gizmo.", params: "inf inf 0 purpose=coords space=entity")]
	vector m_vPoint;
}

//! Shared hull effects. Emitters follow the hull, but emitted water stays in world space.
//! The Hull effects category sets the mist and the waves' shared switch, start speed and points,
//! then the mist, the waves and the foam mat, each switch followed by its file and its own dials;
//! the Hull category holds the hull's measured waterline and the boat's full speed.
//! The Thrust effect category sets and tunes every thruster's prop effects once, outboard or pod:
//! the shared Birth Weight, then the V and the swirl, each switch followed by its file and its own
//! dials. Each motor's opt-in CBM_PropWashComponent plays them and keeps only its prop's measurements.
class CBM_HullWaterEffectsComponent : ScriptGameComponent
{
	[Attribute("0 0 0", UIWidgets.EditBox, "Model-space point at the stern on the centre line, on the waterline, where the foam mat starts while going ahead and the thrust effect's V rides. measure_hull.py measures it.", category: "Hull")]
	protected vector m_vSternPoint;

	[Attribute("0", UIWidgets.EditBox, "Width of the hull at the waterline, in metres. measure_hull.py measures it. Nothing plays while it is 0.", category: "Hull")]
	protected float m_fWaterlineBeam;

	[Attribute("0", UIWidgets.EditBox, "Waterline length in metres; 0 derives it from the bow and stern points.", category: "Hull")]
	protected float m_fWaterlineLength;

	[Attribute("80", UIWidgets.Slider, "The boat's full speed in either direction, in km/h. The mist launches at its file's full Velocity, VelocityRND, Size and SizeRND from this speed up, and at none at Start Speed.", params: "1 300 1", category: "Hull")]
	protected float m_fFullSpeed;

	[Attribute("1", UIWidgets.CheckBox, "Play the mist and the waves: the switch for both, independent of the foam mat.", category: "Hull effects")]
	protected bool m_bEffectsEnabled;

	[Attribute("2", UIWidgets.Slider, "Speed in either direction below which the mist and the waves stop, in km/h. The foam mat has its own Foam Start Speed.", params: "0 300 1", category: "Hull effects")]
	protected float m_fStartSpeed;

	[Attribute("", UIWidgets.Object, "Points on the outside of the hull at the bow, on the waterline, one each side, and the way the mist throws from each. The mist plays here while going ahead, the waves both ways. measure_hull.py measures them.", category: "Hull effects")]
	protected ref array<ref CBM_BowPoint> m_aBowPoints;

	[Attribute("", UIWidgets.Object, "Points on the outside of the hull at the stern, on the waterline, one each side, and the way the mist throws from each. The mist plays here while going astern, the waves both ways. Empty traces the boat's own collider near the stern corners; set these for a tapered transom.", category: "Hull effects")]
	protected ref array<ref CBM_BowPoint> m_aSternPoints;

	[Attribute("1", UIWidgets.CheckBox, "Play the mist: Bow Spray at the leading pair of points, the bow points while going ahead and the stern points while going astern.", category: "Hull effects")]
	protected bool m_bMistEnabled;

	[Attribute("{ADE1A1DE00000060}Particles/Boats/CBM_BowSpray.ptc", UIWidgets.ResourcePickerThumbnail, "The mist's file, played at each leading point with its frame's up turned by Mist Spray Angle and Mist Spray Elevation; each emitter throws along its up axis and the file's Angles add on top. The file plays as authored, but for every emitter's Velocity and VelocityRND and its Size and SizeRND, which come in with speed along Mist Velocity Weight's and Mist Size Weight's curves; its births stop while the point is out of the water or the source is inside the hull. VelAffect passes on the source's travel but never its rise.", "ptc", category: "Hull effects")]
	protected ResourceName m_sBowSpray;

	[Attribute("2", UIWidgets.Slider, "How the mist's Velocity and VelocityRND come in with speed: every emitter launches at 1 - (1 - s)^weight of the file's, s how far the speed has come from Start Speed to the hull's Full Speed, 0 to 1. 1 is linear; above it low speed launches faster than its share, below it slower. At 2 a quarter of the way launches at 44% and halfway at 75%; at 0.5, at 13% and 29%.", params: "0.1 8 0.05", category: "Hull effects")]
	protected float m_fMistVelocityWeight;

	[Attribute("2", UIWidgets.Slider, "How the mist's Size and SizeRND come in with speed: every emitter's particles are born at 1 - (1 - s)^weight of the file's size, s how far the speed has come from Start Speed to the hull's Full Speed, 0 to 1. 1 is linear; above it low speed grows faster than its share, below it slower. At 2 a quarter of the way is born at 44% and halfway at 75%; at 0.5, at 13% and 29%.", params: "0.1 8 0.05", category: "Hull effects")]
	protected float m_fMistSizeWeight;

	[Attribute("90", UIWidgets.Slider, "Direction the mist throws along the hull's side, in degrees, the same at every point and mirrored each side: 90 straight out from the side; below 90 turns it toward the way the boat travels, 0 straight along the side ahead of the bow going ahead and astern of the stern going astern; above 90 turns it back, 180 straight along the side the other way.", params: "0 180 1", category: "Hull effects")]
	protected float m_fMistSprayAngle;

	[Attribute("45", UIWidgets.Slider, "Angle the mist throws above the water, in degrees: 0 level with it, 90 straight up.", params: "0 90 1", category: "Hull effects")]
	protected float m_fMistSprayElevation;

	[Attribute("0", UIWidgets.Slider, "Height the mist plays above the water, in metres. The bow points' height only decides when it plays.", params: "0 5 0.05", category: "Hull effects")]
	protected float m_fMistHeight;

	[Attribute("0", UIWidgets.CheckBox, "Play the waves: Bow Wave at the bow points and the stern points, in either direction of travel, with Stern Wave instead at the stern points when it is set.", category: "Hull effects")]
	protected bool m_bWakeEnabled;

	[Attribute("", UIWidgets.ResourcePickerThumbnail, "The waves' file. Its frame's up runs level out from the hull and its z straight up, so a flat sprite lies on the water with Angles 0 0 0. The file plays as authored; its births stop while the point is out of the water or the source is inside the hull. VelAffect passes on the source's travel but never its rise.", "ptc", category: "Hull effects")]
	protected ResourceName m_sBowWave;

	[Attribute("", UIWidgets.ResourcePickerThumbnail, "Wave played at the stern points instead of Bow Wave, in either direction of travel. Empty plays Bow Wave there too.", "ptc", category: "Hull effects")]
	protected ResourceName m_sSternWave;

	[Attribute("0", UIWidgets.CheckBox, "Play the foam mat: Foam Trail on the water at the stern while the boat moves through the water, ahead or astern, independent of the mist and waves' switch.", category: "Hull effects")]
	protected bool m_bFoamEnabled;

	[Attribute("{ADE1A1DE00000065}Particles/Boats/CBM_FoamTrail.ptc", UIWidgets.ResourcePickerThumbnail, "The foam mat's file, played at the stern point in either direction of travel, at the height of the lowest water along both sides of the hull's waterline, so a wave passing on leaves none in the air, or lower, below Interior Points. Its frame's up runs astern and its z straight up, so a flat sprite lies on the water with Angles 0 0 0 and spins around the vertical. The file plays as authored. VelAffect passes on the source's travel but never its rise.", "ptc", category: "Hull effects")]
	protected ResourceName m_sFoamTrail;

	[Attribute("0", UIWidgets.Slider, "Speed in either direction below which the foam mat's births stop, in km/h; what it birthed plays out. 0 stops them only below 0.05 m/s.", params: "0 300 1", category: "Hull effects")]
	protected float m_fFoamStartSpeed;

	[Attribute("", UIWidgets.Object, "Optional points at the lowest interior position of each portion of the boat along its length, such as both ends of a cabin floor that lies below the waterline. The foam mat is released below the lowest height any of them reached over Interior Memory, as the boat pitches, rolls and heaves, when that is lower than the water, so it never shows inside. Selecting the boat shows them. Empty releases it at the lowest water along the hull.", category: "Hull effects")]
	protected ref array<ref CBM_InteriorPoint> m_aInteriorPoints;

	[Attribute("60", UIWidgets.Slider, "Seconds the interior points' lowest height is remembered: the foam mat is released below the lowest any of them reached in that time, not only where they are now. 0 uses only where they are now.", params: "0 600 1", category: "Hull effects")]
	protected float m_fInteriorMemory;

	[Attribute("2", UIWidgets.Slider, "How the V's and the swirl's births come in with the spin, the same at every thruster: every emitter's BirthRate and BirthRateRND play at 1 - (1 - s)^weight of the file's, s the spin's share from 0 to 1. 1 is linear; above it low spin births more than its share. At 2 a quarter spin births 44% and half spin 75%.", params: "1 8 0.1", category: "Thrust effect")]
	protected float m_fBirthWeight;

	[Attribute("1", UIWidgets.CheckBox, "Play the V at every thruster while its prop turns under water: the forward V behind it while the prop turns ahead, the reverse V ahead of it while the prop turns astern.", category: "Thrust effect")]
	protected bool m_bThrustEffectEnabled;

	[Attribute("", UIWidgets.ResourcePickerThumbnail, "The V a propeller leaves: a file played twice at every thruster, the boat's CBM_OutboardComponent children with a CBM_PropWashComponent, riding on the hull at the still waterline. Its frame has y up and z forward, turned by Thrust Angle; Angles 90 0 0 launches an emitter backward along the turned line and lays a flat sprite on the water. The forward V plays it while the prop turns ahead under water; the reverse V plays it turned about, running ahead, while the prop turns astern. Each comes in over the helm's propeller spin-up time, every emitter's BirthRate and BirthRateRND rising from 0 to the file's, and goes out over the spin-down time once the prop is ordered to stop or reverse; out of the water it stops at once. What it birthed plays out. BirthRateVel scales each emitter's BirthRate with the boat's speed, so it follows, and BirthRate 0 births nothing. The hull's tilt can turn the line down but never raises it above level, and VelAffect takes the boat's velocity without its rise.", "ptc", category: "Thrust effect")]
	protected ResourceName m_sThrustEffect;

	[Attribute("0 0 0", UIWidgets.EditBox, "Where the forward V sits, in metres, the same at every thruster: x is each of its pair's distance out from the shaft, 0 the propeller's radius, half its CBM_PropWashComponent diameter; y is the height above the still waterline; z is the distance ahead of the thruster, negative behind it.", category: "Thrust effect")]
	protected vector m_vForwardThrustOffset;

	[Attribute("0 0 0", UIWidgets.EditBox, "Where the reverse V sits, in metres, the same at every thruster; x, y and z as for Forward Thrust Offset.", category: "Thrust effect")]
	protected vector m_vReverseThrustOffset;

	[Attribute("90", UIWidgets.Slider, "Direction each of the V's pair emits, in degrees, the same at every thruster: 90 runs both straight along the boat's axis, back from the thruster for the forward V and ahead of it for the reverse V; above 90 turns them toward each other, 180 straight at each other; below 90 turns them away from each other, 0 straight away.", params: "0 180 1", category: "Thrust effect")]
	protected float m_fThrustAngle;

	[Attribute("0", UIWidgets.Slider, "Percent of its file's births the V starts at, the same at every thruster: births rise from this at the first spin to the file's at full spin along Birth Weight's curve, floor + (1 - floor) x curve. 0 starts from none.", params: "0 100 1", category: "Thrust effect")]
	protected float m_fThrustBirthFloor;

	[Attribute("2", UIWidgets.Slider, "How the V's particle size comes in with the spin, the same at every thruster: every emitter's Size and SizeRND play at 1 - (1 - s)^weight of the file's, s the spin's share from 0 to 1, so at rest none. 1 is linear; above it low spin grows faster than its share, below it slower. At 2 a quarter spin is born at 44% and half spin at 75%; at 0.5, at 13% and 29%. The swirl's size stays the file's.", params: "0.1 8 0.05", category: "Thrust effect")]
	protected float m_fThrustSizeWeight;

	[Attribute("0", UIWidgets.CheckBox, "Play the swirl at every thruster: Swirl Effect at each of Swirl Blades points round the shaft at the blade tips, turning about it while the prop turns under water.", category: "Thrust effect")]
	protected bool m_bSwirlEnabled;

	[Attribute("{ADE1A1DE0000006C}Particles/Boats/CBM_PropSwirl.ptc", UIWidgets.ResourcePickerThumbnail, "The swirl's file, played at each point round the shaft, which turns about once for each diameter the prop's jet advances, so world-space emitters leave a corkscrew. A point's frame has x up the shaft against the wash and y out along its blade, so an emitter launches out from the shaft and Offset x moves it along the shaft. Every emitter's BirthRate and BirthRateRND are births a second at full spin, scaled down with the spin; out of the water it stops at once. VelAffect takes the boat's velocity, not the point's turn. The hull's tilt can turn the shaft's frame down but never raises the jet above its rise on level water.", "ptc", category: "Thrust effect")]
	protected ResourceName m_sSwirlEffect;

	[Attribute("3", UIWidgets.Slider, "Swirl points spaced evenly round the shaft, usually the propeller's blade count.", params: "1 9 1", category: "Thrust effect")]
	protected int m_iSwirlBlades;

	[Attribute("1", UIWidgets.EditBox, "Swirl ring radius multiplier: the points sit this many times the propeller's radius, half its CBM_PropWashComponent diameter, from the shaft.", params: "0.01 inf", category: "Thrust effect")]
	protected float m_fSwirlRadiusScale;

	[Attribute("0 0 0", UIWidgets.EditBox, "Where the swirl ring's centre sits while the prop turns ahead, in metres from the propeller's hub, the same at every thruster: x to starboard, y up, z ahead along the shaft, negative behind the hub. The frame turns with the shaft when the motor steers.", category: "Thrust effect")]
	protected vector m_vForwardSwirlOffset;

	[Attribute("0 0 0", UIWidgets.EditBox, "Where the swirl ring's centre sits while the prop turns astern; x, y and z as for Forward Swirl Offset.", category: "Thrust effect")]
	protected vector m_vReverseSwirlOffset;

	[Attribute("0", UIWidgets.Slider, "Percent of its file's births the swirl starts at, the same at every thruster: births rise from this at the first spin to the file's at full spin along Birth Weight's curve, floor + (1 - floor) x curve. 0 starts from none.", params: "0 100 1", category: "Thrust effect")]
	protected float m_fSwirlBirthFloor;

	protected VehicleWheeledSimulation m_Simulation;
	protected BuoyancyComponent m_Buoyancy;
	protected bool m_bPlaying;

	//! The hull effects' switches: the mist, the waves and the foam mat, each with its file.
	bool IsMistEnabled() { return m_bMistEnabled; }
	bool IsWakeEnabled() { return m_bWakeEnabled; }
	void SetHullLayers(bool mist, bool wake)
	{
		if (mist == m_bMistEnabled && wake == m_bWakeEnabled) return;
		Stop();
		m_bMistEnabled = mist;
		m_bWakeEnabled = wake;
	}

	bool AreEffectsEnabled() { return m_bEffectsEnabled; }
	void SetEffectsEnabled(bool enabled)
	{
		m_bEffectsEnabled = enabled;
		if (!enabled)
			Stop();
	}

	//! The foam file's longest Lifetime plus LifetimeRND across its emitters, once it has played.
	protected float m_fFoamLifetime;
	//! The foam file's first emitter's BirthRate while it births, 0 while it is stopped.
	protected float m_fFoamBirthRate;

	bool IsFoamEnabled() { return m_bFoamEnabled; }
	//! The longest a foam particle lives, from the foam file; 0 before the foam mat first plays.
	float GetFoamLifetime() { return m_fFoamLifetime; }
	void SetFoamEnabled(bool enabled)
	{
		m_bFoamEnabled = enabled;
		if (!enabled)
			StopFoam();
	}

	protected ref array<ParticleEffectEntity> m_aSprays = {};
	protected ref array<ParticleEffectEntity> m_aBowWaves = {};
	protected ref array<ParticleEffectEntity> m_aRetiredHull = {};
	protected ref array<float> m_aHullBirth = {};
	protected ref array<float> m_aHullMargin = {};
	protected ref array<bool> m_aHullEmitting = {};
	protected ref array<bool> m_aHullContact = {};
	protected ref array<bool> m_aHullBlocked = {};
	protected ref array<vector> m_aHullAnchor = {};
	protected ref TraceSphere m_HullSourceTrace;
	protected ref TraceParam m_HullEdgeTrace;
	// Live particles the foam telemetry reports as the mat's capacity; the file's MaxNum is not readable.
	protected static const int FOAM_BATCH_CAPACITY = 4096;
	protected ref array<ParticleEffectEntity> m_aFoam = {};
	protected ref CBM_OceanReadingGuard m_FoamGuard = new CBM_OceanReadingGuard();
	//! The lowest interior point's world height in each second of Interior Memory, a ring whose
	//! current second is m_iInteriorSecond, and the lowest of them; float.MAX without points.
	protected ref array<float> m_aInteriorLows = {};
	protected int m_iInteriorSecond;
	protected float m_fInteriorClock;
	protected float m_fInteriorLow = float.MAX;
	protected bool m_bFoamPaused = true;
	protected bool m_bReverse;
	protected float m_fLength;
	protected float m_fBowZ;
	protected ref array<ref CBM_BowPoint> m_aActivePoints = {};

	//------------------------------------------------------------------------------------------------
	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		if (System.IsConsoleApp() || SCR_Global.IsEditMode() || m_fWaterlineBeam <= 0)
			return;

		m_Buoyancy = BuoyancyComponent.Cast(owner.FindComponent(BuoyancyComponent));
		m_Simulation = VehicleWheeledSimulation.Cast(owner.FindComponent(VehicleWheeledSimulation));
		if (!m_Simulation || !m_Simulation.IsValid())
			return;

		GetWaterlineLength();
		SetEventMask(owner, EntityEvent.FRAME);
	}

	//------------------------------------------------------------------------------------------------
	override bool OnTicksOnRemoteProxy()
	{
		return true;
	}

	//------------------------------------------------------------------------------------------------
	override void EOnFrame(IEntity owner, float timeSlice)
	{
		PruneHullParticles();
		Physics physics = owner.GetPhysics();
		if (!physics)
			return;

		bool inWater = IsInWater();
		float speed = vector.Dot(physics.GetVelocity(), owner.GetTransformAxis(2));
		RememberInterior(owner, timeSlice);
		UpdateFoam(owner, speed, inWater);
		if (!m_bEffectsEnabled)
			return;
		UpdateHull(owner, vector.Dot(physics.GetVelocity(), owner.GetTransformAxis(2)), inWater);
	}

	//------------------------------------------------------------------------------------------------
	//! Plays spray and small waves while the boat moves through water faster than
	//! m_fStartSpeed in either direction.
	//! \param speed the boat's speed ahead, m/s
	protected void UpdateHull(IEntity owner, float speed, bool inWater)
	{
		bool reverse = speed < 0;
		if (reverse != m_bReverse)
			Stop();
		m_bReverse = reverse;
		speed = Math.AbsFloat(speed);
		if (speed * 3.6 < m_fStartSpeed || (!m_bMistEnabled && !m_bWakeEnabled))
		{
			Stop();
			return;
		}

		if (!inWater)
		{
			Stop();
		}
		else if (!m_bPlaying)
		{
			Start(owner);
		}

		if (!m_bPlaying)
			return;

		foreach (int index, CBM_BowPoint point : m_aActivePoints)
		{
			UpdateHullEmitter(owner, m_aSprays[index], point, index * 2, speed, true);
			UpdateHullEmitter(owner, m_aBowWaves[index], point, index * 2 + 1, speed, false);
		}

	}

	//! Places a spray or wave source on the hull's waterline edge, stood off it, and plays its file
	//! as authored while the point touches the water and the source is clear of the hull; otherwise
	//! its births stop. The mist's Velocity and VelocityRND come in with speed along the Mist Velocity
	//! Weight curve; nothing else in either file changes. The telemetry's margin is how far the
	//! slowest world-space emitter's launch outruns the hull sweeping into the water there, from the
	//! source's actual velocity, including the boat's turn.
	//! \param speed the boat's speed along its length either way, m/s
	protected void UpdateHullEmitter(IEntity owner, ParticleEffectEntity effect, CBM_BowPoint point, int slot, float speed, bool mist)
	{
		if (!effect || !effect.GetParticles()) return;
		Particles particles = effect.GetParticles();
		vector last = effect.GetOrigin();
		vector normal = point.m_vSprayDirection;
		normal[1] = 0;
		normal.Normalize();
		vector local[4];
		if (mist) SprayFrame(MistDirection(point), point.m_vOffset, local);
		else BowWaveFrame(point, local);
		// Stand the source off the hull by 3% of the beam, a metre on a ship, clear of a raked or
		// flared bow above the waterline.
		float clearance = Math.Clamp(m_fWaterlineBeam * 0.03, 0.15, 1);
		local[3] = point.m_vOffset + normal * clearance;
		PlaceOnWater(owner, effect, local);
		if (mist) effect.SetOrigin(effect.GetOrigin() + vector.Up * m_fMistHeight);
		vector source = effect.GetOrigin();
		vector forward = owner.GetTransformAxis(2);
		forward[1] = 0;
		forward.Normalize();
		vector right = vector.Up * forward;
		vector outward = right * normal[0] + forward * normal[2];
		// Water projection changes the hull section on a sloped or rolling boat.
		// Resolve the current edge before adding sprite clearance, not afterward.
		if (!m_HullEdgeTrace) m_HullEdgeTrace = new TraceParam();
		float search = Math.Max(1, m_fWaterlineBeam * 0.15);
		m_HullEdgeTrace.Start = source + outward * search;
		m_HullEdgeTrace.End = source - outward * search;
		m_HullEdgeTrace.Include = owner;
		m_HullEdgeTrace.TargetLayers = EPhysicsLayerDefs.FireGeometry;
		m_HullEdgeTrace.Flags = TraceFlags.ENTS;
		float edgeHit = owner.GetWorld().TraceMove(m_HullEdgeTrace, null);
		bool edgeFound = edgeHit > 0 && edgeHit < 1;
		vector edge = owner.CoordToParent(point.m_vOffset);
		if (edgeFound)
		{
			edge = m_HullEdgeTrace.Start + (m_HullEdgeTrace.End - m_HullEdgeTrace.Start) * edgeHit;
			// Sphere clearance must also account for the slope of the hull face.
			float slopeProjection = Math.Max(0.35, vector.Dot(m_HullEdgeTrace.TraceNorm, outward));
			source = edge + outward * (clearance / slopeProjection);
			effect.SetOrigin(source);
		}
		m_aHullAnchor[slot] = edge;
		vector pointVelocity = owner.GetPhysics().GetVelocityAt(source);
		float sweep = Math.Max(0, vector.Dot(pointVelocity, outward));
		vector surface, extents, waterTransform[4];
		EWaterSurfaceType type;
		vector anchor = owner.CoordToParent(point.m_vOffset);
		vector probe = anchor - vector.Up * Math.Max(2, m_fWaterlineBeam * 0.5);
		bool contact = ChimeraWorldUtils.TryGetWaterSurface(owner.GetWorld(), probe, surface, type, waterTransform, extents);
		contact = contact && Math.AbsFloat(anchor[1] - surface[1]) <= Math.Max(0.3, Math.Min(1, m_fWaterlineBeam * 0.08));
		if (!m_HullSourceTrace) m_HullSourceTrace = new TraceSphere();
		m_HullSourceTrace.Start = source;
		m_HullSourceTrace.End = source;
		m_HullSourceTrace.Radius = clearance * 0.3;
		m_HullSourceTrace.Include = owner;
		m_HullSourceTrace.TargetLayers = EPhysicsLayerDefs.FireGeometry;
		m_HullSourceTrace.Flags = TraceFlags.ENTS;
		bool blocked = owner.GetWorld().TracePosition(m_HullSourceTrace, null) < 0;
		m_aHullContact[slot] = contact;
		m_aHullBlocked[slot] = blocked;

		// The file's births while the source plays, none while it does not.
		bool emitting = contact && !blocked && edgeFound;
		if (emitting && !m_aHullEmitting[slot]) particles.InvalidatePrevPos();
		else HoldRise(particles, last, source);
		m_aHullEmitting[slot] = emitting;
		float gate = 0;
		if (emitting) gate = 1;
		particles.MultParam(-1, EmitterParam.BIRTH_RATE, gate);
		particles.MultParam(-1, EmitterParam.BIRTH_RATE_RND, gate);
		float authoredBirth;
		particles.GetParamOrig(0, EmitterParam.BIRTH_RATE, authoredBirth);
		m_aHullBirth[slot] = authoredBirth * gate;

		// The mist launches at its curves' shares of the file's velocity and size for how far the boat
		// has come from Start Speed to Full Speed; the waves launch at the file's.
		float velocityScale = 1;
		if (mist)
		{
			float share = Math.Clamp((speed * 3.6 - m_fStartSpeed) / Math.Max(m_fFullSpeed - m_fStartSpeed, 0.1), 0, 1);
			velocityScale = 1 - Math.Pow(1 - share, Math.Max(m_fMistVelocityWeight, 0.1));
			particles.MultParam(-1, EmitterParam.VELOCITY, velocityScale);
			particles.MultParam(-1, EmitterParam.VELOCITY_RND, velocityScale);
			float sizeScale = 1 - Math.Pow(1 - share, Math.Max(m_fMistSizeWeight, 0.1));
			particles.MultParam(-1, EmitterParam.SIZE, sizeScale);
			particles.MultParam(-1, EmitterParam.SIZE_RND, sizeScale);
		}

		// A local-space emitter rides with the hull and is never swept.
		float slowest = float.MAX;
		for (int emitter = particles.GetNumEmitters() - 1; emitter >= 0; emitter--)
		{
			float authoredVelocity;
			bool riding;
			particles.GetParamOrig(emitter, EmitterParam.VELOCITY, authoredVelocity);
			particles.GetParamOrig(emitter, EmitterParam.LOCAL_TRANSFORM, riding);
			if (authoredVelocity > 0.01 && !riding)
				slowest = Math.Min(slowest, authoredVelocity * velocityScale);
		}
		if (slowest == float.MAX) slowest = 0;
		m_aHullMargin[slot] = slowest - sweep;
	}

	//! Project the emitter onto water in a yaw-only frame. Hull pitch must not lift
	//! flat wake sprites into the air or bury them below the ocean behind the boat.
	protected void PlaceOnWater(IEntity owner, ParticleEffectEntity effect, vector local[4])
	{
		if (!effect)
			return;
		vector forward = owner.GetTransformAxis(2);
		forward[1] = 0;
		forward.Normalize();
		vector right = vector.Up * forward;
		vector world[4];
		for (int axis = 0; axis < 3; axis++)
		{
			vector localAxis = local[axis];
			world[axis] = right * localAxis[0] + vector.Up * localAxis[1] + forward * localAxis[2];
		}
		world[3] = owner.CoordToParent(local[3]);
		vector surface, extents;
		vector surfaceTransform[4];
		EWaterSurfaceType surfaceType;
		vector probe = world[3];
		probe[1] = probe[1] - Math.Max(2, m_fWaterlineBeam * 0.5);
		if (ChimeraWorldUtils.TryGetWaterSurface(owner.GetWorld(), probe, surface, surfaceType, surfaceTransform, extents))
			world[3][1] = surface[1] + 0.025;
		effect.SetWorldTransform(world);
	}

	//! Raises the source's previous position to its height now when it rose since the last frame, so
	//! its particles inherit its travel but never its rise: water lifting a source throws nothing up.
	protected static void HoldRise(Particles particles, vector last, vector now)
	{
		if (now[1] > last[1])
			particles.OverridePrevPos(Vector(last[0], now[1], last[2]));
	}

	//! Geometry is also needed by wreck settling on servers, where effects never initialize.
	float GetWaterlineBeam() { return m_fWaterlineBeam; }

	float GetWaterlineLength()
	{
		if (m_fLength > 0) return m_fLength;
		m_fBowZ = m_vSternPoint[2] + m_fWaterlineBeam * 2.5;
		if (m_aBowPoints && !m_aBowPoints.IsEmpty())
		{
			m_fBowZ = m_aBowPoints[0].m_vOffset[2];
			foreach (CBM_BowPoint bow : m_aBowPoints)
				m_fBowZ = Math.Max(m_fBowZ, bow.m_vOffset[2]);
		}
		m_fLength = m_fWaterlineLength;
		if (m_fLength <= 0)
			m_fLength = Math.Max(m_fWaterlineBeam, m_fBowZ - m_vSternPoint[2]);
		return m_fLength;
	}

	//! The thrust effect, one set for every thruster: the V's file and placement and the swirl's
	//! file and tuning, each with its switch.
	bool IsThrustEffectEnabled() { return m_bThrustEffectEnabled; }
	bool IsSwirlEnabled() { return m_bSwirlEnabled; }
	ResourceName GetThrustEffect() { return m_sThrustEffect; }
	vector GetForwardThrustOffset() { return m_vForwardThrustOffset; }
	vector GetReverseThrustOffset() { return m_vReverseThrustOffset; }
	float GetThrustAngle() { return m_fThrustAngle; }
	ResourceName GetSwirlEffect() { return m_sSwirlEffect; }
	int GetSwirlBlades() { return m_iSwirlBlades; }
	float GetSwirlRadiusScale() { return m_fSwirlRadiusScale; }
	vector GetForwardSwirlOffset() { return m_vForwardSwirlOffset; }
	vector GetReverseSwirlOffset() { return m_vReverseSwirlOffset; }
	float GetBirthWeight() { return m_fBirthWeight; }
	float GetThrustBirthFloor() { return m_fThrustBirthFloor; }
	float GetSwirlBirthFloor() { return m_fSwirlBirthFloor; }
	float GetThrustSizeWeight() { return m_fThrustSizeWeight; }

	//! Switches the thrust effect's layers at every thruster at once: the V and the swirl.
	void SetThrustLayers(bool effect, bool swirl)
	{
		m_bThrustEffectEnabled = effect;
		m_bSwirlEnabled = swirl;
	}

	//! Model-space height of the still waterline, the stern point's, where the thrust effect's V rides.
	float GetWaterlineHeight() { return m_vSternPoint[1]; }

	//! Plays the foam mat's file as authored at the stern, on the lowest water along the hull, while
	//! the boat moves through it at Foam Start Speed or more, ahead or astern; otherwise its births
	//! stop and what it birthed plays out. Nothing else in the file changes.
	protected void UpdateFoam(IEntity owner, float signedSpeed, bool inWater)
	{
		float speed = Math.AbsFloat(signedSpeed);
		if (!m_bFoamEnabled || !inWater || speed < Math.Max(0.05, m_fFoamStartSpeed / 3.6))
		{
			StopFoam();
			return;
		}

		// Source on the stern's waterline: the fresh translucent patches touch the hull. Up runs
		// astern and z straight up, so the flat sprites' spin turns around the vertical.
		vector local[4];
		local[0] = vector.Right;
		local[1] = -vector.Forward;
		local[2] = vector.Up;
		local[3] = m_vSternPoint;
		vector source = owner.CoordToParent(local[3]);
		vector surface, extents;
		vector surfaceTransform[4];
		EWaterSurfaceType surfaceType;
		// This API only succeeds for a submerged query point. Probe below the edge,
		// while the independent native immersion gate prevents emissions on dry hulls.
		vector probe = source;
		probe[1] = probe[1] - Math.Max(2, m_fWaterlineBeam * 0.5);
		if (!ChimeraWorldUtils.TryGetWaterSurface(owner.GetWorld(), probe, surface, surfaceType, surfaceTransform, extents))
		{
			StopFoam();
			return;
		}

		if (m_aFoam.IsEmpty())
		{
			ParticleEffectEntitySpawnParams spawn = new ParticleEffectEntitySpawnParams();
			spawn.TargetWorld = owner.GetWorld();
			spawn.TransformMode = ETransformMode.WORLD;
			spawn.UseParentAsVelocitySource = false;
			spawn.UseFrameEvent = true;
			Math3D.MatrixIdentity4(spawn.Transform);
			spawn.Transform[3] = surface + vector.Up * 0.025;
			ParticleEffectEntity spawned = Spawn(m_sFoamTrail, spawn);
			if (!spawned)
				return;
			m_aFoam.Insert(spawned);
		}
		ParticleEffectEntity effect = m_aFoam[0];
		if (!effect)
			return;
		vector last = effect.GetOrigin();
		PlaceOnWater(owner, effect, local);
		// Released at the lowest water along the hull, so a wave passing on leaves no foam in the air,
		// and below where every interior point has been over Interior Memory, so none shows inside.
		vector origin = effect.GetOrigin();
		origin[1] = Math.Min(LowestWater(owner, surface[1], surfaceType) + 0.025, m_fInteriorLow - 0.025);
		effect.SetOrigin(origin);
		Particles foam = effect.GetParticles();
		if (!foam)
			return;
		if (m_fFoamLifetime <= 0)
		{
			for (int emitter = foam.GetNumEmitters() - 1; emitter >= 0; emitter--)
			{
				float life, lifeRandom;
				foam.GetParamOrig(emitter, EmitterParam.LIFETIME, life);
				foam.GetParamOrig(emitter, EmitterParam.LIFETIME_RND, lifeRandom);
				m_fFoamLifetime = Math.Max(m_fFoamLifetime, life + lifeRandom);
			}
		}
		if (m_bFoamPaused)
		{
			foam.InvalidatePrevPos();
			foam.MultParam(-1, EmitterParam.BIRTH_RATE, 1);
			foam.MultParam(-1, EmitterParam.BIRTH_RATE_RND, 1);
		}
		else
		{
			HoldRise(foam, last, effect.GetOrigin());
		}
		foam.GetParamOrig(0, EmitterParam.BIRTH_RATE, m_fFoamBirthRate);
		m_bFoamPaused = false;
	}

	//! The lowest water of the stern's type along both sides of the hull's waterline, sampled from the
	//! stern point to the bow about a metre apart, at most 16 a side, and no higher than lowest. Ocean
	//! readings of the engine's flat-patch fault are left out.
	protected float LowestWater(IEntity owner, float lowest, EWaterSurfaceType type)
	{
		BaseWorld world = owner.GetWorld();
		int samples = Math.Clamp(Math.Ceil(m_fLength) + 1, 2, 16);
		vector surface, extents;
		vector surfaceTransform[4];
		EWaterSurfaceType surfaceType;
		for (int side = -1; side <= 1; side += 2)
		{
			for (int sample = 0; sample < samples; sample++)
			{
				float share = sample;
				share /= samples - 1;
				vector point = owner.CoordToParent(Vector(m_vSternPoint[0] + side * m_fWaterlineBeam * 0.5, m_vSternPoint[1], Math.Lerp(m_vSternPoint[2], m_fBowZ, share)));
				// The native query answers only for a submerged probe; start below sea level and the point.
				vector probe = Vector(point[0], Math.Min(world.GetOceanBaseHeight(), point[1]) - 20, point[2]);
				float height;
				if (ChimeraWorldUtils.TryGetWaterSurface(world, probe, surface, surfaceType, surfaceTransform, extents) && surfaceType == type)
					height = surface[1];
				else if (type == EWaterSurfaceType.WST_OCEAN)
					height = world.GetOceanHeight(point[0], point[2]);
				else
					continue;

				if (!m_FoamGuard.Suspect(world, height))
					lowest = Math.Min(lowest, height);
			}
		}

		return lowest;
	}

	//! The world height of the lowest interior point at the boat's current attitude; float.MAX without any.
	protected float LowestInterior(IEntity owner)
	{
		float lowest = float.MAX;
		if (!m_aInteriorPoints)
			return lowest;

		foreach (CBM_InteriorPoint point : m_aInteriorPoints)
		{
			vector world = owner.CoordToParent(point.m_vPoint);
			lowest = Math.Min(lowest, world[1]);
		}

		return lowest;
	}

	//! Keeps the lowest interior point's world height for each second of Interior Memory and sets
	//! m_fInteriorLow to the lowest of them, now included.
	protected void RememberInterior(IEntity owner, float timeSlice)
	{
		float now = LowestInterior(owner);
		if (m_fInteriorMemory <= 0)
		{
			m_fInteriorLow = now;
			return;
		}

		int seconds = Math.Ceil(m_fInteriorMemory);
		if (m_aInteriorLows.Count() != seconds)
		{
			m_aInteriorLows.Clear();
			for (int second = 0; second < seconds; second++)
				m_aInteriorLows.Insert(float.MAX);

			m_iInteriorSecond = 0;
			m_fInteriorClock = 0;
		}

		m_fInteriorClock += timeSlice;
		while (m_fInteriorClock >= 1)
		{
			m_fInteriorClock -= 1;
			m_iInteriorSecond = (m_iInteriorSecond + 1) % seconds;
			m_aInteriorLows[m_iInteriorSecond] = float.MAX;
		}

		m_aInteriorLows[m_iInteriorSecond] = Math.Min(m_aInteriorLows[m_iInteriorSecond], now);
		m_fInteriorLow = now;
		foreach (float low : m_aInteriorLows)
		{
			m_fInteriorLow = Math.Min(m_fInteriorLow, low);
		}
	}

	protected int GetFoamCount()
	{
		int count;
		foreach (ParticleEffectEntity effect : m_aFoam)
		{
			if (effect && effect.GetParticles())
				count += effect.GetParticles().GetNumParticles();
		}
		return count;
	}

	protected void StopFoam()
	{
		foreach (ParticleEffectEntity effect : m_aFoam)
		{
			if (effect && effect.GetParticles())
			{
				effect.GetParticles().MultParam(-1, EmitterParam.BIRTH_RATE, 0);
				effect.GetParticles().MultParam(-1, EmitterParam.BIRTH_RATE_RND, 0);
			}
		}
		m_bFoamPaused = true;
		m_fFoamBirthRate = 0;
	}

	string DescribeFoam()
	{
		vector origin;
		if (!m_aFoam.IsEmpty()) origin = m_aFoam[0].GetOrigin();
		return string.Format("count=%1 capacity=%2 origin=%3 width=%4 life=%5 birth=%6 wet=%7", GetFoamCount(), m_aFoam.Count() * FOAM_BATCH_CAPACITY, origin, m_fWaterlineBeam * 1.15, m_fFoamLifetime, m_fFoamBirthRate, IsInWater());
	}

	//! Read-only telemetry, independent of screenshots. No per-particle positions are
	//! exposed by the native API; visible distance/coverage must be checked from images.
	void LogFoamValidation(float elapsed, string phase, float targetKnots)
	{
		IEntity owner = GetOwner();
		float speed = vector.Dot(owner.GetPhysics().GetVelocity(), owner.GetTransformAxis(2));
		vector edge = owner.CoordToParent(m_vSternPoint);
		vector source;
		float actualBirth, actualLife, actualWidth;
		float sourceError;
		int batches;
		foreach (ParticleEffectEntity effect : m_aFoam)
		{
			if (!effect || !effect.GetParticles()) continue;
			Particles particles = effect.GetParticles();
			float birth, life;
			vector shape;
			particles.GetParam(0, EmitterParam.BIRTH_RATE, birth);
			particles.GetParam(0, EmitterParam.LIFETIME, life);
			particles.GetParam(0, EmitterParam.SHAPE_SIZE, shape);
			actualBirth += birth;
			actualLife = life;
			actualWidth = shape[0] * 2;
			source = effect.GetOrigin();
			vector delta = source - edge;
			delta[1] = 0;
			sourceError = Math.Max(sourceError, delta.Length());
			batches++;
		}
		string sample = string.Format("t=%1 phase=%2 target_kn=%3 speed=%4 wet=%5 enabled=%6", elapsed, phase, targetKnots, speed, IsInWater(), m_bFoamEnabled);
		sample += string.Format(" count=%1 capacity=%2 birth=%3 requested=%4 life=%5 width=%6 beam=%7", GetFoamCount(), batches * FOAM_BATCH_CAPACITY, actualBirth, m_fFoamBirthRate, actualLife, actualWidth, m_fWaterlineBeam);
		sample += string.Format(" source_error=%1 pos=%2 source=%3 length=%4 mass=%5", sourceError, owner.GetOrigin(), source, m_fLength, owner.GetPhysics().GetMass());
		Print("CBM_FOAM " + sample);
	}

	protected void Start(IEntity owner)
	{
		ParticleEffectEntitySpawnParams spawnParams = new ParticleEffectEntitySpawnParams();
		spawnParams.TargetWorld = owner.GetWorld();
		spawnParams.TransformMode = ETransformMode.WORLD;
		spawnParams.UseParentAsVelocitySource = false;
		spawnParams.UseFrameEvent = true;
		m_aActivePoints.Clear();
		m_aHullBirth.Clear();
		m_aHullMargin.Clear();
		m_aHullEmitting.Clear();
		m_aHullContact.Clear();
		m_aHullBlocked.Clear();
		m_aHullAnchor.Clear();
		// Leading pair first, trailing pair second. Wake uses both; mist only leading.
		for (int index = 0; index < 4; index++)
		{
			bool stern = index >= 2;
			if (m_bReverse) stern = !stern;
			CBM_BowPoint point = HullPoint(stern, index % 2);
			m_aActivePoints.Insert(point);
			spawnParams.Transform[3] = owner.CoordToParent(point.m_vOffset);
			ParticleEffectEntity spray, wave;
			ResourceName waveFile = m_sBowWave;
			if (stern && !m_sSternWave.IsEmpty()) waveFile = m_sSternWave;
			if (m_bMistEnabled && index < 2) spray = Spawn(m_sBowSpray, spawnParams);
			if (m_bWakeEnabled) wave = Spawn(waveFile, spawnParams);
			m_aSprays.Insert(spray);
			m_aBowWaves.Insert(wave);
			for (int layer = 0; layer < 2; layer++)
			{
				m_aHullBirth.Insert(0);
				m_aHullMargin.Insert(0);
				m_aHullEmitting.Insert(false);
				m_aHullContact.Insert(false);
				m_aHullBlocked.Insert(false);
				m_aHullAnchor.Insert(vector.Zero);
			}
		}

		m_bPlaying = true;
	}

	protected CBM_BowPoint HullPoint(bool stern, int sideIndex)
	{
		float side = sideIndex * 2 - 1;
		CBM_BowPoint point = new CBM_BowPoint();
		float endZ = m_fBowZ;
		if (stern) endZ = m_vSternPoint[2];
		point.m_vOffset = Vector(side * m_fWaterlineBeam * 0.5, m_vSternPoint[1], endZ);
		point.m_vSprayDirection = Vector(side, 0.25, 0);
		bool found;
		array<ref CBM_BowPoint> authored = m_aBowPoints;
		if (stern) authored = m_aSternPoints;
		if (authored)
		{
			foreach (CBM_BowPoint candidate : authored)
			{
				if (candidate.m_vOffset[0] * side <= 0) continue;
				point.m_vOffset = candidate.m_vOffset;
				found = true;
				vector normal = candidate.m_vSprayDirection;
				normal[1] = 0;
				// Reject inward or degenerate authored directions.
				if (normal[0] * side > 0.1)
					point.m_vSprayDirection = candidate.m_vSprayDirection.Normalized();
				break;
			}
		}
		if (!found)
		{
			// Resolve a tapered stern (or an unauthored bow) against this boat's own
			// collider once per start, rather than assuming the full beam reaches its end.
			float inset = Math.Min(0.5, m_fLength * 0.01);
			float sampleZ = endZ - inset;
			if (stern) sampleZ = endZ + inset;
			IEntity owner = GetOwner();
			TraceParam trace = new TraceParam();
			trace.Start = owner.CoordToParent(Vector(side * (m_fWaterlineBeam * 0.75 + 1), m_vSternPoint[1], sampleZ));
			trace.End = owner.CoordToParent(Vector(m_vSternPoint[0], m_vSternPoint[1], sampleZ));
			trace.Include = owner;
			trace.TargetLayers = EPhysicsLayerDefs.FireGeometry;
			trace.Flags = TraceFlags.ENTS;
			float hit = owner.GetWorld().TraceMove(trace, null);
			if (hit > 0 && hit < 1)
			{
				point.m_vOffset = owner.CoordToLocal(trace.Start + (trace.End - trace.Start) * hit);
				vector outward = owner.VectorToLocal(trace.TraceNorm);
				outward[1] = 0;
				if (outward[0] * side > 0.1)
					point.m_vSprayDirection = outward.Normalized() + vector.Up * 0.25;
			}
		}
		return point;
	}

	//------------------------------------------------------------------------------------------------
	//! Stops every effect's births. Particles already born play out and the effects delete themselves.
	protected void Stop()
	{
		if (!m_bPlaying)
			return;

		foreach (ParticleEffectEntity spray : m_aSprays)
		{
			if (spray)
			{
				spray.StopEmission();
				m_aRetiredHull.Insert(spray);
			}
		}

		foreach (ParticleEffectEntity bowWave : m_aBowWaves)
		{
			if (bowWave)
			{
				bowWave.StopEmission();
				m_aRetiredHull.Insert(bowWave);
			}
		}

		m_aSprays.Clear();
		m_aBowWaves.Clear();
		m_bPlaying = false;
	}

	//! Telemetry measures native emitters, not inferred per-particle positions.
	void LogHullValidation(float elapsed, string phase, int mode, float rudder)
	{
		IEntity owner = GetOwner();
		float speed = vector.Dot(owner.GetPhysics().GetVelocity(), owner.GetTransformAxis(2));
		vector angular = owner.GetPhysics().GetAngularVelocity();
		int retired = PruneHullParticles();
		int count;
		float birth;
		foreach (int index, CBM_BowPoint point : m_aActivePoints)
		{
			ParticleEffectEntity active;
			int slot = index * 2;
			if (mode == 1 && index < m_aSprays.Count()) active = m_aSprays[index];
			if (mode == 2 && index < m_aBowWaves.Count()) { active = m_aBowWaves[index]; slot++; }
			if (!active || !active.GetParticles()) continue;
			Particles particles = active.GetParticles();
			float rate, life;
			particles.GetParam(0, EmitterParam.BIRTH_RATE, rate);
			particles.GetParam(0, EmitterParam.LIFETIME, life);
			count += particles.GetNumParticles();
			birth += rate;
			string row = string.Format("t=%1 index=%2 birth=%3 requested=%4 life=%5 count=%6", elapsed, index, rate, m_aHullBirth[slot], life, particles.GetNumParticles());
			row += string.Format(" contact=%1 blocked=%2 margin=%3 source=%4 anchor=%5", m_aHullContact[slot], m_aHullBlocked[slot], m_aHullMargin[slot], active.GetOrigin(), m_aHullAnchor[slot]);
			Print("CBM_HULL_SOURCE " + row);
		}
		string sample = string.Format("t=%1 phase=%2 mode=%3 speed=%4 wet=%5 enabled=%6 reverse=%7", elapsed, phase, mode, speed, IsInWater(), m_bEffectsEnabled, m_bReverse);
		sample += string.Format(" birth=%1 count=%2 retired=%3 yaw=%4 rudder=%5 start_mps=%6", birth, count, retired, angular[1], rudder, m_fStartSpeed / 3.6);
		sample += string.Format(" beam=%1 length=%2", m_fWaterlineBeam, m_fLength);
		Print("CBM_HULL " + sample);
	}

	protected int PruneHullParticles()
	{
		int retired;
		for (int old = m_aRetiredHull.Count() - 1; old >= 0; old--)
		{
			ParticleEffectEntity effect = m_aRetiredHull[old];
			if (!effect || !effect.GetParticles() || effect.GetParticles().GetNumParticles() == 0)
				m_aRetiredHull.Remove(old);
			else retired += effect.GetParticles().GetNumParticles();
		}
		return retired;
	}

	//------------------------------------------------------------------------------------------------
	//! Native hull immersion, with phantom-wheel liquid contact as a fallback.
	protected bool IsInWater()
	{
		// Native hull immersion stays valid when planing lifts phantom wheels clear.
		if (m_Buoyancy)
			return m_Buoyancy.IsInWater();
		int count = m_Simulation.WheelCount();
		for (int wheel = 0; wheel < count; wheel++)
		{
			if (m_Simulation.WheelGetContactLiquidState(wheel) != EWheelContactLiquidState.NO_CONTACT)
				return true;
		}

		return false;
	}

	//------------------------------------------------------------------------------------------------
	protected static ParticleEffectEntity Spawn(ResourceName particle, ParticleEffectEntitySpawnParams spawnParams)
	{
		if (particle.IsEmpty())
			return null;

		return ParticleEffectEntity.SpawnParticleEffect(particle, spawnParams);
	}

	override void OnDelete(IEntity owner)
	{
		Stop();
		foreach (ParticleEffectEntity effect : m_aFoam)
		{
			if (effect) effect.StopEmission();
		}
		m_aFoam.Clear();
		super.OnDelete(owner);
	}

#ifdef WORKBENCH
	//------------------------------------------------------------------------------------------------
	override int _WB_GetAfterWorldUpdateSpecs(IEntity owner, IEntitySource src)
	{
		return EEntityFrameUpdateSpecs.CALL_WHEN_ENTITY_SELECTED;
	}

	//------------------------------------------------------------------------------------------------
	//! Shows the interior points while the boat is selected.
	override void _WB_AfterWorldUpdate(IEntity owner, float timeSlice)
	{
		if (!m_aInteriorPoints)
			return;

		int color = Color.FromRGBA(255, 140, 40, 255).PackToInt();
		float radius = Math.Max(0.1, m_fWaterlineBeam * 0.02);
		foreach (CBM_InteriorPoint point : m_aInteriorPoints)
		{
			Shape.CreateSphere(color, ShapeFlags.VISIBLE | ShapeFlags.NOZBUFFER | ShapeFlags.ONCE, owner.CoordToParent(point.m_vPoint), radius);
		}
	}
#endif

	//------------------------------------------------------------------------------------------------
	//! The way the mist throws at a leading point, in the boat's level frame: Mist Spray Angle round
	//! from along the side toward the travel, through straight out at 90, to back along the side at
	//! 180, out to the point's side, raised Mist Spray Elevation above the water.
	protected vector MistDirection(CBM_BowPoint point)
	{
		float side = 1;
		if (point.m_vSprayDirection[0] < 0)
			side = -1;

		float travel = 1;
		if (m_bReverse)
			travel = -1;

		float around = m_fMistSprayAngle * Math.DEG2RAD;
		float rise = m_fMistSprayElevation * Math.DEG2RAD;
		return Vector(side * Math.Sin(around) * Math.Cos(rise), Math.Sin(rise), travel * Math.Cos(around) * Math.Cos(rise));
	}

	//------------------------------------------------------------------------------------------------
	//! The spray's frame: up along the direction, forward as near the boat's forward as that allows,
	//! at the offset.
	protected static void SprayFrame(vector direction, vector offset, out vector transform[4])
	{
		vector up = direction.Normalized();
		vector towardBow = vector.Forward;
		if (Math.AbsFloat(vector.Dot(up, towardBow)) > 0.99)
			towardBow = vector.Up;

		vector forward = (towardBow - up * vector.Dot(towardBow, up)).Normalized();
		transform[0] = up * forward;
		transform[1] = up;
		transform[2] = forward;
		transform[3] = offset;
	}

	//------------------------------------------------------------------------------------------------
	//! The bow wave's frame: up level and out to the point's side, z straight up so the emitters'
	//! flat sprites lie on the water, at the point.
	protected static void BowWaveFrame(CBM_BowPoint point, out vector transform[4])
	{
		vector outward = point.m_vSprayDirection;
		outward[1] = 0;
		outward.Normalize();

		transform[0] = outward * vector.Up;
		transform[1] = outward;
		transform[2] = vector.Up;
		transform[3] = point.m_vOffset;
	}
}

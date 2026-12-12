// Replaces the T-Rex character's melee component (same component ID). Bacon Zombies' AI starts only when
// Game Master or its spawner places a character, so a T-Rex placed in a world starts its own AI and group
// on the server. The native melee traces 1.3 m from eye height, 3 m up on this T-Rex, so a bite takes the
// nearest enemy along its neck, and an enemy in front of its jaw starts one. A bite lands on the victim's
// chest, so it wounds and bleeds like any hit there. Footfalls come from the walk animation's events,
// since bone poses stop updating while no camera sees the T-Rex.
[ComponentEditorProps(category: "GameScripted/Mil Slop/Everon", description: "Dinosaurs T-Rex: starts its AI, bites at its jaw, stomps with its feet and knocks vehicles away.")]
class MS_TRexComponentClass : SCR_MeleeComponentClass {}

class MS_TRexComponent : SCR_MeleeComponent
{
	protected static const float BITE_SEARCH_INTERVAL = 0.1;
	protected static const float GUARD_SEARCH_INTERVAL_MS = 250;
	// Spacing of the water checks from a destination in water toward the T-Rex, and how far past the T-Rex
	// they reach once it has run on into the water.
	protected static const float SHORE_STEP = 2;
	protected static const float SHORE_OVERRUN = 20;
	// The legs and body a vehicle can meet, in the T-Rex's frame.
	protected static const vector BODY_MIN = "-1 0 -1.5";
	protected static const vector BODY_MAX = "1 3.9 2.4";
	// A grown T-Rex's mass in kilograms, which a knocked vehicle's own mass resists.
	protected static const float MASS = 8000;
	// Share of the meeting speed a knocked vehicle bounces back with, and share of its knock that lifts it.
	protected static const float KNOCK_BOUNCE = 0.5;
	protected static const float KNOCK_LIFT = 0.3;
	// How far below a bite its blood can land, and how far a stain reaches above and below that ground.
	protected static const float STAIN_REACH = 3;
	protected static const float STAIN_DEPTH = 0.5;
	// The first bites stain both sides of the head: projected from this far to the side of its hit shape,
	// reaching just past the middle, this wide.
	protected static const int MOUTH_STAIN_BITES = 3;
	protected static const float MOUTH_STAIN_SIDE = 1.5;
	protected static const float MOUTH_STAIN_REACH = 1.6;
	protected static const float MOUTH_STAIN_SIZE = 1.6;

	[Attribute("4.5", UIWidgets.EditBox, "Distance from the hips to the jaw, in metres.", "0 inf", category: "T-Rex")]
	protected float m_fJawDistance;

	[Attribute("2", UIWidgets.EditBox, "Bite reach around the line from hips to jaw, in metres. An enemy this close to the jaw starts a bite.", "0 inf", category: "T-Rex")]
	protected float m_fBiteRadius;

	[Attribute("150", UIWidgets.EditBox, "Damage of one bite.", "0 inf", category: "T-Rex")]
	protected float m_fBiteDamage;

	[Attribute("150", UIWidgets.EditBox, "Damage of one bite to a vehicle's hull.", "0 inf", category: "T-Rex")]
	protected float m_fBiteVehicleDamage;

	[Attribute("", UIWidgets.ResourceNamePicker, "Blood effects played where a bite lands, and on the T-Rex where a hit that splashes its blood lands.", "ptc", category: "T-Rex")]
	protected ref array<ResourceName> m_aBiteEffects;

	[Attribute("", UIWidgets.ResourceNamePicker, "Blood stains a bite leaves on the ground under its victim and, for the first few bites, on the T-Rex's jaws, each picked at random. The base game's wet blood decals draw as water puddles in clear weather.", "emat", category: "T-Rex")]
	protected ref array<ResourceName> m_aBiteStains;

	[Attribute("3", UIWidgets.EditBox, "Width of a bite's blood stain on the ground, in metres.", "0 10", category: "T-Rex")]
	protected float m_fBiteStainSize;

	[Attribute("0.5", UIWidgets.EditBox, "Reach of a stomp around the foot that comes down, in metres.", "0 inf", category: "T-Rex")]
	protected float m_fStompRadius;

	[Attribute("60", UIWidgets.EditBox, "Damage of one stomp.", "0 inf", category: "T-Rex")]
	protected float m_fStompDamage;

	[Attribute("60", UIWidgets.EditBox, "Damage of one stomp to the hull of each vehicle under the foot.", "0 inf", category: "T-Rex")]
	protected float m_fStompVehicleDamage;

	[Attribute("2", UIWidgets.EditBox, "People this close to a foot that comes down are knocked off their feet, in metres.", "0 inf", category: "T-Rex")]
	protected float m_fKnockdownRadius;

	[Attribute("1", UIWidgets.EditBox, "Seconds a knocked-down person lies limp before they can get up.", "0 inf", category: "T-Rex")]
	protected float m_fKnockdownTime;

	[Attribute("1", UIWidgets.Slider, "Dust a footfall raises, from the ground's impact dust: 0 tiny, 1 small, 2 medium, 3 big.", "0 3 1", category: "T-Rex")]
	protected int m_iFootfallDust;

	[Attribute("4", UIWidgets.EditBox, "Speed at which a vehicle and the T-Rex's legs or body must meet for the vehicle to be knocked away, in metres per second.", "0 inf", category: "T-Rex")]
	protected float m_fKnockSpeed;

	[Attribute("0", UIWidgets.EditBox, "Distance in metres from the spawn point that the guard behavior tree can chase enemies and beach party guests. Zero disables guarding.", "0 inf", category: "T-Rex")]
	protected float m_fGuardRadius;

	[Attribute("", UIWidgets.ResourceNamePicker, "Fog the T-Rex gives off around itself.", "ptc", category: "T-Rex")]
	protected ResourceName m_sFog;

	protected CharacterControllerComponent m_Controller;
	protected Faction m_Faction;
	protected TNodeId m_LeftHip;
	protected TNodeId m_RightHip;
	protected TNodeId m_LeftFoot;
	protected TNodeId m_RightFoot;
	protected AnimationEventID m_LeftFootDown;
	protected AnimationEventID m_RightFootDown;
	protected float m_fBiteSearchTimer;
	protected int m_iMouthStains;
	protected ChimeraCharacter m_BiteTarget;
	protected ChimeraCharacter m_RaceTarget;
	protected ref TraceParam m_RaceRoofTrace;
	protected ChimeraCharacter m_GuardTarget;
	protected vector m_vGuardHome;
	protected float m_fNextGuardSearch;
	protected vector m_vLastPosition;
	protected ref array<ChimeraCharacter> m_aNearby = {};
	protected ref array<Vehicle> m_aNearbyVehicles = {};
	protected ref array<Vehicle> m_aTouching = {};
	protected ref array<Vehicle> m_aKnocked = {};
	protected ref ParticleEffectEntitySpawnParams m_EffectParams = new ParticleEffectEntitySpawnParams();

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		if (!SCR_Global.IsEditMode(owner))
			GetGame().GetCallqueue().CallLater(Start);
	}

	protected void Start()
	{
		IEntity owner = GetOwner();
		m_Controller = ChimeraCharacter.Cast(owner).GetCharacterController();
		m_LeftHip = owner.GetAnimation().GetBoneIndex("LeftLeg");
		m_RightHip = owner.GetAnimation().GetBoneIndex("RightLeg");
		m_LeftFoot = owner.GetAnimation().GetBoneIndex("LeftFoot");
		m_RightFoot = owner.GetAnimation().GetBoneIndex("RightFoot");
		m_LeftFootDown = GameAnimationUtils.RegisterAnimationEvent("LFootDown");
		m_RightFootDown = GameAnimationUtils.RegisterAnimationEvent("RFootDown");
		SCR_CharacterControllerComponent.Cast(m_Controller).GetOnAnimationEvent().Insert(OnAnimationStep);
		m_EffectParams.TransformMode = ETransformMode.WORLD;
		m_EffectParams.UseFrameEvent = true;
		m_vLastPosition = owner.GetOrigin();
		m_vGuardHome = m_vLastPosition;
		SetEventMask(owner, EntityEvent.FRAME);
		if (!m_sFog.IsEmpty() && !System.IsConsoleApp())
		{
			ParticleEffectEntitySpawnParams fog = new ParticleEffectEntitySpawnParams();
			fog.TargetWorld = owner.GetWorld();
			fog.Parent = owner;
			fog.TransformMode = ETransformMode.LOCAL;
			// A character's physics velocity leaves out its walking, so read the motion from position changes.
			fog.UseParentAsVelocitySource = false;
			fog.UseFrameEvent = true;
			ParticleEffectEntity.SpawnParticleEffect(m_sFog, fog);
		}

		if (!Replication.IsServer())
			return;

		FactionAffiliationComponent affiliation = FactionAffiliationComponent.Cast(owner.FindComponent(FactionAffiliationComponent));
		m_Faction = affiliation.GetAffiliatedFaction();
		AIControlComponent control = AIControlComponent.Cast(owner.FindComponent(AIControlComponent));
		if (!control.IsAIActivated())
		{
			SCR_EditableCharacterComponent editable = SCR_EditableCharacterComponent.Cast(owner.FindComponent(SCR_EditableCharacterComponent));
			SCR_EditableEntityComponent group;
			editable.EOnEditorPlace(group, null, 0, false);
		}
		AIAgent agent = control.GetControlAIAgent();
		SCR_AIGroup group;
		if (agent)
			group = SCR_AIGroup.Cast(agent.GetParentGroup());
		// The trees follow the group's waypoint themselves. The group's own move order would replace their path
		// with a straight run at the waypoint, into any wall in between.
		if (group)
			group.DeactivateAI();
		if (m_fGuardRadius > 0 && agent)
		{
			// AI far from every player stops, which would freeze the guard among the guests.
			agent.SetPermanentLOD(0);
			if (group)
				MS_BotActor.RequestNavigation(group, m_vGuardHome);
		}
	}

	override void EOnFrame(IEntity owner, float timeSlice)
	{
		if (m_Controller.IsDead())
		{
			ClearEventMask(owner, EntityEvent.FRAME);
			return;
		}

		KnockVehicles(owner, timeSlice);
		if (!Replication.IsServer())
			return;

		m_fBiteSearchTimer -= timeSlice;
		if (m_fBiteSearchTimer > 0)
			return;

		m_fBiteSearchTimer = BITE_SEARCH_INTERVAL;
		m_BiteTarget = FindBiteTarget();
		if (m_BiteTarget && !m_Controller.IsMeleeAttack()
			&& (m_BiteTarget == m_RaceTarget || m_fGuardRadius > 0 || JawGap(m_BiteTarget) <= m_fBiteRadius))
			m_Controller.SetMeleeAttack(true);
	}

	protected void OnAnimationStep(AnimationEventID animEventType, AnimationEventID animUserString, int intParam, float timeFromStart, float timeToEnd)
	{
		if (animEventType == m_LeftFootDown)
			Footfall(m_LeftHip, m_LeftFoot);
		else if (animEventType == m_RightFootDown)
			Footfall(m_RightHip, m_RightFoot);
	}

	override protected bool CheckCollisionsSimple(out SCR_MeleeHitDataClass pHitData)
	{
		ChimeraCharacter victim = FindBiteTarget();
		if (!victim)
			return false;

		vector jaw = HeadCentre();
		vector position = victim.AimingPosition();
		vector direction = (position - jaw).Normalized();
		pHitData.m_Entity = victim;
		pHitData.m_iColliderIndex = victim.GetPhysics().GetGeom("UCX_Chest");
		pHitData.m_iNodeIndex = -1;
		pHitData.m_vHitPosition = position;
		pHitData.m_vHitDirection = direction;
		pHitData.m_vHitNormal = -direction;
		pHitData.m_SurfaceProps = null;
		pHitData.m_fDamage = m_fBiteDamage;

		Vehicle vehicle = ShieldingVehicle(victim, jaw);
		if (vehicle)
		{
			pHitData.m_Entity = vehicle;
			pHitData.m_fDamage = m_fBiteVehicleDamage;
		}
		return true;
	}

	// Melee barely scratches a vehicle's hull, so a bite on one does collision damage.
	override protected void HandleDamageDelayed()
	{
		Vehicle vehicle = Vehicle.Cast(m_MeleeHitData.m_Entity);
		if (vehicle)
		{
			HurtVehicle(vehicle, m_MeleeHitData.m_fDamage, m_MeleeHitData.m_vHitPosition);
			return;
		}

		super.HandleDamageDelayed();
		PlayBiteEffects(m_MeleeHitData.m_vHitPosition);
		Rpc(RpcDo_PlayBiteEffects, m_MeleeHitData.m_vHitPosition);
	}

	[RplRpc(RplChannel.Unreliable, RplRcver.Broadcast)]
	protected void RpcDo_PlayBiteEffects(vector position)
	{
		PlayBiteEffects(position);
	}

	protected void PlayBiteEffects(vector position)
	{
		PlayBloodEffects(position);
		StainGround(position);
		StainMouth();
	}

	void SplashBlood(vector position)
	{
		PlayBloodEffects(position);
		Rpc(RpcDo_SplashBlood, position);
	}

	[RplRpc(RplChannel.Unreliable, RplRcver.Broadcast)]
	protected void RpcDo_SplashBlood(vector position)
	{
		PlayBloodEffects(position);
	}

	protected void PlayBloodEffects(vector position)
	{
		foreach (ResourceName effect : m_aBiteEffects)
			PlayEffect(effect, position);
	}

	protected void StainGround(vector position)
	{
		if (m_aBiteStains.IsEmpty() || System.IsConsoleApp())
			return;

		World world = GetOwner().GetWorld();
		TraceParam trace = new TraceParam();
		trace.Start = position;
		trace.End = position - vector.Up * STAIN_REACH;
		trace.Flags = TraceFlags.WORLD | TraceFlags.ENTS;
		float hit = world.TraceMove(trace, IsGround);
		if (!trace.TraceEnt)
			return;

		vector ground = trace.Start + (trace.End - trace.Start) * hit;
		world.CreateDecal(trace.TraceEnt, ground + vector.Up * STAIN_DEPTH, -vector.Up, 0, STAIN_DEPTH * 2, Math.RandomFloat(0, Math.PI2), m_fBiteStainSize, 1, m_aBiteStains.GetRandomElement(), 0, 0xFFFFFFFF);
	}

	// A decal on the T-Rex lands where its body is at that moment and stays on that skin as it moves.
	protected void StainMouth()
	{
		if (m_iMouthStains >= MOUTH_STAIN_BITES || m_aBiteStains.IsEmpty() || System.IsConsoleApp())
			return;

		m_iMouthStains++;
		IEntity owner = GetOwner();
		vector centre = HeadCentre();
		vector right = owner.GetWorldTransformAxis(0);
		World world = owner.GetWorld();
		world.CreateDecal(owner, centre + right * MOUTH_STAIN_SIDE, -right, 0, MOUTH_STAIN_REACH, Math.RandomFloat(0, Math.PI2), MOUTH_STAIN_SIZE, 1, m_aBiteStains.GetRandomElement(), 0, 0xFFFFFFFF);
		world.CreateDecal(owner, centre - right * MOUTH_STAIN_SIDE, right, 0, MOUTH_STAIN_REACH, Math.RandomFloat(0, Math.PI2), MOUTH_STAIN_SIZE, 1, m_aBiteStains.GetRandomElement(), 0, 0xFFFFFFFF);
	}

	protected vector HeadCentre()
	{
		Physics physics = GetOwner().GetPhysics();
		vector mins, maxs;
		physics.GetGeomWorldBounds(physics.GetGeom("UCX_Head"), mins, maxs);
		return (mins + maxs) * 0.5;
	}

	// Blood falls past people, what they carry and loose props onto the ground, fixed objects or vehicles.
	protected bool IsGround(notnull IEntity entity)
	{
		IEntity root = entity.GetRootParent();
		if (ChimeraCharacter.Cast(root))
			return false;

		Physics physics = entity.GetPhysics();
		return !physics || !physics.IsDynamic() || Vehicle.Cast(root);
	}

	// The nearest enemy within bite reach of the line from hips to jaw.
	protected ChimeraCharacter FindBiteTarget()
	{
		vector transform[4];
		GetOwner().GetWorldTransform(transform);
		vector middle = transform[3] + transform[2] * (m_fJawDistance * 0.5);
		float radius = m_fJawDistance * 0.5 + m_fBiteRadius;
		QueryNearby(middle, radius);
		// Seated drivers can be absent from the world's dynamic character query.
		if (m_RaceTarget && !m_RaceTarget.GetCharacterController().IsDead()
			&& vector.DistanceSq(middle, m_RaceTarget.GetOrigin()) <= radius * radius && !m_aNearby.Contains(m_RaceTarget))
			m_aNearby.Insert(m_RaceTarget);

		ChimeraCharacter nearest;
		float nearestGap = m_fBiteRadius;
		foreach (ChimeraCharacter character : m_aNearby)
		{
			if (character != m_RaceTarget && !IsEnemy(character))
				continue;

			float gap = NeckGap(character);
			if (gap <= nearestGap && !IsOutOfReach(character))
			{
				nearest = character;
				nearestGap = gap;
			}
		}
		return nearest;
	}

	// The model drives its full-size body with a human skeleton raised to the T-Rex's hips, so a foot comes
	// down where the line from a hip through the human foot bone meets the ground.
	protected void Footfall(TNodeId hip, TNodeId foot)
	{
		if (m_Controller.IsDead())
			return;

		IEntity owner = GetOwner();
		vector hipBone[4];
		vector footBone[4];
		owner.GetAnimation().GetBoneMatrix(hip, hipBone);
		owner.GetAnimation().GetBoneMatrix(foot, footBone);
		vector hipPosition = hipBone[3];
		vector leg = footBone[3] - hipPosition;
		vector footPosition = owner.CoordToParent(hipPosition + leg * (hipPosition[1] / Math.Max(-leg[1], 0.1)));
		RaiseDust(footPosition);
		if (Replication.IsServer())
			Stomp(owner.CoordToParent(hipPosition), footPosition);
	}

	protected void Stomp(vector hipPosition, vector footPosition)
	{
		QueryNearby(footPosition, m_fStompRadius);
		foreach (ChimeraCharacter character : m_aNearby)
		{
			if (!IsOutOfReach(character) && !ShieldingVehicle(character, hipPosition))
				Crush(character);
		}
		foreach (Vehicle vehicle : m_aNearbyVehicles)
			HurtVehicle(vehicle, m_fStompVehicleDamage, footPosition);

		QueryNearby(footPosition, m_fKnockdownRadius);
		foreach (ChimeraCharacter character : m_aNearby)
		{
			if (CompartmentAccessComponent.GetVehicleIn(character) || IsOutOfReach(character))
				continue;

			RplComponent replication = RplComponent.Cast(character.FindComponent(RplComponent));
			if (!replication || replication.IsOwner())
				KnockDown(character);
			else
				Rpc(RpcDo_KnockDown, replication.Id());
		}
	}

	// A ragdoll can only be started, and timed, where the character is owned.
	[RplRpc(RplChannel.Reliable, RplRcver.Broadcast)]
	protected void RpcDo_KnockDown(RplId id)
	{
		RplComponent replication = RplComponent.Cast(Replication.FindItem(id));
		if (replication && replication.IsOwner())
			KnockDown(ChimeraCharacter.Cast(replication.GetEntity()));
	}

	protected void KnockDown(ChimeraCharacter character)
	{
		CharacterControllerComponent controller = character.GetCharacterController();
		controller.RefreshRagdoll(m_fKnockdownTime);
		controller.Ragdoll();
	}

	// The ground's own impact dust, as a vehicle landing on it raises.
	protected void RaiseDust(vector position)
	{
		TraceParam trace = new TraceParam();
		trace.Start = position + vector.Up;
		trace.End = position - vector.Up;
		trace.Flags = TraceFlags.WORLD | TraceFlags.ENTS;
		trace.Exclude = GetOwner();
		float hit = GetOwner().GetWorld().TraceMove(trace, null);
		GameMaterial ground = trace.SurfaceProps;
		if (ground && ground.GetParticleEffectInfo())
			PlayEffect(ground.GetParticleEffectInfo().GetBlastResource(m_iFootfallDust), trace.Start + (trace.End - trace.Start) * hit);
	}

	protected void PlayEffect(ResourceName effect, vector position)
	{
		if (effect.IsEmpty() || System.IsConsoleApp())
			return;

		vector transform[4];
		Math3D.MatrixIdentity4(transform);
		transform[3] = position;
		m_EffectParams.Transform = transform;
		ParticleEffectEntity.SpawnParticleEffect(effect, m_EffectParams);
	}

	// Each vehicle simulated here is knocked once per contact.
	protected void KnockVehicles(IEntity owner, float timeSlice)
	{
		if (timeSlice <= 0)
			return;

		vector transform[4];
		owner.GetWorldTransform(transform);
		vector velocity = (transform[3] - m_vLastPosition) / timeSlice;
		m_vLastPosition = transform[3];
		m_aTouching.Clear();
		owner.GetWorld().QueryEntitiesByOBB(BODY_MIN, BODY_MAX, transform, CollectTouching, null, EQueryEntitiesFlags.DYNAMIC);
		for (int i = m_aKnocked.Count() - 1; i >= 0; i--)
		{
			if (!m_aTouching.Contains(m_aKnocked[i]))
				m_aKnocked.Remove(i);
		}

		foreach (Vehicle vehicle : m_aTouching)
		{
			if (!m_aKnocked.Contains(vehicle) && Knock(vehicle, transform[3], velocity))
				m_aKnocked.Insert(vehicle);
		}
	}

	protected bool CollectTouching(IEntity entity)
	{
		Vehicle vehicle = Vehicle.Cast(entity);
		if (vehicle)
			m_aTouching.Insert(vehicle);
		return true;
	}

	// Sends the vehicle away from the T-Rex as from an impact between their masses.
	protected bool Knock(Vehicle vehicle, vector origin, vector velocity)
	{
		Physics physics = vehicle.GetPhysics();
		RplComponent replication = RplComponent.Cast(vehicle.FindComponent(RplComponent));
		if (!physics || !physics.IsDynamic() || (replication && replication.Role() != RplRole.Authority && !replication.IsOwnerProxy()))
			return false;

		vector centre = vehicle.CoordToParent(physics.GetCenterOfMass());
		vector away = centre - origin;
		away[1] = 0;
		away.Normalize();
		float meeting = vector.Dot(velocity - physics.GetVelocity(), away);
		if (meeting < m_fKnockSpeed)
			return false;

		float speed = meeting * (1 + KNOCK_BOUNCE) * MASS / (MASS + physics.GetMass());
		physics.ApplyImpulseAt(centre, (away + vector.Up * KNOCK_LIFT) * (speed * physics.GetMass()));
		return true;
	}

	protected void QueryNearby(vector centre, float radius)
	{
		m_aNearby.Clear();
		m_aNearbyVehicles.Clear();
		GetOwner().GetWorld().QueryEntitiesBySphere(centre, radius, CollectNearby, null, EQueryEntitiesFlags.DYNAMIC);
	}

	protected bool CollectNearby(IEntity entity)
	{
		ChimeraCharacter character = ChimeraCharacter.Cast(entity);
		if (character && character != GetOwner() && !character.GetCharacterController().IsDead())
			m_aNearby.Insert(character);

		Vehicle vehicle = Vehicle.Cast(entity);
		if (vehicle)
			m_aNearbyVehicles.Insert(vehicle);
		return true;
	}

	protected bool IsEnemy(ChimeraCharacter character)
	{
		if (m_fGuardRadius > 0)
		{
			if (!IsInGuardArea(character.GetOrigin()))
				return false;
			MS_PartyBoatGuestComponent guest = MS_PartyBoatGuestComponent.Cast(character.FindComponent(MS_PartyBoatGuestComponent));
			if (guest && guest.IsBeachGuest())
				return true;
		}
		FactionAffiliationComponent affiliation = FactionAffiliationComponent.Cast(character.FindComponent(FactionAffiliationComponent));
		if (!m_Faction || !affiliation)
			return false;

		Faction faction = affiliation.GetAffiliatedFaction();
		return faction && m_Faction.IsFactionEnemy(faction);
	}

	protected bool IsInGuardArea(vector position)
	{
		return vector.DistanceSqXZ(m_vGuardHome, position) <= m_fGuardRadius * m_fGuardRadius;
	}

	void BeginRacePursuit()
	{
		m_RaceRoofTrace = new TraceParam();
		m_RaceRoofTrace.Flags = TraceFlags.ENTS;
		m_RaceRoofTrace.LayerMask = EPhysicsLayerPresets.Projectile;
	}

	// Under a building, or on foot with their chest above the jaw's reach.
	bool IsOutOfReach(ChimeraCharacter character)
	{
		if (!m_RaceRoofTrace)
			return false;

		World world = character.GetWorld();
		float reach = HeadCentre()[1] - GetOwner().GetOrigin()[1] + m_fBiteRadius;
		if (!CompartmentAccessComponent.GetVehicleIn(character)
			&& SCR_TerrainHelper.GetHeightAboveTerrain(character.AimingPosition(), world, true) > reach)
			return true;

		m_RaceRoofTrace.Start = character.EyePosition();
		m_RaceRoofTrace.End = m_RaceRoofTrace.Start + vector.Up * 50;
		return world.TraceMove(m_RaceRoofTrace, IsBuilding) < 1;
	}

	protected bool IsBuilding(notnull IEntity entity)
	{
		while (entity && !BaseBuilding.Cast(entity))
			entity = entity.GetParent();
		return entity != null;
	}

	void ClearRaceTarget() { m_RaceTarget = null; }

	// The tree keeps paths off water, and a path to a point in water fails, so such a destination becomes
	// the first dry ground on the line from it through the T-Rex.
	vector Ashore(vector destination)
	{
		IEntity owner = GetOwner();
		BaseWorld world = owner.GetWorld();
		vector back = owner.GetOrigin() - destination;
		back[1] = 0;
		float length = back.NormalizeSize() + SHORE_OVERRUN;
		for (float travelled = 0; travelled < length; travelled += SHORE_STEP)
		{
			vector point = destination + back * travelled;
			point[1] = world.GetSurfaceY(point[0], point[2]);
			if (ChimeraWorldUtils.TryGetWaterSurfaceSimple(world, point))
				continue;
			if (travelled == 0)
				return destination;
			return point;
		}
		return destination;
	}

	ChimeraCharacter SelectRaceTarget(ChimeraCharacter racer, MS_RaceTrack track, float progress, float chaseDistance)
	{
		m_RaceTarget = racer;
		vector origin = GetOwner().GetOrigin();
		float radius = chaseDistance;
		if (progress <= 0)
			radius += vector.DistanceXZ(origin, track.GetStart());
		if (racer)
			radius = Math.Min(radius, vector.DistanceXZ(origin, MP_VehicleCrew.GetCharacterPosition(racer)));
		float nearest = radius * radius;
		QueryNearby(origin, radius);
		foreach (ChimeraCharacter character : m_aNearby)
		{
			MS_PartyBoatGuestComponent guest = MS_PartyBoatGuestComponent.Cast(character.FindComponent(MS_PartyBoatGuestComponent));
			if (!guest || !guest.IsBeachGuest())
				continue;

			float distance = vector.DistanceSqXZ(origin, character.GetOrigin());
			if (distance >= nearest) continue;
			float guestProgress = track.Project(character.GetOrigin());
			if ((progress > 0 || guestProgress > 0) && (distance > chaseDistance * chaseDistance
				|| Math.AbsFloat(guestProgress - progress) > chaseDistance)) continue;
			if (IsOutOfReach(character)) continue;
			nearest = distance;
			m_RaceTarget = character;
		}
		return m_RaceTarget;
	}

	protected ChimeraCharacter FindGuardTarget(vector origin)
	{
		QueryNearby(m_vGuardHome, m_fGuardRadius);
		// A seated driver can be absent from the character query.
		foreach (Vehicle vehicle : m_aNearbyVehicles)
		{
			BaseCompartmentSlot seat = MP_VehicleCrew.PilotSeat(vehicle);
			if (!seat) continue;
			ChimeraCharacter driver = ChimeraCharacter.Cast(seat.GetOccupant());
			if (driver && !driver.GetCharacterController().IsDead() && !m_aNearby.Contains(driver))
				m_aNearby.Insert(driver);
		}
		ChimeraCharacter nearest;
		float nearestDistance = float.MAX;
		foreach (ChimeraCharacter character : m_aNearby)
		{
			if (!IsEnemy(character)) continue;
			float distance = vector.DistanceSqXZ(origin, character.GetOrigin());
			if (distance >= nearestDistance) continue;
			nearestDistance = distance;
			nearest = character;
		}
		return nearest;
	}

	bool TryGetGuardDestination(out vector destination, out IEntity aimTarget, out bool roam)
	{
		roam = false;
		if (!m_Controller || m_fGuardRadius <= 0)
			return false;

		destination = m_vGuardHome;
		aimTarget = null;
		IEntity owner = GetOwner();
		vector origin = owner.GetOrigin();
		World world = owner.GetWorld();
		if (MS_RaceModeModule.IsDriverInDecidedRace(m_GuardTarget) && !m_GuardTarget.GetCharacterController().IsDead())
			m_RaceTarget = m_GuardTarget;
		else
		{
			m_RaceTarget = null;
			if (!IsInGuardArea(origin))
				return true;
			float now = world.GetWorldTime();
			if (now >= m_fNextGuardSearch)
			{
				m_fNextGuardSearch = now + GUARD_SEARCH_INTERVAL_MS;
				m_GuardTarget = FindGuardTarget(origin);
			}
			if (!m_GuardTarget || m_GuardTarget.GetCharacterController().IsDead() || !IsInGuardArea(m_GuardTarget.GetOrigin()))
			{
				roam = true;
				return true;
			}
		}

		vector target = m_GuardTarget.GetOrigin();
		float reach = m_fJawDistance + m_fBiteRadius;
		if (vector.DistanceSqXZ(origin, target) <= reach * reach)
		{
			aimTarget = m_GuardTarget;
			// Let movement close the gap until the bite search can actually reach the target.
			if (m_BiteTarget == m_GuardTarget)
			{
				destination = origin;
				return true;
			}
		}
		destination = target;
		destination[1] = world.GetSurfaceY(destination[0], destination[2]);
		destination = Ashore(destination);
		return true;
	}

	// The intact vehicle that would stop a bullet from a point to a character's head, if any. Physics hulls
	// can enclose open seats.
	protected Vehicle ShieldingVehicle(ChimeraCharacter character, vector from)
	{
		TraceParam trace = new TraceParam();
		trace.Start = from;
		trace.End = character.EyePosition();
		trace.Flags = TraceFlags.ENTS;
		trace.LayerMask = EPhysicsLayerPresets.Projectile;
		GetOwner().GetWorld().TraceMove(trace, IsShield);
		return IntactVehicleOf(trace.TraceEnt);
	}

	protected bool IsShield(notnull IEntity entity)
	{
		return IntactVehicleOf(entity) != null;
	}

	// The intact vehicle an entity is part of, unless it is a person or something a person holds.
	protected Vehicle IntactVehicleOf(IEntity entity)
	{
		while (entity && !ChimeraCharacter.Cast(entity) && !Vehicle.Cast(entity))
			entity = entity.GetParent();

		Vehicle vehicle = Vehicle.Cast(entity);
		if (vehicle && vehicle.GetDamageManager() && vehicle.GetDamageManager().IsDestroyed())
			return null;
		return vehicle;
	}

	// Horizontal distance from the line between hips and jaw.
	protected float NeckGap(ChimeraCharacter character)
	{
		vector local = HorizontalLocal(character);
		local[2] = local[2] - Math.Clamp(local[2], 0, m_fJawDistance);
		return local.Length();
	}

	protected float JawGap(ChimeraCharacter character)
	{
		vector local = HorizontalLocal(character);
		local[2] = local[2] - m_fJawDistance;
		return local.Length();
	}

	// Position in the T-Rex's horizontal frame.
	protected vector HorizontalLocal(ChimeraCharacter character)
	{
		vector transform[4];
		GetOwner().GetWorldTransform(transform);
		vector offset = character.GetOrigin() - transform[3];
		return Vector(vector.Dot(offset, transform[0]), 0, vector.Dot(offset, transform[2]));
	}

	protected void Crush(ChimeraCharacter victim)
	{
		SCR_DamageManagerComponent damageManager = victim.GetDamageManager();
		vector hitPosDirNorm[3];
		hitPosDirNorm[0] = victim.GetOrigin();
		hitPosDirNorm[1] = -vector.Up;
		hitPosDirNorm[2] = vector.Up;
		SCR_DamageContext context = new SCR_DamageContext(EDamageType.MELEE, m_fStompDamage, hitPosDirNorm, victim, damageManager.GetDefaultHitZone(), Instigator.CreateInstigator(GetOwner()), null, -1, -1);
		context.damageEffect = new SCR_MeleeDamageEffect();
		damageManager.HandleDamage(context);
	}

	protected void HurtVehicle(Vehicle vehicle, float damage, vector position)
	{
		SCR_DamageManagerComponent damageManager = SCR_DamageManagerComponent.Cast(vehicle.FindComponent(SCR_DamageManagerComponent));
		if (!damageManager || damageManager.IsDestroyed())
			return;

		vector hitPosDirNorm[3];
		hitPosDirNorm[0] = position;
		hitPosDirNorm[1] = -vector.Up;
		hitPosDirNorm[2] = vector.Up;
		SCR_DamageContext context = new SCR_DamageContext(EDamageType.COLLISION, damage, hitPosDirNorm, vehicle, damageManager.GetDefaultHitZone(), Instigator.CreateInstigator(GetOwner()), null, -1, -1);
		damageManager.HandleDamage(context);
	}
}

modded class MS_RacePursuit
{
	protected MS_TRexComponent m_TRex;

	void MS_RacePursuit(IEntity pursuer, float lookAhead, float directChaseDistance)
	{
		m_TRex = MS_TRexComponent.Cast(pursuer.FindComponent(MS_TRexComponent));
		if (m_TRex) m_TRex.BeginRacePursuit();
	}

	override protected bool CanChaseRacer(IEntity racer)
	{
		return !m_TRex || !m_TRex.IsOutOfReach(ChimeraCharacter.Cast(racer));
	}

	override protected IEntity SelectTarget(IEntity racer, MS_RaceTrack track, float progress)
	{
		if (m_TRex)
			return m_TRex.SelectRaceTarget(ChimeraCharacter.Cast(racer), track, progress, m_fDirectChaseDistance);
		return super.SelectTarget(racer, track, progress);
	}

	override protected vector GetDestination(MS_RaceTrack track, MS_Racer selected)
	{
		vector destination = super.GetDestination(track, selected);
		if (m_TRex)
			return m_TRex.Ashore(destination);
		return destination;
	}

	override void Stop()
	{
		if (m_TRex)
			m_TRex.ClearRaceTarget();
		super.Stop();
	}
}

class MS_AITaskTRexGuardDestination : AITaskScripted
{
	protected static const string DESTINATION = "Destination";
	protected static const string AIM_TARGET = "AimTarget";
	protected static const string ROAM = "Roam";
	protected static ref TStringArray s_aOutputs = {DESTINATION, AIM_TARGET, ROAM};

	static override bool VisibleInPalette() { return true; }
	override TStringArray GetVariablesOut() { return s_aOutputs; }

	override ENodeResult EOnTaskSimulate(AIAgent owner, float dt)
	{
		IEntity character = owner.GetControlledEntity();
		if (!character)
			return ENodeResult.FAIL;

		MS_TRexComponent rex = MS_TRexComponent.Cast(character.FindComponent(MS_TRexComponent));
		vector destination;
		IEntity aimTarget;
		bool roam;
		if (!rex || !rex.TryGetGuardDestination(destination, aimTarget, roam))
			return ENodeResult.FAIL;

		SetVariableOut(ROAM, roam);
		SetVariableOut(DESTINATION, destination);
		if (aimTarget)
			SetVariableOut(AIM_TARGET, aimTarget);
		else
			ClearVariable(AIM_TARGET);
		return ENodeResult.RUNNING;
	}
}

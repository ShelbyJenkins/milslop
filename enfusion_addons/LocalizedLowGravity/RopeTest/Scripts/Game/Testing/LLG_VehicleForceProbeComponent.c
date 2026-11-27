// Isolated live-engine diagnostic. Never attach to a player or production vehicle.
[ComponentEditorProps(category: "GameScripted/Localized Low Gravity/Testing", description: "Isolated empty-vehicle force timing and ownership diagnostics. Never attach to ordinary vehicles.")]
class LLG_VehicleForceProbeComponentClass : ScriptComponentClass {}

class LLG_VehicleForceProbeComponent : ScriptComponent
{
	[Attribute("1", UIWidgets.CheckBox, "Enable AUTOMATED EMPTY-vehicle test loads and ownership transfers. Keep OFF for attended driving."), RplProp()]
	protected bool m_bEnabled;
	[Attribute("0", UIWidgets.EditBox, "0=SIMULATE impulse, 1=FIXEDFRAME impulse, 2=FRAME impulse, 3=SIMULATE force, 4=FIXEDFRAME force, 5=FRAME force."), RplProp()]
	protected int m_iMode;
	[Attribute("0", UIWidgets.CheckBox, "Include remote-owner authority as the stock push action does."), RplProp()]
	protected bool m_bIncludeAuthority;
	[Attribute("0", UIWidgets.CheckBox, "Wait for a real local test connection, give this EMPTY vehicle to it, then take ownership back."), RplProp()]
	protected bool m_bOwnershipTest;
	[Attribute("0", UIWidgets.CheckBox, "Rope-only handoff: sustained horizontal 6 m/s^2 test load. Does not alter gravity or native prediction."), RplProp()]
	protected bool m_bLoadedMooring;
	[Attribute("8", UIWidgets.EditBox, "Seconds per ownership stage, clamped to 4..12.", params: "4 12 1"), RplProp()]
	protected float m_fStageDuration;
	[Attribute("0", UIWidgets.EditBox, "One initial horizontal kick, delta-v in m/s, clamped to 0..8. Automated EMPTY-vehicle test only.", params: "0 8 0.5"), RplProp()]
	protected float m_fLaunchDeltaV;
	protected bool m_bKickApplied;
	[RplProp(onRplName: "OnStageChanged")]
	protected int m_Stage;
	[RplProp()]
	protected string m_sLabel;
	protected float m_Time;
	protected float m_LogTime;
	protected float m_AppliedSeconds;
	protected int m_Applications;
	protected VehicleBaseSimulation m_Vehicle;
	protected float m_ConnectionTime;
	protected int m_RemotePlayerId;
	protected vector m_PreviousCenter;
	protected vector m_PreviousVelocity;
	protected bool m_bHasPrevious;
	protected float m_PeakMotionResidual;
	protected float m_PeakSpeed;
	protected float m_PreviousWorldTime;

	override void OnPostInit(IEntity owner)
	{
		SetEventMask(owner, EntityEvent.INIT | EntityEvent.FRAME | EntityEvent.FIXEDFRAME | EntityEvent.SIMULATE);
		owner.SetFlags(EntityFlags.ACTIVE);
	}
	override void EOnInit(IEntity owner)
	{
		m_Vehicle = VehicleBaseSimulation.Cast(owner.FindComponent(VehicleBaseSimulation));
		if (!Replication.IsClient())
		{
			m_sLabel = owner.GetName();
			Replication.BumpMe();
		}
	}
	protected void Apply(IEntity owner, float dt, int phase)
	{
		if (!m_bEnabled)
			return;
		float forceEnd = 2.5;
		if (m_bLoadedMooring)
			forceEnd = Math.Clamp(m_fStageDuration, 4, 12);
		if (SCR_Global.IsEditMode() || m_Time < 0.5 || m_Time >= forceEnd || dt <= 0 || m_iMode % 3 != phase)
			return;
		if (m_bOwnershipTest && (m_Stage == 0 || m_Stage > LastStage()))
			return;
		bool canApply = IsLocalOwner(owner);
		if (m_bIncludeAuthority && !Replication.IsClient())
			canApply = true;
		if (!canApply)
			return;
		// No occupied vehicles, controller inputs or teleports.
		Vehicle vehicle = Vehicle.Cast(owner);
		if (vehicle && vehicle.IsOccupied())
			return;
		Physics physics = owner.GetPhysics();
		if (!physics || !physics.IsDynamic())
			return;
		physics.SetActive(ActiveState.ACTIVE);
		vector force = Vector(2, 0, 0) * physics.GetMass();
		if (m_bLoadedMooring)
			force = Vector(6, 0, 0) * physics.GetMass();
		if (m_bLoadedMooring && m_Stage == 1 && !m_bKickApplied)
		{
			m_bKickApplied = true;
			vector kick = Vector(Math.Clamp(m_fLaunchDeltaV, 0, 8), 0, 0) * physics.GetMass();
			physics.ApplyImpulse(kick);
			PrintFormat("[LLG-ROPE-TEST-KICK] %1 client=%2 impulse=%3 velocity=%4", m_sLabel, Replication.IsClient(), kick, physics.GetVelocity());
		}
		if (m_iMode < 3)
			physics.ApplyImpulse(force * dt);
		else
			physics.ApplyForce(force);
		m_AppliedSeconds += dt;
		m_Applications++;
	}
	protected int LastStage()
	{
		if (m_bLoadedMooring)
			return 4;
		return 2;
	}
	protected bool IsLocalOwner(IEntity owner)
	{
		RplComponent rpl = RplComponent.Cast(owner.FindComponent(RplComponent));
		return !rpl || rpl.IsOwner();
	}
	protected void OnStageChanged()
	{
		m_Time = 0;
		m_LogTime = 0;
		m_AppliedSeconds = 0;
		m_Applications = 0;
		m_PeakMotionResidual = 0;
		m_PeakSpeed = 0;
		PrintFormat("[LLG-FORCE-STAGE] %1 stage=%2 client=%3 includeAuthority=%4", m_sLabel, m_Stage, Replication.IsClient(), m_bIncludeAuthority);
	}
	protected void UpdateOwnershipTest(IEntity owner, float dt)
	{
		if (!m_bOwnershipTest || Replication.IsClient() || m_Stage > LastStage())
			return;
		Vehicle vehicle = Vehicle.Cast(owner);
		if (!vehicle || vehicle.IsOccupied())
			return;
		RplComponent rpl = RplComponent.Cast(owner.FindComponent(RplComponent));
		if (!rpl || !rpl.Id().IsValid())
			return;
		if (m_Stage == 0)
		{
			array<int> players = {};
			GetGame().GetPlayerManager().GetPlayers(players);
			foreach (int id : players)
			{
				PlayerController controller = GetGame().GetPlayerManager().GetPlayerController(id);
				if (!controller || !controller.GetRplIdentity().IsValid() || controller.GetRplIdentity() == RplIdentity.Local())
					continue;
				m_ConnectionTime += dt;
				if (m_ConnectionTime < 10)
					return;
				rpl.GiveExt(controller.GetRplIdentity(), false);
				m_RemotePlayerId = id;
				m_Stage = 1;
				Replication.BumpMe();
				OnStageChanged();
				return;
			}
		}
		else if (m_Time >= Math.Clamp(m_fStageDuration, 4, 12))
		{
			if (m_Stage % 2 == 1)
				rpl.GiveExt(RplIdentity.Local(), false);
			else if (m_Stage < LastStage())
			{
				PlayerController controller = GetGame().GetPlayerManager().GetPlayerController(m_RemotePlayerId);
				if (!controller || !GetGame().GetPlayerManager().IsPlayerConnected(m_RemotePlayerId))
				{
					m_Stage = LastStage() + 1;
					Replication.BumpMe();
					OnStageChanged();
					return;
				}
				rpl.GiveExt(controller.GetRplIdentity(), false);
			}
			m_Stage++;
			Replication.BumpMe();
			OnStageChanged();
		}
	}
	override void EOnSimulate(IEntity owner, float timeSlice) { Apply(owner, timeSlice, 0); }
	override void EOnFixedFrame(IEntity owner, float timeSlice) { Apply(owner, timeSlice, 1); }
	override void EOnFrame(IEntity owner, float timeSlice)
	{
		if (!m_bEnabled || SCR_Global.IsEditMode())
			return;
		UpdateOwnershipTest(owner, timeSlice);
		m_Time += timeSlice;
		// Wake the isolated fixture before expecting SIMULATE callbacks.
		if (m_iMode % 3 == 0 && m_Time >= 0.5 && m_Time < 2.5 && (!m_bOwnershipTest || (m_Stage > 0 && m_Stage <= LastStage())))
		{
			if (IsLocalOwner(owner) || (m_bIncludeAuthority && !Replication.IsClient()))
			{
				Physics wakePhysics = owner.GetPhysics();
				if (wakePhysics && !wakePhysics.IsActive())
					wakePhysics.SetActive(ActiveState.ACTIVE);
			}
		}
		Apply(owner, timeSlice, 2);
		Physics motionPhysics = owner.GetPhysics();
		if (motionPhysics && m_bLoadedMooring)
		{
			vector center = owner.CoordToParent(motionPhysics.GetCenterOfMass());
			vector velocity = motionPhysics.GetVelocity();
			float now = owner.GetWorld().GetWorldTime() * 0.001;
			float elapsed = now - m_PreviousWorldTime;
			// Native remote-proxy deactivation creates observation gaps. Do not
			// mislabel several seconds of unobserved travel as a one-frame jump.
			if (m_bHasPrevious && elapsed > 0 && elapsed < 0.25)
			{
				vector expectedDelta = (m_PreviousVelocity + velocity) * (0.5 * elapsed);
				m_PeakMotionResidual = Math.Max(m_PeakMotionResidual, (center - m_PreviousCenter - expectedDelta).Length());
			}
			m_PreviousCenter = center;
			m_PreviousWorldTime = now;
			m_PreviousVelocity = velocity;
			m_bHasPrevious = true;
			m_PeakSpeed = Math.Max(m_PeakSpeed, velocity.Length());
		}
		m_LogTime += timeSlice;
		if (m_Time > Math.Clamp(m_fStageDuration, 4, 12) - 0.1 || m_LogTime < 0.25 || (m_bOwnershipTest && (m_Stage == 0 || m_Stage > LastStage())))
			return;
		m_LogTime = 0;
		Physics physics = owner.GetPhysics();
		if (!physics)
			return;
		vector direct[4], world[4], vehicleTransform[4];
		physics.GetDirectWorldTransform(direct);
		physics.GetWorldTransform(world);
		vector vehicleVelocity;
		if (m_Vehicle)
		{
			m_Vehicle.GetWorldTransform(vehicleTransform);
			vehicleVelocity = m_Vehicle.GetVelocity();
		}
		PrintFormat("[LLG-FORCE-PROBE] %1 mode=%2 client=%3 owner=%4 t=%5 count=%6 appliedSeconds=%7 entity=%8 direct=%9", m_sLabel, m_iMode, Replication.IsClient(), IsLocalOwner(owner), m_Time, m_Applications, m_AppliedSeconds, owner.GetOrigin(), direct[3]);
		PrintFormat("[LLG-FORCE-STATE] %1 world=%2 vehicle=%3 physicsVelocity=%4 vehicleVelocity=%5 com=%6 totalForce=%7", m_sLabel, world[3], vehicleTransform[3], physics.GetVelocity(), vehicleVelocity, physics.GetCenterOfMass(), physics.GetTotalForce());
		if (m_bLoadedMooring)
		{
			LLG_MooringBodyComponent mooring = LLG_MooringBodyComponent.Cast(owner.FindComponent(LLG_MooringBodyComponent));
			if (mooring)
				PrintFormat("[LLG-HANDOFF-METRIC] %1 stage=%2 client=%3 peakAppliedAcceleration=%4 peakFrameResidual=%5 peakSpeed=%6", m_sLabel, m_Stage, Replication.IsClient(), mooring.GetPeakAppliedAcceleration(), m_PeakMotionResidual, m_PeakSpeed);
		}
	}
}
